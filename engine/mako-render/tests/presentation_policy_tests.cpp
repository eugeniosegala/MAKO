/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "presentation_policy.hpp"
#include "swapchain/application_acquire_budget.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace mako::layer;
using namespace std::chrono_literals;

namespace {

    void expect(const bool condition, const std::string_view message) {
        if (condition)
            return;
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }

    void testSmoothCadenceCapFollowsActivePlan() {
        const SmoothCadenceBaseCap::TimePoint start{};
        for (const uint32_t target : {60U, 90U, 120U, 144U}) {
            for (size_t validated = 3; validated <= 5; ++validated) {
                for (size_t active = 2; active <= validated; ++active) {
                    SmoothCadenceBaseCap cap;
                    const double activeCap = static_cast<double>(target) / active;
                    SmoothCadenceBaseCap::SchedulerState snapshot{
                        .validatedGenerationLimit = validated - 1,
                        .stableCadenceLimit = active - 1,
                        .smoothedBaseFps = activeCap * 0.97,
                    };
                    static_cast<void>(cap.update(start, true, target, snapshot));
                    auto result = cap.update(start + 1s, true, target, snapshot);
                    if (active == 2) {
                        // FF7 accepted 3x capacity but retained a 2x plan.
                        // Its ordinary half-target cap must remain authoritative.
                        expect(!result.framesPerSecond && !result.changed,
                            "validated higher capacity throttled an active 2x plan");
                    } else {
                        expect(result.framesPerSecond && result.changed &&
                                result.multiplier == active &&
                                std::abs(*result.framesPerSecond - activeCap) < 0.001,
                            "integer cap did not match the active constant plan");
                    }
                }
            }
        }

        SmoothCadenceBaseCap cap;
        SmoothCadenceBaseCap::SchedulerState snapshot{
            .validatedGenerationLimit = 4,
            .smoothedBaseFps = 24.0,
        };
        static_cast<void>(cap.update(start, true, 120, snapshot));
        expect(cap.update(start + 1s, true, 120, snapshot).framesPerSecond == 24.0,
            "validated 5x workload could not qualify without a constant plan");
        snapshot.stableCadenceLimit = 2;
        snapshot.smoothedBaseFps = 39.0;
        auto result = cap.update(start + 2s, true, 120, snapshot);
        expect(!result.framesPerSecond && result.changed,
            "newly accepted 3x plan retained the old 5x cap during qualification");
        result = cap.update(start + 3s, true, 120, snapshot);
        expect(result.framesPerSecond == 40.0 && result.multiplier == 3,
            "active 3x plan could not qualify after releasing a stricter cap");
        snapshot.stableCadenceLimit = 1;
        result = cap.update(start + 3010ms, true, 120, snapshot);
        expect(!result.framesPerSecond && result.changed,
            "newly accepted 2x plan did not immediately release the 3x cap");

        // A lower-load measurement must still override the retained plan.
        snapshot.stableCadenceLimit = 2;
        snapshot.efficiencyProbeGenerationLimit = 1;
        result = cap.update(start + 4s, true, 120, snapshot);
        expect(result.framesPerSecond == 60.0 && result.multiplier == 2,
            "active cadence prevented a lower-load efficiency probe");
    }

    void testOrderedAcquireUsesExplicitFailureOnly() {
        OrderedAcquireRecovery recovery;
        const auto now = OrderedAcquireRecovery::TimePoint{};

        recovery.armTransitionRecreation();
        expect(recovery.transitionRecoveryActive(),
            "explicit transition did not arm one recreation permission");
        const auto healthy = recovery.observe(now, false, false, false);
        expect(!healthy.quarantined && !recovery.active() &&
                !recovery.transitionRecoveryActive() &&
                !recovery.signalRecreation(),
            "successful generated-image transport was treated as a failure");

        recovery.armTransitionRecreation();
        const auto failed = recovery.observe(now, true, false, false);
        expect(failed.quarantined && failed.timedOut &&
                failed.retryDelay == 250ms && recovery.active(),
            "explicit Vulkan timeout did not enter bounded native backoff");
        expect(recovery.signalRecreation() && !recovery.signalRecreation(),
            "transition-scoped recreation was not one-shot");
    }

    void testOrderedAcquireBackoffAndProbeAreFinite() {
        OrderedAcquireRecovery recovery;
        const auto start = OrderedAcquireRecovery::TimePoint{};
        const auto failed = recovery.observe(start, true);
        expect(recovery.beforePresent(start + 249ms).bypassGeneration,
            "direct acquire failure retried before its backoff");
        auto decision = recovery.beforePresent(start + failed.retryDelay);
        expect(decision.beginHistoryWarmup && decision.limitGeneratedFrames &&
                decision.preacquireGeneratedFrame &&
                decision.boundedAcquireProbe,
            "direct acquire failure did not reach one bounded retry");
        const auto missed = recovery.reportNonblockingProbeUnavailable(
            start + failed.retryDelay
        );
        expect(missed.quarantined && missed.boundedProbeFailed &&
                missed.retryDelay == 500ms,
            "failed bounded probe did not return to finite backoff");
        decision = recovery.beforePresent(
            start + failed.retryDelay + missed.retryDelay
        );
        expect(decision.boundedAcquireProbe,
            "second direct retry did not become eligible");
        const auto recovered = recovery.observe(
            start + failed.retryDelay + missed.retryDelay,
            false, false, true
        );
        expect(recovered.recovered && !recovery.active(),
            "successful bounded probe did not end direct recovery");
    }

    void testExternalInterruptionDiscardsOldFailure() {
        OrderedAcquireRecovery recovery;
        const auto now = OrderedAcquireRecovery::TimePoint{};
        recovery.armTransitionRecreation();
        static_cast<void>(recovery.observe(now, true));
        recovery.pauseForExternalInterruption();
        const auto decision = recovery.beforePresent(now + 1s);
        expect(!recovery.active() && !recovery.transitionRecoveryActive() &&
                !recovery.signalRecreation() &&
                !decision.bypassGeneration &&
                !decision.preacquireGeneratedFrame,
            "menu interruption resumed stale acquire recovery evidence");
    }

    void testFifoSourceOverrunEndsTwoXHandoff() {
        using TimePoint = SmoothCadencePacerHandoff::TimePoint;
        const TimePoint start{};
        const auto at = [start](const double seconds) {
            return start + std::chrono::duration_cast<TimePoint::duration>(
                std::chrono::duration<double>(seconds)
            );
        };
        // Deterministic arrival jitter keeps every sample repeatable.
        uint32_t seed = 1;
        const auto jitter = [&seed](const double maximum) {
            seed = seed * 1664525U + 1013904223U;
            return maximum * static_cast<double>(seed >> 8) /
                static_cast<double>(1U << 24);
        };

        // A source that waits on presentation blocks while the 2x FIFO queue
        // holds `queuedFrames` real frames; the display drains one every
        // multiplier refreshes. Hitches and loading stalls drain the queue,
        // after which the game refills it as fast as its frame work allows.
        // The handoff starts from a nearly empty queue, and work below one
        // admitted interval models a higher rung entering above that rate.
        const auto pacedSourceRetainsHandoff = [&](const uint32_t reportedHz,
                const double actualHz, const double workFraction,
                const size_t queuedFrames, const size_t generationLimit = 1) {
            SmoothCadencePacerHandoff handoff;
            const double admitted =
                static_cast<double>(generationLimit + 1) / actualHz;
            double nextSlot = admitted;
            double returned = 0.0;
            size_t queued = 1;
            for (size_t frame = 0; returned < 60.0; ++frame) {
                double work = admitted * workFraction + jitter(admitted * 0.3);
                if (frame % 47 == 0)
                    work += admitted * 3.5;
                if (frame % 997 == 500)
                    work += 0.3;
                const double arrival = returned + work;
                for (; nextSlot <= arrival; nextSlot += admitted) {
                    if (queued > 0)
                        --queued;
                }
                const auto decision = handoff.update(
                    at(arrival), generationLimit, false, reportedHz
                );
                if (!decision.active || decision.sourceOverrun)
                    return false;
                returned = arrival;
                for (; queued >= queuedFrames; nextSlot += admitted) {
                    returned = nextSlot;
                    --queued;
                }
                ++queued;
            }
            return true;
        };
        // Steam Deck LCD 40-60 Hz, OLED 45-90 Hz, and desktop 120/144 Hz.
        // Gamescope rounds the panel's millihertz refresh to the nearest
        // hertz, so its report is at most 0.5 Hz slow; 2 Hz keeps a 4x margin.
        for (const uint32_t refreshHz : {40U, 45U, 50U, 60U, 72U, 90U, 120U, 144U}) {
            for (const double workFraction : {0.2, 0.7, 0.95}) {
                for (const size_t queuedFrames : {size_t{2}, size_t{3}}) {
                    expect(pacedSourceRetainsHandoff(
                            refreshHz, refreshHz, workFraction, queuedFrames),
                        "a FIFO-paced 2x source was treated as a source overrun");
                    for (const double slowReportHz : {0.5, 2.0}) {
                        expect(pacedSourceRetainsHandoff(refreshHz,
                                refreshHz + slowReportHz, workFraction, queuedFrames),
                            "a slow refresh report was treated as a source overrun");
                    }
                }
            }
        }
        // VRR 3x-5x rungs, including sources entering up to 25% above their
        // admission rate before FIFO pulls them down. Six output images hold
        // at most two real frames at 3x.
        for (const uint32_t refreshHz : {60U, 90U, 120U, 144U}) {
            for (const size_t generationLimit : {size_t{2}, size_t{3}, size_t{4}}) {
                for (const double workFraction : {0.2, 0.8, 0.95}) {
                    for (const size_t queuedFrames : {size_t{1}, size_t{2}}) {
                        for (const double slowReportHz : {0.5, 3.0}) {
                            expect(pacedSourceRetainsHandoff(refreshHz,
                                    refreshHz + slowReportHz, workFraction,
                                    queuedFrames, generationLimit),
                                "a FIFO-paced higher rung was treated as a source overrun");
                        }
                    }
                }
            }
        }

        // A game with its own clock keeps delivering at that rate on average.
        const auto overrunAfter = [&](SmoothCadencePacerHandoff& handoff,
                const double sourceHz,
                const std::optional<uint32_t> refreshHz,
                const double from, const double seconds,
                const size_t generationLimit = 1,
                const double jitterFraction = 0.5) -> std::optional<double> {
            const double interval = 1.0 / sourceHz;
            double previous = from - interval;
            for (double tick = 0.0; tick < seconds; tick += interval) {
                const double arrival = std::max(
                    from + tick + jitter(interval * jitterFraction),
                    previous + 0.0005
                );
                previous = arrival;
                const auto decision = handoff.update(
                    at(arrival), generationLimit, false, refreshHz
                );
                if (decision.sourceOverrun) {
                    expect(!decision.active && decision.changed &&
                            decision.previousGenerationLimit == generationLimit,
                        "a source overrun did not restore the rung's normal pacing");
                    return arrival - from;
                }
            }
            return std::nullopt;
        };
        // In-game limiters at half refresh whose timers round slightly fast,
        // such as 33 ms at 60 Hz, 22 ms at 90 Hz, and 16.5 ms at 120 Hz.
        for (const auto& [sourceHz, refreshHz] : std::array{
                std::pair{1.0 / 0.033, 60U}, std::pair{1.0 / 0.022, 90U},
                std::pair{1.0 / 0.0165, 120U}, std::pair{30.0, 60U},
                std::pair{45.0, 90U}}) {
            SmoothCadencePacerHandoff handoff;
            expect(!overrunAfter(handoff, sourceHz, refreshHz, 0.0, 60.0) &&
                    !overrunAfter(handoff, sourceHz, refreshHz, 60.0, 60.0, 1, 0.9) &&
                    handoff.active(),
                "a half-refresh in-game limiter was treated as a source overrun");
        }

        // Independent clocks that overfill 2x FIFO: id Tech 4's 62.5 Hz tick,
        // a 30 ms tick at 60 Hz, and a 20 ms tick at 90 Hz.
        for (const auto& [sourceHz, refreshHz] : std::array{
                std::pair{62.5, 60U}, std::pair{62.5, 90U},
                std::pair{62.5, 120U}, std::pair{1.0 / 0.030, 60U},
                std::pair{50.0, 90U}}) {
            for (const double jitterFraction : {0.5, 1.2}) {
                SmoothCadencePacerHandoff handoff;
                const auto overrun = overrunAfter(
                    handoff, sourceHz, refreshHz, 0.0, 10.0, 1, jitterFraction
                );
                expect(overrun && *overrun > 3.0 && *overrun < 4.5,
                    "an independent game clock did not end its 2x FIFO handoff after three windows");
            }
        }
        for (const uint32_t refreshHz : {60U, 90U, 120U}) {
            SmoothCadencePacerHandoff handoff;
            const auto overrun = overrunAfter(handoff, 62.5, refreshHz, 0.0, 10.0);
            expect(overrun && *overrun > 3.0 && *overrun < 4.0,
                "a 62.5 Hz game clock did not end its 2x FIFO handoff after three windows");
            auto decision = handoff.update(at(300.0), 1, false, refreshHz);
            expect(!decision.active,
                "an overrun 2x FIFO handoff retried against the same game clock");
            decision = handoff.update(at(300.0), 2, false, refreshHz);
            expect(decision.active && decision.generationLimit == 2,
                "a 2x source overrun blocked a separately validated 3x rung");
            handoff.reset();
            decision = handoff.update(at(301.0), 1, false, refreshHz);
            expect(decision.active && decision.changed,
                "an explicit reset did not re-arm the 2x FIFO handoff");
        }

        // Higher VRR rungs use their own admission rate: refresh divided by
        // outputs per real frame. A limiter exactly at that rate is retained.
        for (const auto& [sourceHz, generationLimit] : std::array{
                std::pair{40.0, size_t{2}}, std::pair{30.0, size_t{3}},
                std::pair{24.0, size_t{4}}}) {
            SmoothCadencePacerHandoff handoff;
            expect(!overrunAfter(handoff, sourceHz, 120, 0.0, 60.0,
                        generationLimit, 0.9) &&
                    handoff.activeGenerationLimit() == generationLimit,
                "a limiter at a higher rung's admission rate was treated as a source overrun");
        }
        // A 50 FPS clock at 3x, 40 at 4x, and 30 at 5x overfill 120 Hz FIFO.
        for (const auto& [sourceHz, generationLimit] : std::array{
                std::pair{50.0, size_t{2}}, std::pair{40.0, size_t{3}},
                std::pair{30.0, size_t{4}}}) {
            SmoothCadencePacerHandoff handoff;
            const auto overrun = overrunAfter(
                handoff, sourceHz, 120, 0.0, 10.0, generationLimit, 1.2
            );
            expect(overrun && *overrun > 3.0 && *overrun < 4.5,
                "an independent game clock did not end its higher-rung FIFO handoff");
            auto decision = handoff.update(at(300.0), generationLimit, false, 120);
            expect(!decision.active,
                "an overrun higher-rung FIFO handoff retried against the same game clock");
            decision = handoff.update(at(300.0), 1, false, 120);
            expect(decision.active && decision.generationLimit == 1,
                "a higher-rung source overrun blocked the separately eligible 2x handoff");
        }
        {
            SmoothCadencePacerHandoff handoff;
            expect(!overrunAfter(handoff, 62.5, std::nullopt, 0.0, 10.0) &&
                    handoff.active(),
                "an unknown refresh rate ended a 2x FIFO handoff");
        }
        {
            SmoothCadencePacerHandoff handoff;
            expect(!overrunAfter(handoff, 62.5, 120, 0.0, 2.6),
                "two surplus windows ended a 2x FIFO handoff");
            handoff.pauseForExternalInterruption();
            expect(!overrunAfter(handoff, 62.5, 120, 10.0, 2.6) &&
                    handoff.active(),
                "Steam menu focus retained earlier source-overrun evidence");
        }
    }

    void testApplicationAcquireBudgetHoldsZinkToItsRequest() {
        // Zink sizes its acquire window from the images it sees. MAKO adds
        // generated-frame images, so the window must follow the request.
        expect(ApplicationAcquireBudget::windowFor(3, 3) == 1 &&
                ApplicationAcquireBudget::windowFor(3, 2) == 2 &&
                ApplicationAcquireBudget::windowFor(4, 2) == 3 &&
                ApplicationAcquireBudget::windowFor(2, 3) == 1 &&
                ApplicationAcquireBudget::windowFor(3, 0) == 4,
            "application acquire window ignored the requested image count");

        expect(applicationAcquireBudgetApplies("mesa zink", 3, 6, 3),
            "a Zink swapchain with MAKO images received no acquire budget");
        for (const std::string_view engine : {"DXVK", "vkd3d", "", "Unity",
                "mesa zink 2", "Mesa Zink"}) {
            expect(!applicationAcquireBudgetApplies(engine, 3, 6, 3),
                "a non-Zink application received an acquire budget");
        }
        expect(!applicationAcquireBudgetApplies("mesa zink", 3, 3, 3) &&
                !applicationAcquireBudgetApplies("mesa zink", 3, 6, 0),
            "an acquire budget applied without MAKO images or a surface minimum");

        using namespace std::chrono_literals;
        ApplicationAcquireBudget budget(3, 3);
        expect(budget.waitForSlot(0ms),
            "an empty application window blocked its first acquire");
        budget.acquired();
        expect(!budget.waitForSlot(5ms),
            "a full application window admitted another acquire");
        // Zink presents on a worker thread while its GL thread waits.
        std::thread worker([&budget] {
            std::this_thread::sleep_for(20ms);
            budget.presented();
        });
        const auto waitStarted = ApplicationAcquireBudget::Clock::now();
        expect(budget.waitForSlot(5s) &&
                ApplicationAcquireBudget::Clock::now() - waitStarted < 4s,
            "an application present did not release a waiting acquire");
        worker.join();
        budget.presented();
        expect(budget.heldImages() == 0,
            "an extra application present underflowed the window");

        budget.acquired();
        std::thread destroyer([&budget] {
            std::this_thread::sleep_for(20ms);
            budget.close();
        });
        expect(budget.waitForSlot(5s),
            "swapchain destruction left an acquire waiting");
        destroyer.join();

        expect(budget.firstFallback() && !budget.firstFallback(),
            "an expired acquire budget wait was not reported exactly once");

        // An image released without a present must not stall later acquires.
        ApplicationAcquireBudget stale(3, 3);
        stale.acquired();
        expect(!stale.waitForSlot(5ms),
            "precondition failed: a full window admitted another acquire");
        stale.forgetHeldImages();
        expect(stale.waitForSlot(0ms) && stale.heldImages() == 0,
            "an expired acquire budget kept a stale image count");
    }

    void testCappedFifoBacklogDrainRetiresZinkQueue() {
        using Clock = CappedFifoBacklogDrain::Clock;
        using TimePoint = CappedFifoBacklogDrain::TimePoint;
        const TimePoint start{};
        const auto at = [start](const double seconds) {
            return start + std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(seconds));
        };
        const auto duration = [](const double seconds) {
            return std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(seconds));
        };

        {
            RealFramePacer pacer;
            const auto origin = Clock::time_point{} + std::chrono::hours(100000);
            static_cast<void>(pacer.schedule(origin, 60));
            const auto deadline = pacer.schedule(origin + 2ms, 60);
            const auto held = pacer.hold(deadline, duration(1.0 / 120.0));
            const auto next = pacer.schedule(held, 60);
            expect(held - deadline == duration(1.0 / 120.0) &&
                    next - held == duration(1.0 / 60.0),
                "a held real frame did not move the following cadence with it");
        }

        // A source capped at half refresh under 2x. Each hold retires one
        // queued output; acquires wait for a release until the queue empties.
        struct Run {
            size_t holds{0};
            size_t suspensions{0};
            double clearedAt{-1.0};
        };
        const auto run = [&](const uint32_t refreshHz, const size_t backlog,
                const double seconds, const double waitedShare = 1.0,
                const double capFps = 0.0, const double sourceFps = 0.0) {
            CappedFifoBacklogDrain drain;
            const double period = 1.0 / refreshHz;
            const double cap = capFps > 0.0 ? capFps : refreshHz / 2.0;
            const double source = sourceFps > 0.0 ? sourceFps : cap;
            size_t queued = backlog;
            size_t frame = 0;
            double accrued = 0.0;
            Run result;
            for (double now = 0.0; now < seconds; now += 1.0 / source, ++frame) {
                accrued += waitedShare;
                const bool waits = queued > 0 && accrued >= 1.0;
                if (waits)
                    accrued -= 1.0;
                const auto decision = drain.observe(at(now), cap, refreshHz,
                    duration(waits ? period * 0.6 : 0.00005));
                if (decision.hold > Clock::duration::zero()) {
                    expect(decision.hold == duration(period) &&
                            decision.holds >= 1 &&
                            decision.holds <= CappedFifoBacklogDrain::maximumHolds(cap, refreshHz),
                        "a FIFO backlog hold was not exactly one refresh");
                    ++result.holds;
                    if (queued != std::numeric_limits<size_t>::max() && queued > 0)
                        --queued;
                    if (queued == 0 && result.clearedAt < 0.0)
                        result.clearedAt = now;
                }
                if (decision.suspended)
                    ++result.suspensions;
            }
            return result;
        };
        // Steam Deck LCD 60 Hz, OLED 90 Hz, and 120/144 Hz displays.
        for (const uint32_t refreshHz : {60U, 90U, 120U, 144U}) {
            expect(run(refreshHz, 0, 120.0).holds == 0,
                "an unfilled FIFO queue paid a held frame");
            for (const size_t backlog : {size_t{1}, size_t{2}, size_t{3}}) {
                const auto drained = run(refreshHz, backlog, 60.0);
                expect(drained.holds == backlog && drained.clearedAt > 0.0 &&
                        drained.clearedAt < 0.6 * static_cast<double>(backlog) &&
                        drained.suspensions == 0,
                    "a capped FIFO backlog was not retired one refresh at a time");
            }
            // A bimodal majority of waiting frames still proves the backlog.
            expect(run(refreshHz, 2, 60.0, 0.55).holds == 2,
                "half-waiting windows did not drain a capped FIFO backlog");
            expect(run(refreshHz, 2, 60.0, 0.4).holds == 0,
                "a minority of waiting frames held a real frame");
            // Waits that holds cannot clear stop after a bounded episode.
            const auto stubborn = run(refreshHz, std::numeric_limits<size_t>::max(), 40.0);
            expect(stubborn.holds == 2 * 4 && stubborn.suspensions == 2,
                "persistent acquire waits kept holding real frames");
        }
        // Higher Fixed multipliers queue more outputs per real frame: a 5x cap
        // of 12 FPS at 60 Hz can leave six outputs behind one stall.
        for (const size_t multiplier : {size_t{3}, size_t{4}, size_t{5}}) {
            const double cap = 60.0 / static_cast<double>(multiplier);
            expect(CappedFifoBacklogDrain::maximumHolds(cap, 60) == multiplier + 2,
                "a higher multiplier did not scale its FIFO backlog hold limit");
            const auto deep = run(60, multiplier + 1, 60.0, 1.0, cap);
            expect(deep.holds == multiplier + 1 && deep.suspensions == 0,
                "a higher-multiplier FIFO backlog paused before it drained");
            const auto stubborn = run(60, std::numeric_limits<size_t>::max(), 40.0, 1.0, cap);
            expect(stubborn.holds == 2 * (multiplier + 2) && stubborn.suspensions == 2,
                "persistent higher-multiplier acquire waits kept holding real frames");
        }
        expect(CappedFifoBacklogDrain::maximumHolds(120.0, 120) == 4 &&
                CappedFifoBacklogDrain::maximumHolds(5.0, 240) == 8,
            "the FIFO backlog hold limit left its bounds");
        // Below the refresh-limited rate the queue cannot fill; even a
        // waiting window is evidence of the cap, not missing data.
        expect(run(120, 2, 60.0, 1.0, 40.0).holds == 2,
            "a lower cap ignored a proven FIFO backlog");
        // Arrival jitter a little below the cap still drains the backlog.
        expect(run(120, 2, 60.0, 1.0, 60.0, 54.0).holds == 2,
            "a source just below its cap kept its FIFO backlog");
        // Gamescope's frame limiter consumes slower than refresh: every
        // acquire waits, but the source falls below its cap, and no held
        // refresh drains a queue the limiter keeps full.
        struct Limited {
            uint32_t refreshHz;
            double cap;
            double source;
        };
        for (const auto limiter : std::array{Limited{120, 30.0, 15.0},
                Limited{120, 60.0, 30.0}, Limited{90, 45.0, 30.0},
                Limited{60, 30.0, 10.0}}) {
            const auto limited = run(limiter.refreshHz,
                std::numeric_limits<size_t>::max(), 40.0, 1.0, limiter.cap,
                limiter.source);
            expect(limited.holds == 0 && limited.suspensions == 0,
                "a frame limiter's full FIFO queue held real frames");
        }

        CappedFifoBacklogDrain drain;
        for (double now = 0.0; now < 10.0; now += 1.0 / 60.0) {
            expect(drain.observe(at(now), 60.0, 120U, std::nullopt).hold ==
                    Clock::duration::zero(),
                "a present without a generated acquire was counted as waiting");
        }
        const auto partialThen = [&](const double gap, const double cap) {
            CappedFifoBacklogDrain partial;
            double now = 0.0;
            for (; now < 0.45; now += 1.0 / 60.0)
                static_cast<void>(partial.observe(at(now), 60.0, 120U, 7ms));
            now += gap;
            Clock::duration held{};
            for (const double end = now + 0.2; now < end; now += 1.0 / 60.0)
                held += partial.observe(at(now), cap, 120U, 7ms).hold;
            return held;
        };
        expect(partialThen(0.0, 60.0) > Clock::duration::zero(),
            "precondition failed: continuous waits did not complete a window");
        expect(partialThen(0.3, 60.0) == Clock::duration::zero(),
            "a source stall kept partial FIFO backlog evidence");
        expect(partialThen(0.0, 59.0) == Clock::duration::zero(),
            "a cap change kept partial FIFO backlog evidence");
        expect(drain.observe(at(20.0), 0.0, 120U, 7ms).hold == Clock::duration::zero() &&
                drain.observe(at(20.1), 60.0, std::nullopt, 7ms).hold ==
                    Clock::duration::zero(),
            "an uncapped or unknown-refresh source held a real frame");
    }

    void testZinkFifoBacklogEndsHandoff() {
        using TimePoint = SmoothCadencePacerHandoff::TimePoint;
        using Clock = SmoothCadencePacerHandoff::Clock;
        const TimePoint start{};
        const auto at = [start](const double seconds) {
            return start + std::chrono::duration_cast<TimePoint::duration>(
                std::chrono::duration<double>(seconds));
        };
        const auto backlogAfter = [&](SmoothCadencePacerHandoff& handoff,
                const uint32_t refreshHz, const double from, const double seconds,
                const std::optional<double> waitFraction,
                const double waitedShare = 1.0) -> std::optional<double> {
            const double interval = 2.0 / refreshHz;
            double accrued = 0.0;
            for (double tick = 0.0; tick < seconds; tick += interval) {
                std::optional<Clock::duration> wait;
                if (waitFraction) {
                    accrued += waitedShare;
                    const bool waits = accrued >= 1.0;
                    if (waits)
                        accrued -= 1.0;
                    wait = std::chrono::duration_cast<Clock::duration>(
                        std::chrono::duration<double>(
                            waits ? *waitFraction / refreshHz : 0.00005));
                }
                const auto decision = handoff.update(
                    at(from + tick), 1, false, refreshHz, wait);
                expect(!decision.sourceOverrun,
                    "a FIFO-paced Zink source was treated as a source overrun");
                if (decision.presentationBacklog) {
                    expect(!decision.active && decision.changed &&
                            decision.previousGenerationLimit == 1,
                        "a Zink FIFO backlog did not restore the rung's normal pacing");
                    return tick;
                }
            }
            return std::nullopt;
        };
        for (const uint32_t refreshHz : {60U, 90U, 120U, 144U}) {
            SmoothCadencePacerHandoff handoff;
            const auto ended = backlogAfter(handoff, refreshHz, 0.0, 10.0, 0.6);
            expect(ended && *ended > 3.0 && *ended < 4.5,
                "a full Zink FIFO queue did not end the handoff after three windows");
            auto decision = handoff.update(at(300.0), 1, false, refreshHz, 0ms);
            expect(!decision.active,
                "a Zink FIFO backlog handoff retried against the same game clock");
            handoff.reset();
            decision = handoff.update(at(301.0), 1, false, refreshHz, 0ms);
            expect(decision.active && decision.changed,
                "an explicit reset did not re-arm the Zink FIFO handoff");
        }
        for (const uint32_t refreshHz : {60U, 90U, 120U, 144U}) {
            // Other engines never supply a wait, however long it would be.
            SmoothCadencePacerHandoff other;
            expect(!backlogAfter(other, refreshHz, 0.0, 60.0, std::nullopt) &&
                    other.active(),
                "a swapchain without an acquire window ended its handoff on waits");
            SmoothCadencePacerHandoff unfilled;
            expect(!backlogAfter(unfilled, refreshHz, 0.0, 60.0, 0.2) &&
                    unfilled.active(),
                "sub-threshold Zink acquire waits ended the handoff");
            SmoothCadencePacerHandoff minority;
            expect(!backlogAfter(minority, refreshHz, 0.0, 60.0, 0.6, 0.4) &&
                    minority.active(),
                "a minority of waiting Zink frames ended the handoff");
        }
        SmoothCadencePacerHandoff paused;
        expect(!backlogAfter(paused, 120, 0.0, 2.6, 0.6),
            "two backlog windows ended a Zink FIFO handoff");
        paused.pauseForExternalInterruption();
        expect(!backlogAfter(paused, 120, 10.0, 2.6, 0.6) && paused.active(),
            "Steam menu focus retained earlier Zink FIFO backlog evidence");
    }
}

void testNativeLatchPlacement() {
    using Clock = OrderedPresentTimeline::Clock;
    using TimePoint = Clock::time_point;
    const auto vblank0 = TimePoint{20s};
    // Headless Gamescope wakes about 5 ms before each vblank and shows a
    // frame at the first vblank whose wake-up it beats, held while its
    // requested time is later than that vblank. At 240 Hz the wake-up lies
    // more than a refresh early.
    constexpr auto latch = 5ms;
    for (const double refresh : {120., 240.}) {
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / refresh));
        const auto shownAt = [&](const TimePoint arrived, const TimePoint desired) {
            auto vblank = vblank0 + period * ((arrived + latch - vblank0) / period);
            while (vblank - latch < arrived)
                vblank += period;
            while (desired > vblank)
                vblank += period;
            return vblank;
        };
        const auto frameInterval = period * static_cast<int64_t>(refresh / 60);
        for (const bool enabled : {false, true}) {
            OrderedPresentTimeline timeline;
            if (enabled)
                timeline.enableNativeLatchPlacement();
            // A 60 FPS game arriving on the wake-up, 0.2 ms either side.
            std::optional<TimePoint> previousShown;
            int uneven = 0;
            bool waited = false;
            for (uint32_t frame = 0; frame < 120; ++frame) {
                const auto arrival = vblank0 + frameInterval * (frame + 1) - latch +
                    (frame % 2 == 0 ? -200us : 200us);
                // The bridge announces each source frame before scheduling it.
                timeline.observeSourceBatch(arrival, frame + 1);
                const auto slot = timeline.schedule(arrival, refresh, refresh, 1, false);
                waited = waited || !slot || slot->submitAt != arrival;
                timeline.submitted(frame + 1, slot->presentAt, arrival);
                const auto shown = shownAt(arrival, slot->presentAt);
                timeline.feedback(frame + 1, slot->presentAt, {}, {}, shown);
                if (frame >= 16 && previousShown && shown - *previousShown != frameInterval)
                    ++uneven;
                previousShown = shown;
            }
            expect(!waited, "native latch placement held the application's present");
            expect(enabled ? uneven == 0 : uneven > 0, enabled
                ? "a native output on Gamescope's latch edge still alternated vblanks"
                : "the latch-edge model did not reproduce alternating vblanks");
        }
    }
    // Off by default: the owned-timing timeline requests every native output
    // for its arrival.
    OrderedPresentTimeline plain;
    const auto first = plain.schedule(vblank0, 120, 120, 1, false);
    expect(first && first->presentAt == vblank0 && first->submitAt == vblank0,
        "native latch placement changed a timeline that did not enable it");
}

void testOrderedPresentationTimeline() {
    using Clock = OrderedPresentTimeline::Clock;
    const auto start = Clock::time_point{10s};
    for (const double refresh : {30., 40., 60., 90., 120., 144., 240.}) {
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / refresh));
        // A completion-limited application must not inherit a generated
        // batch's two-refresh lead while live Frame Generation is disabled.
        OrderedPresentTimeline native;
        auto completed = start;
        for (size_t frame = 0; frame < 120; ++frame) {
            const auto slot = native.schedule(completed, refresh, refresh, 1, false);
            expect(slot && slot->submitAt == completed && slot->presentAt == completed,
                "disabled generation delayed a completion-limited application");
            completed += period;
        }
        // Explicit policy changes must retain queued deadlines without a
        // stall. An active Fractional one-output turn still needs its
        // original readiness lead.
        OrderedPresentTimeline transition;
        const auto generated = transition.schedule(start, refresh, refresh, 3);
        const auto disabled = transition.schedule(start, refresh, refresh, 1, false);
        expect(disabled->presentAt == generated->presentAt + period &&
                disabled->submitAt == start,
            "live generation-off overtook queued output or stalled on its lead");
        const auto resumed = transition.schedule(disabled->presentAt, refresh, refresh, 1, true);
        expect(resumed->presentAt == disabled->presentAt + 2 * period,
            "active one-output turn lost its generated readiness lead");
        const auto stalled = transition.schedule(start + 2s, refresh, refresh, 1, false);
        expect(stalled->presentAt == start + 2s && stalled->submitAt == start + 2s,
            "disabled generation retained queue debt after a stall");
        for (size_t multiplier = 2; multiplier <= 5; ++multiplier) {
            // Returning from an application presentation wait does not prove
            // the next frame's asynchronous GPU work is ready. Preserve the
            // readiness lead even when an earlier deadline is still future.
            OrderedPresentTimeline completionLimited;
            auto ready = start;
            auto previousOutput = start;
            for (size_t batch = 0; batch < 60; ++batch) {
                for (size_t output = 0; output < multiplier; ++output) {
                    const auto slot = completionLimited.schedule(
                        ready, refresh, refresh, multiplier);
                    const auto lead = period * static_cast<int64_t>(multiplier);
                    expect(slot && slot->presentAt - ready >= lead &&
                            slot->presentAt > previousOutput,
                        "completion wait consumed asynchronous GPU readiness lead");
                    previousOutput = slot->presentAt;
                    ready = slot->submitAt;
                }
                ready = previousOutput + period / 4;
            }
            OrderedPresentTimeline timeline;
            auto now = start;
            auto last = start;
            for (size_t batch = 0; batch < 60; ++batch) {
                // Outputs arrive as a burst from each generated batch.
                for (size_t output = 0; output < multiplier; ++output) {
                    const auto slot = timeline.schedule(now, refresh, refresh, multiplier);
                    expect(slot && slot->presentAt > last,
                        "bridge burst overtook an earlier output");
                    now = slot->submitAt;
                    const auto lead = period * static_cast<int64_t>(multiplier);
                    expect(slot->presentAt - now >= lead &&
                            slot->presentAt - now <= lead + period,
                        "bridge queue escaped its refresh-relative bounds");
                    if (batch > 0)
                        expect(slot->presentAt - last == period,
                            "bridge burst lost uniform output spacing");
                    last = slot->presentAt;
                }
            }
            const auto late = timeline.schedule(now + 2s, refresh, refresh);
            expect(late->submitAt == now + 2s &&
                    late->presentAt == now + 2s + 2 * period,
                "loading stall left catch-up debt in the bridge");
        }
    }
    OrderedPresentTimeline timeline;
    const auto slow = timeline.schedule(start, 30, 120);
    const auto slowNext = timeline.schedule(start, 30, 120);
    expect(slowNext->presentAt - slow->presentAt >= 33ms &&
            slowNext->presentAt - slowNext->submitAt <= 42ms,
        "below-refresh target escaped its batch-relative queue bound");
    const auto changed = timeline.schedule(slowNext->submitAt, 240, 240);
    expect(changed->presentAt > slowNext->presentAt &&
            changed->presentAt - changed->submitAt <= 12500us,
        "live refresh/target change overtook queued output or lost its bound");
    expect(!timeline.schedule(start, 120, 120, 0) &&
            !timeline.schedule(start, 120, 120, GeneratedFramePlan::capacity + 2),
        "bridge accepted an unbounded generated batch");
    OrderedPresentTimeline fractional;
    auto last = start;
    for (size_t frame = 0; frame < 40; ++frame) {
        auto arrival = start + 50ms * static_cast<int64_t>(frame);
        const size_t count = frame % 2 == 0 ? 5 : 4;
        for (size_t output = 0; output < count; ++output) {
            const auto slot = fractional.schedule(arrival, 90, 120, count);
            expect(slot->presentAt > last && slot->presentAt - slot->submitAt < 64ms,
                "alternating fractional batches lost ordering or grew the queue");
            arrival = slot->submitAt;
            last = slot->presentAt;
        }
    }
    OrderedPresentTimeline growing;
    const auto small = growing.schedule(start, 120, 120, 2);
    const auto larger = growing.schedule(start + 10ms, 120, 120, 5);
    expect(larger->presentAt > small->presentAt &&
            larger->presentAt >= start + 10ms + 41666us,
        "increased generated workload reused a shorter readiness lead");
    for (const double invalid : {0., -1., 1001.,
            std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::quiet_NaN()}) {
        expect(!timeline.schedule(start, invalid, 120) &&
                !timeline.schedule(start, 120, invalid),
            "bridge accepted an invalid timing clock");
    }
}

void testBridgeCompositorReadiness() {
    using Timeline = OrderedPresentTimeline;
    using Clock = Timeline::Clock;
    const auto start = Clock::time_point{10s};
    const auto tick = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(1.0 / 120.0));
    const auto prime = [&](Timeline& timeline, uint32_t id, auto arrival, auto cost) {
        timeline.observeSourceBatch(arrival, id);
        const auto slot = timeline.schedule(arrival, 120, 120, 2);
        timeline.submitted(id, slot->presentAt, slot->submitAt);
        timeline.feedback(id, slot->presentAt, slot->submitAt + cost);
        return *slot;
    };

    // Different CPU arrival gaps with the same readiness evidence must not
    // change GPU allowance. Includes presentation waits, CPU hitches and load.
    for (const auto gap : {16ms, 26ms, 50ms, 80ms}) {
        Timeline timeline;
        prime(timeline, 1, start, tick);
        const auto arrival = start + 200ms;
        timeline.observeSourceBatch(arrival, 2);
        auto slot = timeline.schedule(arrival, 120, 120, 2);
        expect(slot->presentAt == arrival + tick,
            "CPU source interval changed compositor readiness");
        timeline.submitted(2, slot->presentAt, slot->submitAt);
        timeline.feedback(2, slot->presentAt, slot->submitAt + tick);
        timeline.observeSourceBatch(arrival + gap, 3);
        slot = timeline.schedule(arrival + gap, 120, 120, 2);
        expect(slot->presentAt == arrival + gap + tick,
            "presentation waiting fed back into source readiness");
    }

    // Closed loop: each application waits for its real image before supplying
    // another batch. Source timing includes our lead. It must converge instead
    // of multiplying that delay, with every output retaining a distinct slot.
    for (const double refresh : {30., 60., 90., 120., 240.}) {
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / refresh));
        for (size_t count = 2; count <= 5; ++count) {
            Timeline timeline;
            auto arrival = start;
            auto completedReal = start;
            uint32_t id = 0;
            for (uint64_t batch = 0; batch < 80; ++batch) {
                timeline.observeSourceBatch(arrival, batch);
                const auto ready = arrival + period / 2;
                auto last = arrival;
                std::optional<Timeline::Slot> firstOutput;
                uint32_t firstId{};
                std::optional<Timeline::Slot> lastOutput;
                for (size_t output = 0; output < count; ++output) {
                    const auto slot = timeline.schedule(arrival, refresh, refresh, count);
                    timeline.submitted(++id, slot->presentAt, slot->submitAt);
                    if (output == 0) {
                        firstOutput = slot;
                        firstId = id;
                    }
                    expect(slot->presentAt > last,
                        "completion-paced outputs lost ordering");
                    // The real wait releases at compositor refresh, not at
                    // an arbitrary requested timestamp between refreshes.
                    const auto ticks = (slot->presentAt - start + period - 1ns) / period;
                    const auto completed = start + period * ticks;
                    if (batch > 0)
                        expect(completed == completedReal + period *
                                static_cast<int64_t>(output + 1),
                            "serialized source missed a refresh through its own lead");
                    last = completed;
                    lastOutput = slot;
                }
                // Deliver readiness after the real output completes and the
                // application's wait releases, before it begins the next batch.
                timeline.feedback(firstId, firstOutput->presentAt,
                    arrival + period, period - (ready - arrival));
                timeline.feedback(id, lastOutput->presentAt,
                    last, period / 2);
                // Real-image waits can return at the latch before display.
                completedReal = last;
                arrival = last - period / 4;
            }
        }
    }

    // Warm-up native output does not measure generated-batch readiness. Prime
    // when generation first starts, but never re-prime every Fractional turn.
    Timeline warmup;
    warmup.observeSourceBatch(start, 1);
    const auto native = warmup.schedule(start, 120, 120, 1);
    warmup.submitted(1, native->presentAt, start);
    warmup.feedback(1, native->presentAt, start + 1ms);
    warmup.observeSourceBatch(start + 100ms, 2);
    const auto generated = warmup.schedule(start + 100ms, 120, 120, 2);
    expect(generated->presentAt == start + 100ms + 4 * tick,
        "generation startup reused native-only readiness");
    warmup.submitted(2, generated->presentAt, start + 100ms);
    warmup.feedback(2, generated->presentAt, start + 105ms);
    for (uint64_t batch = 3; batch < 12; ++batch) {
        const auto now = start + 100ms * batch;
        warmup.observeSourceBatch(now, batch);
        const auto slot = warmup.schedule(now, 120, 120, batch % 2 ? 1 : 2);
        expect(slot->presentAt == now + tick,
            "Fractional batch alternation repeatedly primed readiness");
        warmup.submitted(static_cast<uint32_t>(batch), slot->presentAt, now);
        warmup.feedback(static_cast<uint32_t>(batch), slot->presentAt, now + 5ms);
    }

    // Asynchronous queued output has extra spacing ahead of its readiness
    // lead. That owned spacing must be subtracted from the readiness sample.
    Timeline queued;
    queued.observeSourceBatch(start, 1);
    const auto first = queued.schedule(start, 120, 120, 2);
    queued.submitted(1, first->presentAt, start);
    const auto real = queued.schedule(start, 120, 120, 2);
    queued.submitted(2, real->presentAt, start);
    queued.observeSourceBatch(start, 2);
    const auto behind = queued.schedule(start, 120, 120, 2);
    queued.submitted(3, behind->presentAt, behind->submitAt);
    queued.feedback(3, behind->presentAt, behind->presentAt - tick);
    queued.observeSourceBatch(start + 200ms, 3);
    const auto afterQueue = queued.schedule(start + 200ms, 120, 120, 2);
    expect(afterQueue->presentAt == start + 200ms + 3 * tick,
        "queued output spacing was counted as GPU work");

    // A separate presentation waiter releases a source-frame credit while
    // the real output of the next batch is still pending. That tail is not
    // a full batch of asynchronous work and must not impose the queue reserve.
    for (size_t count = 2; count <= 5; ++count) {
        Timeline occupancy;
        occupancy.observeSourceBatch(start, 1);
        auto previous = start;
        for (size_t output = 0; output < count; ++output) {
            const auto slot = occupancy.schedule(start, 120, 120, count);
            occupancy.submitted(static_cast<uint32_t>(output + 1), slot->presentAt, start);
            previous = slot->presentAt;
            if (output + 1 < count)
                occupancy.feedback(static_cast<uint32_t>(output + 1), previous, start + tick / 2);
        }
        const auto arrival = previous - 1ms;
        occupancy.observeSourceBatch(arrival, 2);
        const auto tail = occupancy.schedule(arrival, 120, 120, count);
        expect(tail->presentAt == previous + tick,
            "partial queued batch added a hold or lost its next ordered slot");
        occupancy.submitted(static_cast<uint32_t>(count + 1), tail->presentAt, arrival);
        // Keep the next batch pending without acknowledging the old real image.
        for (size_t output = 1; output < count; ++output) {
            const auto slot = occupancy.schedule(arrival, 120, 120, count);
            occupancy.submitted(static_cast<uint32_t>(count + output + 1), slot->presentAt, arrival);
        }
        const auto nextArrival = previous + tick;
        occupancy.observeSourceBatch(nextArrival, 3);
        const auto queuedSlot = occupancy.schedule(nextArrival, 120, 120, count);
        expect(queuedSlot->presentAt >= nextArrival + 3 * tick,
            "fully queued asynchronous work lost its bounded reserve");
        occupancy.submitted(static_cast<uint32_t>(2 * count + 1), queuedSlot->presentAt, nextArrival);
        occupancy.feedback(static_cast<uint32_t>(2 * count + 1), queuedSlot->presentAt, nextArrival + tick / 2);
        occupancy.observeSourceBatch(start + 200ms, 4);
        expect(occupancy.schedule(start + 200ms, 120, 120, count)->presentAt == start + 200ms + tick,
            "completion-paced source retained the asynchronous queue reserve");
    }

    // The next batch can be entirely pending when a separate waiter releases
    // a credit. At depth two, adding a reserve here limits throughput even
    // though every frame's CPU/GPU work fits inside the source budget.
    for (size_t count = 2; count <= 5; ++count) {
        Timeline pipeline;
        pipeline.observeSourceBatch(start, 0);
        const auto learned = pipeline.schedule(start, 120, 120, count);
        pipeline.submitted(UINT32_MAX, learned->presentAt, start);
        pipeline.feedback(UINT32_MAX, learned->presentAt, start + tick / 2);
        const auto arrival = start + 200ms;
        pipeline.observeSourceBatch(arrival, 1);
        auto last = arrival;
        for (size_t output = 0; output < count; ++output) {
            const auto slot = pipeline.schedule(arrival, 120, 120, count);
            pipeline.submitted(static_cast<uint32_t>(output), slot->presentAt, arrival);
            last = slot->presentAt;
        }
        pipeline.observeSourceBatch(last - 1ms, 2);
        expect(pipeline.schedule(last - 1ms, 120, 120, count)->presentAt == last + tick,
            "one pending batch added a hold or lost its next ordered slot");
    }

    // FIFO eligibility includes older outputs. Remove their owned slots from
    // the learned work allowance, but do not subtract spacing already removed
    // by the desired-deadline correction a second time.
    for (const auto arrivalGap : {1ms, 9ms}) {
        Timeline fifo;
        prime(fifo, 1, start, tick / 2);
        const auto producer = start + 200ms;
        fifo.observeSourceBatch(producer, 2);
        const auto priorFirst = fifo.schedule(producer, 120, 120, 2);
        fifo.submitted(2, priorFirst->presentAt, producer);
        const auto priorReal = fifo.schedule(producer, 120, 120, 2);
        fifo.submitted(3, priorReal->presentAt, producer);
        const auto arrival = producer + arrivalGap;
        fifo.observeSourceBatch(arrival, 3);
        const auto first = fifo.schedule(arrival, 120, 120, 2);
        fifo.submitted(4, first->presentAt, arrival);
        const auto reserved = std::max(Clock::duration::zero(),
            first->presentAt - arrival - tick);
        const auto ownedHold = std::max(reserved, 2 * tick);
        fifo.feedback(4, first->presentAt, arrival + ownedHold + tick / 2);
        fifo.observeSourceBatch(start + 400ms, 4);
        expect(fifo.schedule(start + 400ms, 120, 120, 2)->presentAt == start + 400ms + tick,
            "FIFO occupancy was learned as GPU work or deducted twice");
    }

    // Rising GPU cost extends readiness immediately. Four recent batches
    // retain that protection; one late output cannot lower the first deadline.
    Timeline rising;
    prime(rising, 1, start, tick);
    prime(rising, 2, start + 200ms, 26ms);
    rising.observeSourceBatch(start + 300ms, 3);
    const auto expensive = rising.schedule(start + 300ms, 120, 120, 2);
    expect(expensive->presentAt == start + 326ms,
        "GPU readiness feedback did not extend the deadline");
    rising.submitted(3, expensive->presentAt, expensive->submitAt);
    const auto expensiveReal = rising.schedule(start + 300ms, 120, 120, 2);
    rising.submitted(4, expensiveReal->presentAt, expensiveReal->submitAt);
    rising.feedback(3, expensive->presentAt, start + 326ms);
    rising.feedback(4, expensiveReal->presentAt, start + 327ms);
    for (uint32_t id = 5; id < 9; ++id)
        prime(rising, id, start + 200ms * id, tick);
    rising.observeSourceBatch(start + 1900ms, 10);
    expect(rising.schedule(start + 1900ms, 120, 120, 2)->presentAt ==
            start + 1900ms + tick,
        "recovered GPU work retained stale readiness");

    // Compositors need not report a dropped first output. Later feedback must
    // still correct that batch's first deadline rather than hide the miss.
    Timeline dropped;
    dropped.observeSourceBatch(start, 1);
    const auto droppedFirst = dropped.schedule(start, 120, 120, 2);
    dropped.submitted(UINT32_MAX, droppedFirst->presentAt, start);
    const auto surviving = dropped.schedule(start, 120, 120, 2);
    dropped.submitted(0, surviving->presentAt, start);
    dropped.feedback(0, surviving->presentAt, start + 50ms);
    dropped.observeSourceBatch(start + 200ms, 2);
    expect(dropped.schedule(start + 200ms, 120, 120, 2)->presentAt == start + 250ms,
        "dropped first output or protocol-ID wrap lost readiness feedback");

    Timeline invalid;
    invalid.observeSourceBatch(start, 1);
    const auto initial = invalid.schedule(start, 120, 120, 2);
    invalid.submitted(1, initial->presentAt, start);
    invalid.feedback(99, initial->presentAt, start + tick);
    invalid.feedback(1, initial->presentAt + 1ns, start + tick);
    invalid.feedback(1, initial->presentAt, {});
    invalid.feedback(1, initial->presentAt, start - 1ns);
    invalid.feedback(1, initial->presentAt, start + 1s);
    invalid.feedback(1, initial->presentAt, start + tick, -1ns);
    invalid.feedback(1, initial->presentAt, start + tick, (start + tick).time_since_epoch());
    invalid.observeSourceBatch(start + 200ms, 2);
    expect(invalid.schedule(start + 200ms, 120, 120, 2)->presentAt ==
            start + 200ms + 4 * tick,
        "unmatched or invalid compositor feedback affected readiness");
    // No feedback is bounded even after the fixed pending ring wraps.
    for (uint64_t batch = 3; batch < 1000; ++batch) {
        const auto now = start + 200ms * batch;
        invalid.observeSourceBatch(now, batch);
        const auto slot = invalid.schedule(now, 120, 120, 2);
        invalid.submitted(static_cast<uint32_t>(batch), slot->presentAt, now);
        expect(slot->presentAt == now + 4 * tick,
            "missing feedback inflated bridge lead");
    }
    invalid.feedback(1, initial->presentAt, start + tick);

    Timeline transitions;
    prime(transitions, 1, start, 50ms);
    transitions.observeSourceBatch(start + 100ms, 2);
    const auto queuedBeforeOff = transitions.schedule(start + 100ms, 120, 120, 2);
    const auto off = transitions.schedule(start + 101ms, 120, 120, 1, false);
    expect(off->presentAt > queuedBeforeOff->presentAt &&
            off->submitAt == start + 101ms,
        "FG off discarded queued order or stalled on generated readiness");
    transitions.observeSourceBatch(start + 300ms, 3);
    expect(transitions.schedule(start + 300ms, 120, 120, 2)->presentAt ==
            start + 300ms + 4 * tick,
        "FG re-enable reused stale feedback");
    prime(transitions, 4, start + 500ms, tick);
    transitions.observeSourceBatch(start + 3s, 5);
    expect(transitions.schedule(start + 3s, 120, 120, 2)->presentAt ==
            start + 3s + 2 * tick,
        "long pause lost its bounded recovery reserve");

    // A pause can drain the old queue without its feedback being consumed.
    // Retire those IDs and prime recovery once. Native history warm-up must
    // not release the allowance before generation resumes, nor add a second
    // startup hold. Fresh samples age the recovery allowance out naturally.
    for (const auto cost : {tick, 3 * tick}) {
        Timeline paused;
        prime(paused, 1, start, cost);
        const auto beforePause = start + 100ms;
        paused.observeSourceBatch(beforePause, 2);
        auto old = paused.schedule(beforePause, 120, 120, 2);
        paused.submitted(2, old->presentAt, beforePause);
        for (uint32_t id = 3; id <= 6; ++id) {
            const auto slot = paused.schedule(beforePause, 120, 120, 2);
            paused.submitted(id, slot->presentAt, slot->submitAt);
        }
        // More native-only frames than the readiness window, including a
        // second pause, must not consume the generated recovery allowance.
        for (uint32_t batch = 3; batch <= 16; ++batch) {
            const auto now = start + 2s + 100ms * (batch - 3) +
                (batch >= 9 ? 2s : 0s);
            paused.observeSourceBatch(now, batch);
            // Late feedback from before the pause must not contaminate the
            // retained estimate or the new queue's completion accounting.
            paused.feedback(2, old->presentAt, beforePause + 90ms);
            const auto slot = paused.schedule(now, 120, 120, batch >= 11 ? 2 : 1);
            const auto expected = batch < 7 ? cost : batch < 11 ? tick :
                batch < 15 ? std::max(cost, 2 * tick) : tick;
            expect(slot->presentAt == now + expected,
                "pause warm-up released recovery lead early or re-primed generation");
            paused.submitted(batch + 4, slot->presentAt, now);
            paused.feedback(batch + 4, slot->presentAt, now + tick / 2);
        }
        const auto backwards = start + 1s;
        paused.observeSourceBatch(backwards, 17);
        // Deadlines remain ordered, but the old cost must be invalidated.
        const auto fresh = start + 8s;
        paused.observeSourceBatch(fresh, 18);
        expect(paused.schedule(fresh, 120, 120, 2)->presentAt == fresh + 4 * tick,
            "clock reset retained an invalid readiness estimate");
    }
}

void testBridgeCompletionReturnDoesNotDrift() {
    using Timeline = OrderedPresentTimeline;
    const auto start = Timeline::TimePoint{10s};
    for (const double refresh : {60., 90., 120., 144., 240.}) {
        const auto tick = std::chrono::duration_cast<Timeline::Clock::duration>(
            std::chrono::duration<double>(1.0 / refresh));
        for (size_t count = 1; count <= 5; ++count) {
            for (const auto returnDelay : {100us, 300us, 1000us}) {
                Timeline timeline;
                auto arrival = start;
                auto previous = start;
                uint32_t id = 0;
                for (uint64_t batch = 1; batch <= 120; ++batch) {
                    timeline.observeSourceBatch(arrival, batch);
                    auto submit = arrival;
                    auto first = Timeline::Slot{};
                    uint32_t firstId = 0;
                    for (size_t output = 0; output < count; ++output) {
                        const auto slot = timeline.schedule(submit, refresh, refresh, count);
                        expect(slot.has_value(), "completion-paced bridge rejected a valid batch");
                        submit = slot->submitAt;
                        timeline.submitted(++id, slot->presentAt, submit);
                        if (output == 0) {
                            first = *slot;
                            firstId = id;
                        }
                        if (batch > 1)
                            expect(slot->presentAt == previous + tick,
                                "completion-return overhead drifted a ready ordered deadline");
                        expect(slot->presentAt >= submit + tick / 2,
                            "retained deadline consumed measured GPU work allowance");
                        previous = slot->presentAt;
                    }
                    // The next CPU turn follows completion slightly late, but
                    // the observed work still fits before the next output.
                    timeline.feedback(firstId, first.presentAt, first.submitAt + tick / 2);
                    timeline.feedback(id, previous, submit + tick / 2);
                    arrival = previous + returnDelay;
                }
                // A real source hitch must rebase, never replay old slots.
                const auto late = previous + 100ms;
                timeline.observeSourceBatch(late, 121);
                const auto resumed = timeline.schedule(late, refresh, refresh, count);
                expect(resumed->presentAt == late + tick,
                    "completion-return tolerance retained debt across a source hitch");
            }
        }
    }
}

void testNativeReleaseDrainsQueuedLead() {
    // Near-target native output, or Frame Generation turned off live, releases
    // the bridge's generated readiness lead. Its queued outputs stay ahead, so
    // a single wait to the next deadline stalled the game for the whole lead
    // (28-33 ms on hardware). Each output may now shorten the queue by at most
    // 1/32 refresh: a game paced at refresh stays above 96% of it, a slower
    // game never waits, and native spacing resumes once the queue is gone.
    using Timeline = OrderedPresentTimeline;
    using Clock = Timeline::Clock;
    const auto start = Clock::time_point{10s};
    for (const double refresh : {60., 90., 120., 144., 240.}) {
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / refresh));
        const auto step = period / 32;
        for (const double frameScale : {0.9, 1.0, 1.04}) {
            const auto frame = std::chrono::duration_cast<Clock::duration>(
                period * frameScale);
            Timeline timeline;
            auto now = start;
            auto previous = Clock::time_point{};
            uint32_t id = 0;
            // Two-output batches with no readiness feedback keep the
            // four-refresh startup lead, as the bridge does before learning.
            for (uint64_t batch = 1; batch <= 20; ++batch) {
                timeline.observeSourceBatch(now, batch);
                auto submit = now;
                for (size_t output = 0; output < 2; ++output) {
                    const auto slot = timeline.schedule(submit, refresh, refresh, 2);
                    submit = slot->submitAt;
                    timeline.submitted(++id, slot->presentAt, submit);
                    previous = slot->presentAt;
                }
                now = submit + 2 * frame;
            }
            // The next native deadline follows the last queued output; only
            // the part beyond native's one refresh of reserve was a stall.
            const auto queued = previous - now;
            expect(queued >= 2 * period,
                "native release test did not start behind a generated queue");
            const auto maximumFrames = static_cast<size_t>(queued / step) + 4;
            const auto releaseStart = now;
            size_t frames = 0;
            bool released = false;
            auto submitted = now;
            for (; frames < maximumFrames + 64; ++frames) {
                const auto slot = timeline.schedule(now, refresh, refresh, 1, false);
                submitted = slot->submitAt;
                expect(slot && slot->presentAt > previous,
                    "native release overtook a queued generated output");
                const auto wait = slot->submitAt - now;
                const auto refreshWait = std::max(Clock::duration::zero(), period - frame);
                expect(wait <= refreshWait + step,
                    "native release stalled the game for the queued lead");
                if (frameScale > 1.0)
                    expect(slot->submitAt == now,
                        "a game slower than refresh waited while its queue drained");
                previous = slot->presentAt;
                if (slot->presentAt - slot->submitAt <= period) {
                    released = true;
                    break;
                }
                now = slot->submitAt + frame;
            }
            expect(released && frames <= maximumFrames,
                "native release kept the generated lead too long");
            if (frameScale == 1.0) {
                const auto rate = static_cast<double>(frames) /
                    std::chrono::duration<double>(now - releaseStart).count();
                expect(frames == 0 || rate >= refresh * 0.96,
                    "native release pushed a refresh-paced game below the retention floor");
            }
            // Native spacing then follows refresh with one refresh of reserve.
            for (size_t output = 0; output < 16; ++output) {
                now = submitted + frame;
                const auto slot = timeline.schedule(now, refresh, refresh, 1, false);
                expect(slot->presentAt - slot->submitAt <= period,
                    "released native output rebuilt a queued lead");
                submitted = slot->submitAt;
            }
        }
        // A stall that empties the queue ends the release: a faster game
        // afterwards cannot rebuild the queue with the leftover allowance.
        Timeline stalled;
        auto now = start;
        for (uint64_t batch = 1; batch <= 4; ++batch) {
            stalled.observeSourceBatch(now, batch);
            const auto slot = stalled.schedule(now, refresh, refresh, 2);
            stalled.submitted(static_cast<uint32_t>(batch), slot->presentAt, slot->submitAt);
            now = slot->submitAt + 2 * period;
        }
        const auto first = stalled.schedule(now, refresh, refresh, 1, false);
        expect(first->submitAt == now, "native release stalled its first output");
        now += 500ms;
        const auto resumed = stalled.schedule(now, refresh, refresh, 1, false);
        expect(resumed->presentAt == now && resumed->submitAt == now,
            "native output kept queue debt after a stall");
        for (size_t output = 0; output < 16; ++output) {
            now += period / 2;
            const auto slot = stalled.schedule(now, refresh, refresh, 1, false);
            expect(slot->presentAt - slot->submitAt <= period,
                "a stall left native release allowance to rebuild a queue");
            now = slot->submitAt;
        }
    }
}

void testGeneratedLeadRebuildAfterNative() {
    // Resuming generated output after native output used to re-prime its
    // four-refresh readiness lead in one step: the screen held one image for
    // 41-51 ms on hardware. Real frames alone now rebuild that lead, each at
    // most 1/4 refresh beyond its own frame time, and report when a generated
    // batch would need no later first deadline. A generated batch never gets
    // less than its full unknown-work lead, even if it arrives mid-rebuild.
    using Timeline = OrderedPresentTimeline;
    using Clock = Timeline::Clock;
    const auto start = Clock::time_point{10s};
    for (const double refresh : {60., 90., 120., 144., 240.}) {
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / refresh));
        const auto prime = std::min(4 * period, Clock::duration(100ms));
        const auto step = period / 4;
        for (const double frameScale : {0.9, 1.0, 1.25, 1.5}) {
            const auto frame = std::chrono::duration_cast<Clock::duration>(
                period * frameScale);
            for (const bool interrupt : {false, true}) {
                Timeline timeline;
                auto now = start;
                uint64_t serial = 0;
                uint32_t id = 0;
                auto previous = Clock::time_point{};
                const auto present = [&](const size_t outputs, const bool generated) {
                    timeline.observeSourceBatch(now, ++serial);
                    auto submit = now;
                    Timeline::Slot first{};
                    for (size_t output = 0; output < outputs; ++output) {
                        const auto slot = timeline.schedule(
                            submit, refresh, refresh, outputs, generated);
                        expect(slot && slot->presentAt > previous,
                            "lead rebuild reordered presentation");
                        if (output == 0)
                            first = *slot;
                        submit = slot->submitAt;
                        timeline.submitted(++id, slot->presentAt, submit);
                        previous = slot->presentAt;
                    }
                    const auto arrived = now;
                    now = submit + (generated && outputs > 1 ? 2 * frame : frame);
                    return std::pair{first, arrived};
                };
                for (size_t batch = 0; batch < 20; ++batch)
                    present(2, true);
                // Native output at refresh releases the generated lead.
                const auto nativeFrame = frame;
                for (size_t native = 0; native < 400; ++native) {
                    timeline.observeSourceBatch(now, ++serial);
                    const auto slot = timeline.schedule(now, refresh, refresh, 1, false);
                    previous = slot->presentAt;
                    now = slot->submitAt + std::max(nativeFrame, period);
                }
                expect(previous - now < prime,
                    "precondition failed: native output kept the generated lead");
                size_t rebuildFrames = 0;
                bool ready = false;
                for (; rebuildFrames < 24 && !ready; ++rebuildFrames) {
                    const auto before = previous;
                    if (interrupt && rebuildFrames == 3) {
                        const auto [slot, arrived] = present(2, true);
                        expect(slot.presentAt - arrived >= prime,
                            "a generated batch during the rebuild lost readiness lead");
                        break;
                    }
                    const auto [slot, arrived] = present(1, true);
                    expect(slot.presentAt - before <= std::max(frame, period) + step,
                        "a real frame rebuilding the lead held the previous image");
                    ready = slot.generatedLeadReady;
                    expect(ready == (slot.presentAt - arrived >= prime),
                        "lead readiness disagreed with the queued lead");
                }
                if (interrupt)
                    continue;
                expect(ready && rebuildFrames <= 18,
                    "real frames did not rebuild the generated lead");
                // The first generated batch has its full lead without a held image.
                const auto before = previous;
                const auto [first, arrived] = present(2, true);
                expect(first.presentAt - arrived >= prime &&
                        first.presentAt - before <= std::max(frame, period) + step,
                    "generated output resumed with a held image or short readiness lead");
            }
        }
        // A pause leaves the display idle, so resuming takes the lead at once.
        Timeline paused;
        auto now = start;
        paused.observeSourceBatch(now, 1);
        auto slot = paused.schedule(now, refresh, refresh, 1, false);
        now = slot->presentAt + 200ms;
        paused.observeSourceBatch(now, 2);
        slot = paused.schedule(now, refresh, refresh, 1, true);
        expect(slot->presentAt - now >= prime && slot->generatedLeadReady,
            "an idle display rebuilt the lead instead of resuming with it");

        // A generated timeline that never released its lead, as with Steady or
        // explicit priorities while the scheduler prefers native, owes nothing.
        Timeline kept;
        now = start;
        uint32_t keptId = 0;
        for (uint64_t batch = 1; batch <= 40; ++batch) {
            kept.observeSourceBatch(now, batch);
            const auto first = kept.schedule(now, refresh, refresh, 2);
            kept.submitted(++keptId, first->presentAt, first->submitAt);
            kept.feedback(keptId, first->presentAt, first->submitAt + period / 2);
            const auto second = kept.schedule(now, refresh, refresh, 2);
            kept.submitted(++keptId, second->presentAt, second->submitAt);
            now = std::max(now, second->submitAt) + 2 * period;
        }
        for (uint64_t frame = 41; frame <= 60; ++frame) {
            kept.observeSourceBatch(now, frame);
            const auto real = kept.schedule(now, refresh, refresh, 1);
            expect(real->generatedLeadReady,
                "a generated timeline that kept its lead reported a rebuild");
            now = std::max(now, real->submitAt) + period;
        }
    }
}

void testLongSessionDeadlineBounds() {
    const auto start = RealFramePacer::TimePoint{std::chrono::hours(2400)};
    for (const double fps : {45., 60., 90., 120.}) {
        RealFramePacer pacer;
        OrderedPresentTimeline timeline;
        const auto period = std::chrono::duration_cast<RealFramePacer::Clock::duration>(
            std::chrono::duration<double>(1.0 / fps));
        static_cast<void>(pacer.schedule(start, fps));
        auto bridgeArrival = start;
        const size_t frames = static_cast<size_t>(fps * 7200);
        for (size_t frame = 1; frame <= frames; ++frame) {
            const auto expected = start + period * static_cast<int64_t>(frame);
            const auto arrival = expected - 1ms;
            expect(pacer.schedule(arrival, fps) == expected,
                "two-hour source cap accumulated extra deadline debt");
            const auto slot = timeline.schedule(bridgeArrival, fps, fps, 2);
            expect(slot && slot->presentAt - slot->submitAt <= 3 * period,
                "two-hour ordered timeline accumulated a growing queue");
            bridgeArrival = slot->submitAt;
        }
        const auto elapsedNs = std::chrono::duration<long double, std::nano>(
            period * static_cast<int64_t>(frames)).count();
        const auto idealNs = static_cast<long double>(frames) * 1'000'000'000.L / fps;
        expect(std::abs(elapsedNs - idealNs) < 1'000'000.L,
            "two-hour nanosecond rounding became a millisecond-scale pacing error");
        const auto late = start + 2h + 100ms;
        expect(pacer.schedule(late, fps) == late,
            "late source frame after two hours retained old timing debt");
        const auto slot = timeline.schedule(bridgeArrival + 100ms, fps, fps, 2);
        expect(slot && slot->submitAt == bridgeArrival + 100ms,
            "late ordered frame after two hours retained old queue debt");
    }
}

void testFixedUsesExistingSourceDeadline() {
    using Clock = RealFramePacer::Clock;
    const auto start = Clock::time_point{10s};
    for (const double outputFps : {60., 90., 120.}) {
        for (const size_t count : {2U, 3U, 4U, 5U}) {
            const double sourceFps = outputFps / count;
            const auto sourceInterval = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(1. / sourceFps));
            const auto outputInterval = std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(1. / outputFps));
            RealFramePacer pacer;
            static_cast<void>(pacer.schedule(start, sourceFps));
            auto previousReal = start;
            std::optional<Clock::time_point> previousOutput;
            for (size_t frame = 0; frame < 120; ++frame) {
                const auto real = pacer.schedule(previousReal + 1ms, sourceFps);
                expect(real == previousReal + sourceInterval,
                    "Fixed output pacing changed the existing source cap");
                const auto batch = pacer.scheduleOutputs(previousReal + 2ms,
                    real, outputFps, count, false);
                expect(batch && batch->count == count &&
                        batch->first > previousReal && batch->at(count - 1) <= real,
                    "Fixed output batch escaped its reserved source interval");
                for (size_t output = 0; output < count; ++output) {
                    const auto deadline = batch->at(output);
                    if (previousOutput) {
                        const auto error = deadline - *previousOutput - outputInterval;
                        expect(error >= -100ns && error <= 100ns,
                            "Fixed generated and real frames lost uniform output spacing");
                    }
                    previousOutput = deadline;
                }
                previousReal = real;
            }
            const auto late = previousReal + 2s;
            const auto real = pacer.schedule(late, sourceFps);
            expect(real == late && !pacer.scheduleOutputs(late, real, outputFps, count, false),
                "Fixed loading stall accumulated catch-up output debt");
            const auto next = pacer.schedule(late + 1ms, sourceFps);
            expect(!pacer.scheduleOutputs(next - 1ms, next, outputFps, count, false),
                "slow Fixed preparation compressed an expired output batch");
            expect(!pacer.scheduleOutputs(late + 1ms, next, outputFps, 1, false),
                "native Fixed recovery acquired a generated-output deadline");
        }
    }

    // A batch anchored to Gamescope's displayed time retimes the output
    // clock: the next batch follows that vblank phase when it is earlier
    // than the cap clock, and the cap deadline still bounds a later one.
    {
        RealFramePacer pacer;
        const auto sourceInterval = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1. / 30.));
        const auto outputInterval = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1. / 60.));
        static_cast<void>(pacer.schedule(start, 30.));
        const auto real = pacer.schedule(start + 1ms, 30.);
        const auto batch = pacer.scheduleOutputs(start + 2ms, real, 60., 2, false);
        expect(batch && batch->at(1) == real, "the cap batch did not end at its source deadline");
        const auto anchored = real - 3ms;
        pacer.retimeOutputClock(anchored);
        const auto nextReal = pacer.schedule(real + 1ms, 30.);
        const auto next = pacer.scheduleOutputs(real + 2ms, nextReal, 60., 2, false);
        expect(next && next->first == anchored + outputInterval,
            "a cap output clock ignored the displayed vblank phase");
        pacer.retimeOutputClock(next->at(1) + 6ms);
        const auto thirdReal = pacer.schedule(nextReal + 1ms, 30.);
        const auto third = pacer.scheduleOutputs(nextReal + 2ms, thirdReal, 60., 2, false);
        expect(third && third->at(1) == thirdReal && thirdReal - nextReal == sourceInterval,
            "a later displayed phase held a capped batch past its source deadline");
        RealFramePacer idle;
        idle.retimeOutputClock(start);
        static_cast<void>(idle.schedule(start, 30.));
        const auto idleReal = idle.schedule(start + 1ms, 30.);
        const auto idleBatch = idle.scheduleOutputs(start + 2ms, idleReal, 60., 2, false);
        expect(idleBatch && idleBatch->at(1) == idleReal,
            "retiming a stopped output clock changed its first batch");
    }
}

void testSourceIntervalSpacing() {
    using Spacing = SourceIntervalOutputSpacing;
    using Clock = Spacing::Clock;
    using Transition = Spacing::Transition;
    const auto start = Clock::time_point{100s};
    static constexpr auto prepare = 2ms;

    // An application model: `period` is its own cadence and `work` the time
    // it needs after its present returns. A throughput-bound game has no own
    // cadence; a timer-driven one waits for its next slot when late.
    struct Source {
        Clock::duration period{};
        Clock::duration work{};
        bool throughputBound{false};
        bool timerSlots{false};
    };
    struct Run {
        Spacing spacing;
        Clock::time_point arrival;
        Clock::time_point due;
        size_t count{2};
        std::vector<Spacing::Observation> transitions;
        size_t frames{};
        size_t held{};
        size_t unspaced{};

        void until(const Clock::time_point end, const Source& source) {
            while (this->arrival < end) {
                const auto observed = this->spacing.observe(this->arrival, true);
                if (observed.transition != Transition::None)
                    this->transitions.push_back(observed);
                auto returned = this->arrival + prepare;
                const bool engaged = this->spacing.engaged();
                if (const auto batch = this->spacing.schedule(returned, this->count)) {
                    ++this->held;
                    returned = batch->at(this->count - 1);
                } else if (engaged) {
                    ++this->unspaced;
                }
                ++this->frames;
                const auto ready = returned + source.work;
                if (source.throughputBound) {
                    this->arrival = this->due = ready;
                    continue;
                }
                this->due += source.period;
                if (source.timerSlots) {
                    while (this->due < ready)
                        this->due += source.period;
                } else {
                    this->due = std::max(this->due, ready);
                }
                this->arrival = this->due;
            }
        }
    };

    // A heavier scene can make every interval exceed twice the old baseline.
    // This is sustained work, not an endless sequence of isolated hitches.
    {
        Run run{.arrival = start, .due = start};
        run.until(start + 3s, {.period = 25ms, .work = 5ms});
        expect(run.spacing.engaged(), "the light scene did not engage spacing");
        const auto changed = run.arrival;
        const auto heldBefore = run.held;
        run.until(changed + 1s, {.work = 55ms, .throughputBound = true});
        expect(run.transitions.size() == 2 &&
                run.transitions.back().transition == Transition::Slowed &&
                run.transitions.back().retryAfter == 5s && !run.spacing.engaged(),
            "sustained intervals above twice the baseline kept spacing engaged");
        expect(run.held - heldBefore <= Spacing::windowSize,
            "a heavier scene was held for more than one observation window");
        const auto unspacedAt = run.arrival;
        const auto framesBefore = run.frames;
        run.until(unspacedAt + 1s, {.work = 55ms, .throughputBound = true});
        expect((run.arrival - unspacedAt) /
                static_cast<int64_t>(run.frames - framesBefore) == prepare + 55ms,
            "a released heavy scene retained a spacing delay");
    }

    // Every steady baseline, below 20 FPS included, leaves one frame unspaced
    // per probe interval and keeps spacing when its own cadence holds.
    for (const auto period : {50ms, 51ms, 200ms}) {
        Run run{.arrival = start, .due = start};
        run.until(start + 60s, {.period = period, .work = 1ms});
        expect(run.transitions.size() == 1 &&
                run.transitions[0].transition == Transition::Engaged &&
                run.transitions[0].sourceInterval == period,
            "a steady source released its spacing after a recovery probe");
        expect(run.unspaced == 5 &&
                run.held == run.frames - Spacing::windowSize - 5,
            "recovery probes skipped a steady source or disturbed it more than once per interval");
    }

    // MAKO's own cap times every arrival on deadlines that never catch up,
    // so a source it holds at the baseline cannot look faster: its probe
    // only dropped a generated frame every 10 s at 30 FPS x2 on the
    // desktop. A probe that came due under the cap runs once the cap rises,
    // and a source slower than its cap keeps probing.
    {
        const auto period = [](const double fps) {
            return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps));
        };
        const auto cap30 = period(30.0);
        Spacing spacing;
        auto arrival = start;
        size_t engagements = 0;
        size_t unspaced = 0;
        for (; arrival < start + 60s; arrival += cap30) {
            const auto observed = spacing.observe(arrival, true);
            expect(observed.transition == Transition::None ||
                    observed.transition == Transition::Engaged,
                "a source held at its cap released spacing");
            engagements += observed.transition == Transition::Engaged;
            const bool engaged = spacing.engaged();
            if (!spacing.schedule(arrival + prepare, 2, std::nullopt, std::nullopt,
                    std::nullopt, true, cap30) && engaged)
                ++unspaced;
        }
        expect(engagements == 1 && unspaced == 0,
            "a source held at MAKO's cap lost a spaced batch to the faster-source probe");

        const auto raisedAt = arrival;
        std::vector<Clock::time_point> probes;
        for (; arrival < raisedAt + 1s; arrival += cap30) {
            expect(spacing.observe(arrival, true).transition == Transition::None,
                "a probe at an unchanged cadence released spacing");
            if (!spacing.schedule(arrival + prepare, 2, std::nullopt, std::nullopt,
                    std::nullopt, true, period(60.0)))
                probes.push_back(arrival);
        }
        expect(probes.size() == 1 && probes.front() == raisedAt,
            "a probe due under the cap did not run on the first batch after the cap rose");

        Spacing slower;
        size_t slowerUnspaced = 0;
        for (auto at = start; at < start + 60s; at += 40ms) {
            static_cast<void>(slower.observe(at, true));
            const bool engaged = slower.engaged();
            if (!slower.schedule(at + prepare, 2, std::nullopt, std::nullopt,
                    std::nullopt, true, cap30) && engaged)
                ++slowerUnspaced;
        }
        expect(slowerUnspaced == 5,
            "a source slower than its cap stopped probing for a faster cadence");
    }

    // A game that qualifies on a 15 FPS timer-driven loading screen and then
    // needs 28 ms per frame returns within the hold. Its spaced cadence
    // (2 + 33.3 + 28 ms) stays inside the slowdown guard, so only the probe
    // shows the game is faster; it must not stay near half its frame rate.
    {
        Run run{.arrival = start, .due = start};
        run.until(start + 3s, {.period = 66667us, .work = 1ms, .timerSlots = true});
        expect(run.spacing.engaged() && run.transitions.size() == 1,
            "the loading screen did not engage spacing");
        const Source game{.work = 28ms, .throughputBound = true};
        const auto gameplay = run.arrival;
        while (run.transitions.back().transition != Transition::Faster &&
                run.arrival < gameplay + Spacing::probeInterval + 1s)
            run.until(run.arrival + 1ms, game);
        expect(run.transitions.back().transition == Transition::Faster &&
                run.transitions.back().sourceInterval > 50ms,
            "a work-bound game stayed held at a loading-screen baseline below 20 FPS");
        // Requalifying at the game's own 30 ms cadence slows it, so spacing
        // backs off and the game keeps its unspaced frame rate.
        const auto released = run.transitions.size();
        run.until(run.arrival + 1s, game);
        expect(run.transitions.size() == released + 2 &&
                run.transitions[released].transition == Transition::Engaged &&
                run.transitions[released].sourceInterval == prepare + 28ms &&
                run.transitions[released + 1].transition == Transition::Slowed,
            "the released game requalified away from its own cadence");
        const auto framesBefore = run.frames;
        run.until(run.arrival + 1s, game);
        expect(!run.spacing.engaged() && run.frames - framesBefore >= 33,
            "the released game did not return to its unspaced frame rate");
    }

    // A 5 FPS video at 5x: after one stable window every output, the real
    // frame included, is 40 ms after the previous one across batches, except
    // the one ordinary batch each recovery probe leaves every 10 seconds.
    {
        Spacing spacing;
        std::optional<Clock::time_point> previous;
        int64_t engagedAt = -1;
        size_t probes = 0;
        for (int64_t frame = 0; frame < 200; ++frame) {
            const auto arrival = start + frame * 200ms;
            const auto observed = spacing.observe(arrival, true);
            if (observed.transition == Transition::Engaged) {
                expect(engagedAt < 0 && observed.sourceInterval == 200ms,
                    "video spacing engaged twice or at the wrong interval");
                engagedAt = frame;
            } else {
                expect(observed.transition == Transition::None,
                    "a steady video released its spacing");
            }
            const auto batch = spacing.schedule(arrival + prepare, 5);
            if (engagedAt >= 0 && !batch) {
                ++probes;
                previous.reset();
                continue;
            }
            if (!batch)
                continue;
            expect(batch->at(4) < arrival + 200ms,
                "the real frame borrowed the next source interval");
            for (size_t output = 0; output < batch->count; ++output) {
                if (previous)
                    expect(batch->at(output) - *previous == 40ms,
                        "video outputs lost uniform 40 ms spacing");
                previous = batch->at(output);
            }
        }
        expect(engagedAt == static_cast<int64_t>(Spacing::windowSize),
            "spacing did not engage after one stable window");
        // Engaged at 1.6 s; probes at 11.6, 21.6 and 31.6 s of a 40 s video.
        expect(probes == 3, "video recovery probes did not run once every 10 seconds");
    }

    // With a known Gamescope refresh, only outputs that FIFO would show on
    // consecutive refreshes wait: 30 FPS x2 at 120 or 144 Hz and 40 FPS x2
    // at 144 Hz are spaced; 30 FPS x2 at 60 or 90 Hz and 40 FPS x3 at
    // 120 Hz already appear as evenly as the refresh allows. Spaced outputs
    // step by whole refreshes, the nearest to the source-interval share.
    {
        struct Case {
            Clock::duration period;
            size_t count;
            uint32_t refreshHz;
            bool spaced;
        };
        for (const auto& [period, count, refreshHz, spaced] : {
                Case{33333us, 2, 120, true}, Case{33333us, 2, 144, true},
                Case{25ms, 2, 144, true}, Case{33333us, 2, 90, false},
                Case{33333us, 2, 60, false}, Case{25ms, 3, 120, false},
                Case{25ms, 2, 120, false}}) {
            Spacing spacing;
            for (int64_t frame = 0; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
                spacing.observe(start + period * frame, true);
            const auto arrival = start + period * static_cast<int64_t>(Spacing::windowSize);
            expect(spacing.engaged(), "a steady self-paced source did not engage spacing");
            // Burn the recovery probe so the refresh rule alone decides.
            (void)spacing.schedule(arrival + prepare, count);
            spacing.observe(arrival + period, true);
            const auto batch = spacing.schedule(arrival + period + prepare, count, refreshHz);
            expect(batch.has_value() == spaced,
                "the refresh rule spaced outputs FIFO already shows evenly, or skipped judder");
            if (batch) {
                const auto refresh = std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double>(1.0 / refreshHz));
                const auto steps = std::lround(std::chrono::duration<double>(
                    period / static_cast<int64_t>(count)).count() * refreshHz);
                expect(batch->interval == refresh * steps &&
                        batch->at(count - 1) - batch->at(0) ==
                            refresh * steps * static_cast<int64_t>(count - 1),
                    "Gamescope spacing did not step by the nearest whole refreshes");
            }
            expect(spacing.schedule(arrival + period + prepare, count).has_value(),
                "the desktop rule lost a batch that only the refresh rule leaves unspaced");
        }
    }

    // Diagnostics report an engagement at its first held batch, once, and a
    // release only from an engagement that held. 72 FPS x2 at 144 Hz fills
    // the refresh, so FIFO already shows it evenly and its engagement holds
    // nothing: neither it nor its release is reported. 30 FPS x2 at 144 Hz
    // holds and reports both. A requalified engagement starts unheld.
    for (const auto& [period, spaced] : {std::pair{13889us, false}, std::pair{33333us, true}}) {
        Spacing spacing;
        for (int64_t frame = 0; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
            spacing.observe(start + period * frame, true);
        auto arrival = start + period * static_cast<int64_t>(Spacing::windowSize);
        expect(spacing.engaged() && spacing.takeFirstHold().transition == Transition::None,
            "spacing reported an engagement before it held an output");
        for (size_t frame = 0; frame < 3; ++frame) {
            const bool held = spacing.schedule(arrival + prepare, 2, 144).has_value();
            const auto first = spacing.takeFirstHold();
            expect(held == spaced &&
                    (first.transition == Transition::Engaged) == (spaced && frame == 0) &&
                    first.heldOutput == (spaced && frame == 0) &&
                    (!first.heldOutput || first.sourceInterval == period),
                "spacing misreported whether an engagement held its first batch");
            arrival += period;
            spacing.observe(arrival, true);
        }
        const auto released = spacing.observe(arrival + 300ms, true);
        expect(released.transition == Transition::Stalled && released.heldOutput == spaced,
            "a release did not carry whether its engagement held output");
        arrival += 300ms;
        for (int64_t frame = 1; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
            spacing.observe(arrival + period * frame, true);
        arrival += period * static_cast<int64_t>(Spacing::windowSize);
        expect(spacing.engaged() && !spacing.observe(arrival + 300ms, true).heldOutput,
            "a requalified engagement inherited the previous one's held output");
    }

    // The displayed first output re-anchors the rest half a refresh before
    // each whole-refresh step, so a source clock sitting on a vblank latch
    // cannot pair them again; a batch that would end past the next source
    // frame even when the first output shows a refresh late stays unspaced.
    {
        const auto refresh = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / 120.0));
        const Spacing::OutputBatch batch{start, refresh * 2, 3};
        const auto shown = start + 3ms;
        const auto anchored = Spacing::anchorToDisplay(batch, shown, refresh);
        expect(anchored.count == 3 && anchored.interval == refresh * 2 &&
                anchored.at(1) == shown + refresh * 2 - refresh / 2 &&
                anchored.at(2) == shown + refresh * 4 - refresh / 2,
            "display anchoring moved outputs off the half-refresh latch margin");
        // A cap batch keeps its own output clock until anchored: 59 FPS
        // output steps by two 120 Hz refreshes like 60 FPS does.
        const Spacing::OutputBatch capped{start, std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / 59.0)), 2};
        expect(Spacing::anchorToDisplay(capped, shown, refresh).interval == refresh * 2,
            "a cap batch was anchored off the whole-refresh steps");
        expect(Spacing::displayStep(capped.interval, 2, 120) == refresh * 2 &&
                !Spacing::displayStep(capped.interval, 2, 90) &&
                !Spacing::displayStep(refresh, 2, 120),
            "display steps applied where consecutive refreshes already show outputs evenly");
        // 70 FPS at 120 Hz is 1.71 refreshes: a pair may round to two, but a
        // Fractional batch of four would overrun its source share by 7 ms.
        const auto seventy = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / 70.0));
        expect(Spacing::displayStep(seventy, 2, 120) == refresh * 2 &&
                !Spacing::displayStep(seventy, 3, 120) && !Spacing::displayStep(seventy, 4, 120),
            "a fractional ratio stepped a batch whose rounding moved its last output past half a refresh");
        expect(Spacing::displayStep(std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double>(1.0 / 60.0)), 4, 120) == refresh * 2,
            "an exact two-refresh batch of four lost its display steps");
        // The cap clock takes the displayed phase but keeps its own period:
        // 60 FPS at 144 Hz steps 13.9 ms on screen, yet the clock still
        // advances 16.7 ms, so it cannot walk earlier on every batch.
        const auto refresh144 = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / 144.0));
        const auto sixty = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / 60.0));
        const Spacing::OutputBatch planned144{start, sixty, 2};
        const auto shown144 = start + 2ms;
        expect(Spacing::capClockAfterDisplay(planned144, shown144, refresh144) ==
                    shown144 - refresh144 / 2 + sixty &&
                Spacing::anchorToDisplay(planned144, shown144, refresh144).at(1) ==
                    shown144 - refresh144 / 2 + refresh144 * 2,
            "the cap clock took the whole-refresh step as its period");

        Spacing spacing;
        for (int64_t frame = 0; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
            spacing.observe(start + 33333us * frame, true);
        const auto arrival = start + 33333us * static_cast<int64_t>(Spacing::windowSize);
        (void)spacing.schedule(arrival + prepare, 2);
        spacing.observe(arrival + 33333us, true);
        expect(spacing.schedule(arrival + 33333us + 7ms, 2, 120).has_value(),
            "a batch that fits after a late first display was left unspaced");
        expect(!spacing.schedule(arrival + 33333us + 9ms, 2, 120).has_value(),
            "a batch that can end past the next source frame was spaced");
    }

    // The first output of a batch leaves the latch too: it is submitted half
    // a refresh after a vblank of the displayed grid, never before it is
    // ready, so a source clock on the latch cannot slip it a refresh.
    {
        const auto refresh = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / 120.0));
        const auto vblank = start + 40ms;
        expect(Spacing::midSlotAtOrAfter(vblank + 1ms, vblank, refresh) == vblank + refresh / 2 &&
                Spacing::midSlotAtOrAfter(vblank + refresh / 2, vblank, refresh) == vblank + refresh / 2 &&
                Spacing::midSlotAtOrAfter(vblank + 5ms, vblank, refresh) == vblank + refresh + refresh / 2 &&
                Spacing::midSlotAtOrAfter(vblank + 3 * refresh + 1ms, vblank, refresh) ==
                    vblank + 3 * refresh + refresh / 2 &&
                Spacing::midSlotAtOrAfter(vblank - 10ms, vblank, refresh) ==
                    vblank + refresh / 2 - refresh,
            "the first output was not placed at the next mid-refresh slot");
        expect(Spacing::midSlotAtOrBefore(vblank + 5ms, vblank, refresh) == vblank + refresh / 2 &&
                Spacing::midSlotAtOrBefore(vblank + refresh / 2, vblank, refresh) == vblank + refresh / 2 &&
                Spacing::midSlotAtOrBefore(vblank + 1ms, vblank, refresh) ==
                    vblank + refresh / 2 - refresh,
            "a capped output was not moved to the mid-refresh slot at or before it");
        expect(Spacing::latchSafeOutput(vblank + refresh / 2, vblank, refresh) == vblank + refresh / 2 &&
                Spacing::latchSafeOutput(vblank + refresh / 2 - 1ns, vblank, refresh) ==
                    vblank + refresh / 2 - 1ns &&
                Spacing::latchSafeOutput(vblank + refresh / 2 + 1ms, vblank, refresh) ==
                    vblank + refresh / 2 + 1ms &&
                Spacing::latchSafeOutput(vblank + refresh - 1ms, vblank, refresh) == vblank + refresh / 2 &&
                Spacing::latchSafeOutput(vblank + refresh + 1ms, vblank, refresh) == vblank + refresh / 2,
            "a capped output near its slot moved, or one near the latch stayed there");
        const auto output = [](const double fps) {
            return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fps));
        };
        expect(Spacing::onRefreshGrid(output(60.0), 120) && Spacing::onRefreshGrid(output(60.0), 240) &&
                Spacing::onRefreshGrid(output(30.0), 120) && Spacing::onRefreshGrid(output(120.0), 120) &&
                !Spacing::onRefreshGrid(output(70.0), 120) && !Spacing::onRefreshGrid(output(60.0), 144) &&
                !Spacing::onRefreshGrid(output(60.0), 0),
            "a cap clock off whole refreshes was treated as one vblank phase");
        // 30 FPS spaced at 120 Hz holds the present call about three
        // refreshes: without leaving that out, Dynamic Cadence Recovery read
        // a self-capped game as held and showed a native probe every 2 s.
        const auto interval = 33333us;
        const auto share = applicationLayerShare(26ms, 25ms, interval);
        expect(share && *share > 0.02 && *share < 0.04 &&
                applicationLayerShare(26ms, 0ms, interval).value_or(0.0) > 0.75 &&
                applicationLayerShare(5ms, 25ms, interval) == std::optional{0.0} &&
                applicationLayerShare(5ms, -1ms, interval) ==
                    applicationLayerShare(5ms, 0ms, interval) &&
                !applicationLayerShare(5ms, 0ms, 0ms),
            "the application layer share counted self-paced spacing holds");

        Spacing spacing;
        for (int64_t frame = 0; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
            spacing.observe(start + 33333us * frame, true);
        const auto arrival = start + 33333us * static_cast<int64_t>(Spacing::windowSize);
        (void)spacing.schedule(arrival + prepare, 2);
        const auto next = arrival + 33333us;
        spacing.observe(next, true);
        // Ready 5 ms after a vblank: still 3.3 ms before the next one, so
        // the first output goes at once instead of a refresh later.
        const auto shown = next - 3ms;
        const auto batch = spacing.schedule(next + prepare, 2, 120, std::nullopt, shown);
        expect(batch && batch->at(0) == next + prepare && batch->interval == refresh * 2,
            "a first output clear of the next latch did not go out at once");

        // Placement: up to five eighths of a refresh after a vblank shows at
        // the next one, waiting for its mid-slot when asked; later waits a
        // refresh. A late decision holds until the phase is a quarter
        // refresh earlier.
        bool late = false;
        auto placed = Spacing::placeFirstOutput(vblank + 1ms, vblank, refresh, true, late);
        expect(!late && placed.submitAt == vblank + refresh / 2 && placed.shownBy == vblank + refresh,
            "an early first output did not wait for its mid-refresh slot");
        placed = Spacing::placeFirstOutput(vblank + 1ms, vblank, refresh, false, late);
        expect(!late && placed.submitAt == vblank + 1ms && placed.shownBy == vblank + refresh,
            "a Fractional first output clear of the latch was held");
        placed = Spacing::placeFirstOutput(vblank + refresh - 1ms, vblank, refresh, false, late);
        expect(late && placed.submitAt == vblank + refresh + refresh / 2 &&
                placed.shownBy == vblank + 2 * refresh,
            "a first output ready on the latch was not moved a refresh later");
        placed = Spacing::placeFirstOutput(vblank + refresh / 2, vblank, refresh, false, late);
        expect(late && placed.shownBy == vblank + 2 * refresh,
            "a late decision released inside its hysteresis band");
        placed = Spacing::placeFirstOutput(vblank + refresh / 4, vblank, refresh, false, late);
        expect(!late && placed.submitAt == vblank + refresh / 4 && placed.shownBy == vblank + refresh,
            "a late decision held after the phase moved a quarter refresh earlier");
        // A 30 FPS source whose phase sits on the edge, 0.2 ms either side:
        // one slip onto the late side, then an even 4-refresh cadence.
        late = false;
        std::optional<Clock::time_point> previousShown;
        int slips = 0;
        bool uneven = false;
        for (int frame = 0; frame < 40; ++frame) {
            const auto ready = vblank + refresh * (4 * frame) + refresh * 5 / 8 +
                (frame % 2 == 0 ? -200us : 200us);
            const auto shownBy = Spacing::placeFirstOutput(ready, vblank, refresh, false, late).shownBy;
            if (previousShown) {
                slips += shownBy - *previousShown == refresh * 5;
                uneven = uneven || (shownBy - *previousShown != refresh * 4 &&
                    shownBy - *previousShown != refresh * 5);
            }
            previousShown = shownBy;
        }
        expect(slips == 1 && !uneven,
            "a source whose phase sits on the latch edge alternated a refresh early and late");
        // A source drifting 0.3 ms later per frame slips one refresh per
        // refresh of drift, never back, including across the vblank wrap.
        late = false;
        previousShown.reset();
        slips = 0;
        uneven = false;
        for (int frame = 0; frame < 60; ++frame) {
            const auto ready = vblank + refresh * (4 * frame) + 300us * frame;
            const auto shownBy = Spacing::placeFirstOutput(ready, vblank, refresh, false, late).shownBy;
            if (previousShown) {
                slips += shownBy - *previousShown == refresh * 5;
                uneven = uneven || (shownBy - *previousShown != refresh * 4 &&
                    shownBy - *previousShown != refresh * 5);
            }
            previousShown = shownBy;
        }
        expect(slips == 2 && !uneven,
            "a drifting source slipped more than once per refresh of drift");
    }

    // A capped frame the cap cannot space waits only while the game's own
    // idle time absorbs it: 30 FPS x2 at 120 Hz holds the real frame up to
    // 27 ms past an arrival 2 ms before readyAt, so 13.5 ms of slack before
    // the cap deadline is needed. A game arriving within 1 ms paces itself
    // at the cap rate and is bounded by the slowdown guard instead.
    {
        Spacing spacing;
        expect(!spacing.capSpacingDeadline(start, 1ms).has_value() &&
                !spacing.capSpacingDeadline(start, 0ms).has_value(),
            "a game pacing itself at the cap rate was bounded by invisible slack");
        expect(spacing.capSpacingDeadline(start, 10ms) == start + 20ms,
            "capped spacing did not allow twice the game's idle time");
        for (int64_t frame = 0; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
            spacing.observe(start + 33333us * frame, true);
        const auto arrival = start + 33333us * static_cast<int64_t>(Spacing::windowSize);
        (void)spacing.schedule(arrival + prepare, 2);
        spacing.observe(arrival + 33333us, true);
        const auto next = arrival + 33333us;
        expect(spacing.schedule(next + prepare, 2, 120,
                    spacing.capSpacingDeadline(next, 14ms)).has_value(),
            "a capped game with enough idle time was left paired");
        expect(!spacing.schedule(next + prepare, 2, 120,
                    spacing.capSpacingDeadline(next, 11ms)).has_value(),
            "a capped game without enough idle time was held into its next frame");
        expect(spacing.schedule(next + prepare, 2, 120,
                    spacing.capSpacingDeadline(next, 500us)).has_value(),
            "a game pacing itself at the cap rate was left paired");
    }

    // A game limiting itself at the cap rate hides its idle time in its own
    // limiter. One early return tells: a work-bound game arrives that much
    // earlier, a self-limited one at its own time, which unbounds spacing
    // until a slowdown disproves it. Probes wait 30 s and never stack, and
    // only follow two consecutive unspaced batches: one late source frame
    // leaves a single batch unspaced and must not move the next outputs.
    {
        Spacing spacing;
        for (int64_t frame = 0; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
            spacing.observe(start + 33333us * frame, true);
        auto arrival = start + 33333us * static_cast<int64_t>(Spacing::windowSize);
        const auto advance = [&] {
            arrival += 33333us;
            spacing.observe(arrival, true);
        };
        (void)spacing.observeCapSpacing(2ms, false);
        expect(!spacing.capProbe(arrival, 2ms, 1500us),
            "a single unspaced batch started a cap probe");
        // A batch paced by the cap clock skips observeCapSpacing and capProbe.
        // Even one such present must break the run of misses.
        for (const int gap : {1, 30}) {
            for (int frame = 0; frame < gap; ++frame)
                advance();
            advance();
            (void)spacing.observeCapSpacing(2ms, false);
            expect(!spacing.capProbe(arrival, 2ms, 1500us),
                "a cap-clock batch between misses allowed a 3 ms hold");
        }
        advance();
        (void)spacing.observeCapSpacing(6ms, true);
        advance();
        (void)spacing.observeCapSpacing(6ms, false);
        expect(!spacing.capProbe(arrival, 6ms, 4ms),
            "unspaced batches separated by a spaced one started a cap probe");
        advance();
        const auto afterOneMiss = spacing;
        (void)spacing.observeCapSpacing(6ms, false);
        expect(spacing.capProbe(arrival, 6ms, 4ms) == 2ms,
            "a cap probe was not due or used more than half the time left");
        expect(!spacing.capProbe(arrival, 6ms, 4ms),
            "a second cap probe started while one was pending");
        expect(spacing.observeCapSlack(6ms + 1ms) == false && !spacing.capIdleProven(),
            "a work-bound game arriving a lead earlier was taken for idle");
        expect(!spacing.capProbe(arrival + 29s, 6ms, 8ms) &&
                spacing.capProbe(arrival + 30s, 6ms, 8ms) == Spacing::capProbeLead,
            "cap probes did not wait 30 s between attempts");
        expect(spacing.observeCapSlack(6ms + 500us) == true && spacing.capIdleProven() &&
                !spacing.capSpacingDeadline(arrival, 6ms).has_value(),
            "a self-limited game kept the visible-slack bound after its probe");
        expect(!spacing.observeCapSlack(std::nullopt).has_value() &&
                !spacing.capProbe(arrival + 120s, 6ms, 8ms),
            "a resolved or proven game probed again");
        auto missing = afterOneMiss;
        (void)missing.observeCapSpacing(6ms, false);
        (void)missing.capProbe(arrival, 6ms, 8ms);
        expect(missing.observeCapSlack(std::nullopt) == false,
            "a probe whose next frame was not capped proved idle time");

        // A game arriving 1 to 3 ms before its deadline leaves no time for
        // an early return once its batch is prepared, so its probe returns
        // control late instead. A self-limited game absorbs the hold and
        // keeps its slack; a work-bound one arrives later, with less slack
        // or none (after the deadline), and stays bounded.
        const auto heldProbe = [&](const Clock::duration available) {
            auto held = afterOneMiss;
            (void)held.observeCapSpacing(2ms, false);
            const auto lead = held.capProbe(arrival, 2ms, available);
            return std::pair{std::move(held), lead};
        };
        {
            auto [held, lead] = heldProbe(1500us);
            expect(lead == -Spacing::capProbeHold,
                "a capped frame with no time left before its deadline did not hold its probe");
            expect(held.observeCapSlack(2ms - 200us) == true && held.capIdleProven() &&
                    !held.capSpacingDeadline(arrival, 2ms).has_value(),
                "a self-limited game that absorbed a held probe stayed bounded");
        }
        {
            auto [held, lead] = heldProbe(-500us);
            expect(lead == -Spacing::capProbeHold,
                "a frame prepared past its deadline did not hold its probe");
            expect(held.observeCapSlack(std::nullopt) == false && !held.capIdleProven(),
                "a work-bound game arriving after its deadline was taken for idle");
        }
        {
            auto [held, lead] = heldProbe(1500us);
            (void)lead;
            expect(held.observeCapSlack(2ms - Spacing::capProbeHold + 500us) == false &&
                    !held.capIdleProven(),
                "a work-bound game arriving a hold later was taken for idle");
        }

        // Eight capped frames spaced within 1 ms of the deadline prove the
        // game limits itself: an arrival 1.3 ms early, which the visible-
        // slack bound would decline and pair, then stays spaced. A frame
        // that was not spaced, or a larger slack, restarts the count.
        Spacing selfLimited;
        for (int64_t frame = 0; frame <= static_cast<int64_t>(Spacing::windowSize); ++frame)
            selfLimited.observe(start + 33333us * frame, true);
        bool proven = false;
        for (size_t frame = 0; frame + 1 < Spacing::windowSize; ++frame)
            proven = selfLimited.observeCapSpacing(frame == 3 ? 2ms : 500us, true) || proven;
        expect(!proven && selfLimited.capSpacingDeadline(arrival, 1300us).has_value(),
            "a larger slack did not restart the self-limited count");
        proven = selfLimited.observeCapSpacing(500us, false);
        for (size_t frame = 0; frame + 1 < Spacing::windowSize; ++frame)
            proven = selfLimited.observeCapSpacing(500us, true) || proven;
        expect(!proven, "an unspaced frame did not restart the self-limited count");
        proven = selfLimited.observeCapSpacing(500us, true);
        expect(proven && selfLimited.capIdleProven() &&
                !selfLimited.capSpacingDeadline(arrival, 1300us).has_value() &&
                !selfLimited.observeCapSpacing(500us, true),
            "eight self-limited capped frames did not prove idle time once");
    }

    // A game held at 40 FPS by its own limiter keeps its cadence while
    // spaced; only the game-rate probe leaves one frame unspaced per 10 s.
    {
        Run run{.arrival = start, .due = start, .count = 3};
        run.until(start + 60s, {.period = 25ms, .work = 5ms});
        expect(run.transitions.size() == 1 &&
                run.transitions[0].transition == Transition::Engaged &&
                run.transitions[0].sourceInterval == 25ms,
            "a frame-limited game did not keep its spacing");
        expect(run.unspaced == 5 && run.held == run.frames - Spacing::windowSize - 5,
            "game-rate spacing probed more often than every 10 s");
    }

    // A game running flat out loses frame rate to any wait. The guard
    // releases it within one window, backs off 5/15/30/60 s, then leaves an
    // unchanged cadence alone; a changed cadence earns one more attempt.
    {
        Run run{.arrival = start, .due = start};
        run.until(start + 600s, {.work = 23ms, .throughputBound = true});
        std::vector<Clock::duration> retries;
        for (const auto& transition : run.transitions)
            if (transition.transition == Transition::Slowed)
                retries.push_back(transition.retryAfter);
        expect(retries == std::vector<Clock::duration>{5s, 15s, 30s, 60s},
            "throughput-bound retries did not back off and stop");
        expect(run.held <= retries.size() * Spacing::windowSize,
            "the slowdown guard held a throughput-bound game for more than a window");
        expect((run.arrival - start) / static_cast<int64_t>(run.frames) < 25ms + 50us,
            "spacing cost a throughput-bound game its frame rate");

        const auto changed = run.arrival;
        run.until(changed + 120s, {.work = 40ms, .throughputBound = true});
        size_t slowed = 0;
        for (const auto& transition : run.transitions)
            slowed += transition.transition == Transition::Slowed;
        expect(slowed == 5 && run.transitions.back().retryAfter == 60s,
            "a changed throughput-bound cadence was not retried exactly once");
    }

    // An emulator only just keeping its 62.5 FPS cadence loses 3% to the
    // wait (16.5 ms instead of 16 ms); the guard releases it.
    {
        Run run{.arrival = start, .due = start};
        run.until(start + 2s, {.period = 16ms, .work = 6500us});
        expect(run.transitions.size() == 2 &&
                run.transitions[0].sourceInterval == 16ms &&
                run.transitions[1].transition == Transition::Slowed,
            "a 3% emulator slowdown kept its spacing");
    }

    // A source that speeds up presents as soon as the wait returns; the
    // median sees the shorter interval and spacing requalifies at once.
    {
        Run run{.arrival = start, .due = start};
        run.until(start + 3s, {.period = 32ms, .work = 1ms});
        run.until(start + 4s, {.period = 16ms, .work = 1ms});
        expect(run.transitions.size() == 3 &&
                run.transitions[1].transition == Transition::Faster &&
                run.transitions[2].transition == Transition::Engaged &&
                run.transitions[2].sourceInterval == 16ms,
            "a faster source stayed throttled by the old spacing");
    }

    // A timer-driven emulator that switches 30 -> 60 FPS waits for its next
    // slot, so the old wait hides the new cadence until the next probe.
    {
        Run run{.arrival = start, .due = start};
        run.until(start + 3s, {.period = 32ms, .work = 1ms, .timerSlots = true});
        const auto switched = run.arrival;
        run.until(switched + 12s, {.period = 16ms, .work = 1ms, .timerSlots = true});
        expect(run.transitions.size() == 3 &&
                run.transitions[1].transition == Transition::Faster &&
                run.transitions[2].sourceInterval == 16ms,
            "the game-rate probe missed a hidden 30 -> 60 FPS switch");
    }

    // A source that qualifies too fast to space (120 FPS at 2x is under the
    // 240 Hz floor) and then settles at 60 FPS replaces its stale baseline
    // without a penalty and is spaced at the settled cadence.
    {
        Run run{.arrival = start, .due = start};
        run.until(start + 1s, {.period = 8ms, .work = 1ms});
        expect(run.spacing.engaged() && run.held == 0,
            "an unspaceable cadence was spaced");
        run.until(start + 2s, {.period = 16ms, .work = 1ms});
        expect(run.transitions.size() == 3 &&
                run.transitions[1].transition == Transition::Changed &&
                run.transitions[2].transition == Transition::Engaged &&
                run.transitions[2].sourceInterval == 16ms && run.held > 0,
            "a stale unspaced baseline blocked spacing at the settled cadence");
    }

    // Playback that qualifies on a slightly slow start-up cadence settles to
    // its real cadence within one window instead of leaving a short last gap.
    {
        Spacing spacing;
        auto arrival = start;
        for (size_t frame = 0; frame <= Spacing::windowSize; ++frame, arrival += 215ms)
            static_cast<void>(spacing.observe(arrival, true));
        arrival -= 215ms;
        for (size_t frame = 0; frame < 2 * Spacing::windowSize; ++frame) {
            expect(spacing.schedule(arrival + prepare, 5).has_value(),
                "settling video spacing skipped a batch");
            arrival += 200ms;
            expect(spacing.observe(arrival, true).transition == Transition::None,
                "a slightly faster settled cadence released spacing");
        }
        const auto batch = spacing.schedule(arrival + prepare, 5);
        expect(batch && batch->interval == 40ms,
            "spacing kept a slow start-up baseline after settling");
    }

    // A 30 FPS game catching up after a late return shows a few short
    // intervals. Lowering the baseline to that window's median ratcheted it
    // under the game's cadence until ordinary intervals read as a slowdown;
    // a dip shorter than a window now leaves it, and spacing, in place.
    {
        Spacing spacing;
        auto arrival = start;
        for (size_t frame = 0; frame <= Spacing::windowSize; ++frame, arrival += 33333us)
            static_cast<void>(spacing.observe(arrival, true));
        arrival -= 33333us;
        bool released = false;
        for (int frame = 0; frame < 240; ++frame) {
            (void)spacing.schedule(arrival + prepare, 2);
            const int beat = frame % 16;
            arrival += beat == 0 ? 35000us : beat <= 5 ? 32500us : 33333us + (frame % 2 ? 150us : -150us);
            released = released || spacing.observe(arrival, true).transition != Transition::None;
        }
        const auto batch = spacing.schedule(arrival + prepare, 2);
        expect(!released && batch && batch->interval > 16400us,
            "catch-up bursts ratcheted the baseline until a 30 FPS game released spacing");
    }

    // One hitch, even above twice the baseline, keeps spacing; a loading
    // stall releases it without a penalty.
    for (const auto [period, hitch] : std::array{
            std::pair{25ms, 75ms}, std::pair{200ms, 240ms}}) {
        Spacing spacing;
        auto arrival = start;
        for (size_t frame = 0; frame <= Spacing::windowSize; ++frame, arrival += period)
            static_cast<void>(spacing.observe(arrival, true));
        arrival -= period;
        expect(spacing.engaged(), "steady video did not engage");
        for (size_t frame = 0; frame < 20; ++frame) {
            expect(spacing.schedule(arrival + prepare, 5).has_value(),
                "engaged video spacing skipped a batch");
            arrival += frame == 10 ? hitch : period;
            expect(spacing.observe(arrival, true).transition == Transition::None,
                "one hitch released video spacing");
        }
        arrival += 300ms;
        expect(spacing.observe(arrival, true).transition == Transition::Stalled,
            "a loading stall kept stale spacing");
        for (size_t frame = 0; frame < Spacing::windowSize; ++frame) {
            arrival += period;
            static_cast<void>(spacing.observe(arrival, true));
        }
        expect(spacing.engaged(), "a stall imposed a retry penalty");
    }

    // An irregular source is never spaced.
    {
        Spacing spacing;
        auto arrival = start;
        for (size_t frame = 0; frame < 200; ++frame) {
            arrival += frame % 2 ? 22ms : 28ms;
            expect(spacing.observe(arrival, true).transition == Transition::None &&
                    !spacing.schedule(arrival + prepare, 2),
                "an irregular source was spaced");
        }
    }

    // Ineligible frames release spacing but keep the retry penalty; a slowed
    // attempt is forgiven only after 10 s of clean spacing.
    {
        // Engaged after 8 x 25 ms, then slowed after 8 x 37.5 ms: 500 ms.
        Run run{.arrival = start, .due = start};
        run.until(start + 510ms, {.work = 23ms, .throughputBound = true});
        const auto slowedAt = start + 500ms;
        expect(run.transitions.size() == 2 &&
                run.transitions.back().transition == Transition::Slowed &&
                run.transitions.back().retryAfter == 5s,
            "throughput-bound attempt was not released");
        for (size_t frame = 0; frame < 4; ++frame, run.arrival += 25ms)
            static_cast<void>(run.spacing.observe(run.arrival, false));
        run.due = run.arrival;
        run.until(slowedAt + 4s, {.period = 25ms, .work = 5ms});
        expect(!run.spacing.engaged(), "an ineligible interval cleared the retry delay");
        run.until(slowedAt + 20s, {.period = 25ms, .work = 5ms});
        expect(run.spacing.engaged(), "a source-paced game was not spaced after its retry");
        run.until(slowedAt + 21s, {.work = 23ms, .throughputBound = true});
        expect(run.transitions.back().transition == Transition::Slowed &&
                run.transitions.back().retryAfter == 5s,
            "clean spacing did not forgive an earlier slowdown");
        run.spacing.reset();
        expect(!run.spacing.engaged(), "reset kept spacing engaged");
    }

    // Batches that cannot be spaced keep ordinary delivery.
    {
        Spacing spacing;
        auto arrival = start;
        for (size_t frame = 0; frame <= Spacing::windowSize; ++frame, arrival += 10ms)
            static_cast<void>(spacing.observe(arrival, true));
        arrival -= 10ms;
        expect(spacing.engaged() && spacing.schedule(arrival + prepare, 2) &&
                !spacing.schedule(arrival + prepare, 3),
            "outputs closer than a 240 Hz refresh were spaced");
        expect(!spacing.schedule(arrival + prepare, 1) &&
                !spacing.schedule(arrival + prepare, GeneratedFramePlan::capacity + 2),
            "a native frame or oversized batch was spaced");
        expect(!spacing.schedule(arrival + 6ms, 2),
            "late preparation pushed the real frame past the next source frame");
    }
}

void testFractionalUsesExistingSourceDeadline() {
    using Clock = RealFramePacer::Clock;
    const auto start = Clock::time_point{10s};
    for (const auto [sourceFps, targetFps] : std::array{
            std::pair{60., 90.}, std::pair{40., 60.}, std::pair{24., 60.},
            std::pair{20., 70.}, std::pair{20., 90.}, std::pair{72., 120.}}) {
        const auto sourceInterval = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / sourceFps));
        const auto outputInterval = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / targetFps));
        RealFramePacer pacer;
        static_cast<void>(pacer.schedule(start, sourceFps));
        auto previousReal = start;
        std::optional<Clock::time_point> previousOutput;
        double credit = 0.5;
        for (size_t frame = 0; frame < 60; ++frame) {
            // The cap reserves the same return deadline regardless of whether
            // the Fractional ledger grants a shorter or longer output batch.
            const auto real = pacer.schedule(previousReal + sourceInterval / 8, sourceFps);
            expect(real == previousReal + sourceInterval,
                "Fractional output placement changed the source-cap cadence");
            credit += targetFps / sourceFps;
            const auto count = static_cast<size_t>(std::floor(credit + 1e-9));
            credit -= static_cast<double>(count);
            const auto batch = pacer.scheduleOutputs(previousReal + 1ms, real, targetFps, count, true);
            expect(batch && batch->count == count &&
                    batch->first > previousReal && batch->at(count - 1) <= real,
                "Fractional outputs escaped the reserved source interval");
            for (size_t output = 0; output < count; ++output) {
                const auto deadline = batch->at(output);
                if (previousOutput) {
                    expect(deadline > *previousOutput,
                        "Fractional output overtook an earlier image");
                    if (frame > 2) {
                        const auto error = deadline - *previousOutput - outputInterval;
                        expect(error >= -100ns && error <= 100ns,
                            "alternating Fractional batches lost the target-output clock");
                    }
                }
                previousOutput = deadline;
            }
            previousReal = real;
        }
        const auto lateArrival = previousReal + 2s;
        const auto real = pacer.schedule(lateArrival, sourceFps);
        const auto resumed = pacer.scheduleOutputs(lateArrival, real, targetFps, 2, true);
        expect(real == lateArrival && !resumed,
            "loading stall retained catch-up debt or extended the source cap");
        pacer.resetOutputs();
        const auto changed = pacer.scheduleOutputs(real, real + sourceInterval, targetFps, 1, true);
        expect(changed && changed->first == real + sourceInterval,
            "leaving Fractional retained an earlier output clock");
    }
    RealFramePacer pacer;
    expect(!pacer.scheduleOutputs(start, start, 90., 2, true),
        "output pacing invented an unconfigured source cap");
    static_cast<void>(pacer.schedule(start, 60.));
    expect(!pacer.scheduleOutputs(start, start + 17ms, 90., 5, true) &&
            !pacer.scheduleOutputs(start, start + 17ms, 90., 0, true),
        "output pacing borrowed extra source time for an unplaceable batch");
    for (size_t frame = 1; frame <= 6; ++frame) {
        const auto deadline = start + 17ms * frame;
        expect(!pacer.scheduleOutputs(deadline - 16ms, deadline, 90., 1, false),
            "native-only startup/probe frames must retain the source-cap deadline");
    }
    const auto resumed = pacer.scheduleOutputs(start + 134ms, start + 150ms, 90., 1, true);
    expect(resumed && resumed->first == start + 150ms,
        "native-only pacing retained stale Fractional output debt");
    expect(pacer.scheduleOutputs(start + 151ms, start + 167ms, 120., 2, false).has_value(),
        "an accepted constant generated cadence lost capped output pacing");
    // A cap never guarantees the game reaches it. Both late arrivals and
    // preparation that consumes the cap's slack must keep ordinary delivery.
    for (const auto [cap, actual] : std::array{
            std::pair{30., 27.}, std::pair{45., 38.}, std::pair{45., 37.},
            std::pair{60., 58.}, std::pair{60., 57.}}) {
        RealFramePacer late;
        static_cast<void>(late.schedule(start, cap));
        const auto arrival = start + std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1. / actual));
        const auto deadline = late.schedule(arrival, cap);
        expect(deadline == arrival &&
                !late.scheduleOutputs(arrival, deadline, 2 * cap, 2, true),
            "below-cap source acquired an additional output wait");
        const auto next = late.schedule(arrival + 1ms, cap);
        expect(late.scheduleOutputs(arrival + 1ms, next, 2 * cap, 2, true).has_value(),
            "return to the cap retained stale output debt");
        expect(!late.scheduleOutputs(next + 1ms, next, 2 * cap, 2, true),
            "slow preparation compressed an expired output batch");
    }
    for (const double invalid : {0., -1., 1001.,
            std::numeric_limits<double>::infinity(),
            std::numeric_limits<double>::quiet_NaN()}) {
        expect(!pacer.scheduleOutputs(start, start + 17ms, invalid, 2, true),
            "Fractional output pacing accepted an invalid target");
    }
}

void testLateFractionalBatchSharesRemainingInterval() {
    using Clock = RealFramePacer::Clock;
    // 20 -> 90 FPS: a game a few ms slower than usual is ready after the
    // first slot of a five-output batch. Its outputs end on the unchanged
    // real-frame deadline instead of waiting for it.
    const auto start = Clock::time_point{10s};
    const auto outputInterval = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(1.0 / 90.));
    RealFramePacer pacer;
    static_cast<void>(pacer.schedule(start, 20.));
    const auto first = pacer.schedule(start + 1ms, 20.);
    const auto opening = pacer.scheduleOutputs(start + 2ms, first, 90., 4, true);
    expect(opening.has_value(), "the opening Fractional batch lost its output clock");
    const auto real = pacer.schedule(first + 7ms, 20.);
    // The batch's latest first slot leaves exactly four output intervals.
    const auto readyAt = real - outputInterval * 4 + 2ms;
    expect(!pacer.scheduleOutputs(readyAt, real, 90., 5, true),
        "an output slot that already passed was scheduled");
    const auto late = pacer.scheduleLateOutputs(readyAt, real, 90., 5);
    expect(late && late->count == 5 && late->first >= readyAt &&
            late->first - readyAt < 4ns && late->at(4) == real &&
            late->interval < outputInterval &&
            late->interval == (real - readyAt) / 4,
        "a slightly late batch did not share the rest of its source interval");
    // The next batch continues the output clock from the real frame.
    const auto nextReal = pacer.schedule(real + 1ms, 20.);
    const auto next = pacer.scheduleOutputs(real + 2ms, nextReal, 90., 4, true);
    expect(next && next->first == real + outputInterval,
        "the batch after a late one lost the target-output clock");
    // A passed clock slot with the whole interval still left (the previous
    // batch's last wait overslept) keeps the interval and ends on the
    // deadline; a game 16.5 ms late shares the 38 ms left.
    const auto roomy = pacer.scheduleLateOutputs(real - outputInterval * 4 - 3ms, real, 90., 5);
    expect(roomy && roomy->interval == outputInterval && roomy->at(4) == real,
        "a late batch with a whole interval left was compressed");
    const auto slower = pacer.scheduleLateOutputs(real - 38ms, real, 90., 5);
    expect(slower && slower->interval == Clock::duration{38ms} / 4 && slower->at(4) == real,
        "a batch 16.5 ms late still waited for its deadline");
    // Closer than a refresh at 240 Hz the outputs keep the deadline, as do a
    // deadline already reached, one output, a batch that cannot fit the
    // source interval and an unconfigured cap.
    expect(!pacer.scheduleLateOutputs(real - 16ms, real, 90., 5) &&
            !pacer.scheduleLateOutputs(real, real, 90., 5) &&
            !pacer.scheduleLateOutputs(readyAt, real, 90., 1) &&
            !pacer.scheduleLateOutputs(real - 45ms, real, 20., 3),
        "a late batch was compressed into catch-up submissions");
    RealFramePacer unconfigured;
    expect(!unconfigured.scheduleLateOutputs(readyAt, real, 90., 5),
        "late spacing invented an unconfigured source cap");
}

void testLateBatchKeepsRunningOutputClock() {
    using Clock = RealFramePacer::Clock;
    // 24 -> 60 FPS at 120 Hz: display anchoring keeps the output clock a few
    // ms before the cap deadlines. A two-output batch ready 2 ms after its
    // first slot shows that output when ready and keeps the second slot, so
    // the clock never moves to the deadline and back (25 ms, then 8 ms).
    const auto outputInterval = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(1.0 / 60.));
    const auto start = Clock::time_point{10s};
    struct Running {
        RealFramePacer pacer;
        Clock::time_point real;
        Clock::time_point slot;
    };
    const auto running = [&] {
        Running state;
        static_cast<void>(state.pacer.schedule(start, 24.));
        const auto opening = state.pacer.schedule(start + 1ms, 24.);
        expect(state.pacer.scheduleOutputs(start + 2ms, opening, 60., 2, true).has_value(),
            "the opening Fractional batch lost its output clock");
        state.pacer.retimeOutputClock(opening - 6ms);
        state.real = state.pacer.schedule(opening + 1ms, 24.);
        state.slot = opening - 6ms + outputInterval;
        return state;
    };
    auto kept = running();
    const auto readyAt = kept.slot + 2ms;
    expect(!kept.pacer.scheduleOutputs(readyAt, kept.real, 60., 2, true),
        "an output slot that already passed was scheduled");
    const auto late = kept.pacer.scheduleLateOutputs(readyAt, kept.real, 60., 2);
    expect(late && late->first == kept.slot && late->interval == outputInterval &&
            late->at(1) == kept.slot + outputInterval && late->at(1) < kept.real,
        "a batch late for its first slot alone moved the running output clock");
    const auto nextReal = kept.pacer.schedule(kept.real + 1ms, 24.);
    const auto next = kept.pacer.scheduleOutputs(kept.real + 2ms, nextReal, 60., 3, true);
    expect(next && next->first == late->at(1) + outputInterval,
        "the batch after a kept clock lost its phase");
    // The passed slot serves one late batch only.
    auto once = running();
    expect(!once.pacer.scheduleOutputs(readyAt, once.real, 60., 2, true) &&
            once.pacer.scheduleLateOutputs(readyAt, once.real, 60., 2).has_value(),
        "a batch late for its first slot alone was not scheduled");
    const auto again = once.pacer.scheduleLateOutputs(readyAt, once.real, 60., 2);
    expect(again && again->at(1) == once.real,
        "a passed clock slot was reused");
    // Too late to keep a refresh at 240 Hz before the next slot, the batch
    // ends on the deadline as before.
    auto later = running();
    const auto slowReady = later.slot + outputInterval - 4ms;
    expect(!later.pacer.scheduleOutputs(slowReady, later.real, 60., 2, true),
        "an output slot that already passed was scheduled");
    const auto shared = later.pacer.scheduleLateOutputs(slowReady, later.real, 60., 2);
    expect(shared && shared->first >= slowReady && shared->at(1) == later.real,
        "a batch late past its clock's next slot kept that clock");
}

void testBridgeSourceDeadlinePreservesDisplayClock() {
    using Clock = OrderedPresentTimeline::Clock;
    const auto start = Clock::time_point{10s};
    OrderedPresentTimeline ordinary;
    OrderedPresentTimeline capped;
    ordinary.observeSourceBatch(start, 1);
    capped.observeSourceBatch(start, 1);
    (void)ordinary.schedule(start, 60, 120, 2);
    (void)capped.schedule(start, 60, 120, 2);
    // A below-refresh batch can outlast the normal submission lookahead.
    // Its producer's existing deadline permits earlier staging, never an
    // earlier display target or a second output clock.
    auto expected = ordinary.schedule(start, 60, 120, 2);
    auto actual = capped.schedule(start, 60, 120, 2, true, start + 5ms);
    expect(expected->submitAt > start + 5ms && actual->submitAt == start + 5ms &&
            actual->presentAt == expected->presentAt,
        "bridge source budget changed display timing or consumed the next source interval");
    expected = ordinary.schedule(start, 60, 120, 2);
    actual = capped.schedule(start, 60, 120, 2, true, start - 1ms);
    expect(actual->submitAt == start && actual->presentAt == expected->presentAt,
        "expired source budget moved submission into the past or compressed display targets");
    expected = ordinary.schedule(start, 60, 120, 2);
    actual = capped.schedule(start, 60, 120, 2);
    expect(actual->submitAt == expected->submitAt && actual->presentAt == expected->presentAt,
        "bridge retained a source budget after its producer released it");
}

void testBridgeStagedReadiness() {
    using Clock = OrderedPresentTimeline::Clock;
    const auto start = Clock::time_point{10s};
    for (const double refresh : {30., 60., 90., 120., 144., 240.}) {
        const auto period = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / refresh));
        for (size_t batchSize = 2; batchSize <= 5; ++batchSize) {
            // Different compositor holds must learn identical queue readiness.
            for (const auto hold : {0ms, 20ms, 60ms}) {
                OrderedPresentTimeline timeline;
                timeline.observeSourceBatch(start, 1);
                const auto slot = timeline.schedule(start, refresh, refresh, batchSize);
                constexpr uint64_t serial = uint64_t{UINT32_MAX} + 5;
                timeline.submittedTiming(serial, slot->presentAt, start);
                timeline.feedbackTiming(serial, start + 2ms, start + 2ms + hold);
                timeline.feedbackTiming(serial, start + 90ms, start + 90ms); // Duplicate.
                const auto next = start + 500ms;
                timeline.observeSourceBatch(next, 2);
                const auto learned = timeline.schedule(next, refresh, refresh, batchSize);
                expect(learned->presentAt == next + period,
                    "V2 readiness included compositor waiting or duplicate evidence");
                // Idle recovery and native history retain the existing guard.
                timeline.observeSourceBatch(next + 2s, 3);
                const auto recovered = timeline.schedule(next + 2s, refresh, refresh, batchSize);
                expect(recovered->presentAt == next + 2s + 2 * period,
                    "V2 feedback lost bounded recovery readiness");
            }
        }
    }
    for (const int invalid : {0, 1, 2, 3, 4}) {
        OrderedPresentTimeline timeline;
        timeline.observeSourceBatch(start, 1);
        const auto slot = timeline.schedule(start, 120, 120, 2);
        constexpr uint64_t serial = uint64_t{UINT32_MAX} + 8;
        timeline.submittedTiming(serial, slot->presentAt, start);
        timeline.feedbackTiming(invalid == 4 ? static_cast<uint32_t>(serial) : serial,
            invalid == 0 ? Clock::time_point{} : invalid == 1 ? start - 1ns :
            invalid == 2 ? start + 101ms : start + 2ms,
            invalid == 3 ? start + 1ms : start + 200ms);
        timeline.observeSourceBatch(start + 500ms, 2);
        const auto next = timeline.schedule(start + 500ms, 120, 120, 2);
        expect(next->presentAt - (start + 500ms) > 30ms,
            "drop, malformed clock or truncated serial fabricated V2 readiness");
    }
    OrderedPresentTimeline outOfOrder;
    {
        OrderedPresentTimeline droppedFirst;
        droppedFirst.observeSourceBatch(start, 1);
        auto slot = droppedFirst.schedule(start, 120, 120, 2);
        droppedFirst.submittedTiming(1, slot->presentAt, start);
        slot = droppedFirst.schedule(start + 20ms, 120, 120, 2);
        droppedFirst.submittedTiming(2, slot->presentAt, start + 20ms);
        droppedFirst.feedbackTiming(1, {}, start + 40ms);
        droppedFirst.feedbackTiming(2, start + 22ms, start + 40ms);
        droppedFirst.observeSourceBatch(start + 500ms, 2);
        slot = droppedFirst.schedule(start + 500ms, 120, 120, 2);
        expect(slot->presentAt - (start + 500ms) < 9ms,
            "later V2 feedback learned CPU spacing after an earlier dropped output");
    }
    uint64_t serial = 0;
    for (uint64_t batch = 1; batch <= 3; ++batch) {
        const auto now = start + batch * 20ms;
        outOfOrder.observeSourceBatch(now, batch);
        for (size_t output = 0; output < 2; ++output) {
            const auto slot = outOfOrder.schedule(now, 120, 120, 2);
            outOfOrder.submittedTiming(++serial, slot->presentAt, now);
        }
    }
    outOfOrder.feedbackTiming(1, start + 22ms, start + 100ms);
    outOfOrder.feedbackTiming(6, {}, start + 100ms); // Drop newer output first.
    outOfOrder.feedbackTiming(6, {}, start + 100ms); // Duplicate must not retire twice.
    outOfOrder.observeSourceBatch(start + 500ms, 4);
    auto slot = outOfOrder.schedule(start + 500ms, 120, 120, 2);
    expect(slot->presentAt - (start + 500ms) > 24ms,
        "out-of-order V2 drop retired unacknowledged older outputs");
    for (uint64_t id = 2; id <= 5; ++id)
        outOfOrder.feedbackTiming(id, {}, start + 501ms);
    outOfOrder.observeSourceBatch(start + 700ms, 5);
    slot = outOfOrder.schedule(start + 700ms, 120, 120, 2);
    expect(slot->presentAt - (start + 700ms) < 9ms,
        "explicit V2 drops retained nonexistent queue occupancy");
    OrderedPresentTimeline missing;
    serial = 0;
    for (uint64_t batch = 1; batch <= 33; ++batch) {
        const auto now = start + batch * 20ms;
        missing.observeSourceBatch(now, batch);
        for (size_t output = 0; output < 2; ++output) {
            slot = missing.schedule(now, 120, 120, 2);
            missing.submittedTiming(++serial, slot->presentAt, now);
        }
    }
    missing.feedbackTiming(66, start + 662ms, start + 700ms);
    for (uint64_t id = 35; id < 66; ++id)
        missing.feedbackTiming(id, {}, start + 700ms);
    missing.feedbackTiming(1, start + 750ms, start + 750ms); // Expired ring entry.
    missing.observeSourceBatch(start + 900ms, 34);
    slot = missing.schedule(start + 900ms, 120, 120, 2);
    expect(slot->presentAt - (start + 900ms) < 9ms,
        "V2 ring expiry retained phantom occupancy or accepted stale feedback");
}

void testBridgeQueuedRefreshRealignment() {
    using Timeline = OrderedPresentTimeline;
    using Clock = Timeline::Clock;
    const auto tick = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(1.0 / 120.0));
    struct Output {
        uint32_t id;
        Timeline::Slot slot;
    };
    // A 60 FPS source at 2x: one real and one generated output per batch.
    struct Bridge {
        Timeline timeline;
        uint32_t id{};
        uint64_t batch{};
        Clock::time_point arrival{10s};
        Clock::time_point now{10s};
        std::array<Output, 2> produce(Clock::duration tickDuration) {
            arrival = std::max(arrival + 2 * tickDuration, now);
            now = arrival;
            timeline.observeSourceBatch(arrival, ++batch);
            std::array<Output, 2> outputs{};
            for (auto& output : outputs) {
                const auto slot = timeline.schedule(now, 120, 120, 2);
                timeline.submitted(++id, slot->presentAt, slot->submitAt);
                output = {id, *slot};
                now = std::max(now, slot->submitAt);
            }
            return outputs;
        }
    };
    const auto display = [](Bridge& bridge, const Output& output, Clock::duration lateness) {
        bridge.timeline.feedback(output.id, output.slot.presentAt, {}, {},
            output.slot.presentAt + lateness);
    };

    // A missed refresh leaves every later output shown one whole refresh late.
    {
        Bridge bridge;
        std::array<Output, 2> last{};
        for (size_t batch = 0; batch < 6; ++batch) {
            last = bridge.produce(tick);
            for (const auto& output : last)
                display(bridge, output, tick + 1ms);
        }
        const auto realigned = bridge.produce(tick);
        expect(realigned[0].slot.realignment == tick &&
                realigned[0].slot.presentAt >= last[1].slot.presentAt + 2 * tick,
            "queued refresh was not drained from the next output target");
        expect(realigned[1].slot.realignment == Clock::duration::zero() &&
                realigned[1].slot.presentAt - realigned[0].slot.presentAt == tick,
            "realignment changed spacing after its single drained slot");
        // Feedback for outputs requested before the realignment still shows
        // the old queue and must not remove a second refresh.
        for (size_t batch = 0; batch < 6; ++batch) {
            const auto outputs = bridge.produce(tick);
            for (const auto& output : last)
                display(bridge, output, tick + 1ms);
            static_cast<void>(outputs);
        }
        expect(bridge.produce(tick)[0].slot.realignment == Clock::duration::zero(),
            "pre-realignment feedback removed the same queued refresh twice");
    }

    // Timing phase alone stays below one refresh and never moves deadlines.
    {
        Bridge bridge;
        bool moved = false;
        for (size_t batch = 0; batch < 20; ++batch) {
            for (const auto& output : bridge.produce(tick)) {
                moved |= output.slot.realignment > Clock::duration::zero();
                display(bridge, output, tick - 50us);
            }
        }
        expect(!moved, "timing phase within one refresh was treated as a queue");
    }

    // One output shown within a refresh disproves the queue and restarts evidence.
    {
        Bridge bridge;
        bool moved = false;
        size_t index = 0;
        for (size_t batch = 0; batch < 10; ++batch) {
            for (const auto& output : bridge.produce(tick)) {
                moved |= output.slot.realignment > Clock::duration::zero();
                display(bridge, output, ++index % 10 == 0 ? 1ms : tick + 1ms);
            }
        }
        expect(!moved, "a transient late output was treated as a persistent queue");
    }

    // Two queued refreshes drain together.
    {
        Bridge bridge;
        std::array<Output, 2> last{};
        for (size_t batch = 0; batch < 6; ++batch) {
            last = bridge.produce(tick);
            for (const auto& output : last)
                display(bridge, output, 2 * tick + 1ms);
        }
        expect(bridge.produce(tick)[0].slot.realignment == 2 * tick,
            "two queued refreshes were not drained together");
    }

    // A source pause rebases deadlines and discards pending queue evidence.
    {
        Bridge bridge;
        for (size_t batch = 0; batch < 6; ++batch)
            for (const auto& output : bridge.produce(tick))
                display(bridge, output, tick + 1ms);
        bridge.arrival += 2s;
        bridge.now = bridge.arrival;
        expect(bridge.produce(tick)[0].slot.realignment == Clock::duration::zero(),
            "a pause applied queue evidence from before the rebase");
    }

    const auto countRealignments = [&](Bridge& bridge, size_t batches,
            Clock::duration lateness) {
        size_t realignments = 0;
        for (size_t batch = 0; batch < batches; ++batch) {
            for (const auto& output : bridge.produce(tick)) {
                realignments += output.slot.realignment > Clock::duration::zero();
                display(bridge, output, lateness);
            }
        }
        return realignments;
    };

    // Compositor latency of a whole refresh is not a queue: the realigned
    // output stays late, so repeating the delay would hold a refresh every
    // evidence window. One test realignment is allowed, then none.
    {
        Bridge bridge;
        expect(countRealignments(bridge, 30, tick + 1ms) == 1,
            "constant compositor latency repeatedly held a refresh as a queue");
        // A pause or timing reset re-arms realignment for a new queue.
        bridge.arrival += 2s;
        bridge.now = bridge.arrival;
        expect(countRealignments(bridge, 7, tick + 1ms) == 1,
            "a timing reset did not re-arm realignment after a disproved one");
    }

    // A realignment that drained its queue keeps later queues eligible.
    {
        Bridge bridge;
        expect(countRealignments(bridge, 6, tick + 1ms) == 0,
            "queue evidence realigned before it was complete");
        expect(countRealignments(bridge, 4, 1ms) == 1,
            "queued refresh was not drained");
        expect(countRealignments(bridge, 6, tick + 1ms) == 0,
            "a drained queue was realigned again");
        expect(countRealignments(bridge, 1, 1ms) == 1,
            "a proven realignment disabled draining a later queue");
    }

    // Lateness is timing phase or compositor latency plus a FIFO queue that
    // only a realignment hold drains.
    const auto refresh60 = std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(1.0 / 60.0));
    struct Stream {
        Timeline timeline;
        uint32_t id{};
        uint64_t batch{};
        Clock::time_point arrival{10s};
        Clock::time_point now{10s};
        Clock::duration phase{1ms};
        Clock::duration queue{};
        // Source frames `interval` apart, each shown as `outputs` at 60 Hz.
        size_t run(const size_t frames, const Clock::duration interval,
                const size_t outputs) {
            size_t realignments = 0;
            for (size_t frame = 0; frame < frames; ++frame) {
                arrival = std::max(arrival + interval, now);
                now = arrival;
                timeline.observeSourceBatch(arrival, ++batch);
                for (size_t output = 0; output < outputs; ++output) {
                    const auto slot = timeline.schedule(now, 60, 60, outputs);
                    timeline.submitted(++id, slot->presentAt, slot->submitAt);
                    if (slot->realignment > Clock::duration::zero()) {
                        ++realignments;
                        queue = std::max(Clock::duration::zero(), queue - slot->realignment);
                    }
                    timeline.feedback(id, slot->presentAt, {}, {},
                        slot->presentAt + phase + queue);
                    now = std::max(now, slot->submitAt);
                }
            }
            return realignments;
        }
    };

    // Frostpunk 2 resumed Steady from the Steam menu on 30 FPS real frames
    // shown just over a refresh late. A 30 FPS output leaves an idle refresh
    // that drains any queue, so that phase was never one; holding it proved
    // so once and then stopped draining for the session, and later missed
    // refreshes queued 53-66 ms behind 2x output.
    {
        Stream steady;
        expect(steady.run(60, 2 * refresh60, 2) == 0,
            "2x output without a queue realigned");
        steady.phase = refresh60 + 1ms;
        expect(steady.run(60, 2 * refresh60, 1) == 0,
            "30 FPS output at 60 Hz held a refresh for timing phase");
        steady.phase = 1ms;
        expect(steady.run(30, 2 * refresh60, 2) == 0,
            "returning 2x output without a queue realigned");
        steady.queue = refresh60;
        expect(steady.run(30, 2 * refresh60, 2) == 1 && steady.queue == Clock::duration::zero(),
            "a missed refresh after 30 FPS output stayed queued behind 2x output");
    }

    // A realignment proven wrong only raises the bar to its own lateness and
    // lasts as long as that timing phase.
    {
        Stream latency;
        latency.phase = refresh60 + 1ms;
        expect(latency.run(30, 2 * refresh60, 2) == 1,
            "constant compositor latency did not get exactly one test hold");
        // Jitter just below a refresh is the same phase, not a new one.
        latency.phase = refresh60 - 1ms;
        static_cast<void>(latency.run(1, 2 * refresh60, 2));
        latency.phase = refresh60 + 1ms;
        expect(latency.run(30, 2 * refresh60, 2) == 0,
            "jitter around proven latency held a refresh again");
        // A missed refresh on top of proven latency is still a queue.
        latency.queue = refresh60;
        expect(latency.run(30, 2 * refresh60, 2) == 1 &&
                latency.queue == Clock::duration::zero(),
            "a queued refresh behind proven compositor latency was not drained");
        // Output shown half a refresh earlier ends the proof.
        latency.phase = 1ms;
        static_cast<void>(latency.run(5, 2 * refresh60, 2));
        latency.queue = refresh60;
        expect(latency.run(30, 2 * refresh60, 2) == 1 &&
                latency.queue == Clock::duration::zero(),
            "a queued refresh after the timing phase moved was not drained");
        expect(latency.run(30, 2 * refresh60, 2) == 0,
            "a drained queue was realigned again");
    }

    // Qualified native Automatic and FG-off keep absolute deadlines too. Their
    // display evidence was ignored, so each missed refresh stayed queued until
    // the swapchain filled: Brotato through Zink reached about 140 ms at 60 Hz.
    {
        const auto refresh = std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double>(1.0 / 60.0));
        struct Native {
            Timeline timeline;
            Clock::time_point now{10s};
            uint64_t serial{};
            uint32_t id{};
            // A display-paced game renders 1 ms after MAKO releases its present.
            std::pair<Timeline::Slot, Clock::time_point> present(
                    const Clock::duration lateness, const bool readiness = false) {
                timeline.observeSourceBatch(now, ++serial);
                const auto slot = timeline.schedule(now, 60, 60, 1, false);
                timeline.submitted(++id, slot->presentAt, slot->submitAt);
                timeline.feedback(id, slot->presentAt,
                    readiness ? slot->submitAt + 1ms : Clock::time_point{},
                    readiness ? 500us : Clock::duration{}, slot->presentAt + lateness);
                const auto arrived = now;
                now = slot->submitAt + 1ms;
                return {*slot, arrived};
            }
        };
        Native native;
        for (size_t frame = 0; frame < 30; ++frame)
            static_cast<void>(native.present(1ms));
        Timeline::Slot last{};
        for (size_t frame = 0; frame < 12; ++frame) {
            const auto [slot, arrived] = native.present(refresh + 1ms);
            expect(slot.realignment == Clock::duration::zero(),
                "native output realigned before its queue evidence was complete");
            static_cast<void>(arrived);
            last = slot;
        }
        // The drain is spread over eight outputs: no single wait moves the
        // game's next frame twice as far, and together they remove exactly
        // the queued refresh.
        const auto step = refresh / 8;
        const auto [realigned, arrived] = native.present(1ms);
        expect(realigned.realignmentStarted == refresh && realigned.realignment == step &&
                realigned.presentAt == last.presentAt + refresh + step,
            "a queued refresh behind native output did not start draining");
        expect(realigned.submitAt - arrived == refresh + step - 1ms,
            "the first native drain step held the game for more than one step");
        auto drained = realigned.realignment;
        auto previous = realigned;
        size_t steps = 1;
        while (drained < refresh && steps < 32) {
            const auto [slot, slotArrived] = native.present(1ms);
            expect(slot.realignmentStarted == Clock::duration::zero() &&
                    slot.realignment > Clock::duration::zero() &&
                    slot.realignment < 2 * step &&
                    slot.presentAt - previous.presentAt == refresh + slot.realignment &&
                    slot.submitAt - slotArrived == refresh + slot.realignment - 1ms,
                "a native drain step held the game for more than about an eighth of a refresh");
            drained += slot.realignment;
            previous = slot;
            ++steps;
        }
        expect(drained == refresh && steps == 8,
            "the native drain did not remove exactly one refresh over eight outputs");
        const auto [next, nextArrived] = native.present(1ms);
        expect(next.realignment == Clock::duration::zero() &&
                next.presentAt - previous.presentAt == refresh &&
                next.submitAt - nextArrived == refresh - 1ms,
            "native realignment changed later spacing or held another refresh");

        // Constant compositor latency is not a queue: one test drain, then none.
        Native latency;
        size_t holds = 0;
        for (size_t frame = 0; frame < 120; ++frame)
            holds += latency.present(refresh + 1ms).first.realignmentStarted >
                Clock::duration::zero();
        expect(holds == 1,
            "constant compositor latency repeatedly held native output");

        // Generated output still drains in one wait (realigned[0] above for
        // 2x). Resuming generation resets the timeline as before, which ends
        // a native drain still in progress instead of finishing it at once.
        Native switching;
        for (size_t frame = 0; frame < 30; ++frame)
            static_cast<void>(switching.present(1ms));
        for (size_t frame = 0; frame < 12; ++frame)
            static_cast<void>(switching.present(refresh + 1ms));
        const auto [firstStep, firstArrived] = switching.present(1ms);
        static_cast<void>(firstArrived);
        expect(firstStep.realignment == step, "native drain did not start spread");
        switching.timeline.observeSourceBatch(switching.now, ++switching.serial);
        const auto resumedBatch = switching.timeline.schedule(switching.now, 60, 60, 2);
        expect(resumedBatch->realignment == Clock::duration::zero() &&
                resumedBatch->realignmentStarted == Clock::duration::zero(),
            "resumed generation applied the rest of a native drain in one wait");

        // Native evidence never teaches generated readiness: the first
        // generated batch afterwards still primes its full unknown-work lead.
        Native resumed;
        for (size_t frame = 0; frame < 30; ++frame)
            static_cast<void>(resumed.present(1ms, true));
        resumed.timeline.observeSourceBatch(resumed.now, ++resumed.serial);
        const auto generated = resumed.timeline.schedule(resumed.now, 60, 60, 2);
        expect(generated->presentAt - resumed.now >=
                std::min(4 * refresh, Clock::duration(100ms)),
            "native display feedback shortened the resumed generated lead");
    }
}

int main() {
    {
        mako::layer::RealFramePacer pacer;
        using Clock = mako::layer::RealFramePacer::Clock;
        const auto origin = Clock::time_point{} + std::chrono::hours(100000);
        expect(pacer.schedule(origin, 40) == origin, "initial cap does not wait");
        const auto arrival = origin + std::chrono::milliseconds(2);
        const auto changed = pacer.schedule(arrival, 38, true);
        const auto interval = std::chrono::duration<double>(changed - origin).count();
        expect(interval > .026 && interval < .027,
            "small governor rate change preserves the outstanding source boundary");
        const auto restored = pacer.schedule(changed + std::chrono::milliseconds(2), 40, true);
        const auto restoredInterval = std::chrono::duration<double>(restored - changed).count();
        expect(restoredInterval > .024 && restoredInterval < .026,
            "governor relaxation preserves source cadence without a free frame");
        expect(pacer.schedule(restored, 0, true) == restored,
            "disabling a governed cap releases the source immediately");
    }

    testLongSessionDeadlineBounds();
    testFractionalUsesExistingSourceDeadline();
    testLateFractionalBatchSharesRemainingInterval();
    testLateBatchKeepsRunningOutputClock();
    testFixedUsesExistingSourceDeadline();
    testSourceIntervalSpacing();
    testSmoothCadenceCapFollowsActivePlan();
    testOrderedPresentationTimeline();
    testNativeLatchPlacement();
    testBridgeCompositorReadiness();
    testBridgeCompletionReturnDoesNotDrift();
    testNativeReleaseDrainsQueuedLead();
    testGeneratedLeadRebuildAfterNative();
    testBridgeStagedReadiness();
    testBridgeQueuedRefreshRealignment();
    testBridgeSourceDeadlinePreservesDisplayClock();
    testOrderedAcquireUsesExplicitFailureOnly();
    testOrderedAcquireBackoffAndProbeAreFinite();
    testExternalInterruptionDiscardsOldFailure();
    testFifoSourceOverrunEndsTwoXHandoff();
    testApplicationAcquireBudgetHoldsZinkToItsRequest();
    testCappedFifoBacklogDrainRetiresZinkQueue();
    testZinkFifoBacklogEndsHandoff();
    expect(!shouldRejectManagedMultiSwapchainPresent(1, true) &&
            !shouldRejectManagedMultiSwapchainPresent(2, false) &&
            shouldRejectManagedMultiSwapchainPresent(2, true),
        "managed multi-swapchain batches must fail closed before shared waits are consumed");

    const PresentationEnvironmentPolicy normalEnvironment{};
    const PresentationEnvironmentPolicy isolatedEnvironment{
        .gamescopeWsiDisabled = true,
        .hdrExposureDisabled = true,
    };
    // Regression boundary: only an HDR-capable swapchain managed by Gamescope
    // may use the compositor bridge. In particular, merely discovering
    // Gamescope must not route an ordinary SDR game away from ordered FIFO.
    expect(selectPresentationTransport(false, false, normalEnvironment) ==
            PresentationTransport::OrderedSdr,
        "ordinary SDR did not retain the ordered fork transport");
    expect(selectPresentationTransport(false, true, normalEnvironment) ==
            PresentationTransport::OrderedSdr,
        "non-Gamescope HDR unexpectedly selected the Gamescope bridge");
    expect(selectPresentationTransport(true, false, normalEnvironment) ==
            PresentationTransport::OrderedSdr,
        "Gamescope SDR was routed through the HDR transport");
    expect(selectPresentationTransport(true, true, normalEnvironment) ==
            PresentationTransport::GamescopeHdr,
        "HDR-capable Gamescope swapchain did not select the HDR bridge");
    expect(selectPresentationTransport(true, true, isolatedEnvironment) ==
            PresentationTransport::OrderedSdr,
        "WSI-isolated launch selected the unavailable Gamescope HDR bridge");

    expect(!orderedGeneratedBatchNeedsNonblockingAdmission(3, 5, 0) &&
            !orderedGeneratedBatchNeedsNonblockingAdmission(3, 5, 1) &&
            !orderedGeneratedBatchNeedsNonblockingAdmission(3, 5, 2) &&
            !orderedGeneratedBatchNeedsNonblockingAdmission(4, 5, 1) &&
            orderedGeneratedBatchNeedsNonblockingAdmission(3, 4, 2) &&
            !orderedGeneratedBatchNeedsNonblockingAdmission(4, 6, 1) &&
            orderedGeneratedBatchNeedsNonblockingAdmission(4, 3, 1),
        "ordered admission did not distinguish a fitting batch from insufficient headroom");
    const GamescopePresentationFeedback fixedRefresh{
        .vrrEnabled = false,
        .vrrCapable = true,
        .vrrActive = false,
        .allowTearing = false,
    };
    const GamescopePresentationFeedback fixedRefreshWithTearing{
        .vrrEnabled = false,
        .vrrCapable = true,
        .vrrActive = false,
        .allowTearing = true,
    };
    const GamescopePresentationFeedback requestedVrr{
        .vrrEnabled = true,
        .vrrCapable = true,
        .vrrActive = false,
        .allowTearing = false,
    };
    const GamescopePresentationFeedback activeVrr{
        .vrrEnabled = true,
        .vrrCapable = true,
        .vrrActive = true,
        .allowTearing = true,
    };
    const GamescopePresentationFeedback incapableVrr{
        .vrrEnabled = true,
        .vrrCapable = false,
        .vrrActive = false,
        .allowTearing = true,
    };
    const auto fixedPolicy = selectAdaptiveOrderedDeliveryPolicy(
        true, true, false, false, false, fixedRefresh, 1
    );
    expect(fixedPolicy ==
                AdaptiveOrderedDeliveryPolicy::NotApplicable &&
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, false, false, false,
                fixedRefreshWithTearing, 1
            ) == fixedPolicy &&
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, false, false, false, incapableVrr, 1
            ) == fixedPolicy &&
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, false, false, false, {}, 2
            ) == fixedPolicy,
        "Adaptive fixed-refresh delivery diverged from the 3.3 ordered path");
    const auto variablePolicy = selectAdaptiveOrderedDeliveryPolicy(
        true, true, false, false, false, requestedVrr, 1
    );
    expect(variablePolicy ==
                AdaptiveOrderedDeliveryPolicy::VariableRefreshBounded &&
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, false, false, false, activeVrr, 2
            ) == variablePolicy,
        "Adaptive VRR feedback did not select bounded delivery");
    for (const auto policy : {
            selectAdaptiveOrderedDeliveryPolicy(
                false, true, false, false, false, fixedRefresh, 1),
            selectAdaptiveOrderedDeliveryPolicy(
                true, false, false, false, false, fixedRefresh, 1),
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, true, false, false, fixedRefresh, 1),
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, false, true, false, fixedRefresh, 1),
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, false, false, true, fixedRefresh, 1),
            selectAdaptiveOrderedDeliveryPolicy(
                true, true, false, false, false, fixedRefresh, 0),
        }) {
        expect(policy == AdaptiveOrderedDeliveryPolicy::NotApplicable,
            "non-normal Adaptive delivery selected a pacing adapter");
    }
    expect(adaptiveVariableRefreshDeliveryAcquireBudget(
                variablePolicy, 50'000'000) ==
                    50'000'000 &&
            adaptiveVariableRefreshDeliveryAcquireBudget(
                variablePolicy, 20'000'000) ==
                    20'000'000 &&
            adaptiveVariableRefreshDeliveryAcquireBudget(
                variablePolicy, std::nullopt) ==
                    50'000'000 &&
            adaptiveVariableRefreshDeliveryAcquireBudget(
                fixedPolicy, 17'000'000) ==
                    17'000'000,
        "Adaptive VRR delivery lost its finite application-present ceiling");
    expect(adaptiveOrderedDeliveryNeedsPressurePreflight(
                variablePolicy, true, 1) &&
            !adaptiveOrderedDeliveryNeedsPressurePreflight(
                fixedPolicy, true, 1) &&
            !adaptiveOrderedDeliveryNeedsPressurePreflight(
                variablePolicy, false, 1) &&
            !adaptiveOrderedDeliveryNeedsPressurePreflight(
                variablePolicy, true, 0),
        "Adaptive ordered pressure did not enter bounded zero-wait retry");
    expect(adaptiveOrderedDeliveryMissRequiresFallback(
                true, true, 2, 0, true) &&
            adaptiveOrderedDeliveryMissRequiresFallback(
                true, true, 2, 1, true) &&
            !adaptiveOrderedDeliveryMissRequiresFallback(
                true, true, 2, 2, true) &&
            !adaptiveOrderedDeliveryMissRequiresFallback(
                true, true, 0, 0, true) &&
            !adaptiveOrderedDeliveryMissRequiresFallback(
                false, true, 2, 0, true) &&
            !adaptiveOrderedDeliveryMissRequiresFallback(
                true, false, 2, 0, true),
        "Adaptive ordered multiplier probes lost immediate fallback policy");
    for (size_t requested = 1; requested <= 4; ++requested) {
        for (size_t admitted = 0; admitted < requested; ++admitted) {
            expect(!adaptiveOrderedDeliveryMissRequiresFallback(
                    true, true, requested, admitted, false),
                "zero-wait admission miss demoted an already validated load");
        }
    }
    for (uint32_t applicationImages = 2; applicationImages <= 4; ++applicationImages) {
        for (size_t generated = 1; generated <= 4; ++generated) {
            const size_t images = applicationImages + generated;
            expect(orderedGeneratedBatchCanPrepareBeforeCap(
                    applicationImages, images, generated, false) &&
                    !orderedGeneratedBatchCanPrepareBeforeCap(
                        applicationImages, images - 1, generated, false) &&
                    !orderedGeneratedBatchCanPrepareBeforeCap(
                        applicationImages, images, generated, true),
                "source-cap preparation moved undersized or pressured admission before image release");
            expect(!orderedGeneratedBatchCanPrepareBeforeCap(
                    applicationImages, images, generated + 1, false),
                "source-cap preparation ignored a possible higher generated batch");
            expect(!orderedGeneratedBatchNeedsNonblockingAdmission(
                    applicationImages, images, generated),
                "a fitting generated batch was dropped solely for lacking a relief image");
            expect(orderedGeneratedBatchNeedsNonblockingAdmission(
                    applicationImages, images - 1, generated),
                "an undersized pool lost its nonblocking admission protection");
            expect(orderedGeneratedBatchAcquireBudget(
                    applicationImages, images, generated, std::nullopt) == 50'000'000 &&
                    orderedGeneratedBatchAcquireBudget(
                        applicationImages, images, generated, 100'000'000) == 50'000'000 &&
                    orderedGeneratedBatchAcquireBudget(
                        applicationImages, images, generated, 5'000'000) == 5'000'000,
                "tight-pool delivery lost its shared finite ceiling or shorter user limit");
            expect(!orderedGeneratedBatchAcquireBudget(
                    applicationImages, images + 1, generated, std::nullopt),
                "relief-bearing ordered delivery changed its existing acquire contract");
        }
    }
    expect(!orderedGeneratedBatchCanPrepareBeforeCap(3, 7, 0, false) &&
            !orderedGeneratedBatchCanPrepareBeforeCap(3, 2, 1, false),
        "source-cap preparation accepted inactive generation or an invalid pool");
    expect(!orderedGeneratedBatchAcquireBudget(3, 3, 0, std::nullopt) &&
            !orderedGeneratedBatchAcquireBudget(3, 2, 1, std::nullopt),
        "empty or malformed pools gained a synthetic acquire budget");
    expect(adaptiveOrderedWsiLimitAfterPartialAdmission(
                true, true, true, 2, 1, std::nullopt) == 1 &&
            adaptiveOrderedWsiLimitAfterPartialAdmission(
                true, true, true, 4, 2, 3) == 2,
        "partial Adaptive ordered admission did not retain its proven lower capacity");
    expect(!adaptiveOrderedWsiLimitAfterPartialAdmission(
                false, true, true, 2, 1, std::nullopt) &&
            !adaptiveOrderedWsiLimitAfterPartialAdmission(
                true, false, true, 2, 1, std::nullopt) &&
            !adaptiveOrderedWsiLimitAfterPartialAdmission(
                true, true, false, 2, 1, std::nullopt) &&
            !adaptiveOrderedWsiLimitAfterPartialAdmission(
                true, true, true, 2, 0, std::nullopt) &&
            !adaptiveOrderedWsiLimitAfterPartialAdmission(
                true, true, true, 2, 2, std::nullopt) &&
            !adaptiveOrderedWsiLimitAfterPartialAdmission(
                true, true, true, 3, 2, 1),
        "Adaptive ordered admission limit escaped its partial, tighter, nonzero boundary");
    constexpr uint64_t acquireBudget = 50'000'000;
    expect(remainingGeneratedImageAcquireBudget(
            std::nullopt, 32'805'100) == std::nullopt,
        "unconfigured ordered acquire unexpectedly gained a finite budget");
    expect(remainingGeneratedImageAcquireBudget(
            acquireBudget, 0) == acquireBudget,
        "fresh ordered acquire budget did not retain its full deadline");
    expect(remainingGeneratedImageAcquireBudget(
            acquireBudget, 32'805'100) == 17'194'900,
        "second generated image did not receive only the remaining present budget");
    expect(remainingGeneratedImageAcquireBudget(
            acquireBudget, 49'999'999) == 1,
        "ordered acquire budget lost its final nanosecond");
    expect(remainingGeneratedImageAcquireBudget(
            acquireBudget, acquireBudget) == 0 &&
            remainingGeneratedImageAcquireBudget(
                acquireBudget, acquireBudget + 1) == 0,
        "exhausted ordered acquire budget allowed another blocking wait");
    expect(orderedRecoveryAcquireTimeout(120, acquireBudget) == acquireBudget &&
            orderedRecoveryAcquireTimeout(60, acquireBudget) == acquireBudget,
        "recovery probe ignored the configured acquire contract");
    expect(orderedRecoveryAcquireTimeout(120, std::nullopt) == 8'333'334 &&
            orderedRecoveryAcquireTimeout(60, std::nullopt) == 16'666'667,
        "unconfigured recovery probe lost its one-period display contract");
    expect(orderedRecoveryAcquireTimeout(std::nullopt, std::nullopt) == 0,
        "unknown unconfigured recovery invented a timeout");
    expect(orderedGeneratedImageAcquireTimeout(120, acquireBudget) ==
            acquireBudget,
        "per-image acquire did not use the authoritative remaining budget");
    expect(orderedGeneratedImageAcquireTimeout(120, 17'194'900) ==
            17'194'900,
        "the per-image ceiling ignored the remaining cumulative budget");
    expect(orderedGeneratedImageAcquireTimeout(120, 7'500'000) ==
            7'500'000,
        "the per-image ceiling exceeded the remaining cumulative budget");
    for (const uint32_t refresh : {40U, 60U, 90U, 120U, 240U, 360U}) {
        expect(orderedGeneratedImageAcquireTimeout(refresh, acquireBudget) ==
                acquireBudget,
            "refresh-rate heuristic changed the configured acquire budget");
    }
    expect(orderedGeneratedImageAcquireTimeout(
            std::nullopt, acquireBudget) == acquireBudget,
        "unknown refresh changed the configured acquire budget");
    expect(orderedGeneratedImageAcquireTimeout(120, std::nullopt) ==
            std::numeric_limits<uint64_t>::max(),
        "an unconfigured ordered path unexpectedly gained a finite timeout");

    GeneratedImageAdmission admission;
    expect(!admission.underPressure(),
        "generated-image admission started under pressure");
    expect(admission.reportUnavailable(),
        "first nonblocking admission miss was not diagnostic");
    expect(admission.underPressure(),
        "admission pressure was not retained");
    admission.reportBypassedFrame();
    expect(admission.reportUnavailable(),
        "second admission miss should be a power-of-two diagnostic");
    expect(!admission.reportUnavailable(),
        "third admission miss should be aggregated");
    admission.reportBypassedFrame();
    const auto pendingRecovery = admission.reportAvailable(2);
    expect(!pendingRecovery.resumed && admission.underPressure(),
        "one available batch prematurely re-armed admission");
    expect(admission.reportUnavailable(),
        "a miss after partial recovery lost pressure diagnostics");
    admission.reportBypassedFrame();
    const auto pendingAgain = admission.reportAvailable(2);
    expect(!pendingAgain.resumed && admission.underPressure(),
        "interrupted admission stability was not reset");
    const auto recovery = admission.reportAvailable(2);
    expect(recovery.resumed && recovery.missedAttempts == 4 &&
            recovery.bypassedFrames == 3 && recovery.stableBatches == 2 &&
            recovery.requiredStableBatches == 2,
        "admission recovery lost its aggregated pressure counters");
    expect(!admission.underPressure(),
        "admission recovery did not reset pressure");
    expect(generatedImageAdmissionRecoveryBatches(7, 2) == 3 &&
            generatedImageAdmissionRecoveryBatches(7, 1) == 4 &&
            generatedImageAdmissionRecoveryBatches(4, 3) == 1 &&
            generatedImageAdmissionRecoveryBatches(0, 2) == 1 &&
            generatedImageAdmissionRecoveryBatches(7, 0) == 1,
        "admission recovery was not derived from lower WSI turnover");

    expect(OrderedAcquireRecovery::maximumRetryDelay() == 30s,
        "ordered acquire recovery must cap direct-failure retry delay");
    expect(!preacquiredImagesRequireRetirement(false, 1) &&
            !preacquiredImagesRequireRetirement(true, 0) &&
            preacquiredImagesRequireRetirement(true, 1),
        "pre-acquired image retirement lost its ownership contract");

    ScalingAdmissionRetrySurfaceBudget scalingRetryBudget;
    const ScalingAdmissionRetryKey firstScalingEpisode{1920, 1080, 7};
    const ScalingAdmissionRetryKey changedSourceEpisode{2560, 1440, 7};
    const ScalingAdmissionRetryKey changedPolicyEpisode{2560, 1440, 8};
    expect(scalingRetryBudget.available(firstScalingEpisode),
        "fresh scaling admission episode did not allow one retry");
    scalingRetryBudget.record(firstScalingEpisode);
    expect(!scalingRetryBudget.available(firstScalingEpisode) &&
            scalingRetryBudget.available(changedSourceEpisode),
        "scaling admission retry looped or failed to reset for a new source");
    scalingRetryBudget.record(changedSourceEpisode);
    expect(!scalingRetryBudget.available(changedSourceEpisode) &&
            scalingRetryBudget.available(changedPolicyEpisode),
        "scaling admission retry did not distinguish a new policy revision");

    PipelineBusyRecovery pipelineBusy;
    auto now = PipelineBusyRecovery::TimePoint{};
    for (size_t frame = 0; frame < 12; ++frame) {
        const auto busy = pipelineBusy.reportBusy(now);
        expect(!busy.requestHistoryWarmup,
            "normal one-frame GPU overlap requested history warm-up");
        expect(busy.consecutiveFrames == 1,
            "a ready frame did not end the previous busy interval");
        const auto ready = pipelineBusy.reportReady(now + 8ms);
        expect(ready.resumed && !ready.historyWarmupRequested,
            "transient pipeline overlap recovered as a temporal failure");
        now += 16ms;
    }

    pipelineBusy.reset();
    const auto busyStart = PipelineBusyRecovery::TimePoint{};
    expect(!pipelineBusy.reportBusy(busyStart).requestHistoryWarmup,
        "pipeline pressure requested warm-up immediately");
    expect(!pipelineBusy.reportBusy(busyStart + 249ms).requestHistoryWarmup,
        "pipeline pressure requested warm-up before the sustained threshold");
    expect(pipelineBusy.reportBusy(busyStart + 250ms).requestHistoryWarmup,
        "sustained pipeline pressure did not request history warm-up");
    expect(!pipelineBusy.reportBusy(busyStart + 300ms).requestHistoryWarmup,
        "one busy interval requested history warm-up more than once");
    const auto busyRecovery = pipelineBusy.reportReady(busyStart + 320ms);
    expect(busyRecovery.resumed && busyRecovery.historyWarmupRequested &&
            busyRecovery.bypassedFrames == 4,
        "sustained pipeline recovery lost its one-shot warm-up state");

    // Reproduce the hardware trace: every submitted warm-up frame remains in
    // flight for the following game present. Transient busy/ready alternation
    // must allow the 3 -> 2 -> 1 sequence to terminate instead of rearming it.
    pipelineBusy.reset();
    size_t fixedWarmupRemaining = 3;
    now = PipelineBusyRecovery::TimePoint{};
    while (fixedWarmupRemaining > 0) {
        fixedWarmupRemaining--;
        const auto busy = pipelineBusy.reportBusy(now + 8ms);
        if (busy.requestHistoryWarmup && fixedWarmupRemaining == 0)
            fixedWarmupRemaining = 3;
        static_cast<void>(pipelineBusy.reportReady(now + 16ms));
        now += 24ms;
    }
    expect(fixedWarmupRemaining == 0,
        "transient pipeline overlap trapped fixed mode in history warm-up");

    RealFramePacer framePacer;
    const auto pacingStart = RealFramePacer::TimePoint{};
    expect(framePacer.schedule(pacingStart, 60) == pacingStart,
        "the first capped frame must not be delayed");
    const auto secondDeadline = framePacer.schedule(
        pacingStart + 16ms, 60
    );
    const auto thirdDeadline = framePacer.schedule(
        pacingStart + 32ms, 60
    );
    expect(secondDeadline > pacingStart + 16ms &&
            secondDeadline < pacingStart + 17ms,
        "60 FPS pacing did not schedule a 16.67 ms second frame");
    expect(thirdDeadline > pacingStart + 33ms &&
            thirdDeadline < pacingStart + 34ms,
        "early application frames did not remain on the absolute 60 FPS cadence");

    const auto afterStall = framePacer.schedule(pacingStart + 200ms, 60);
    expect(afterStall == pacingStart + 200ms,
        "a late frame was delayed for stale pacing debt");
    const auto afterStallDeadline = framePacer.schedule(
        pacingStart + 205ms, 60
    );
    expect(afterStallDeadline > pacingStart + 216ms &&
            afterStallDeadline < pacingStart + 217ms,
        "pacing did not rebase after a loading stall");

    expect(framePacer.schedule(pacingStart + 210ms, 0) ==
            pacingStart + 210ms,
        "disabling the cap delayed an application frame");
    expect(framePacer.schedule(pacingStart + 211ms, 60) ==
            pacingStart + 211ms,
        "re-enabling the cap retained a stale deadline");
    expect(framePacer.schedule(pacingStart + 220ms, 30) ==
            pacingStart + 220ms,
        "changing the cap retained the previous cadence");
    const auto thirtyFpsDeadline = framePacer.schedule(
        pacingStart + 230ms, 30
    );
    expect(thirtyFpsDeadline > pacingStart + 253ms &&
            thirtyFpsDeadline < pacingStart + 254ms,
        "30 FPS pacing did not establish a new 33.33 ms cadence");

    framePacer.reset();
    expect(framePacer.schedule(pacingStart, 82.5) == pacingStart,
        "the first fractionally capped frame must not be delayed");
    const auto fractionalDeadline = framePacer.schedule(
        pacingStart + 12ms, 82.5
    );
    expect(fractionalDeadline > pacingStart + 12ms &&
            fractionalDeadline < pacingStart + 13ms,
        "82.5 FPS pacing did not retain its fractional interval");

    SmoothCadenceBaseCap cadenceBaseCap;
    SmoothCadenceBaseCap::SchedulerState cadenceSnapshot{
        .validatedGenerationLimit = 2,
        .smoothedBaseFps = 45.0,
    };
    auto cadenceCap = cadenceBaseCap.update(
        pacingStart, true, 120, cadenceSnapshot
    );
    expect(!cadenceCap.framesPerSecond && !cadenceCap.changed,
        "Steady integer cadence activated without qualification");
    expect(!cadenceBaseCap.activeGenerationLimit(),
        "pending integer cap was reported as applied pacing");
    cadenceCap = cadenceBaseCap.update(
        pacingStart + 999ms, true, 120, cadenceSnapshot
    );
    expect(!cadenceCap.framesPerSecond,
        "Steady integer cadence activated before its qualification hold");
    cadenceCap = cadenceBaseCap.update(
        pacingStart + SmoothCadenceBaseCap::qualificationDuration(),
        true, 120, cadenceSnapshot
    );
    expect(cadenceCap.framesPerSecond && cadenceCap.changed &&
            cadenceCap.multiplier == 3 &&
            std::abs(*cadenceCap.framesPerSecond - 40.0) < 0.001,
        "Steady Adaptive did not align a proven 3x load to 40 -> 120 FPS");
    expect(cadenceBaseCap.activeGenerationLimit() == 2,
        "qualified integer cap did not expose its applied generation rung");
    cadenceCap = cadenceBaseCap.update(
        pacingStart + 2s, true, 120, cadenceSnapshot
    );
    expect(cadenceCap.framesPerSecond && !cadenceCap.changed,
        "retained Steady integer cadence reported a false transition");

    cadenceSnapshot.rampEvaluationActive = true;
    cadenceCap = cadenceBaseCap.update(
        pacingStart + 3s, true, 120, cadenceSnapshot
    );
    expect(!cadenceCap.framesPerSecond && cadenceCap.changed,
        "an Adaptive ramp did not restore the conservative target/2 cap");
    expect(!cadenceBaseCap.activeGenerationLimit(),
        "released integer cap retained stale applied pacing authority");
    cadenceSnapshot.rampEvaluationActive = false;
    cadenceSnapshot.validatedGenerationLimit = 1;
    cadenceSnapshot.smoothedBaseFps = 58.0;
    cadenceCap = cadenceBaseCap.update(
        pacingStart + 5s, true, 120, cadenceSnapshot
    );
    expect(!cadenceCap.framesPerSecond && !cadenceCap.changed,
        "the integer ladder altered a healthy near-2x source cadence");

    cadenceSnapshot.validatedGenerationLimit = 3;
    cadenceSnapshot.smoothedBaseFps = 32.0;
    cadenceCap = cadenceBaseCap.update(
        pacingStart + 6s, true, 120, cadenceSnapshot
    );
    cadenceCap = cadenceBaseCap.update(
        pacingStart + 7s, true, 120, cadenceSnapshot
    );
    expect(cadenceCap.framesPerSecond && cadenceCap.multiplier == 4 &&
            std::abs(*cadenceCap.framesPerSecond - 30.0) < 0.001,
        "Steady Adaptive did not align a proven 4x load to 30 -> 120 FPS");
    cadenceCap = cadenceBaseCap.update(
        pacingStart + 8s, false, 120, cadenceSnapshot
    );
    expect(!cadenceCap.framesPerSecond && cadenceCap.changed,
        "losing the ordered target-matched guard did not restore the base cap");

    // RE4 hovered around the 95% entry threshold (38 FPS for 40 -> 120).
    // Once qualified, keep the pacer stable across that boundary on every
    // supported integer rung, including handheld refresh rates.
    for (const uint32_t target : {60U, 90U, 120U, 144U}) {
        for (size_t multiplier = 3; multiplier <= 5; ++multiplier) {
            SmoothCadenceBaseCap stableCap;
            auto now = pacingStart;
            const double cap = static_cast<double>(target) / multiplier;
            SmoothCadenceBaseCap::SchedulerState snapshot{
                .validatedGenerationLimit = multiplier - 1,
                .smoothedBaseFps = cap * 0.97,
            };
            static_cast<void>(stableCap.update(now, true, target, snapshot));
            now += 1s;
            auto decision = stableCap.update(now, true, target, snapshot);
            expect(decision.changed && decision.framesPerSecond &&
                    std::abs(*decision.framesPerSecond - cap) < 0.001,
                "integer cadence matrix failed to qualify its initial cap");

            const auto jitterUntil = now + 95s;
            size_t frame = 0;
            while (now < jitterUntil) {
                snapshot.smoothedBaseFps = cap * (frame++ % 2 ? 0.94 : 0.97);
                now += std::chrono::duration_cast<
                    SmoothCadenceBaseCap::Clock::duration>(
                        std::chrono::duration<double>{
                            1.0 / snapshot.smoothedBaseFps});
                decision = stableCap.update(now, true, target, snapshot);
                expect(decision.framesPerSecond && !decision.changed,
                    "entry-boundary jitter repeatedly reset Smooth Cadence pacing");
            }

            snapshot.smoothedBaseFps = cap * 0.85;
            static_cast<void>(stableCap.update(now, true, target, snapshot));
            now += 100ms;
            snapshot.smoothedBaseFps = cap * 0.94;
            decision = stableCap.update(now, true, target, snapshot);
            expect(decision.framesPerSecond && !decision.changed,
                "a short cadence dip unnecessarily released the qualified cap");

            now += 1s;
            snapshot.smoothedBaseFps = cap * 0.85;
            decision = stableCap.update(now, true, target, snapshot);
            expect(decision.framesPerSecond && !decision.changed,
                "a recovered dip left stale cap-release evidence");
            decision = stableCap.update(now + 249ms, true, target, snapshot);
            expect(decision.framesPerSecond && !decision.changed,
                "cap release ignored its sustained-loss hold");
            decision = stableCap.update(now + 250ms, true, target, snapshot);
            expect(!decision.framesPerSecond && decision.changed,
                "sustained cadence loss could not release the integer cap");

            now += 251ms;
            snapshot.smoothedBaseFps = cap * 0.97;
            decision = stableCap.update(now, true, target, snapshot);
            expect(!decision.framesPerSecond && !decision.changed,
                "released cap reactivated without new stable evidence");
            now += 1s;
            decision = stableCap.update(now, true, target, snapshot);
            expect(decision.framesPerSecond && decision.changed,
                "healthy cadence could not requalify after a genuine slowdown");

            snapshot.smoothedBaseFps = static_cast<double>(target) /
                (multiplier - 1);
            static_cast<void>(stableCap.update(now, true, target, snapshot));
            decision = stableCap.update(now + 250ms, true, target, snapshot);
            expect(!decision.framesPerSecond && decision.changed,
                "a sustained return to a lower multiplier retained the old cap");
        }
    }

    // Safety and scheduler transitions bypass the cadence-only hold, even
    // when a release timer is already pending.
    for (size_t guard = 0; guard < 5; ++guard) {
        SmoothCadenceBaseCap guardedCap;
        SmoothCadenceBaseCap::SchedulerState snapshot{
            .validatedGenerationLimit = 2,
            .smoothedBaseFps = 40.0,
        };
        static_cast<void>(guardedCap.update(pacingStart, true, 120, snapshot));
        static_cast<void>(guardedCap.update(pacingStart + 1s, true, 120, snapshot));
        snapshot.smoothedBaseFps = 34.0;
        static_cast<void>(guardedCap.update(pacingStart + 2s, true, 120, snapshot));
        snapshot.rampEvaluationActive = guard == 1;
        snapshot.rearmRequired = guard == 2;
        snapshot.discontinuityRecoveryActive = guard == 3;
        snapshot.validatedGenerationLimit = guard == 4 ? 1 : 2;
        const auto decision = guardedCap.update(
            pacingStart + 2010ms, guard != 0, 120, snapshot);
        expect(!decision.framesPerSecond && decision.changed,
            "cadence retention delayed a transport or scheduler safety exit");
    }

    SmoothCadenceBaseCap probedCap;
    SmoothCadenceBaseCap::SchedulerState probeSnapshot{
        .validatedGenerationLimit = 2,
        .smoothedBaseFps = 40.0,
    };
    static_cast<void>(probedCap.update(pacingStart, true, 120, probeSnapshot));
    static_cast<void>(probedCap.update(pacingStart + 1s, true, 120, probeSnapshot));
    probeSnapshot.smoothedBaseFps = 34.0;
    static_cast<void>(probedCap.update(pacingStart + 2s, true, 120, probeSnapshot));
    probeSnapshot.efficiencyProbeGenerationLimit = 1;
    auto probeCap = probedCap.update(pacingStart + 2010ms, true, 120, probeSnapshot);
    expect(probeCap.framesPerSecond == 60.0 && probeCap.changed,
        "cadence retention prevented a lower-load probe from changing its cap");
    probeSnapshot.efficiencyProbeGenerationLimit.reset();
    probeSnapshot.smoothedBaseFps = 37.7;
    probeCap = probedCap.update(pacingStart + 3s, true, 120, probeSnapshot);
    expect(probeCap.framesPerSecond == 40.0 && probeCap.changed,
        "a rejected lower-load probe failed to restore its retained integer cap");

    SmoothCadencePacerHandoff pacerHandoff;
    auto handoff = pacerHandoff.update(pacingStart, 1);
    expect(handoff.active && handoff.changed && handoff.generationLimit == 1,
        "qualified Smooth Cadence did not hand pacing to ordered FIFO");
    handoff = pacerHandoff.update(pacingStart + 1s, 1);
    expect(handoff.active && !handoff.changed,
        "retained ordered-FIFO handoff reported a false transition");
    handoff = pacerHandoff.update(pacingStart + 2s, std::nullopt);
    expect(!handoff.active && handoff.changed,
        "lost Smooth Cadence qualification did not restore the base cap");
    handoff = pacerHandoff.update(pacingStart + 30s, 1);
    expect(!handoff.active && !handoff.changed,
        "failed pacing handoff retried before its long cooldown");
    handoff = pacerHandoff.update(pacingStart + 30s, 2);
    expect(handoff.active && handoff.changed && handoff.generationLimit == 2,
        "2x pacing cooldown blocked a separately validated 3x rung");
    handoff = pacerHandoff.update(pacingStart + 31s, std::nullopt);
    expect(!handoff.active && handoff.changed &&
            handoff.previousGenerationLimit == 2,
        "lost 3x qualification did not restore the base cap");
    handoff = pacerHandoff.update(pacingStart + 32s, 2);
    expect(!handoff.active,
        "failed 3x handoff retried before its own cooldown");
    handoff = pacerHandoff.update(
        pacingStart + 2s + SmoothCadencePacerHandoff::retryDelay(), 1
    );
    expect(handoff.active && handoff.changed,
        "eligible pacing handoff did not retry after its cooldown");
    pacerHandoff.reset();
    handoff = pacerHandoff.update(pacingStart + 3s, 1);
    expect(handoff.active && handoff.changed,
        "explicit pacing-handoff reset retained stale cooldown state");
    pacerHandoff.pauseForExternalInterruption();
    handoff = pacerHandoff.update(pacingStart + 4s, std::nullopt);
    expect(!handoff.active && !handoff.changed,
        "menu suspension retained an active FIFO handoff");
    handoff = pacerHandoff.update(pacingStart + 5s, 1);
    expect(handoff.active && handoff.changed,
        "menu suspension invented a gameplay pacing cooldown");
    static_cast<void>(pacerHandoff.update(pacingStart + 6s, std::nullopt));
    pacerHandoff.pauseForExternalInterruption();
    handoff = pacerHandoff.update(pacingStart + 7s, 1);
    expect(!handoff.active,
        "menu suspension erased a genuine earlier pacing-failure cooldown");
    pacerHandoff.reset();
    handoff = pacerHandoff.update(pacingStart + 8s, 2);
    expect(handoff.active && handoff.generationLimit == 2,
        "validated 3x did not enter its VRR FIFO handoff before menu focus");
    pacerHandoff.pauseForExternalInterruption();
    handoff = pacerHandoff.update(pacingStart + 9s, std::nullopt);
    expect(!handoff.active && !handoff.changed,
        "Steam menu focus retained the 3x FIFO handoff");
    handoff = pacerHandoff.update(pacingStart + 10s, 2);
    expect(handoff.active && handoff.changed && handoff.generationLimit == 2,
        "Steam menu return imposed a failure cooldown on validated 3x");
    handoff = pacerHandoff.update(pacingStart + 11s, std::nullopt, true);
    expect(!handoff.active && handoff.changed &&
            handoff.previousGenerationLimit == 2,
        "planned VRR efficiency probe retained its previous FIFO handoff");
    handoff = pacerHandoff.update(pacingStart + 12s, 2);
    expect(handoff.active && handoff.changed,
        "rejected VRR efficiency probe invented a 3x retry cooldown");
    handoff = pacerHandoff.update(pacingStart + 13s, std::nullopt, true);
    handoff = pacerHandoff.update(pacingStart + 14s, 1);
    expect(handoff.active && handoff.generationLimit == 1,
        "accepted efficiency probe did not hand off the lower 2x rung");
    handoff = pacerHandoff.update(pacingStart + 15s, std::nullopt);
    expect(!handoff.active && handoff.changed,
        "genuine 2x qualification loss did not restore normal pacing");
    handoff = pacerHandoff.update(pacingStart + 16s, 1);
    expect(!handoff.active,
        "planned 3x probe cleared the genuine 2x retry cooldown");
    handoff = pacerHandoff.update(pacingStart + 16s, 2);
    expect(handoff.active && handoff.generationLimit == 2,
        "accepted 2x probe delayed a separately revalidated 3x rung");
    pacerHandoff.reset();
    static_cast<void>(pacerHandoff.update(pacingStart + 17s, 2));
    handoff = pacerHandoff.update(pacingStart + 18s, 1, true);
    expect(handoff.active && handoff.generationLimit == 1,
        "planned-pause flag prevented an eligible rung transition");
    handoff = pacerHandoff.update(pacingStart + 19s, 2);
    expect(!handoff.active,
        "planned-pause flag bypassed cooldown for an actual rung switch");

    for (size_t remaining = 0; remaining <= 3; ++remaining) {
        expect(historyWarmupFramesAfterRequest(remaining, 3, true) == 3,
            "a new Fixed menu return retained incomplete pre-menu history");
        expect(historyWarmupFramesAfterRequest(remaining, 3, false) ==
                (remaining == 0 ? 3 : remaining),
            "ordinary Fixed readiness checks restarted an active warm-up");
    }
    auto menuWarmupRemaining = historyWarmupFramesAfterRequest(0, 3, true);
    --menuWarmupRemaining;
    menuWarmupRemaining = historyWarmupFramesAfterRequest(menuWarmupRemaining, 3, true);
    for (size_t frame = 0; frame < 3; ++frame) {
        expect(menuWarmupRemaining == 3 - frame,
            "second Fixed interruption did not require three new real frames");
        --menuWarmupRemaining;
    }
    expect(menuWarmupRemaining == 0,
        "Fixed history warm-up did not complete after three fresh frames");

    const auto warmupFrameStarted =
        std::chrono::steady_clock::time_point{} + 100ms;
    const auto warmupRecoveryCompleted = warmupFrameStarted + 12ms;
    expect(historyWarmupCadenceBoundary(
            warmupFrameStarted, warmupRecoveryCompleted, false) ==
            warmupRecoveryCompleted,
        "ordinary scheduler recovery stopped using the 3.3 completion boundary");
    expect(historyWarmupCadenceBoundary(
            warmupFrameStarted, warmupRecoveryCompleted, true) ==
            warmupFrameStarted,
        "event recovery included private work in resumed gameplay cadence");

    expect(automaticRecoveryRecreationAllowed(false) &&
            !automaticRecoveryRecreationAllowed(true) &&
            automaticRecoveryRecreationAllowed(true, true) &&
            !automaticRecoveryRecreationAllowed(true, true, true),
        "staged recovery recreation crossed the combined spatial-scaling safety boundary");

    FixedRefreshBudget budget;
    const auto start = FixedRefreshBudget::TimePoint{};
    size_t generated = 0;
    for (size_t frame = 0; frame <= 630; ++frame) {
        generated += budget.plan(
            start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(static_cast<double>(frame) / 63.0)
            ),
            120,
            1
        );
    }
    // The first real frame is deliberately ungenerated while timing warms up.
    expect(generated >= 565 && generated <= 575,
        "63 FPS Fixed 2x should budget approximately 120 displayed FPS");

    budget.reset();
    generated = 0;
    for (size_t frame = 0; frame <= 600; ++frame) {
        generated += budget.plan(start + frame * 10ms, 120, 1);
    }
    expect(generated >= 115 && generated <= 125,
        "100 FPS Fixed 2x should synthesize only the displayable remainder");

    // With Smooth Cadence and ordered FIFO, Fixed requests its full multiplier
    // and lets the present queue provide back-pressure instead of sleeping in
    // the game present call. First-frame and long-stall guards still apply.
    for (const uint32_t refreshHz : {60U, 90U, 120U, 144U}) {
        for (size_t multiplier = 2; multiplier <= 5; ++multiplier) {
            budget.reset();
            const size_t maximumGenerated = multiplier - 1;
            expect(budget.plan(start, refreshHz, maximumGenerated, true) == 0,
                "FIFO-paced Fixed generated on its first timing sample");
            for (size_t frame = 1; frame <= 30; ++frame) {
                expect(budget.plan(
                    start + frame * 10ms, refreshHz,
                    maximumGenerated, true
                ) == maximumGenerated,
                    "FIFO-paced Fixed suppressed part of its multiplier");
            }
            expect(budget.plan(
                start + 1s, refreshHz, maximumGenerated, true
            ) == 0,
                "FIFO-paced Fixed ignored a long timing discontinuity");

            // FIFO backpressure can return slightly early. Keep the selected
            // multiplier stable instead of dropping one output because the
            // fractional refresh budget saw a short interval.
            budget.reset();
            expect(budget.plan(start, refreshHz, maximumGenerated, true) == 0,
                "FIFO-paced Fixed generated on its first timing sample");
            for (size_t frame = 1; frame <= 16; ++frame) {
                const double seconds =
                    static_cast<double>(frame * multiplier) /
                        static_cast<double>(refreshHz) +
                    (frame % 2 == 0 ? 0.001 : -0.001);
                const auto when = start +
                    std::chrono::duration_cast<
                        std::chrono::steady_clock::duration
                    >(std::chrono::duration<double>(seconds));
                expect(budget.plan(
                    when, refreshHz, maximumGenerated, true
                ) == maximumGenerated,
                    "FIFO timing jitter changed the Fixed multiplier");
            }
        }
    }

    // Partitioned 50 FPS at 3x on a 120 Hz desktop FIFO that holds one
    // output ahead. A present that queues more outputs than fit before the
    // next real frame holds that frame on MAKO's own queue. Counted as a
    // slower game, the hold earned three outputs again and settled at
    // 40 + 80; taken out, the limit keeps about 50 + 70. A game too slow for
    // its limit waits on no outputs and keeps the full split.
    {
        using Seconds = std::chrono::duration<double>;
        const auto ticks = [](const double seconds) {
            return std::chrono::duration_cast<std::chrono::steady_clock::duration>(Seconds(seconds));
        };
        struct Delivery {
            double realFps;
            double outputsPerFrame;
        };
        struct Queue {
            uint32_t refreshHz{120};
            size_t multiplier{3};
            bool beforePresent{false};
            bool antiLag{false};
            bool partitioned{false};
        };
        const auto run = [&](const bool takeOutHold, const double limitFps, const double render,
                const Queue queue = {}) {
            FixedRefreshBudget held;
            const double vblank = 1.0 / queue.refreshHz, limit = 1.0 / limitFps;
            uint32_t noise = 1;
            double release = 0.0, queueTail = 0.0, wait = 0.0, measuredStart = 0.0;
            size_t outputs = 0, frames = 0;
            for (size_t frame = 0; frame < 1500; ++frame) {
                const size_t generated = held.plan(start + ticks(release), queue.refreshHz,
                    queue.multiplier - 1, false, ticks(takeOutHold && !queue.beforePresent ? wait : 0.0),
                    takeOutHold ? limitFps : 0.0, queue.partitioned, queue.antiLag);
                // One late frame takes every output.
                const size_t count = frame == 300 ? queue.multiplier : generated + 1;
                held.reportDelivery(count - 1);
                queueTail = std::max(queueTail, release) + static_cast<double>(count) * vblank;
                const double returned = std::max(release, queueTail - vblank);
                wait = returned - release;
                if (frame == 700)
                    measuredStart = release;
                if (frame > 700) {
                    outputs += count;
                    ++frames;
                }
                noise = noise * 1103515245U + 12345U;
                const double jitter = 0.003 * static_cast<double>(noise >> 8) / 16777216.0;
                release = std::max(release + limit, returned + render + jitter);
            }
            return Delivery{static_cast<double>(frames) / (release - measuredStart),
                static_cast<double>(outputs) / static_cast<double>(frames)};
        };
        const auto trapped = run(false, 50.0, 0.004);
        expect(trapped.realFps < 42.0 && trapped.outputsPerFrame > 2.9,
            "the desktop FIFO model must reproduce the 40 + 80 trap without taking out MAKO's hold");
        const auto kept = run(true, 50.0, 0.004);
        expect(kept.realFps > 46.0 && kept.outputsPerFrame > 2.3 && kept.outputsPerFrame < 2.5,
            "Partitioned 50 FPS at 3x on 120 Hz must keep about 50 real + 70 generated");
        const auto slowWithout = run(false, 50.0, 0.024);
        const auto slowWith = run(true, 50.0, 0.024);
        expect(std::abs(slowWith.realFps - slowWithout.realFps) < 0.5 &&
                std::abs(slowWith.outputsPerFrame - slowWithout.outputsPerFrame) < 0.05,
            "a game too slow for its limit must keep following its real frame rate");

        // Anti-Lag can move the queue wait ahead of MAKO's acquire timer.
        // Keep the limit and Partitioned split active in the negative control.
        const auto hidden = run(true, 50.0, 0.004, {120, 3, true, false, true});
        expect(hidden.realFps < 42.0 && hidden.outputsPerFrame > 2.9,
            "an unobserved queue hold must reproduce the whole-multiplier trap");
        for (const bool partitioned : {false, true}) {
            const auto high = run(true, 50.0, 0.004, {120, 3, true, true, partitioned});
            const auto low = run(true, 50.0, 0.004, {90, 2, true, true, partitioned});
            expect(high.realFps > 46.0 && std::abs(high.outputsPerFrame - 2.4) < 0.01,
                "Anti-Lag must keep 50 on 120 Hz from locking to 3x");
            expect(low.realFps > 46.0 && std::abs(low.outputsPerFrame - 1.8) < 0.01,
                "Anti-Lag must keep 50 on 90 Hz from locking to 2x");
            const auto observed = run(true, 50.0, 0.004, {120, 3, false, true, partitioned});
            expect(std::abs(observed.outputsPerFrame - kept.outputsPerFrame) < 0.01,
                "Anti-Lag must retain the split when MAKO already measured the hold");
            const auto slower = run(true, 50.0, 0.024, {120, 3, true, true, partitioned});
            expect(std::abs(slower.outputsPerFrame - slowWith.outputsPerFrame) < 0.05,
                "a slower game must still earn a full batch with Anti-Lag");
        }

        // A fall in the actual source rate remains visible after a shorter
        // batch. A later recovery must release the full multiplier again.
        FixedRefreshBudget changing;
        double now = 0.0;
        const auto phase = [&](const double fps) {
            size_t outputs = 0;
            for (size_t frame = 0; frame < 400; ++frame) {
                now += 1.0 / fps;
                const size_t generated = changing.plan(start + ticks(now), 120, 2, false,
                    {}, 50.0, true, true);
                changing.reportDelivery(generated);
                if (frame >= 100)
                    outputs += generated + 1;
            }
            return static_cast<double>(outputs) / 300.0;
        };
        for (const double fps : {50.0, 45.0, 40.0, 50.0})
            expect(std::abs(phase(fps) - 120.0 / fps) < 0.01,
                "Anti-Lag must follow genuine source changes in both directions");
        changing.reset();
        expect(changing.plan(start, 120, 2, false, {}, 50.0, true, true) == 0,
            "a reset must start a fresh Anti-Lag budget");
        expect(changing.plan(start + 25ms, 120, 2, false, {}, 50.0, true, true) == 2,
            "with no preceding delivery a 25 ms interval must count in full");
        changing.reportDelivery(0);
        expect(changing.plan(start + 50ms, 120, 2, false, {}, 50.0, true, true) == 2,
            "undelivered generated frames must never discount the next interval");
    }

    // Partitioned fills the refresh at every split its sliders offer. Splits
    // just above a whole number of outputs per frame, such as 115 real on
    // 120 Hz, sat inside the stable ceiling's dead band and generated
    // nothing; an exact split such as 60 on 120 Hz must still never add a
    // third output for a late frame.
    {
        struct Split {
            uint32_t refreshHz;
            uint32_t realFps;
            size_t multiplier;
        };
        const auto outputsPerSecond = [&](const Split split, const bool fill, size_t& mostOutputs) {
            FixedRefreshBudget partitioned;
            const double interval = 1.0 / static_cast<double>(split.realFps);
            constexpr size_t frames = 1200;
            size_t outputs = 0;
            mostOutputs = 0;
            for (size_t frame = 0; frame < frames; ++frame) {
                // Alternate 0.2 ms early and late around the limit.
                const double seconds = static_cast<double>(frame) * interval +
                    (frame % 2 == 0 ? 0.0002 : -0.0002);
                const size_t generated = partitioned.plan(start +
                        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                            std::chrono::duration<double>(seconds)),
                    split.refreshHz, split.multiplier - 1, false, {},
                    static_cast<double>(split.realFps), fill);
                if (frame >= 200) {
                    outputs += generated + 1;
                    mostOutputs = std::max(mostOutputs, generated + 1);
                }
            }
            return static_cast<double>(outputs) / (static_cast<double>(frames - 200) * interval);
        };
        // A 30 FPS split saved for 120 Hz can still have a 4x ceiling when
        // the game reports 90 Hz. Both ceilings must plan 30 real + 60 generated.
        for (const Split split : {Split{90, 30, 3}, Split{90, 30, 4}, Split{90, 45, 2}, Split{90, 60, 2},
                 Split{120, 115, 2}, Split{120, 110, 2}, Split{120, 105, 2},
                 Split{90, 85, 2}, Split{60, 55, 2}, Split{144, 140, 2}, Split{144, 130, 2},
                 Split{144, 70, 3}, Split{144, 35, 5}, Split{165, 80, 3}, Split{165, 40, 5},
                 Split{120, 50, 3}, Split{45, 30, 3}}) {
            size_t mostOutputs = 0;
            const double filled = outputsPerSecond(split, true, mostOutputs);
            expect(std::abs(filled - static_cast<double>(split.refreshHz)) <
                    0.02 * static_cast<double>(split.refreshHz),
                "Partitioned " + std::to_string(split.realFps) + " on " +
                    std::to_string(split.refreshHz) + " Hz must fill the refresh, got " +
                    std::to_string(filled));
        }
        size_t mostOutputs = 0;
        outputsPerSecond(Split{120, 60, 2}, true, mostOutputs);
        expect(mostOutputs == 2, "Partitioned 60 on 120 Hz must keep exactly two outputs a frame");
        // Fixed 2x is never capped below one generated frame a real frame, so
        // 115 FPS on 120 Hz fills the refresh by credit, as Partitioned does.
        const double fixedNearRefresh = outputsPerSecond(Split{120, 115, 2}, false, mostOutputs);
        expect(std::abs(fixedNearRefresh - 120.0) < 2.4,
            "Fixed 2x at 115 FPS on 120 Hz must fill the refresh, got " + std::to_string(fixedNearRefresh));
    }

    budget.reset();
    generated = 0;
    for (size_t frame = 0; frame < 600; ++frame) {
        generated += budget.plan(
            start + std::chrono::milliseconds(frame * 5 / 3), 90, 1
        );
    }
    expect(generated == 0,
        "600 FPS toward a 90 Hz display must remain real-only");

    for (const uint32_t refreshHz : {40U, 60U, 90U, 120U}) {
        for (size_t generatedCapacity = 1; generatedCapacity <= 3;
                ++generatedCapacity) {
            budget.reset();
            generated = 0;
            constexpr size_t sampleRealFrames = 600;
            const double realFps = static_cast<double>(refreshHz) /
                static_cast<double>(generatedCapacity + 1);
            for (size_t frame = 0; frame <= sampleRealFrames; ++frame) {
                const auto when = start +
                    std::chrono::duration_cast<
                        std::chrono::steady_clock::duration
                    >(std::chrono::duration<double>(
                        static_cast<double>(frame) / realFps
                    ));
                generated += budget.plan(
                    when, refreshHz, generatedCapacity
                );
            }
            const double seconds =
                static_cast<double>(sampleRealFrames) / realFps;
            const double outputFps = static_cast<double>(
                sampleRealFrames + generated
            ) / seconds;
            expect(std::abs(outputFps - static_cast<double>(refreshHz)) < 0.5,
                "fixed refresh matrix missed its display budget at " +
                    std::to_string(refreshHz) + " Hz / " +
                    std::to_string(generatedCapacity + 1) + "x");
        }
    }

    // Equal early/late timestamp noise must not slowly drain a full Fixed
    // multiplier. Check the settled tail so startup rounding is not mistaken
    // for a recurring skip, across refresh rates and every supported rung.
    for (const uint32_t refreshHz : {60U, 90U, 120U, 144U}) {
        for (size_t multiplier = 2; multiplier <= 5; ++multiplier) {
            for (const double jitterSeconds : {0.0001, 0.0005, 0.001}) {
                budget.reset();
                (void)budget.plan(start, refreshHz, multiplier - 1);
                size_t tailSkipped = 0;
                for (size_t frame = 1; frame <= 2400; ++frame) {
                    const double seconds =
                        static_cast<double>(frame * multiplier) / refreshHz +
                        (frame % 2 ? jitterSeconds : 0.0);
                    const auto when = start + std::chrono::duration_cast<
                        std::chrono::steady_clock::duration>(
                            std::chrono::duration<double>(seconds));
                    const size_t count = budget.plan(when, refreshHz, multiplier - 1);
                    if (frame > 1200)
                        tailSkipped += multiplier - 1 - count;
                }
                expect(tailSkipped == 0,
                    "balanced timestamp jitter drained the Fixed refresh budget");
            }
        }
    }

    // A source at refresh/k with timing jitter keeps k outputs per real frame.
    // Fixed 3x from about 60 FPS on a 120 Hz display must not mix rare thirds
    // and real-only pairs into its midpoints, at either jitter sign.
    for (const double jitterSeconds : {0.0003, 0.0008, 0.0015}) {
        budget.reset();
        (void)budget.plan(start, 120, 2);
        size_t thirds = 0, midpoints = 0;
        for (size_t frame = 1; frame <= 1200; ++frame) {
            const double seconds = static_cast<double>(frame) / 60.0 +
                (frame % 3 == 0 ? jitterSeconds : (frame % 3 == 1 ? -jitterSeconds : 0.0));
            const auto when = start + std::chrono::duration_cast<
                std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds));
            const size_t count = budget.plan(when, 120, 2);
            if (frame > 600) {
                thirds += count == 2;
                midpoints += count == 1;
            }
        }
        expect(thirds == 0, "60 FPS Fixed 3x at 120 Hz occasionally scheduled thirds");
        expect(midpoints >= 590, "60 FPS Fixed 3x at 120 Hz stopped generating its midpoints");
    }
    // A fractional fit still alternates to fill the display: 48 FPS at 3x
    // shows 2.5 outputs per real frame on 120 Hz.
    budget.reset();
    generated = 0;
    for (size_t frame = 0; frame <= 960; ++frame) {
        const auto when = start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(static_cast<double>(frame) / 48.0));
        const size_t count = budget.plan(when, 120, 2);
        if (frame > 480)
            generated += count;
    }
    expect(generated >= 715 && generated <= 725,
        "48 FPS Fixed 3x should still fill a 120 Hz display");

    // A source that fills the refresh rate takes about one output a frame,
    // but credit must still give it the occasional generated frame: that
    // frame lets ordered FIFO pace an uncapped game into Fixed 2x, as
    // MAKO 5.5.0 did. With a one-output ceiling, Fixed 2x of vkcube in
    // Gamescope never generated (Gym fixed-2x-fp32).
    {
        budget.reset();
        uint32_t noise = 7;
        double seconds = 0.0;
        generated = 0;
        for (size_t frame = 0; frame < 1200; ++frame) {
            noise = noise * 1103515245U + 12345U;
            // 118 FPS with up to 0.4 ms of timing jitter either way.
            seconds += 1.0 / 118.0 + 0.0004 * (static_cast<double>(noise >> 8) / 8388608.0 - 1.0);
            const size_t count = budget.plan(start + std::chrono::duration_cast<
                std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds)), 120, 1);
            if (frame >= 200)
                generated += count;
        }
        expect(generated > 0, "Fixed 2x of a source filling 120 Hz never generated");
    }

    // A 100 FPS game at Fixed 2x on 120 Hz takes 1.2 outputs a frame, so a
    // generated frame fills every fifth refresh. That must hold whether the
    // game starts there or settles there after a few faster frames or a
    // slow drift down from 110 FPS; a ceiling fixed at one output by its
    // first samples once never rose again (Gym fixed-high-base-display-budget).
    for (const auto& [startFps, startFrames] : {std::pair{100.0, size_t{0}},
             std::pair{125.0, size_t{5}}, std::pair{110.0, size_t{60}}}) {
        budget.reset();
        double seconds = 0.0;
        const auto at = [&](const double time) {
            return start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::duration<double>(time));
        };
        (void)budget.plan(at(seconds), 120, 1);
        for (size_t frame = 0; frame < startFrames; ++frame) {
            seconds += 1.0 / startFps;
            (void)budget.plan(at(seconds), 120, 1);
        }
        generated = 0;
        for (size_t frame = 0; frame < 1000; ++frame) {
            seconds += 0.01;
            const size_t count = budget.plan(at(seconds), 120, 1);
            if (frame >= 200)
                generated += count;
        }
        expect(generated >= 155 && generated <= 165,
            "100 FPS Fixed 2x on 120 Hz must generate every fifth refresh after starting at " +
                std::to_string(static_cast<int>(startFps)) + " FPS, got " + std::to_string(generated));
    }

    // A slow period may leave one output of credit, not a multi-frame bank
    // capable of defeating the display ceiling after a source-rate increase.
    budget.reset();
    for (size_t frame = 0; frame <= 100; ++frame)
        (void)budget.plan(start + frame * 100ms, 120, 1);
    generated = 0;
    for (size_t frame = 1; frame <= 1000; ++frame) {
        const size_t count = budget.plan(start + 10s + frame * 10ms, 120, 1);
        if (frame > 100)
            generated += count;
    }
    expect(generated >= 179 && generated <= 181,
        "slow-source timing credit defeated the later display budget");

    std::cout << "presentation policy tests passed\n";
    return 0;
}

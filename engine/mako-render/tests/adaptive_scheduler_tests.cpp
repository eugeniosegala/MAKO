/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "adaptive_scheduler.hpp"
#include "generated_frame_delivery.hpp"
#include "presentation_policy.hpp"
#include "profile_update.hpp"
#include "swapchain/application_acquire_budget.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace mako::layer;
using namespace std::chrono_literals;

namespace {
    using TimePoint = AdaptiveScheduler::TimePoint;

    struct TestFailure {
        std::string message;
    };

    void require(const bool condition, std::string message) {
        if (!condition)
            throw TestFailure{std::move(message)};
    }

    void requireNear(const float actual, const float expected,
            const float tolerance, std::string message) {
        if (std::abs(actual - expected) > tolerance) {
            message += ": expected " + std::to_string(expected) +
                ", got " + std::to_string(actual);
            throw TestFailure{std::move(message)};
        }
    }

    struct RecordingDiagnostics final : AdaptiveSchedulerDiagnostics {
        struct Event {
            std::string operation;
            std::string reason;
            bool accepted{false};
            size_t previousLimit{0};
            size_t testedLimit{0};
            double previousBaseFps{0.0};
            double currentBaseFps{0.0};
            std::chrono::milliseconds duration{0};
        };

        struct NativeProbe {
            std::string operation;
            size_t nativeFrames{0};
            std::chrono::steady_clock::duration nativeDuration{};
            std::string reason;
            std::optional<double> maximumLayerShare;
        };

        std::vector<Event> events;
        std::vector<NativeProbe> nativeProbes;
        std::vector<AdaptivePlanDiagnostic> plans;
        std::optional<AdaptivePlanDiagnostic> latestPlan;

        [[nodiscard]] bool enabled() const override { return true; }

        void plan(const AdaptivePlanDiagnostic& plan) override {
            this->plans.push_back(plan);
            this->latestPlan = plan;
        }

        void stabilization(const std::string_view reason,
                const std::chrono::steady_clock::duration duration) override {
            this->events.push_back({
                .operation = "stabilization",
                .reason = std::string(reason),
                .duration = std::chrono::duration_cast<
                    std::chrono::milliseconds>(duration),
            });
        }

        void ramp(const size_t previousLimit, const size_t testedLimit,
                double) override {
            this->events.push_back({
                .operation = "ramp",
                .reason = {},
                .previousLimit = previousLimit,
                .testedLimit = testedLimit,
            });
        }

        void rampResult(const bool accepted, const size_t previousLimit,
                const size_t testedLimit, const double previousBaseFps,
                const double currentBaseFps, double,
                double, const std::string_view reason) override {
            this->events.push_back({
                .operation = "ramp-result",
                .reason = std::string(reason),
                .accepted = accepted,
                .previousLimit = previousLimit,
                .testedLimit = testedLimit,
                .previousBaseFps = previousBaseFps,
                .currentBaseFps = currentBaseFps,
            });
        }

        void probeAborted(std::string_view reason, size_t testedLimit) override {
            this->events.push_back({
                .operation = "probe-aborted",
                .reason = std::string(reason),
                .testedLimit = testedLimit,
            });
        }

        void rearm(std::string_view operation, std::string_view reason,
                size_t failures, size_t, std::chrono::steady_clock::duration retry,
                double, double, std::string_view) override {
            this->events.push_back({
                .operation = std::string(operation),
                .reason = std::string(reason),
                .previousLimit = failures,
                .duration = std::chrono::duration_cast<std::chrono::milliseconds>(retry),
            });
        }

        void rampBackoff(size_t testedLimit, size_t failures, double,
                std::chrono::steady_clock::duration retry) override {
            this->events.push_back({
                .operation = "ramp-backoff",
                .reason = {},
                .previousLimit = failures,
                .testedLimit = testedLimit,
                .duration = std::chrono::duration_cast<std::chrono::milliseconds>(retry),
            });
        }

        void targetConstrained(uint32_t, size_t maximumMultiplier,
                double, double) override {
            this->events.push_back({
                .operation = "target-constrained",
                .testedLimit = maximumMultiplier,
            });
        }

        void fastCadenceBurst(double, double, double, size_t, size_t,
                std::chrono::steady_clock::duration) override {
            this->events.push_back({
                .operation = "fast-burst",
                .reason = {},
            });
        }

        void fastCadenceBurstComplete(size_t,
                std::chrono::steady_clock::duration) override {
            this->events.push_back({
                .operation = "fast-burst-complete",
                .reason = {},
            });
        }

        void cadenceRefresh(std::string_view reason, size_t retainedLimit,
                size_t historyFrames) override {
            this->events.push_back({
                .operation = "cadence-refresh",
                .reason = std::string(reason),
                .previousLimit = retainedLimit,
                .testedLimit = historyFrames,
            });
        }

        void recoveryResume(size_t generationLimit,
                std::chrono::steady_clock::duration higherProbeDelay,
                std::string_view reason) override {
            this->events.push_back({
                .operation = "adaptive-recovery-resume-scheduled",
                .reason = std::string(reason),
                .testedLimit = generationLimit,
                .duration = std::chrono::duration_cast<
                    std::chrono::milliseconds>(higherProbeDelay),
            });
        }

        void automaticBaseCapSuppressed(size_t generationLimit, double,
                double, std::string_view reason) override {
            this->events.push_back({
                .operation = "automatic-base-cap-suppressed",
                .reason = std::string(reason),
                .testedLimit = generationLimit,
            });
        }

        void nativeCadenceProbe(
                const AdaptiveNativeCadenceProbeDiagnostic& probe) override {
            this->events.push_back({
                .operation = std::string(probe.operation),
            });
            this->nativeProbes.push_back({
                .operation = std::string(probe.operation),
                .nativeFrames = probe.nativeFrames,
                .nativeDuration = probe.nativeDuration,
                .reason = std::string(probe.reason),
                .maximumLayerShare = probe.maximumLayerShare,
            });
        }

        void nearTargetNativePreference(std::string_view operation, uint32_t,
                double, double, double,
                std::chrono::steady_clock::duration,
                std::string_view reason) override {
            this->events.push_back({
                .operation = std::string(operation),
                .reason = std::string(reason),
            });
        }

        void stableCadence(const std::string_view operation,
                const size_t generatedLimit, const double baselineBaseFps,
                const double currentBaseFps, const std::string_view reason) override {
            this->events.push_back({
                .operation = std::string(operation),
                .reason = std::string(reason),
                .testedLimit = operation.starts_with(
                    "adaptive-efficiency-probe"
                ) || operation.starts_with("adaptive-paced-load")
                    ? generatedLimit : 0,
                .previousBaseFps = baselineBaseFps,
                .currentBaseFps = currentBaseFps,
            });
        }

        void rescueStart(size_t previousLimit, double, double, double,
                std::string_view reason) override {
            this->events.push_back({
                .operation = "rescue-start",
                .reason = std::string(reason),
                .previousLimit = previousLimit,
            });
        }

        void rescueComplete(size_t previousLimit, size_t resumedLimit,
                size_t, size_t, double, double,
                std::string_view decision) override {
            this->events.push_back({
                .operation = "rescue-complete",
                .reason = std::string(decision),
                .previousLimit = previousLimit,
                .testedLimit = resumedLimit,
            });
        }

        void automaticBaseCapRestored(size_t previousLimit,
                double baselineBaseFps, double measuredBaseFps,
                std::string_view reason) override {
            this->events.push_back({
                .operation = "automatic-base-cap-restored",
                .reason = std::string(reason),
                .previousLimit = previousLimit,
                .previousBaseFps = baselineBaseFps,
                .currentBaseFps = measuredBaseFps,
            });
        }

        void discontinuityRecoveryComplete(size_t previousLimit, double,
                double, std::string_view decision) override {
            this->events.push_back({
                .operation = "discontinuity-complete",
                .reason = std::string(decision),
                .previousLimit = previousLimit,
            });
        }

        [[nodiscard]] bool contains(const std::string_view operation) const {
            for (const auto& event : this->events) {
                if (event.operation == operation)
                    return true;
            }
            return false;
        }

        [[nodiscard]] const Event* last(const std::string_view operation) const {
            for (auto event = this->events.rbegin();
                    event != this->events.rend(); ++event) {
                if (event->operation == operation)
                    return &*event;
            }
            return nullptr;
        }

        [[nodiscard]] size_t count(const std::string_view operation) const {
            size_t result = 0;
            for (const auto& event : this->events) {
                if (event.operation == operation)
                    result++;
            }
            return result;
        }
    };

    struct Harness {
        RecordingDiagnostics diagnostics;
        AdaptiveScheduler scheduler;
        TimePoint now{};
        std::optional<TimePoint> queuedPresentationDeadline;
        double headroomSourceCapFps{};
        std::optional<double> applicationLayerShare;

        Harness(const uint32_t targetFps, const size_t maximumMultiplier,
                const bool stableCadence = false,
                const AdaptiveRecoveryPolicy recoveryPolicy =
                    AdaptiveRecoveryPolicy::ConservativeHdr,
                const bool dynamicCadenceRecovery = false,
                const std::chrono::milliseconds dynamicCadenceProbeInterval =
                    ls::dynamicCadenceProbeIntervalDuration(
                        ls::GameConfDefaults::
                            dynamicCadenceProbeIntervalSeconds
                    ),
                const std::optional<uint32_t> displayRefreshFps =
                    std::nullopt,
                const bool nearTargetNativePreference = true,
                const bool automaticBaseFpsCap = false,
                const bool validateIntegerPacing = false,
                const bool qualifyTargetNativeCadence = false,
                const bool fifoHeldSourceRecovery = false,
                const double fractionalSourceCapFps = 0.0,
                const bool antiLagApplied = false,
                const std::optional<uint32_t> desktopRefreshFps = std::nullopt) :
            scheduler(
                AdaptiveSchedulerConfig{
                    .targetFps = targetFps,
                    .maximumMultiplier = maximumMultiplier,
                    .generatedFrameCapacity = GeneratedFramePlan::capacity,
                    .stableCadence = stableCadence,
                    .automaticBaseFpsCap = automaticBaseFpsCap,
                    .nearTargetNativePreference =
                        nearTargetNativePreference,
                    .qualifyTargetNativeCadence = qualifyTargetNativeCadence,
                    .validateIntegerPacing = validateIntegerPacing,
                    .fifoHeldSourceRecovery = fifoHeldSourceRecovery,
                    .fractionalSourceCapFps = fractionalSourceCapFps,
                    .dynamicCadenceRecovery = dynamicCadenceRecovery,
                    .dynamicCadenceProbeInterval =
                        dynamicCadenceProbeInterval,
                    .antiLagApplied = antiLagApplied,
                    .displayRefreshFps = displayRefreshFps,
                    .desktopRefreshFps = desktopRefreshFps,
                    .recoveryPolicy = recoveryPolicy,
                },
                &this->diagnostics
            ) {}

        void start() {
            this->scheduler.beginStabilization(this->now, "startup");
            for (size_t i = 0;
                    i < AdaptiveScheduler::historyWarmupFrameCount(); ++i) {
                this->now += 16ms;
                this->scheduler.consumeHistoryWarmupFrame(this->now);
            }
        }

        AdaptiveFramePlan frame(const std::chrono::nanoseconds interval,
                const bool acquireBackoff = false,
                const bool reportDelivery = true) {
            this->now += interval;
            const auto plan = this->scheduler.planFrame(this->now, acquireBackoff,
                std::nullopt, std::nullopt, this->queuedPresentationDeadline,
                this->headroomSourceCapFps, this->applicationLayerShare);
            // Ordinary workload simulations deliver their plan. Fault tests
            // opt out before supplying their own missing/partial observation.
            if (reportDelivery)
                this->scheduler.reportGeneratedFrameDelivery({
                    plan.size(), plan.size(),
                });
            return plan;
        }

        AdaptiveFramePlan frameAtFps(const double fps,
                const bool acquireBackoff = false,
                const bool reportDelivery = true) {
            return this->frame(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::duration<double>(1.0 / fps)
            ), acquireBackoff, reportDelivery);
        }

        AdaptiveFramePlan deliveredFrameAtFps(const double fps,
                const std::optional<bool> delivered = true) {
            this->now += std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::duration<double>(1.0 / fps)
            );
            if (this->scheduler.historyWarmupActive()) {
                this->scheduler.consumeHistoryWarmupFrame(this->now);
                return {};
            }
            auto plan = this->scheduler.planFrame(this->now, false,
                std::nullopt, std::nullopt, this->queuedPresentationDeadline,
                this->headroomSourceCapFps, this->applicationLayerShare);
            if (delivered)
                this->scheduler.reportGeneratedFrameDelivery({
                    plan.size(), *delivered ? plan.size() : 0,
                });
            return plan;
        }

        AdaptiveFramePlan runAtFps(const double fps,
                const std::chrono::nanoseconds duration,
                const bool reportDelivery = true) {
            AdaptiveFramePlan result;
            const size_t frames = static_cast<size_t>(
                std::ceil(fps * std::chrono::duration<double>(duration).count())
            );
            for (size_t i = 0; i < frames; ++i)
                result = this->frameAtFps(fps, false, reportDelivery);
            return result;
        }
    };

    void requireValidTimestamps(const AdaptiveFramePlan& timestamps,
            const size_t capacity) {
        require(timestamps.size() <= capacity,
            "generated timestamps exceeded destination capacity");
        float previous = 0.0F;
        for (const float timestamp : timestamps) {
            require(timestamp > previous,
                "generated timestamps were not strictly increasing");
            require(timestamp < 1.0F,
                "generated timestamp reached or exceeded the real frame");
            previous = timestamp;
        }
    }

    class TraceFingerprint {
    public:
        void mix(const uint64_t value) {
            this->value ^= value;
            this->value *= 1099511628211ULL;
        }

        void mix(const std::string_view text) {
            for (const char character : text)
                this->mix(static_cast<unsigned char>(character));
            this->mix(0xffU);
        }

        [[nodiscard]] uint64_t get() const { return this->value; }

    private:
        uint64_t value{1469598103934665603ULL};
    };

    uint64_t characterizeTrace(const uint32_t targetFps,
            const size_t maximumMultiplier, const bool stableCadence,
            const AdaptiveRecoveryPolicy recoveryPolicy,
            const std::vector<std::chrono::nanoseconds>& intervals) {
        Harness harness(
            targetFps, maximumMultiplier, stableCadence, recoveryPolicy
        );
        harness.start();
        TraceFingerprint fingerprint;
        for (const auto interval : intervals) {
            const auto plan = harness.frame(interval, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            fingerprint.mix(plan.size());
            for (const float timestamp : plan)
                fingerprint.mix(std::bit_cast<uint32_t>(timestamp));

            const auto snapshot = harness.scheduler.snapshot();
            fingerprint.mix(static_cast<uint8_t>(snapshot.phase));
            fingerprint.mix(snapshot.generationLimit);
            fingerprint.mix(snapshot.validatedGenerationLimit);
            fingerprint.mix(snapshot.stableCadenceLimit.has_value());
            fingerprint.mix(snapshot.stableCadenceLimit.value_or(0));
            fingerprint.mix(snapshot.historyWarmupRemaining);
            fingerprint.mix(snapshot.rampEvaluationActive);
            fingerprint.mix(snapshot.rearmRequired);
            fingerprint.mix(snapshot.discontinuityRecoveryActive);
            fingerprint.mix(snapshot.automaticBaseCapSuppressed);
        }
        for (const auto& event : harness.diagnostics.events) {
            fingerprint.mix(event.operation);
            fingerprint.mix(event.reason);
            fingerprint.mix(event.accepted);
            fingerprint.mix(event.previousLimit);
            fingerprint.mix(event.testedLimit);
        }
        return fingerprint.get();
    }

    std::vector<std::chrono::nanoseconds> constantTrace(
            const std::chrono::nanoseconds interval, const size_t frames) {
        return std::vector<std::chrono::nanoseconds>(frames, interval);
    }

    void testCharacterizationTraceCorpus() {
        const auto steady45 = characterizeTrace(
            90, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            constantTrace(22'222'222ns, 540)
        );
        const auto boundary425 = characterizeTrace(
            90, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            constantTrace(23'529'411ns, 510)
        );
        const auto boundary4275 = characterizeTrace(
            90, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            constantTrace(23'391'812ns, 513)
        );
        const auto boundary43 = characterizeTrace(
            90, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            constantTrace(23'255'813ns, 516)
        );

        std::vector<std::chrono::nanoseconds> disruptionTrace;
        disruptionTrace.reserve(640);
        constexpr std::array cadence{
            17ms, 16ms, 17ms, 16ms, 50ms, 16ms, 17ms, 200ms,
            16ms, 16ms, 17ms, 1ms, 1ms, 16ms, 33ms, 34ms,
        };
        for (size_t replay = 0; replay < 40; ++replay) {
            disruptionTrace.insert(
                disruptionTrace.end(), cadence.begin(), cadence.end()
            );
        }
        const auto disruptions = characterizeTrace(
            120, 4, true, AdaptiveRecoveryPolicy::ConservativeHdr,
            disruptionTrace
        );

        require(steady45 == 2958441852441804317ULL,
            "45-to-90 characterization changed: " +
                std::to_string(steady45));
        // Higher-rung traces include the delivered lower-load qualification;
        // the target-satisfied 2x and disruption traces retain their identities.
        require(boundary425 == 10506803357898072879ULL,
            "42.5-to-90 characterization changed: " +
                std::to_string(boundary425));
        require(boundary4275 == 15426359556047636635ULL,
            "42.75-to-90 characterization changed: " +
                std::to_string(boundary4275));
        require(boundary43 == 17608479708632752434ULL,
            "43-to-90 characterization changed: " +
                std::to_string(boundary43));
        require(disruptions == 3251577126843654263ULL,
            "disruption characterization changed: " +
                std::to_string(disruptions));
    }

    void testStartupWarmupIsExplicit() {
        Harness harness(120, 3);
        require(harness.scheduler.historyWarmupRemaining() == 3,
            "Adaptive must start with three temporal-history frames");
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::HistoryWarmup,
            "startup history warm-up was not exposed as scheduler state");
        harness.start();
        require(!harness.scheduler.historyWarmupActive(),
            "startup history warm-up did not complete deterministically");
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::Stabilizing,
            "scheduler left startup stabilization too early");
    }

    void testSwapchainRecreationUsesBoundedSettlingGuard() {
        Harness harness(60, 2);
        harness.scheduler.beginStabilization(
            harness.now, "swapchain-recreation"
        );
        const auto* recreation = harness.diagnostics.last("stabilization");
        require(recreation && recreation->reason == "swapchain-recreation" &&
                recreation->duration == 1s,
            "known swapchain replacement did not use the one-second recovery guard");

        Harness startup(60, 2);
        startup.scheduler.beginStabilization(startup.now, "startup");
        const auto* coldStart = startup.diagnostics.last("stabilization");
        require(coldStart && coldStart->duration == 3s,
            "cold startup lost its three-second splash-screen guard");
    }

    void testTransportRecoveryInvalidatesStableCadence() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();
        harness.runAtFps(60.0, 12s);
        const auto before = harness.scheduler.snapshot();
        require(before.phase == AdaptiveSchedulerPhase::StableCadence &&
                before.stableCadenceLimit == 1,
            "precondition failed: ordered Smooth Cadence was not accepted");

        harness.scheduler.beginTransportRecovery(harness.now);
        const auto after = harness.scheduler.snapshot();
        require(after.phase == AdaptiveSchedulerPhase::Stabilizing &&
                !after.stableCadenceLimit &&
                after.generationLimit == 0 &&
                after.validatedGenerationLimit == 0,
            "transport recovery retained stale stable-cadence or pacing state");
        const auto* stabilization = harness.diagnostics.last("stabilization");
        require(stabilization &&
                stabilization->reason == "generated-image-recovery" &&
                stabilization->duration == 1s,
            "transport recovery did not request one fresh cadence qualification");
    }

    void testExplicitAcquireTimeoutPreservesValidatedCadence() {
        for (const size_t maximumMultiplier : {2U, 4U}) {
            for (const double baseFps : {45.0, 60.0}) {
                Harness harness(
                    90, maximumMultiplier, false,
                    AdaptiveRecoveryPolicy::OrderedSdr
                );
                OrderedAcquireRecovery recovery;
                harness.start();
                harness.runAtFps(baseFps, 12s);
                const auto validated = harness.scheduler.snapshot();
                require(validated.validatedGenerationLimit == 1,
                    "precondition failed: 90 FPS delivery was not validated");

                const auto miss = recovery.observe(harness.now, true);
                require(miss.quarantined && recovery.active(),
                    "explicit acquire timeout did not enter transport backoff");
                require(harness.scheduler.snapshot().validatedGenerationLimit ==
                        validated.validatedGenerationLimit,
                    "transport timeout itself demoted accepted Adaptive state");
                const auto retryAt = harness.now + miss.retryDelay;
                const auto retry = recovery.beforePresent(retryAt);
                require(retry.boundedAcquireProbe,
                    "transport timeout did not reach its bounded retry");
                const auto ready = recovery.observe(
                    retryAt, false, false, true
                );
                require(ready.recovered && !recovery.active(),
                    "successful bounded retry did not end transport recovery");
                require(harness.scheduler.snapshot().validatedGenerationLimit ==
                        validated.validatedGenerationLimit,
                    "ordinary direct recovery changed the validated multiplier");
            }
        }
    }

    void testBusyWarmupNotificationIsIdempotent() {
        Harness harness(120, 3);
        harness.scheduler.consumeHistoryWarmupFrame(harness.now + 16ms);
        require(harness.scheduler.historyWarmupRemaining() == 2,
            "precondition failed: initial warm-up did not advance");
        harness.scheduler.ensureHistoryWarmup(3, true);
        require(harness.scheduler.historyWarmupRemaining() == 2,
            "a repeated busy notification restarted active warm-up");
        harness.scheduler.consumeHistoryWarmupFrame(harness.now + 32ms);
        require(harness.scheduler.historyWarmupRemaining() == 1,
            "warm-up did not continue after an intermittent busy frame");
    }

    void testTransientBusyFrameDoesNotRearmCompletedWarmup() {
        Harness harness(120, 3);
        PipelineBusyRecovery pipelineBusy;

        for (size_t frame = 0;
                frame < AdaptiveScheduler::historyWarmupFrameCount(); ++frame) {
            harness.now += 16ms;
            harness.scheduler.consumeHistoryWarmupFrame(harness.now);

            const auto busy = pipelineBusy.reportBusy(harness.now + 8ms);
            if (busy.requestHistoryWarmup) {
                harness.scheduler.ensureHistoryWarmup(
                    AdaptiveScheduler::historyWarmupFrameCount(), true
                );
            }
            static_cast<void>(pipelineBusy.reportReady(harness.now + 16ms));
        }

        require(!harness.scheduler.historyWarmupActive(),
            "normal GPU overlap rearmed a completed Adaptive warm-up");
        require(harness.scheduler.historyWarmupRemaining() == 0,
            "Adaptive warm-up did not reach a generation-eligible state");
    }

    void testInvalidConfigurationIsRejectedAtBoundary() {
        bool invalidTargetRejected = false;
        try {
            AdaptiveScheduler scheduler({
                .targetFps = 0,
                .maximumMultiplier = 3,
                .generatedFrameCapacity = 3,
            });
            static_cast<void>(scheduler);
        } catch (const std::invalid_argument&) {
            invalidTargetRejected = true;
        }
        require(invalidTargetRejected,
            "scheduler accepted an invalid target FPS");

        bool invalidMultiplierRejected = false;
        try {
            AdaptiveScheduler scheduler({
                .targetFps = 120,
                .maximumMultiplier = 6,
                .generatedFrameCapacity = 3,
            });
            static_cast<void>(scheduler);
        } catch (const std::invalid_argument&) {
            invalidMultiplierRejected = true;
        }
        require(invalidMultiplierRejected,
            "scheduler accepted an invalid maximum multiplier");

        bool invalidCapacityRejected = false;
        try {
            AdaptiveScheduler scheduler({
                .targetFps = 120,
                .maximumMultiplier = 5,
                .generatedFrameCapacity = 5,
            });
            static_cast<void>(scheduler);
        } catch (const std::invalid_argument&) {
            invalidCapacityRejected = true;
        }
        require(invalidCapacityRejected,
            "scheduler accepted more than four generated-frame slots");
    }

    void testGeneratedDeliveryWindowContract() {
        GeneratedDeliveryWindow window;
        require(window.healthy(),
            "an empty delivery window should be healthy");

        window.record({.requested = 1, .acceptedForPresentation = 0});
        require(!window.healthy(),
            "complete loss in a short window was incorrectly tolerated");

        window.reset();
        window.record({.requested = 19, .acceptedForPresentation = 18});
        require(!window.healthy(),
            "short evaluation windows must require complete delivery");

        window.reset();
        window.record({.requested = 20, .acceptedForPresentation = 19});
        require(window.healthy(),
            "one isolated miss in a full window should be tolerated");
        window.record({.requested = 0, .acceptedForPresentation = 20});
        require(window.healthy(),
            "accepted-frame clamping changed delivery health");

        window.reset();
        window.record({.requested = 1, .acceptedForPresentation = 2});
        window.record({.requested = 1, .acceptedForPresentation = 0});
        require(window.acceptedForPresentation() == 1 && !window.healthy(),
            "surplus acceptance from one sample hid a later miss");

        window.reset();
        window.record({.requested = 20, .acceptedForPresentation = 18});
        require(!window.healthy(),
            "persistent delivery pressure was incorrectly tolerated");
    }

    void testReplacementBackendStabilizationIsBounded() {
        using Clock = ReplacementBackendStabilization::Clock;
        const auto start = Clock::time_point{};

        ReplacementBackendStabilization coldStart;
        coldStart.begin(false, true, start);
        const auto coldDecision = coldStart.beforeFrame(start);
        require(!coldStart.active() && !coldDecision.bypassBackend &&
                !coldDecision.resumed,
            "A cold swapchain was incorrectly given replacement-only backend stabilization");

        ReplacementBackendStabilization disabledReplacement;
        disabledReplacement.begin(true, false, start);
        const auto disabledDecision = disabledReplacement.beforeFrame(
            start + ReplacementBackendStabilization::duration * 2
        );
        require(!disabledReplacement.active() &&
                !disabledDecision.bypassBackend && !disabledDecision.resumed,
            "A replacement armed private-backend stabilization while Frame Generation was disabled");

        ReplacementBackendStabilization replacement;
        replacement.begin(true, true, start);
        const auto first = replacement.beforeFrame(start);
        const auto repeated = replacement.beforeFrame(
            start + ReplacementBackendStabilization::duration / 2
        );
        const auto resumed = replacement.beforeFrame(
            start + ReplacementBackendStabilization::duration
        );
        const auto completed = replacement.beforeFrame(
            start + ReplacementBackendStabilization::duration * 2
        );
        require(first.bypassBackend && first.diagnostic &&
                repeated.bypassBackend && !repeated.diagnostic &&
                !resumed.bypassBackend && resumed.resumed &&
                !replacement.active() && !completed.bypassBackend &&
                !completed.resumed,
            "Replacement backend stabilization did not bypass once, resume once, and retire at its fixed deadline");
    }

    void testSteadySixtyRampsToTwoXFor120Target() {
        Harness harness(120, 3);
        harness.start();
        const auto timestamps = harness.runAtFps(60.0, 7s);
        requireValidTimestamps(timestamps, 3);
        require(timestamps.size() == 1,
            "60 FPS toward 120 FPS should settle at one generated frame");
        requireNear(timestamps.front(), 0.5F, 0.0001F,
            "2x interpolation timestamp changed");
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.validatedGenerationLimit == 1,
            "2x level was not validated after its evaluation window");
        require(!snapshot.rampEvaluationActive,
            "steady 2x policy remained in a transient probe");
        require(snapshot.targetOutputClockActive &&
                std::abs(snapshot.targetOutputPhaseErrorOutputs) <= 0.5,
            "steady 2x output was not phase-bounded by the target clock");
    }

    void testFractionalTargetClockAssignsWorkToLongIntervals() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(60.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: fractional clock had no generated capacity");

        harness.scheduler.resetTiming(harness.now);
        constexpr auto shortInterval = 13ms;
        constexpr auto longInterval = 20'333'333ns;
        for (size_t pair = 0; pair < 20; ++pair) {
            harness.frame(shortInterval);
            harness.frame(longInterval);
        }
        size_t scheduledOutputs = 0;
        double elapsedSeconds = 0.0;
        std::vector<double> plannedIntervalsMilliseconds;
        std::vector<double> legacyPlannedIntervalsMilliseconds;
        plannedIntervalsMilliseconds.reserve(540);
        legacyPlannedIntervalsMilliseconds.reserve(540);

        for (size_t pair = 0; pair < 180; ++pair) {
            const auto shortPlan = harness.frame(shortInterval);
            const auto longPlan = harness.frame(longInterval);
            require(shortPlan.empty(),
                "fractional clock assigned the extra output to a short interval");
            require(longPlan.size() == 1,
                "fractional clock did not subdivide the longer interval");
            requireNear(longPlan.front(), 0.5F, 0.0001F,
                "fractional target clock changed the minimum-variance timestamp");

            scheduledOutputs += shortPlan.size() + longPlan.size() + 2;
            elapsedSeconds += std::chrono::duration<double>(
                shortInterval + longInterval
            ).count();
            plannedIntervalsMilliseconds.push_back(13.0);
            plannedIntervalsMilliseconds.push_back(20.333333 / 2.0);
            plannedIntervalsMilliseconds.push_back(20.333333 / 2.0);
            legacyPlannedIntervalsMilliseconds.push_back(13.0 / 2.0);
            legacyPlannedIntervalsMilliseconds.push_back(13.0 / 2.0);
            legacyPlannedIntervalsMilliseconds.push_back(20.333333);

            const auto snapshot = harness.scheduler.snapshot();
            require(snapshot.targetOutputClockActive &&
                    std::abs(snapshot.targetOutputPhaseErrorOutputs) <=
                        0.5 + 1e-9,
                "fractional target-clock phase escaped its half-output bound");
        }

        const double outputFps = static_cast<double>(scheduledOutputs) /
            elapsedSeconds;
        require(std::abs(outputFps - 90.0) < 0.001,
            "fractional target clock lost the requested long-term output rate");

        const auto populationStandardDeviation = [](const auto& samples) {
            double mean = 0.0;
            for (const double sample : samples)
                mean += sample;
            mean /= static_cast<double>(samples.size());
            double squaredDeviation = 0.0;
            for (const double sample : samples) {
                const double delta = sample - mean;
                squaredDeviation += delta * delta;
            }
            return std::sqrt(
                squaredDeviation / static_cast<double>(samples.size())
            );
        };
        const double standardDeviation = populationStandardDeviation(
            plannedIntervalsMilliseconds
        );
        const double legacyStandardDeviation = populationStandardDeviation(
            legacyPlannedIntervalsMilliseconds
        );
        require(standardDeviation < 1.5 &&
                standardDeviation < legacyStandardDeviation * 0.25,
            "noisy fractional plan retained excessive temporal-spacing variance");

        require(harness.diagnostics.latestPlan.has_value(),
            "fractional pacing aggregate was not reported");
        const auto& pacing = *harness.diagnostics.latestPlan;
        require(pacing.targetOutputClockActive &&
                pacing.pacingSourceSamples > 0 &&
                pacing.generatedCountChanges > 0,
            "fractional pacing aggregate omitted target-clock activity");
        require(pacing.requestedIntervalStdDevMilliseconds < 1.5 &&
                std::abs(pacing.requestedIntervalP99Milliseconds - 13.5) <
                    1e-6,
            "fractional pacing aggregate did not expose the improved outliers");
        require(pacing.targetPhaseErrorSamples == pacing.pacingSourceSamples,
            "fractional pacing aggregate omitted phase-error sample coverage");
        require(pacing.targetPhaseErrorMaximumMilliseconds <=
                1000.0 / 90.0 / 2.0 + 1e-6,
            "reported target-clock error exceeded half an output interval");
    }

    void testFractionalTargetClockStartsCenterAligned() {
        Harness harness(
            120, 2, false, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();
        harness.runAtFps(90.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: centered clock had no generated capacity");

        harness.scheduler.resetTiming(harness.now);
        constexpr auto sourceInterval = 11'111'111ns;
        constexpr size_t sourceFrames = 600;
        size_t scheduledOutputs = 0;
        double elapsedSeconds = 0.0;
        double maximumAbsolutePrefixError = 0.0;
        bool sawRealOnly = false;
        bool sawGenerated = false;

        for (size_t frame = 0; frame < sourceFrames; ++frame) {
            const auto plan = harness.frame(sourceInterval);
            requireValidTimestamps(plan, 1);
            scheduledOutputs += plan.size() + 1;
            elapsedSeconds +=
                std::chrono::duration<double>(sourceInterval).count();
            const double requestedOutputs =
                elapsedSeconds * 120.0;
            maximumAbsolutePrefixError = std::max(
                maximumAbsolutePrefixError,
                std::abs(
                    static_cast<double>(scheduledOutputs) -
                    requestedOutputs
                )
            );
            sawRealOnly |= plan.empty();
            sawGenerated |= !plan.empty();
        }

        require(sawRealOnly && sawGenerated,
            "centered Fractional clock did not retain its 0/1 cadence");
        require(maximumAbsolutePrefixError <= 0.5 + 1e-6,
            "Fractional output demand lagged by more than half an output");
        require(std::abs(
                static_cast<double>(scheduledOutputs) / elapsedSeconds - 120.0
            ) < 0.2,
            "centered Fractional clock changed the long-term target rate");
    }

    void testOrderedFractionalClockDoesNotDeferFifoWork() {
        Harness harness(
            120, 2, false, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();
        harness.runAtFps(90.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: ordered clock had no generated capacity");

        harness.scheduler.resetTiming(harness.now);
        constexpr std::array<std::chrono::nanoseconds, 4> sourceTrace{
            9ms, 12ms, 10ms, 13ms,
        };
        size_t scheduledOutputs = 0;
        double requestedOutputs = 0.0;
        double maximumAbsolutePrefixError = 0.0;
        for (size_t cycle = 0; cycle < 300; ++cycle) {
            for (const auto interval : sourceTrace) {
                const auto plan = harness.frame(interval);
                requireValidTimestamps(plan, 1);
                scheduledOutputs += plan.size() + 1;
                const auto snapshot = harness.scheduler.snapshot();
                require(snapshot.targetOutputClockActive &&
                        snapshot.smoothedBaseFps > 0.0,
                    "ordered noisy trace left Fractional scheduling");
                require(!snapshot.targetOutputDeferredBudgetOutput,
                    "ordered FIFO moved earned work behind its target queue");
                requestedOutputs += 120.0 / snapshot.smoothedBaseFps;
                maximumAbsolutePrefixError = std::max(
                    maximumAbsolutePrefixError,
                    std::abs(
                        static_cast<double>(scheduledOutputs) -
                        requestedOutputs
                    )
                );
            }
        }
        require(maximumAbsolutePrefixError <= 0.5 + 1e-6,
            "ordered Fractional workload escaped its half-output prefix bound");
    }

    void testFractionalTargetClockIgnoresMarginalPlacementBenefit() {
        Harness harness(120, 2);
        harness.start();
        harness.runAtFps(90.5, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: marginal-placement clock had no capacity");

        harness.scheduler.resetTiming(harness.now);
        bool sawRealOnly = false;
        bool sawGenerated = false;
        for (size_t frame = 0; frame < 600; ++frame) {
            const auto plan = harness.frameAtFps(90.5);
            requireValidTimestamps(plan, 1);
            sawRealOnly |= plan.empty();
            sawGenerated |= !plan.empty();
            require(!harness.scheduler.snapshot().
                    targetOutputDeferredBudgetOutput,
                "marginal high-base spacing noise relocated earned work");
        }
        require(sawRealOnly && sawGenerated,
            "marginal-placement guard changed Fractional target delivery");
    }

    void testTargetClockCoversSteadyAndNoisyCadenceMatrix() {
        struct PacingCase {
            double baseFps;
            uint32_t targetFps;
        };
        constexpr std::array cases{
            PacingCase{45.0, 90},
            PacingCase{60.0, 90},
            PacingCase{60.0, 120},
            PacingCase{80.0, 120},
            PacingCase{89.0, 120},
        };

        for (const auto pacingCase : cases) {
            Harness harness(pacingCase.targetFps, 2);
            harness.start();
            harness.runAtFps(pacingCase.baseFps, 7s);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
                "pacing matrix did not validate 2x capacity");

            size_t steadyOutputs = 0;
            bool steadySawRealOnly = false;
            bool steadySawGenerated = false;
            constexpr size_t steadyFrames = 240;
            for (size_t frame = 0; frame < steadyFrames; ++frame) {
                const auto plan = harness.frameAtFps(pacingCase.baseFps);
                requireValidTimestamps(plan, 1);
                steadyOutputs += plan.size() + 1;
                steadySawRealOnly |= plan.empty();
                steadySawGenerated |= !plan.empty();
            }
            const double steadyOutputFps =
                static_cast<double>(steadyOutputs) /
                (static_cast<double>(steadyFrames) / pacingCase.baseFps);
            require(std::abs(
                    steadyOutputFps -
                        static_cast<double>(pacingCase.targetFps)
                ) < 0.3,
                "steady pacing matrix lost its requested target average at " +
                    std::to_string(pacingCase.baseFps) + " to " +
                    std::to_string(pacingCase.targetFps) + ": " +
                    std::to_string(steadyOutputFps));
            const bool integerRelationship =
                (pacingCase.baseFps == 45.0 &&
                 pacingCase.targetFps == 90) ||
                (pacingCase.baseFps == 60.0 &&
                 pacingCase.targetFps == 120);
            if (integerRelationship) {
                require(!steadySawRealOnly && steadySawGenerated,
                    "integer pacing matrix did not retain constant 2x");
            } else {
                require(steadySawRealOnly && steadySawGenerated,
                    "fractional steady pacing did not exercise both counts");
            }

            harness.scheduler.resetTiming(harness.now);
            const auto meanInterval = std::chrono::duration<double>(
                1.0 / pacingCase.baseFps
            );
            const auto shortInterval =
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    meanInterval * 0.9
                );
            const auto longInterval =
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    meanInterval * 1.1
                );
            size_t scheduledOutputs = 0;
            double elapsedSeconds = 0.0;

            for (size_t pair = 0; pair < 240; ++pair) {
                for (const auto interval : {shortInterval, longInterval}) {
                    const auto plan = harness.frame(interval);
                    requireValidTimestamps(plan, 1);
                    scheduledOutputs += plan.size() + 1;
                    elapsedSeconds += std::chrono::duration<double>(
                        interval
                    ).count();
                    const auto snapshot = harness.scheduler.snapshot();
                    require(snapshot.targetOutputClockActive &&
                            std::abs(snapshot.targetOutputPhaseErrorOutputs) <=
                                0.5 + 1e-9,
                        "noisy pacing matrix escaped the target-clock phase bound");
                }
            }

            const double outputFps =
                static_cast<double>(scheduledOutputs) / elapsedSeconds;
            require(std::abs(
                    outputFps - static_cast<double>(pacingCase.targetFps)
                ) < 0.3,
                "noisy pacing matrix lost its requested target average at " +
                    std::to_string(pacingCase.baseFps) + " to " +
                    std::to_string(pacingCase.targetFps) + ": " +
                    std::to_string(outputFps));
        }
    }

    void testAdaptiveNativePresentationAboveTarget() {
        // Join the scheduler, applied policy and production output timeline.
        // Submission backpressure feeds the next source interval, reproducing
        // a native source held at target despite having no generated output.
        struct Scenario {
            uint32_t targetFps;
            uint32_t refreshHz;
            double nativeFps;
            size_t maximumMultiplier;
            uint32_t baseFpsCap{0};
        };
        constexpr std::array scenarios{
            Scenario{60, 90, 60., 2},
            Scenario{60, 90, 75., 2},
            Scenario{60, 90, 90., 2},
            Scenario{60, 90, 150., 2},
            Scenario{90, 120, 110., 3},
            Scenario{120, 144, 144., 4},
            Scenario{30, 60, 45., 5},
            Scenario{60, 90, 75., 2, 90},
            Scenario{60, 120, 150., 2, 90},
            Scenario{60, 90, 75., 2, 60},
            Scenario{60, 90, 150., 2, 120},
            Scenario{100, 144, 110., 3, 120},
        };
        for (const bool bridge : {false, true}) {
            for (const bool smooth : {false, true}) {
                for (const auto& [targetFps, refreshHz, nativeFps, maximumMultiplier,
                        baseFpsCap] : scenarios) {
                    for (const bool recovery : {false, true}) {
                        // Dynamic Cadence Recovery is disabled by an effective cap.
                        if (recovery && baseFpsCap > 0)
                            continue;
                        ls::GameConf profile;
                        profile.frame_generation_provisioned = true;
                        profile.frame_generation_enabled = true;
                        profile.adaptive = true;
                        profile.target_fps = targetFps;
                        profile.adaptive_max_multiplier = maximumMultiplier;
                        profile.adaptive_auto_base_fps_cap = false;
                        profile.adaptive_fractional_real_frame_priority =
                            ls::AdaptiveFractionalRealFramePriority::Auto;
                        profile.base_fps_cap = baseFpsCap;
                        profile.dynamic_cadence_recovery = recovery;
                        const auto schedulerPolicy = generationSchedulerPolicy(profile, refreshHz);
                        require(schedulerPolicy.has_value(), "Adaptive scheduler policy is absent");
                        Harness harness(targetFps, maximumMultiplier, smooth,
                            AdaptiveRecoveryPolicy::OrderedSdr, recovery, 2s, refreshHz,
                            schedulerPolicy->nearTargetNativePreference, false, false,
                            schedulerPolicy->qualifyTargetNativeCadence);
                        harness.start();
                        RealFramePacer sourcePacer;
                        OrderedPresentTimeline timeline;
                        TimePoint lastOutput{};
                        uint64_t serial = 0;
                        // Clang 14 needs an init-capture for a structured binding.
                        auto present = [&, refreshHz = refreshHz](const double sourceFps) {
                            const auto renderInterval =
                                std::chrono::duration_cast<TimePoint::duration>(
                                    std::chrono::duration<double>(1.0 / sourceFps));
                            const auto arrival = harness.now + renderInterval;
                            const auto deadline = sourcePacer.schedule(arrival,
                                effectiveBaseFpsCap(profile,
                                    harness.scheduler.snapshot(), refreshHz));
                            // Feed the production source-cap wait into the
                            // same clock as rendering and presentation waits.
                            harness.now += deadline - arrival;
                            const auto plan = harness.deliveredFrameAtFps(sourceFps);
                            const auto policy = gamescopeBridgeOutputPolicy(
                                profile, refreshHz, harness.scheduler.snapshot());
                            if (bridge)
                                timeline.observeSourceBatch(harness.now, ++serial);
                            for (size_t i = 0; i <= plan.size(); ++i) {
                                const auto slot = timeline.schedule(harness.now,
                                    policy.outputFps, refreshHz, plan.size() + 1,
                                    policy.generatedTimeline);
                                require(slot && slot->presentAt > lastOutput,
                                    "Adaptive transition overtook queued output");
                                harness.now = slot->submitAt;
                                lastOutput = slot->presentAt;
                            }
                            harness.queuedPresentationDeadline = lastOutput;
                            return plan;
                        };
                        const auto settledAt = harness.now + 8s;
                        while (harness.now < settledAt)
                            present(nativeFps);
                        require(harness.scheduler.snapshot().nearTargetNativePreference,
                            "at/above-target source never qualified native presentation");
                        const auto firstOutput = lastOutput;
                        constexpr size_t measuredFrames = 450;
                        for (size_t frame = 0; frame < measuredFrames; ++frame)
                            require(present(nativeFps).empty(),
                                "target-capable native source generated an unnecessary frame");
                        const double outputFps = measuredFrames /
                            std::chrono::duration<double>(lastOutput - firstOutput).count();
                        const double expectedFps = std::min({nativeFps, double(refreshHz),
                            baseFpsCap > 0 ? double(baseFpsCap) : nativeFps});
                        require(std::abs(outputFps - expectedFps) < 0.1,
                            "Automatic presentation lost native FPS or its source cap: " +
                                std::to_string(outputFps) + " expected=" + std::to_string(expectedFps));

                        // A completion-paced caller must not retain a generated
                        // readiness lead after qualification, in either transport.
                        const auto nativePolicy = gamescopeBridgeOutputPolicy(
                            profile, refreshHz, harness.scheduler.snapshot());
                        const auto afterWait = lastOutput +
                            std::chrono::duration_cast<TimePoint::duration>(
                                std::chrono::duration<double>(2.0 / refreshHz));
                        const auto nativeSlot = timeline.schedule(afterWait,
                            nativePolicy.outputFps, refreshHz, 1, nativePolicy.generatedTimeline);
                        require(nativeSlot && nativeSlot->presentAt == afterWait,
                            "native Automatic retained generated-work readiness delay");
                        lastOutput = nativeSlot->presentAt;
                        harness.now = afterWait;

                        bool resumedGeneration = false;
                        const auto lowEnd = harness.now + 8s;
                        while (harness.now < lowEnd) {
                            const auto plan = present(double(targetFps) / 2.0);
                            if (!plan.empty()) {
                                const auto policy = gamescopeBridgeOutputPolicy(
                                    profile, refreshHz, harness.scheduler.snapshot());
                                require(policy.outputFps == targetFps && policy.generatedTimeline,
                                    "resumed generation lost its target or readiness lead");
                                resumedGeneration = true;
                            }
                        }
                        require(resumedGeneration,
                            "sustained native deficit did not resume generated output");
                        // A faster source hidden by generated backpressure needs
                        // the existing opt-in native probe before it is observable.
                        if (!recovery)
                            continue;
                        const auto recoveredAt = harness.now + 10s;
                        while (harness.now < recoveredAt)
                            present(nativeFps);
                        require(!gamescopeBridgeOutputPolicy(profile, refreshHz,
                                harness.scheduler.snapshot()).generatedTimeline,
                            "recovered native source retained the generated output ceiling: native=" +
                                std::to_string(nativeFps) + " bridge=" + std::to_string(bridge) +
                                " smooth=" + std::to_string(smooth) + " measured=" +
                                std::to_string(harness.scheduler.snapshot().smoothedBaseFps) +
                                " phase=" + std::to_string(static_cast<int>(
                                    harness.scheduler.snapshot().phase)));
                    }
                }
            }
        }
    }

    void testTargetNativeQualificationIsFractionalOnly() {
        using Priority = ls::AdaptiveFractionalRealFramePriority;
        struct Scenario {
            bool adaptive;
            bool steady;
            Priority priority;
            uint32_t cap;
            bool qualifies;
        };
        constexpr std::array scenarios{
            Scenario{true, false, Priority::Auto, 0, true},
            Scenario{true, false, Priority::Auto, 60, true},
            Scenario{true, false, Priority::Auto, 90, true},
            Scenario{true, false, Priority::Auto, 59, false},
            Scenario{true, false, Priority::Auto, 30, false},
            Scenario{true, false, Priority::Low, 90, false},
            Scenario{true, false, Priority::Medium, 90, false},
            Scenario{true, false, Priority::High, 90, false},
            Scenario{true, false, Priority::VeryHigh, 90, false},
            Scenario{true, true, Priority::Auto, 0, false},
            Scenario{true, true, Priority::Auto, 90, false},
            Scenario{false, false, Priority::Auto, 0, false},
        };
        for (const auto& scenario : scenarios) {
            for (const bool smooth : {false, true}) {
                ls::GameConf profile;
                profile.frame_generation_provisioned = true;
                profile.frame_generation_enabled = true;
                profile.adaptive = scenario.adaptive;
                profile.adaptive_auto_base_fps_cap = scenario.steady;
                profile.adaptive_fractional_real_frame_priority = scenario.priority;
                profile.base_fps_cap = scenario.cap;
                profile.target_fps = 60;
                profile.adaptive_max_multiplier = 2;
                profile.multiplier = 2;
                profile.adaptive_stable_cadence = smooth;
                // Fixed only creates a scheduler for opt-in cadence recovery.
                profile.dynamic_cadence_recovery = !scenario.adaptive;
                const auto policy = generationSchedulerPolicy(profile, 90);
                require(policy && policy->qualifyTargetNativeCadence == scenario.qualifies,
                    "native qualification escaped its Fractional Automatic profile boundary");
                for (const double ratio : {1.0, 1.25}) {
                    Harness harness(policy->targetFps, policy->maximumMultiplier,
                        policy->stableCadence, AdaptiveRecoveryPolicy::OrderedSdr,
                        policy->dynamicCadenceRecovery, 2s, 90,
                        policy->nearTargetNativePreference, scenario.steady, false,
                        policy->qualifyTargetNativeCadence);
                    harness.start();
                    // Deliberately bypass the source cap: unusual fast samples
                    // must not activate the new state in an ineligible mode.
                    harness.runAtFps(policy->targetFps * ratio, 8s);
                    const auto snapshot = harness.scheduler.snapshot();
                    require(snapshot.nearTargetNativePreference == scenario.qualifies,
                        "at/above-target samples changed another mode's native preference");
                    const auto output = gamescopeBridgeOutputPolicy(profile, 90, snapshot);
                    require(output.generatedTimeline == !scenario.qualifies &&
                            output.outputFps == (scenario.qualifies || !scenario.adaptive ? 90 : 60),
                        "native qualification changed another mode's output timing");
                }
            }
        }
    }

    void testNearTargetNativePreferenceCoversSteadySweep() {
        constexpr uint32_t targetFps = 120;
        for (size_t baseFps = 60; baseFps < targetFps; ++baseFps) {
            Harness harness(targetFps, 2);
            harness.start();
            harness.runAtFps(static_cast<double>(baseFps), 8s);
            const auto snapshot = harness.scheduler.snapshot();

            if (baseFps >= 114) {
                require(snapshot.nearTargetNativePreference,
                    "steady near-target cadence did not prefer native at " +
                        std::to_string(baseFps) + " FPS");
                require(snapshot.validatedGenerationLimit == 0,
                    "near-target native preference retained generated work");
                require(harness.diagnostics.count(
                        "adaptive-near-target-native-enabled") == 1,
                    "steady near-target cadence did not enter exactly once");
                require(harness.frameAtFps(
                        static_cast<double>(baseFps)).empty(),
                    "near-target native preference generated a frame");
                require(harness.diagnostics.latestPlan.has_value() &&
                        harness.diagnostics.latestPlan->
                            nearTargetNativePreference &&
                        harness.diagnostics.latestPlan->
                            predictedNativeIntervalRmsMilliseconds <=
                        harness.diagnostics.latestPlan->
                            predictedFractionalIntervalRmsMilliseconds + 1e-6,
                    "near-target diagnostic omitted its derived quality basis");
                continue;
            }

            require(!snapshot.nearTargetNativePreference,
                "below-boundary cadence incorrectly preferred native at " +
                    std::to_string(baseFps) + " FPS");
            size_t outputs = 0;
            constexpr size_t sampleFrames = 600;
            for (size_t frame = 0; frame < sampleFrames; ++frame) {
                const auto plan = harness.frameAtFps(
                    static_cast<double>(baseFps)
                );
                requireValidTimestamps(plan, 1);
                outputs += plan.size() + 1;
            }
            const double outputFps = static_cast<double>(outputs) /
                (static_cast<double>(sampleFrames) /
                    static_cast<double>(baseFps));
            require(std::abs(outputFps - static_cast<double>(targetFps)) < 0.21,
                "below-boundary Fractional cadence lost target average at " +
                    std::to_string(baseFps) + " FPS: " +
                    std::to_string(outputFps));
        }
    }

    void testNearTargetNativePreferenceScalesAcrossTargets() {
        struct RatioCase {
            uint32_t targetFps;
            double nativePreferredBaseFps;
            double fractionalPreferredBaseFps;
        };
        constexpr std::array cases{
            RatioCase{60, 57.0, 56.0},
            RatioCase{90, 86.0, 84.0},
            RatioCase{100, 95.0, 94.0},
            RatioCase{120, 114.0, 113.0},
            RatioCase{144, 137.0, 136.0},
        };

        for (const auto& ratioCase : cases) {
            Harness nativeHarness(ratioCase.targetFps, 2);
            nativeHarness.start();
            nativeHarness.runAtFps(ratioCase.nativePreferredBaseFps, 8s);
            require(nativeHarness.scheduler.snapshot().
                    nearTargetNativePreference &&
                    nativeHarness.scheduler.snapshot().
                        validatedGenerationLimit == 0,
                "native-preference output floor did not scale at target " +
                    std::to_string(ratioCase.targetFps));

            Harness fractionalHarness(ratioCase.targetFps, 2);
            fractionalHarness.start();
            fractionalHarness.runAtFps(
                ratioCase.fractionalPreferredBaseFps, 8s
            );
            require(!fractionalHarness.scheduler.snapshot().
                    nearTargetNativePreference &&
                    fractionalHarness.scheduler.snapshot().
                        validatedGenerationLimit == 1,
                "Fractional side of output floor did not scale at target " +
                    std::to_string(ratioCase.targetFps));
        }
    }

    void testNearTargetNativePreferenceToleratesBoundaryMeasurementNoise() {
        Harness nominalBoundary(120, 2);
        nominalBoundary.start();
        nominalBoundary.runAtFps(114.0, 8s);
        require(nominalBoundary.scheduler.snapshot().
                    nearTargetNativePreference &&
                nominalBoundary.scheduler.snapshot().
                    validatedGenerationLimit == 0,
            "native-retention boundary did not prefer a target-near real cadence");

        Harness usefulFractional(120, 2);
        usefulFractional.start();
        usefulFractional.runAtFps(113.0, 8s);
        require(!usefulFractional.scheduler.snapshot().
                    nearTargetNativePreference &&
                usefulFractional.scheduler.snapshot().
                    validatedGenerationLimit == 1,
            "boundary tolerance suppressed a materially useful Fractional cadence");
    }

    void testNearTargetNativePreferenceCoversNoisySweep() {
        constexpr uint32_t targetFps = 120;
        for (size_t baseFps = 60; baseFps < targetFps; ++baseFps) {
            Harness harness(targetFps, 2);
            harness.start();
            const auto meanInterval = std::chrono::duration<double>(
                1.0 / static_cast<double>(baseFps)
            );
            const std::array intervals{
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    meanInterval * 0.9
                ),
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    meanInterval * 1.1
                ),
            };
            const size_t frames = baseFps * 12;
            for (size_t frame = 0; frame < frames; ++frame) {
                const auto plan = harness.frame(intervals[frame & 1U]);
                requireValidTimestamps(plan, 1);
            }

            const size_t enabled = harness.diagnostics.count(
                "adaptive-near-target-native-enabled"
            );
            const size_t disabled = harness.diagnostics.count(
                "adaptive-near-target-native-disabled"
            );
            require(enabled + disabled <= 1,
                "noisy sweep caused near-target preference chatter at " +
                    std::to_string(baseFps) + " FPS");
            if (baseFps <= 110) {
                require(!harness.scheduler.snapshot().
                        nearTargetNativePreference &&
                        harness.scheduler.snapshot().
                            validatedGenerationLimit == 1,
                    "clearly Fractional-favourable noisy cadence chose native at " +
                        std::to_string(baseFps) + " FPS");
            } else if (baseFps >= 116) {
                require(harness.scheduler.snapshot().
                        nearTargetNativePreference &&
                        harness.scheduler.snapshot().
                            validatedGenerationLimit == 0,
                    "clearly native-favourable noisy cadence retained Fractional at " +
                        std::to_string(baseFps) + " FPS");
            }
        }
    }

    void testNearTargetNativePreferenceHasHysteresisAndNoChatter() {
        for (const double nativeFps : {119.0, 125.0}) {
            Harness harness(120, 2);
            harness.start();
            harness.runAtFps(80.0, 8s);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 1 &&
                    !harness.scheduler.snapshot().nearTargetNativePreference,
                "precondition failed: 80 FPS did not settle on Fractional");

            bool generatedDuringEntryHold = false;
            for (size_t frame = 0; frame < 50; ++frame) {
                const auto plan = harness.frameAtFps(nativeFps);
                requireValidTimestamps(plan, 1);
                generatedDuringEntryHold = generatedDuringEntryHold ||
                    !plan.empty();
            }
            require(!harness.scheduler.snapshot().nearTargetNativePreference &&
                    harness.scheduler.snapshot().validatedGenerationLimit == 1 &&
                    generatedDuringEntryHold &&
                    harness.diagnostics.count(
                        "adaptive-near-target-native-enabled") == 0,
                "cadence rise changed Fractional policy before the native-preference hold completed");
            harness.runAtFps(nativeFps, 2500ms);
            require(harness.scheduler.snapshot().nearTargetNativePreference &&
                    harness.scheduler.snapshot().validatedGenerationLimit == 0,
                "cadence rise did not enter near-target native preference");

            constexpr std::array boundaryCadence{116.0, 120.0};
            for (size_t frame = 0; frame < 1200; ++frame)
                harness.frameAtFps(boundaryCadence[frame & 1U]);
            require(harness.scheduler.snapshot().nearTargetNativePreference &&
                    harness.diagnostics.count(
                        "adaptive-near-target-native-enabled") == 1 &&
                    harness.diagnostics.count(
                        "adaptive-near-target-native-disabled") == 0,
                "boundary oscillation caused native-preference chatter");

            harness.runAtFps(80.0, 500ms);
            require(harness.scheduler.snapshot().nearTargetNativePreference,
                "brief cadence drop bypassed native-preference hysteresis");
            harness.runAtFps(80.0, 2500ms);
            require(!harness.scheduler.snapshot().nearTargetNativePreference &&
                    harness.scheduler.snapshot().validatedGenerationLimit == 1 &&
                    harness.diagnostics.count(
                        "adaptive-near-target-native-disabled") == 1,
                "sustained Fractional advantage did not resume generation");

            harness.runAtFps(nativeFps, 3s);
            require(harness.scheduler.snapshot().nearTargetNativePreference &&
                harness.scheduler.snapshot().validatedGenerationLimit == 0 &&
                    harness.diagnostics.count(
                        "adaptive-near-target-native-enabled") == 2,
                "second sustained cadence rise did not re-enter native preference");

            const auto interruptionPlan = harness.frame(400ms);
            require(interruptionPlan.empty() &&
                    harness.scheduler.snapshot().phase ==
                        AdaptiveSchedulerPhase::Stabilizing &&
                    !harness.scheduler.snapshot().nearTargetNativePreference,
                "native preference took ownership from cadence stabilization");
        }
    }

    void testNearTargetNativeExitWaitsForPresentationLead() {
        // Native output released presentation's generated readiness lead.
        // Leaving native keeps planning real frames alone while presentation
        // rebuilds it, so the first generated batch has its full lead without
        // a held image. Presentation without an owned clock, a lead already in
        // place and a stalled rebuild must not delay generation further.
        // Only Fractional Automatic presentation releases the generated lead.
        const auto automatic = [](const bool stableCadence = false) {
            return Harness(120, 2, stableCadence,
                AdaptiveRecoveryPolicy::ConservativeHdr, false,
                ls::dynamicCadenceProbeIntervalDuration(
                    ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds),
                std::nullopt, true, false, false, true);
        };
        const auto enterNative = [](Harness& harness) {
            harness.start();
            harness.runAtFps(119.0, 8s);
            require(harness.scheduler.snapshot().nearTargetNativePreference &&
                    harness.scheduler.snapshot().validatedGenerationLimit == 0,
                "precondition failed: 119 FPS did not prefer native");
        };
        const auto exitFrames = [](Harness& harness, const size_t maximumFrames) {
            for (size_t frame = 0; frame < maximumFrames; ++frame) {
                const auto plan = harness.frameAtFps(80.0);
                if (harness.scheduler.snapshot().nearTargetNativeExitPending) {
                    require(plan.empty() &&
                            harness.scheduler.snapshot().nearTargetNativePreference,
                        "a held native exit planned generated output");
                    return frame;
                }
                if (!harness.scheduler.snapshot().nearTargetNativePreference)
                    return frame;
            }
            return maximumFrames;
        };

        auto rebuilt = automatic();
        enterNative(rebuilt);
        rebuilt.scheduler.observeGeneratedLeadReady(false);
        exitFrames(rebuilt, 400);
        require(rebuilt.scheduler.snapshot().nearTargetNativeExitPending &&
                rebuilt.diagnostics.count("adaptive-near-target-native-exit-held") == 1 &&
                rebuilt.diagnostics.count("adaptive-near-target-native-disabled") == 0,
            "native exit did not wait for presentation's lead");
        for (size_t frame = 0; frame < 16; ++frame) {
            const auto plan = rebuilt.frameAtFps(80.0);
            require(plan.empty() && rebuilt.scheduler.snapshot().nearTargetNativeExitPending,
                "native exit stopped waiting before presentation rebuilt its lead");
        }
        rebuilt.scheduler.observeGeneratedLeadReady(true);
        rebuilt.frameAtFps(80.0);
        require(!rebuilt.scheduler.snapshot().nearTargetNativePreference &&
                !rebuilt.scheduler.snapshot().nearTargetNativeExitPending &&
                rebuilt.diagnostics.count("adaptive-near-target-native-disabled") == 1,
            "native exit did not complete once presentation's lead was ready");
        rebuilt.runAtFps(80.0, 2500ms);
        require(rebuilt.scheduler.snapshot().validatedGenerationLimit == 1,
            "generation did not resume after the presentation lead was rebuilt");

        auto stalled = automatic();
        enterNative(stalled);
        stalled.scheduler.observeGeneratedLeadReady(false);
        exitFrames(stalled, 400);
        require(stalled.scheduler.snapshot().nearTargetNativeExitPending,
            "precondition failed: stalled rebuild did not hold the native exit");
        stalled.runAtFps(80.0, 550ms);
        require(!stalled.scheduler.snapshot().nearTargetNativePreference &&
                stalled.diagnostics.count("adaptive-near-target-native-disabled") == 1,
            "a stalled presentation rebuild kept native output past its bound");

        for (const std::optional<bool> ready : {std::optional<bool>{}, std::optional<bool>{true}}) {
            auto immediate = automatic();
            enterNative(immediate);
            immediate.scheduler.observeGeneratedLeadReady(ready);
            exitFrames(immediate, 400);
            require(!immediate.scheduler.snapshot().nearTargetNativePreference &&
                    immediate.diagnostics.count("adaptive-near-target-native-exit-held") == 0 &&
                    immediate.diagnostics.count("adaptive-near-target-native-disabled") == 1,
                "native exit waited without a lead to rebuild");
        }

        // A recovered game cancels the held exit and stays native.
        auto recovered = automatic();
        enterNative(recovered);
        recovered.scheduler.observeGeneratedLeadReady(false);
        exitFrames(recovered, 400);
        require(recovered.scheduler.snapshot().nearTargetNativeExitPending,
            "precondition failed: recovery case did not hold the native exit");
        recovered.runAtFps(119.0, 300ms);
        require(recovered.scheduler.snapshot().nearTargetNativePreference &&
                !recovered.scheduler.snapshot().nearTargetNativeExitPending,
            "a recovered native cadence kept rebuilding the generated lead");

        // Steady and explicit priorities keep the generated timeline while the
        // scheduler prefers native; their exits must never wait.
        for (const bool stableCadence : {false, true}) {
            Harness kept(120, 2, stableCadence);
            enterNative(kept);
            kept.scheduler.observeGeneratedLeadReady(false);
            exitFrames(kept, 400);
            require(!kept.scheduler.snapshot().nearTargetNativePreference &&
                    kept.diagnostics.count("adaptive-near-target-native-exit-held") == 0,
                "a profile without native presentation waited to leave native preference");
        }
    }

    void testNearTargetNativePreferenceResumesAcrossNoisyHighExcursions() {
        Harness harness(120, 2);
        harness.start();
        harness.runAtFps(119.0, 8s);
        require(harness.scheduler.snapshot().nearTargetNativePreference &&
                harness.scheduler.snapshot().validatedGenerationLimit == 0,
            "precondition failed: high-base cadence did not prefer native");

        // Reproduce the RE4 resolution-change failure shape: native cadence
        // previously remained latched while the game fluctuated around
        // 95-110 FPS against a 120 FPS target. That policy made Adaptive look
        // inactive even though Fixed 2x continued to generate successfully.
        constexpr std::array noisyCadence{96.0, 105.0, 100.0, 110.0};
        bool resumed = false;
        size_t resumedAt = 0;
        for (size_t frame = 0; frame < 420; ++frame) {
            const auto plan = harness.frameAtFps(
                noisyCadence[frame % noisyCadence.size()]
            );
            if (!plan.empty() && !resumed) {
                resumed = true;
                resumedAt = frame;
            }
        }

        require(resumed && resumedAt < 320 &&
                !harness.scheduler.snapshot().nearTargetNativePreference &&
                harness.scheduler.snapshot().validatedGenerationLimit == 1 &&
                harness.diagnostics.count(
                    "adaptive-near-target-native-disabled") == 1,
            "noisy sustained cadence drop did not resume Fractional FG within its bounded evidence window");
        const auto transition = std::find_if(
            harness.diagnostics.events.cbegin(),
            harness.diagnostics.events.cend(),
            [](const RecordingDiagnostics::Event& event) {
                return event.operation ==
                    "adaptive-near-target-native-disabled";
            }
        );
        require(transition != harness.diagnostics.events.cend() &&
                transition->reason ==
                    "native-output-below-retention-floor",
            "resolution-change recovery did not identify its target-output deficit");
    }

    void testNearTargetNativePreferenceBypassesOnlyMarginalRamp() {
        Harness nearTarget(120, 2);
        nearTarget.start();
        nearTarget.runAtFps(119.0, 8s);
        require(nearTarget.scheduler.snapshot().nearTargetNativePreference &&
                nearTarget.diagnostics.count("ramp") == 0 &&
                nearTarget.diagnostics.count("ramp-result") == 0,
            "near-target policy measured a marginal generated ramp");

        Harness fractional(120, 2);
        fractional.start();
        fractional.runAtFps(100.0, 8s);
        require(!fractional.scheduler.snapshot().nearTargetNativePreference &&
                fractional.scheduler.snapshot().validatedGenerationLimit == 1 &&
                fractional.diagnostics.count("ramp") == 1 &&
                fractional.diagnostics.count("ramp-result") == 1,
            "useful below-boundary Fractional ramp was not retained");
    }

    void testNearTargetNativePreferenceDoesNotChangeFixedRecoveryPolicy() {
        Harness fixedRecovery(
            120,
            2,
            false,
            AdaptiveRecoveryPolicy::OrderedSdr,
            true,
            2s,
            120,
            false
        );
        fixedRecovery.start();
        fixedRecovery.runAtFps(100.0, 8s);

        require(!fixedRecovery.scheduler.snapshot().
                    nearTargetNativePreference &&
                fixedRecovery.scheduler.snapshot().
                    validatedGenerationLimit == 1,
            "Adaptive-only native preference changed Fixed recovery policy");
        require(fixedRecovery.diagnostics.count(
                "adaptive-near-target-native-enabled") == 0,
            "Fixed recovery emitted an Adaptive-only preference transition");
        bool observedGeneratedFrame = false;
        for (size_t frame = 0; frame < 120; ++frame) {
            const auto plan = fixedRecovery.frameAtFps(100.0);
            requireValidTimestamps(plan, 1);
            observedGeneratedFrame = observedGeneratedFrame || !plan.empty();
        }
        require(observedGeneratedFrame,
            "Fixed recovery lost its established fractional ceiling policy");
    }

    void testTargetClockHandlesMultiLevelFractionalCadence() {
        Harness harness(120, 3);
        harness.start();
        harness.runAtFps(45.0, 10s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 2,
            "precondition failed: multi-level test had no 3x capacity");

        constexpr std::chrono::nanoseconds shortInterval = 18'888'889ns;
        constexpr std::chrono::nanoseconds longInterval = 25'555'555ns;
        size_t scheduledOutputs = 0;
        double elapsedSeconds = 0.0;
        bool sawOneGeneratedFrame = false;
        bool sawTwoGeneratedFrames = false;
        bool sawDeferredOutput = false;
        for (size_t pair = 0; pair < 600; ++pair) {
            for (const auto interval : {shortInterval, longInterval}) {
                const auto plan = harness.frame(interval);
                requireValidTimestamps(plan, 2);
                sawOneGeneratedFrame |= plan.size() == 1;
                sawTwoGeneratedFrames |= plan.size() == 2;
                scheduledOutputs += plan.size() + 1;
                elapsedSeconds +=
                    std::chrono::duration<double>(interval).count();
                const auto snapshot = harness.scheduler.snapshot();
                sawDeferredOutput |=
                    snapshot.targetOutputDeferredBudgetOutput;
                require(snapshot.targetOutputClockActive &&
                        std::abs(snapshot.targetOutputPhaseErrorOutputs) <=
                            0.5 + 1e-9,
                    "multi-level fractional phase escaped its bound");
            }
        }

        require(sawOneGeneratedFrame && sawTwoGeneratedFrames,
            "multi-level fractional cadence did not exercise both counts");
        require(sawDeferredOutput,
            "multi-level fractional cadence did not exercise placement");
        require(std::abs(
                static_cast<double>(scheduledOutputs) / elapsedSeconds - 120.0
            ) < 0.2,
            "multi-level fractional cadence lost its target average");

        constexpr std::array<std::chrono::nanoseconds, 4> tailTrace{
            11ms, 18'333'333ns, 20'833'333ns, 20'833'334ns,
        };
        const auto tailTraceDuration =
            tailTrace[0] + tailTrace[1] + tailTrace[2] + tailTrace[3];
        const double tailBaseFps = 4.0 /
            std::chrono::duration<double>(tailTraceDuration).count();
        Harness tailHarness(120, 3);
        tailHarness.start();
        tailHarness.runAtFps(tailBaseFps, 10s);
        for (size_t frame = 0;
                frame < 120 && tailHarness.scheduler.snapshot().
                    targetOutputDeferredBudgetOutput;
                ++frame) {
            tailHarness.frameAtFps(tailBaseFps);
        }
        const auto initial = tailHarness.scheduler.snapshot();
        require(initial.validatedGenerationLimit == 2 &&
                !initial.targetOutputDeferredBudgetOutput,
            "precondition failed: tail guard had no 3x capacity");

        double legacyCredit = initial.targetOutputBudgetCreditOutputs;
        size_t actualOutputCount = 0;
        size_t legacyOutputCount = 0;
        double actualMaximumInterval = 0.0;
        double legacyMaximumInterval = 0.0;
        std::vector<double> actualIntervals;
        std::vector<double> legacyIntervals;
        actualIntervals.reserve(7'200);
        legacyIntervals.reserve(7'200);

        for (size_t cycle = 0; cycle < 600; ++cycle) {
            for (const auto interval : tailTrace) {
                const auto plan = tailHarness.frame(interval);
                requireValidTimestamps(plan, 2);
                const auto snapshot = tailHarness.scheduler.snapshot();
                legacyCredit += 120.0 / snapshot.smoothedBaseFps;
                const size_t requestedOutputs = std::max<size_t>(
                    1,
                    static_cast<size_t>(std::floor(legacyCredit + 1e-9))
                );
                const size_t baselineOutputs = std::min<size_t>(
                    requestedOutputs, 3
                );
                legacyCredit -= static_cast<double>(baselineOutputs);
                if (legacyCredit < 0.0)
                    legacyCredit = 0.0;
                if (baselineOutputs == 3 && legacyCredit >= 1.0)
                    legacyCredit = std::fmod(legacyCredit, 1.0);

                const size_t actualOutputs = plan.size() + 1;
                actualOutputCount += actualOutputs;
                legacyOutputCount += baselineOutputs;
                require(actualOutputCount <= legacyOutputCount &&
                        legacyOutputCount - actualOutputCount <= 1,
                    "multi-level placement changed the workload envelope");

                const double intervalMilliseconds =
                    std::chrono::duration<double, std::milli>(interval).count();
                const double actualSpacing = intervalMilliseconds /
                    static_cast<double>(actualOutputs);
                const double legacySpacing = intervalMilliseconds /
                    static_cast<double>(baselineOutputs);
                actualMaximumInterval = std::max(
                    actualMaximumInterval, actualSpacing
                );
                legacyMaximumInterval = std::max(
                    legacyMaximumInterval, legacySpacing
                );
                require(actualMaximumInterval <=
                        legacyMaximumInterval + 1e-9,
                    "multi-level placement worsened the requested maximum");
                for (size_t output = 0; output < actualOutputs; ++output)
                    actualIntervals.push_back(actualSpacing);
                for (size_t output = 0; output < baselineOutputs; ++output)
                    legacyIntervals.push_back(legacySpacing);
            }
        }

        std::sort(actualIntervals.begin(), actualIntervals.end());
        std::sort(legacyIntervals.begin(), legacyIntervals.end());
        const auto percentile = [](const std::vector<double>& samples,
                const double quantile) {
            const size_t rank = std::max<size_t>(
                1,
                static_cast<size_t>(std::ceil(
                    quantile * static_cast<double>(samples.size())
                ))
            );
            return samples[rank - 1];
        };
        require(percentile(actualIntervals, 0.95) <=
                percentile(legacyIntervals, 0.95) + 1e-9 &&
                percentile(actualIntervals, 0.99) <=
                    percentile(legacyIntervals, 0.99) + 1e-9,
            "multi-level placement worsened requested tail intervals");
    }

    void testTargetClockPreservesNoisyIntegerCeiling() {
        Harness harness(120, 2);
        harness.start();
        harness.runAtFps(60.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: noisy integer test had no 2x capacity");

        constexpr std::chrono::nanoseconds shortInterval = 10ms;
        constexpr std::chrono::nanoseconds longInterval = 23'333'333ns;
        for (size_t pair = 0; pair < 20; ++pair) {
            harness.frame(shortInterval);
            harness.frame(longInterval);
        }

        size_t scheduledOutputs = 0;
        double elapsedSeconds = 0.0;
        for (size_t pair = 0; pair < 240; ++pair) {
            for (const auto interval : {shortInterval, longInterval}) {
                const auto plan = harness.frame(interval);
                require(plan.size() == 1,
                    "raw placement reduced an achievable noisy 2x cadence");
                scheduledOutputs += plan.size() + 1;
                elapsedSeconds +=
                    std::chrono::duration<double>(interval).count();
                require(std::abs(
                        harness.scheduler.snapshot().
                            targetOutputPhaseErrorOutputs
                    ) <= 0.5 + 1e-9,
                    "noisy integer target phase escaped its bounded residual");
            }
        }
        require(std::abs(
                static_cast<double>(scheduledOutputs) / elapsedSeconds - 120.0
            ) < 0.001,
            "noisy achievable 2x cadence lost the target average");
    }

    void testTargetClockRecoversNoisyThreeXCeilingAfterThrottle() {
        Harness harness(120, 3, false,
            AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(40.0, 10s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 2,
            "precondition failed: throttle recovery had no 3x capacity");

        harness.runAtFps(30.0, 15s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 2,
            "external throttle discarded the validated 3x ceiling");

        size_t phaseFrames = 0;
        while (harness.scheduler.snapshot().
                    targetOutputBudgetCreditOutputs < 0.98 &&
                phaseFrames < 400) {
            harness.frameAtFps(39.9);
            phaseFrames++;
        }
        require(phaseFrames < 400,
            "precondition failed: noisy ceiling did not reach its rollover phase");

        const auto slowPlan = harness.frame(26ms);
        requireValidTimestamps(slowPlan, 2);
        require(slowPlan.size() == 2 &&
                harness.scheduler.snapshot().
                    targetOutputBudgetCreditOutputs >= 0.95,
            "ceiling saturation discarded recoverable output credit");
        const auto fastPlan = harness.frame(22ms);
        requireValidTimestamps(fastPlan, 2);
        require(fastPlan.size() == 2,
            "ceiling-credit rollover dropped a generated output");

        std::array<std::chrono::nanoseconds, 200> intervals{};
        uint32_t jitterState = 10;
        for (auto& interval : intervals) {
            jitterState ^= jitterState << 13;
            jitterState ^= jitterState >> 17;
            jitterState ^= jitterState << 5;
            const int64_t jitter = static_cast<int64_t>(
                jitterState % 1'000'001U
            ) - 500'000;
            interval = std::chrono::nanoseconds{25'000'000 + jitter};
        }
        constexpr size_t windowFrames = 40;
        constexpr size_t windows = intervals.size() / windowFrames;
        for (size_t window = 0; window < windows; ++window) {
            std::chrono::nanoseconds elapsed{};
            for (size_t frame = 0; frame < windowFrames; ++frame)
                elapsed += intervals[window * windowFrames + frame];
            const auto correction =
                (elapsed - 1s) / static_cast<int64_t>(windowFrames);
            for (size_t frame = 0; frame < windowFrames; ++frame)
                intervals[window * windowFrames + frame] -= correction;
        }

        for (size_t frame = 0; frame < 80; ++frame) {
            const auto plan = harness.frame(intervals[frame]);
            requireValidTimestamps(plan, 2);
        }

        size_t targetWindows = 0;
        size_t longestTargetStreak = 0;
        for (size_t window = 0; window < windows; ++window) {
            size_t scheduledOutputs = 0;
            std::chrono::nanoseconds elapsed{};
            for (size_t frame = 0; frame < windowFrames; ++frame) {
                const auto interval =
                    intervals[window * windowFrames + frame];
                const auto plan = harness.frame(interval);
                requireValidTimestamps(plan, 2);
                require(plan.size() == 2,
                    "near-integer 3x recovery dropped a generated output");
                const auto snapshot = harness.scheduler.snapshot();
                require(snapshot.targetOutputClockActive &&
                        snapshot.targetOutputBudgetCreditOutputs >= 0.0 &&
                        snapshot.targetOutputBudgetCreditOutputs < 1.0 &&
                        std::abs(snapshot.targetOutputPhaseErrorOutputs) <=
                            0.5 + 1e-9,
                    "near-integer 3x recovery escaped bounded clock state");
                scheduledOutputs += plan.size() + 1;
                elapsed += interval;
            }
            const double outputFps =
                static_cast<double>(scheduledOutputs) /
                std::chrono::duration<double>(elapsed).count();
            if (outputFps >= 117.6 && outputFps <= 122.4) {
                targetWindows++;
                longestTargetStreak = std::max(
                    longestTargetStreak, targetWindows
                );
            } else {
                targetWindows = 0;
            }
        }
        require(longestTargetStreak >= 3,
            "noisy 3x ceiling did not sustain three 120 FPS windows");
    }

    void testDeferredOutputRepaymentPreservesPacingBenefit() {
        constexpr std::array traces{
            std::array<std::chrono::nanoseconds, 3>{
                27'777'778ns, 13'333'333ns, 8'888'889ns,
            },
            std::array<std::chrono::nanoseconds, 3>{
                23'333'333ns, 23'333'333ns, 8'888'889ns,
            },
        };

        for (const auto& trace : traces) {
            const auto traceDuration = trace[0] + trace[1] + trace[2];
            const double baseFps = 3.0 /
                std::chrono::duration<double>(traceDuration).count();
            Harness harness(90, 2);
            harness.start();
            harness.runAtFps(baseFps, 7s);
            const auto initial = harness.scheduler.snapshot();
            require(initial.validatedGenerationLimit == 1 &&
                    !initial.targetOutputDeferredBudgetOutput,
                "precondition failed: irregular trace had stale placement debt");

            double legacyCredit = initial.targetOutputBudgetCreditOutputs;
            double actualSquaredError = 0.0;
            double legacySquaredError = 0.0;
            size_t actualOutputs = 0;
            size_t legacyOutputs = 0;
            bool sawDeferredOutput = false;
            bool sawRepaidOutput = false;
            bool deferredOutputPending = false;
            constexpr double targetIntervalMilliseconds = 1000.0 / 90.0;

            for (size_t cycle = 0; cycle < 600; ++cycle) {
                for (const auto interval : trace) {
                    const auto plan = harness.frame(interval);
                    const auto snapshot = harness.scheduler.snapshot();
                    require(snapshot.targetOutputClockActive &&
                            snapshot.smoothedBaseFps > 0.0,
                        "irregular trace left active fractional scheduling");

                    legacyCredit += 90.0 / snapshot.smoothedBaseFps;
                    const size_t requestedOutputs = std::max<size_t>(
                        1,
                        static_cast<size_t>(std::floor(
                            legacyCredit + 1e-9
                        ))
                    );
                    const size_t baselineOutputs = std::min<size_t>(
                        requestedOutputs, 2
                    );
                    legacyCredit -= static_cast<double>(baselineOutputs);
                    if (legacyCredit < 0.0)
                        legacyCredit = 0.0;
                    if (baselineOutputs == 2 && legacyCredit >= 1.0)
                        legacyCredit = std::fmod(legacyCredit, 1.0);

                    const size_t scheduledOutputs = plan.size() + 1;
                    actualOutputs += scheduledOutputs;
                    legacyOutputs += baselineOutputs;
                    require(actualOutputs <= legacyOutputs &&
                            legacyOutputs - actualOutputs <= 1,
                        "raw placement changed the smoothed workload envelope");
                    sawDeferredOutput |=
                        snapshot.targetOutputDeferredBudgetOutput;
                    const bool repaidOutput = deferredOutputPending &&
                        !snapshot.targetOutputDeferredBudgetOutput;
                    sawRepaidOutput |= repaidOutput;
                    if (repaidOutput) {
                        require(actualOutputs == legacyOutputs,
                            "deferred repayment did not restore baseline work");
                    }
                    deferredOutputPending =
                        snapshot.targetOutputDeferredBudgetOutput;

                    const double intervalMilliseconds =
                        std::chrono::duration<double, std::milli>(
                            interval
                        ).count();
                    const auto squaredError = [intervalMilliseconds](
                            const size_t outputCount) {
                        const double error = intervalMilliseconds /
                            static_cast<double>(outputCount) -
                            targetIntervalMilliseconds;
                        return static_cast<double>(outputCount) *
                            error * error;
                    };
                    actualSquaredError += squaredError(scheduledOutputs);
                    legacySquaredError += squaredError(baselineOutputs);
                    require(actualSquaredError <=
                            legacySquaredError + 1e-6,
                        "placement worsened a prefix of requested pacing");
                }
            }

            require(sawDeferredOutput,
                "irregular trace did not exercise deferred placement");
            require(sawRepaidOutput,
                "irregular trace never repaid a deferred output");
            require(legacyOutputs - actualOutputs <= 1,
                "deferred placement lost more than one bounded output");
            require(actualSquaredError <= legacySquaredError + 1e-6,
                "deferred repayment made requested pacing worse than baseline");
        }
    }

    void testTargetClockResetClearsDeferredOutput() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(60.0, 7s);

        constexpr std::array<std::chrono::nanoseconds, 3> trace{
            27'777'778ns, 13'333'333ns, 8'888'889ns,
        };
        bool createdDeferredOutput = false;
        for (size_t cycle = 0;
                cycle < 120 && !createdDeferredOutput; ++cycle) {
            for (const auto interval : trace) {
                harness.frame(interval);
                if (harness.scheduler.snapshot().
                        targetOutputDeferredBudgetOutput) {
                    createdDeferredOutput = true;
                    break;
                }
            }
        }
        require(createdDeferredOutput,
            "precondition failed: reset test created no deferred output");

        harness.scheduler.resetTiming(harness.now);
        const auto reset = harness.scheduler.snapshot();
        require(!reset.targetOutputClockActive &&
                reset.targetOutputBudgetCreditOutputs == 0.0 &&
                reset.targetOutputPhaseErrorOutputs == 0.0 &&
                !reset.targetOutputDeferredBudgetOutput,
            "timing reset retained fractional placement state");
    }

    void testRawPlacementCannotMintGeneratedWork() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(60.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: placement guard had no generated capacity");

        harness.scheduler.resetTiming(harness.now);
        require(harness.frame(10ms).empty(),
            "above-target source interval unexpectedly generated a frame");
        const auto delayedIntervalPlan = harness.frame(19ms);
        require(delayedIntervalPlan.empty(),
            "raw interval minted work before the smoothed budget earned it");
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.targetOutputClockActive &&
                snapshot.targetOutputBudgetCreditOutputs > 0.0 &&
                snapshot.targetOutputBudgetCreditOutputs < 1.0,
            "fractional placement clock did not activate for the delayed interval");
    }

    void testTargetClockDiscardsUnreachableCeilingDebt() {
        Harness harness(240, 3);
        harness.start();
        const auto saturatedPlan = harness.runAtFps(60.0, 10s);
        require(saturatedPlan.size() == 2 &&
                harness.scheduler.snapshot().validatedGenerationLimit == 2,
            "precondition failed: target clock did not reach its 3x ceiling");
        require(harness.scheduler.snapshot().
                    targetOutputBudgetCreditOutputs < 1.0,
            "unreachable ceiling accumulated whole-output budget debt");

        harness.scheduler.resetTiming(harness.now);
        for (size_t frame = 0; frame < 120; ++frame) {
            const auto recoveredPlan = harness.frameAtFps(120.0);
            require(recoveredPlan.size() <= 1,
                "unreachable target debt produced a catch-up output after recovery");
            require(std::abs(
                    harness.scheduler.snapshot().targetOutputPhaseErrorOutputs
                ) <= 0.5 + 1e-9,
                "ceiling saturation retained whole-output target debt");
        }
    }

    void testPacingDiagnosticsRestartAfterPolicyGap() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(60.0, 7s);

        const size_t initialPlanCount = harness.diagnostics.plans.size();
        for (size_t frame = 0;
                frame < 120 &&
                    harness.diagnostics.plans.size() == initialPlanCount;
                ++frame) {
            harness.frameAtFps(60.0);
        }
        require(harness.diagnostics.plans.size() > initialPlanCount,
            "precondition failed: no baseline pacing aggregate was emitted");

        for (size_t frame = 0; frame < 30; ++frame)
            harness.frameAtFps(60.0);
        harness.diagnostics.plans.clear();
        harness.frameAtFps(60.0, true);

        size_t postGapFrames = 0;
        while (harness.diagnostics.plans.empty() && postGapFrames < 120) {
            harness.frameAtFps(60.0);
            postGapFrames++;
        }
        require(!harness.diagnostics.plans.empty(),
            "no pacing aggregate was emitted after acquisition bypass");
        const auto& postGap = harness.diagnostics.plans.front();
        require(postGap.pacingSourceSamples > 0 &&
                postGap.pacingSourceSamples <= postGapFrames,
            "post-bypass aggregate retained pre-bypass pacing samples");
        require(postGap.targetPhaseErrorSamples ==
                postGap.pacingSourceSamples,
            "post-bypass phase RMS mixed a different policy window");
    }

    void testIsolatedGeneratedFrameMissDoesNotRejectRamp() {
        Harness harness(120, 2);
        harness.start();
        bool reportedMiss = false;
        for (size_t frame = 0; frame < 600; ++frame) {
            const auto plan = harness.frameAtFps(60.0, false, false);
            if (harness.scheduler.snapshot().rampEvaluationActive &&
                    !reportedMiss && !plan.empty()) {
                harness.scheduler.reportGeneratedFrameDelivery({
                    .requested = plan.size(),
                    .acceptedForPresentation = plan.size() - 1,
                });
                reportedMiss = true;
            } else {
                harness.scheduler.reportGeneratedFrameDelivery({
                    .requested = plan.size(),
                    .acceptedForPresentation = plan.size(),
                });
            }
            if (reportedMiss && harness.diagnostics.contains("ramp-result"))
                break;
        }
        const auto* result = harness.diagnostics.last("ramp-result");
        require(reportedMiss && result && result->accepted,
            "one isolated compositor admission miss rejected a healthy ramp");
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "healthy delivery with one isolated miss was not validated");
    }

    void testPersistentGeneratedFrameMissesRejectRamp() {
        Harness harness(120, 2);
        harness.start();
        bool reportedPressure = false;
        for (size_t frame = 0; frame < 600; ++frame) {
            const auto plan = harness.frameAtFps(60.0, false, false);
            if (harness.scheduler.snapshot().rampEvaluationActive &&
                    !plan.empty()) {
                harness.scheduler.reportGeneratedFrameDelivery({
                    .requested = plan.size(),
                    .acceptedForPresentation = 0,
                });
                reportedPressure = true;
            } else {
                harness.scheduler.reportGeneratedFrameDelivery({
                    .requested = plan.size(),
                    .acceptedForPresentation = plan.size(),
                });
            }
            if (reportedPressure && harness.diagnostics.contains("ramp-result"))
                break;
        }
        const auto* result = harness.diagnostics.last("ramp-result");
        require(reportedPressure && result && !result->accepted,
            "persistent compositor admission loss did not reject the ramp");
        require(harness.scheduler.snapshot().validatedGenerationLimit == 0,
            "persistent delivery loss was retained as a validated multiplier");
    }

    void testEscalationClosesNinetyFivePercentTargetGap() {
        Harness harness(120, 3, false,
            AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(58.0, 10s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 2,
            "a 116 FPS 2x ceiling was incorrectly accepted for a 120 FPS target");
        const auto* higherProbe = harness.diagnostics.last("ramp-result");
        require(higherProbe && higherProbe->testedLimit == 2 &&
                higherProbe->accepted,
            "the scheduler did not validate available 3x headroom near target");
    }

    void testNearTargetRungDoesNotProbeHigherMultiplier() {
        constexpr uint32_t targetFps = 120;
        for (size_t higherMultiplier = 2; higherMultiplier <= 5;
                ++higherMultiplier) {
            const double lowerRungBaseFps =
                static_cast<double>(targetFps) /
                static_cast<double>(higherMultiplier - 1);
            Harness nearTarget(targetFps, higherMultiplier, false,
                AdaptiveRecoveryPolicy::OrderedSdr, false, 2s, targetFps,
                false);
            nearTarget.start();
            nearTarget.runAtFps(lowerRungBaseFps * 0.995, 12s);
            require(nearTarget.scheduler.snapshot().validatedGenerationLimit ==
                    higherMultiplier - 2 &&
                    !nearTarget.scheduler.snapshot().rampEvaluationActive,
                "near-target Adaptive rung probed a higher multiplier at " +
                    std::to_string(higherMultiplier) + "x");

            Harness meaningfulDeficit(targetFps, higherMultiplier, false,
                AdaptiveRecoveryPolicy::OrderedSdr, false, 2s, targetFps,
                false);
            meaningfulDeficit.start();
            meaningfulDeficit.runAtFps(lowerRungBaseFps * 0.97, 20s);
            require(meaningfulDeficit.scheduler.snapshot().
                    validatedGenerationLimit == higherMultiplier - 1,
                "meaningful target deficit could not validate " +
                    std::to_string(higherMultiplier) + "x");
        }
    }

    void testMultiplierCeilingDeficitIsReportedOnce() {
        Harness harness(120, 2, false,
            AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(55.0, 12s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "the maximum configured 2x policy was not retained");
        require(harness.diagnostics.count("target-constrained") == 1,
            "a sustained multiplier-ceiling deficit was not reported exactly once");
        const auto* constrained =
            harness.diagnostics.last("target-constrained");
        require(constrained && constrained->testedLimit == 2,
            "the target-constrained diagnostic lost the configured multiplier");
    }

    void testFourXPlanUsesEvenInterpolationTimestamps() {
        Harness harness(120, 4);
        harness.start();
        const auto timestamps = harness.runAtFps(30.0, 15s);
        requireValidTimestamps(timestamps, 3);
        require(timestamps.size() == 3,
            "30 FPS toward 120 FPS did not settle at the 4x ceiling");
        requireNear(timestamps[0], 0.25F, 0.0001F,
            "first 4x interpolation timestamp changed");
        requireNear(timestamps[1], 0.50F, 0.0001F,
            "second 4x interpolation timestamp changed");
        requireNear(timestamps[2], 0.75F, 0.0001F,
            "third 4x interpolation timestamp changed");
    }

    void testFiveXPlanUsesEvenInterpolationTimestamps() {
        Harness harness(120, 5);
        harness.start();
        harness.runAtFps(24.0, 20s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 4,
            "24 FPS toward 120 FPS did not validate the 5x ceiling");
        AdaptiveFramePlan fullPlan;
        for (size_t frame = 0; frame < 120; ++frame) {
            const auto timestamps = harness.frameAtFps(24.0);
            if (timestamps.size() == 4) {
                fullPlan = timestamps;
                break;
            }
        }
        requireValidTimestamps(fullPlan, 4);
        require(fullPlan.size() == 4,
            "24 FPS toward 120 FPS did not schedule a 5x frame plan");
        requireNear(fullPlan[0], 0.20F, 0.0001F,
            "first 5x interpolation timestamp changed");
        requireNear(fullPlan[1], 0.40F, 0.0001F,
            "second 5x interpolation timestamp changed");
        requireNear(fullPlan[2], 0.60F, 0.0001F,
            "third 5x interpolation timestamp changed");
        requireNear(fullPlan[3], 0.80F, 0.0001F,
            "fourth 5x interpolation timestamp changed");
    }

    void testSchedulerCannotReduceAboveTargetCadence() {
        Harness harness(120, 4);
        harness.start();
        const auto timestamps = harness.runAtFps(144.0, 6s);
        require(timestamps.empty(),
            "scheduler generated frames when real cadence exceeded target");
        require(harness.scheduler.snapshot().validatedGenerationLimit == 0,
            "above-target cadence raised the validated generation level");
        require(!harness.scheduler.snapshot().targetOutputClockActive,
            "above-target cadence retained fractional target-clock debt");
    }

    void testAcquireBackoffDoesNotAdvancePolicy() {
        Harness harness(120, 3);
        harness.start();
        harness.runAtFps(60.0, 7s);
        const auto before = harness.scheduler.snapshot();
        for (size_t i = 0; i < 120; ++i) {
            const auto timestamps = harness.frameAtFps(60.0, true);
            require(timestamps.size() == 1,
                "acquire backoff must perform exactly one availability probe");
            requireNear(timestamps.front(), 0.5F, 0.0001F,
                "acquire-backoff probe timestamp changed");
        }
        const auto after = harness.scheduler.snapshot();
        require(after.generationLimit == before.generationLimit,
            "acquire backoff advanced generation policy");
        require(after.validatedGenerationLimit ==
                before.validatedGenerationLimit,
            "acquire backoff changed the validated level");
        require(!after.targetOutputClockActive,
            "acquire backoff retained a stale fractional target phase");
    }

    void testValidatedTwoXUsesCommonCadenceStallPolicy() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(45.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: 2x was not validated");

        const auto hitchPlan = harness.frame(200ms);
        require(hitchPlan.empty(),
            "2x cadence stall generated from stale temporal history");
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.discontinuityRecoveryActive &&
                snapshot.generationLimit == 0,
            "2x cadence stall bypassed the common recovery policy");
    }

    // On the Gamescope HDR transport a long gap is ambiguous: it can be a
    // menu/focus transition, a colour-pipeline transition, or compositor
    // admission pressure. Do not resume generated work until cadence is proven.
    void testHdrLongHitchUsesConservativeDiscontinuityRecovery() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(45.0, 7s);
        const auto hitchPlan = harness.frame(400ms);
        require(hitchPlan.empty(),
            "long hitch unexpectedly generated a frame");
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.discontinuityRecoveryActive,
            "long hitch bypassed menu/focus discontinuity recovery");
        require(snapshot.generationLimit == 0,
            "long hitch retained generated load during stabilization");
    }

    void testRecoveredCadenceRestoresValidatedLevel() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(45.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: 2x was not validated");
        harness.frame(400ms);
        require(harness.scheduler.discontinuityRecoveryActive(),
            "precondition failed: long hitch did not start recovery");

        harness.runAtFps(45.0, 3s);
        const auto snapshot = harness.scheduler.snapshot();
        require(!snapshot.discontinuityRecoveryActive,
            "healthy cadence did not complete discontinuity recovery");
        require(snapshot.validatedGenerationLimit == 1,
            "healthy cadence did not restore the proven 2x level");
        require(harness.frameAtFps(45.0).size() == 1,
            "restored 2x policy did not resume generation");
    }

    void testDiscontinuityRecoveryTimesOutToFreshRamp() {
        Harness harness(90, 2);
        harness.start();
        harness.runAtFps(45.0, 7s);
        harness.frame(400ms);
        require(harness.scheduler.discontinuityRecoveryActive(),
            "precondition failed: long hitch did not start recovery");

        for (size_t frame = 0;
                frame < 160 &&
                    !harness.diagnostics.contains("discontinuity-complete");
                ++frame) {
            harness.frameAtFps(20.0);
        }
        const auto* completion = harness.diagnostics.last(
            "discontinuity-complete"
        );
        require(completion && completion->reason == "timeout-ramp-from-zero",
            "unrecovered cadence did not take the bounded timeout path");
        const auto snapshot = harness.scheduler.snapshot();
        require(!snapshot.discontinuityRecoveryActive,
            "expired discontinuity recovery remained active");
        require(snapshot.generationLimit == 0,
            "expired discontinuity recovery retained stale generated load");
    }

    void testSustainedCadenceDropRebasesWithoutMenuRecovery() {
        Harness harness(120, 3);
        harness.start();
        harness.runAtFps(60.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: 2x was not validated");

        harness.frameAtFps(30.0);
        harness.frameAtFps(30.0);
        harness.frameAtFps(30.0);
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.phase == AdaptiveSchedulerPhase::Stabilizing,
            "sustained gameplay cadence drop did not rebase through stabilization");
        require(!snapshot.discontinuityRecoveryActive,
            "ordinary gameplay cadence drop was mistaken for a menu discontinuity");
        require(snapshot.generationLimit == 0,
            "cadence rebase retained load before measuring the new scene");
    }

    void testSdrLongHitchRefreshesHistoryWithoutDroppingValidatedLevel() {
        // Ordered FIFO delivery makes an SDR hitch a temporal-history problem,
        // not evidence that the previously validated multiplier is unsafe.
        Harness harness(90, 2, false, AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(45.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: SDR 2x was not validated");

        require(harness.frame(400ms).empty(),
            "SDR cadence refresh generated from stale history");
        auto snapshot = harness.scheduler.snapshot();
        require(!snapshot.discontinuityRecoveryActive,
            "ordinary SDR hitch entered HDR-style discontinuity recovery");
        require(snapshot.validatedGenerationLimit == 1,
            "ordinary SDR hitch discarded the validated 2x level");
        require(snapshot.historyWarmupRemaining == 2,
            "ordinary SDR hitch did not request the short history refresh");
        const auto* refresh = harness.diagnostics.last("cadence-refresh");
        require(refresh && refresh->reason == "cadence-stall" &&
                refresh->previousLimit == 1 && refresh->testedLimit == 2,
            "SDR cadence refresh was not reported accurately");

        harness.now += 22ms;
        harness.scheduler.consumeHistoryWarmupFrame(harness.now);
        harness.now += 22ms;
        harness.scheduler.consumeHistoryWarmupFrame(harness.now);
        require(harness.frameAtFps(45.0).empty(),
            "SDR resumed before recovered cadence was confirmed");
        require(harness.frameAtFps(45.0).empty(),
            "SDR resumed before three healthy cadence samples");
        const auto thirdResumedPlan = harness.frameAtFps(45.0);
        const auto fourthResumedPlan = harness.frameAtFps(45.0);
        require(thirdResumedPlan.size() == 1 || fourthResumedPlan.size() == 1,
            "SDR did not resume its validated 2x level after confirmed recovery");
    }

    void testUnconfirmedCadenceDropRetainsSlowSamples() {
        for (const auto recovery : {AdaptiveRecoveryPolicy::OrderedSdr,
                AdaptiveRecoveryPolicy::ConservativeHdr}) {
            Harness harness(150, 3, false, recovery);
            harness.start();
            harness.runAtFps(75.0, 7s);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
                "precondition failed: 75-to-150 generation was not validated");

            // Hold the old baseline while two slow samples could still become
            // a three-frame discontinuity. Once that candidate is rejected,
            // those samples remain part of the real source cadence.
            harness.frame(40ms);
            harness.frame(40ms);
            requireNear(harness.scheduler.snapshot().smoothedBaseFps,
                75.0F, 0.01F, "unconfirmed drop changed its comparison baseline");
            harness.frameAtFps(75.0);
            const auto measured = harness.scheduler.snapshot().smoothedBaseFps;
            require(measured > 40.0 && measured < 55.0,
                "rejected cadence drop discarded its slow source samples");
            require(!harness.scheduler.historyWarmupActive(),
                "two slow frames triggered discontinuity recovery");

            // Pending observations cannot cross a timing reset.
            harness.frame(60ms);
            harness.scheduler.resetTiming(harness.now);
            harness.frame(20ms);
            requireNear(harness.scheduler.snapshot().smoothedBaseFps,
                50.0F, 0.01F, "timing reset inherited pending slow samples");

            harness.frame(60ms);
            harness.frame(20ms, true);
            harness.frame(20ms);
            requireNear(harness.scheduler.snapshot().smoothedBaseFps,
                50.0F, 0.01F, "acquire backoff inherited pending slow samples");
        }
    }

    void testBurstySourceCadenceDoesNotLockOntoFastSamples() {
        for (const auto recovery : {AdaptiveRecoveryPolicy::OrderedSdr,
                AdaptiveRecoveryPolicy::ConservativeHdr}) {
            for (const bool automaticCap : {false, true}) {
                for (const bool stableCadence : {false, true}) {
                    Harness harness(150, 3, stableCadence, recovery, false, 2s,
                        240, true, automaticCap);
                    harness.start();
                    harness.runAtFps(75.0, 12s);
                    require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
                        "precondition failed: burst trace had no proven generation");

                    // A 50 FPS source alternates 8/32 ms. The slow half alone is
                    // not a sustained drop. Previously it was discarded forever,
                    // reporting 125 FPS and suppressing most generated work. The
                    // capped variant uses 14/30 ms: both intervals respect the
                    // reporter's automatic 75 FPS cap, but previously only the
                    // 14 ms half contributed to the estimate.
                    size_t outputs = 0;
                    for (size_t frame = 0; frame < 1200; ++frame) {
                        const auto shortInterval = automaticCap ? 14ms : 8ms;
                        const auto longInterval = automaticCap ? 30ms : 32ms;
                        const auto plan = harness.frame(
                            frame % 2 ? longInterval : shortInterval, false, false);
                        requireValidTimestamps(plan, 2);
                        require(!harness.scheduler.historyWarmupActive(),
                            "alternating sub-stall intervals restarted history");
                        harness.scheduler.reportGeneratedFrameDelivery(
                            {plan.size(), plan.size()});
                        if (frame >= 1000)
                            outputs += 1 + plan.size();
                    }
                    const auto snapshot = harness.scheduler.snapshot();
                    require(snapshot.smoothedBaseFps > 40.0 &&
                            snapshot.smoothedBaseFps < 60.0,
                        "bursty source cadence locked onto only the fast samples");
                    require(outputs >= 540 && outputs <= 600,
                        "bursty source lost useful generation or exceeded its ceiling: outputs=" +
                            std::to_string(outputs) + ", limit=" +
                            std::to_string(snapshot.validatedGenerationLimit) +
                            ", recovery=" + std::to_string(static_cast<int>(recovery)) +
                            ", cap=" + std::to_string(automaticCap) +
                            ", smooth=" + std::to_string(stableCadence));
                    require(harness.diagnostics.count("cadence-refresh") == 0,
                        "bursty source was mistaken for a sustained cadence drop");
                }
            }
        }
    }

    void testHistoryWarmupUsesPresentStartDespitePrivateWork() {
        for (const bool smooth : {false, true}) {
            Harness harness(120, 3, smooth, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            harness.runAtFps(60.0, 12s);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
                "precondition failed: recovery needs a validated 2x baseline");
            const auto refreshes = harness.diagnostics.count("cadence-refresh");
            harness.scheduler.ensureHistoryWarmup(3, true);
            const auto period = std::chrono::nanoseconds{16'666'667};
            auto nextPresent = harness.now;
            size_t generated = 0;
            for (size_t frame = 0; frame < 300; ++frame) {
                nextPresent += period;
                const auto presentStarted = nextPresent;
                harness.now = presentStarted;
                AdaptiveFramePlan plan;
                if (!harness.scheduler.historyWarmupActive())
                    plan = harness.scheduler.planFrame(presentStarted, false);
                harness.scheduler.reportGeneratedFrameDelivery({
                    .requested = plan.size(),
                    .acceptedForPresentation = plan.size(),
                });
                // Completion would seed ~214 FPS from a steady 60-FPS source
                // and restart history every five frames. Keep the entry clock.
                harness.now += 12ms;
                if (harness.scheduler.historyWarmupActive())
                    harness.scheduler.consumeHistoryWarmupFrame(presentStarted);
                generated += plan.size();
            }
            require(harness.diagnostics.count("cadence-refresh") == refreshes,
                "private history work caused a false cadence-drop loop");
            require(generated >= 295 && generated <= 300,
                "steady source did not promptly resume full 2x delivery");
            require(std::abs(harness.scheduler.snapshot().smoothedBaseFps - 60.0) < 0.01,
                "post-warmup cadence included a partial application frame");
        }
    }

    void testSdrCadenceDropRefreshesHistoryWithoutFullStabilization() {
        Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(60.0, 7s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: SDR 2x was not validated");

        harness.frameAtFps(30.0);
        harness.frameAtFps(30.0);
        harness.frameAtFps(30.0);
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.phase == AdaptiveSchedulerPhase::HistoryWarmup,
            "SDR cadence drop did not use a short history refresh");
        require(snapshot.validatedGenerationLimit == 1,
            "SDR cadence drop discarded the validated multiplier");
        require(!snapshot.discontinuityRecoveryActive,
            "SDR cadence drop entered discontinuity recovery");
        const auto* refresh = harness.diagnostics.last("cadence-refresh");
        require(refresh && refresh->reason == "cadence-drop",
            "SDR cadence-drop refresh was not observable");
    }

    void testSdrSustainedHardStallDoesNotRestartHistoryRefresh() {
        Harness harness(120, 2, true, AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(60.0, 12s);
        require(harness.scheduler.snapshot().phase ==
                    AdaptiveSchedulerPhase::StableCadence &&
                harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: SDR Smooth Cadence 2x was not accepted");

        // A hard interval starts the short SDR refresh, then the following real
        // frames remain too slow for generation. They must remain
        // native/history-only rather than scheduling another two-frame refresh
        // indefinitely.
        require(harness.frame(150ms).empty(),
            "first SDR stall generated from stale temporal history");
        require(harness.frame(150ms).empty(),
            "consecutive SDR stall bypassed history recovery");
        for (size_t frame = 0; frame < 2; ++frame) {
            harness.now += 150ms;
            harness.scheduler.consumeHistoryWarmupFrame(harness.now);
        }
        for (size_t frame = 0; frame < 8; ++frame) {
            require(harness.frame(150ms).empty(),
                "sustained hard SDR stall generated output");
        }
        require(harness.diagnostics.count("cadence-refresh") == 1,
            "sustained hard SDR stall restarted the history refresh");
        require(!harness.scheduler.historyWarmupActive(),
            "sustained hard SDR stall left history warm-up active");

        // Hovering around the old 10-FPS boundary must neither restart the
        // refresh nor count as a confirmed recovery. This is the remaining
        // boundary chatter that remains after the refresh-loop fix.
        for (size_t frame = 0; frame < 4; ++frame) {
            require(harness.frame(90ms).empty(),
                "near-boundary SDR cadence resumed generation");
            require(harness.frame(110ms).empty(),
                "near-boundary SDR cadence generated output");
        }
        require(harness.diagnostics.count("cadence-refresh") == 1,
            "near-boundary SDR cadence restarted the history refresh");

        require(harness.frameAtFps(60.0).empty(),
            "SDR resumed on the first healthy recovery sample");
        require(harness.frameAtFps(60.0).empty(),
            "SDR resumed before recovery hysteresis completed");
        const auto thirdRecoveredPlan = harness.frameAtFps(60.0);
        const auto fourthRecoveredPlan = harness.frameAtFps(60.0);
        require(thirdRecoveredPlan.size() == 1 ||
                fourthRecoveredPlan.size() == 1,
            "SDR did not resume its retained 2x level after confirmed recovery");
    }

    void testImpossibleFastBurstDoesNotCorruptCadence() {
        Harness harness(120, 3);
        harness.start();
        harness.runAtFps(60.0, 7s);
        const auto before = harness.scheduler.snapshot();
        for (size_t i = 0; i < 30; ++i)
            require(harness.frame(1ms).empty(),
                "impossible fast-present burst generated interpolation work");
        harness.frameAtFps(60.0);
        const auto after = harness.scheduler.snapshot();
        require(after.validatedGenerationLimit ==
                before.validatedGenerationLimit,
            "fast-present burst corrupted the proven generation level");
        require(after.smoothedBaseFps < 80.0,
            "fast-present burst polluted the gameplay cadence estimate");
        require(harness.diagnostics.contains("fast-burst-complete"),
            "fast-present burst completion was not observable");
    }

    void testRejectedFirstProbeEntersBoundedRearm() {
        Harness harness(180, 2);
        harness.start();
        for (size_t frame = 0;
                frame < 600 &&
                    !harness.scheduler.snapshot().rampEvaluationActive;
                ++frame) {
            harness.frameAtFps(60.0);
        }
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "precondition failed: initial multiplier probe did not begin");
        // 34 FPS is slow enough to make 2x counterproductive against the
        // 60 FPS baseline, but not slow enough to trip the separate 2x raw
        // cadence-discontinuity detector before the one-second probe ends.
        harness.runAtFps(34.0, 2s);
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.rearmRequired,
            "harmful first multiplier probe did not enter rearm cooldown");
        require(snapshot.validatedGenerationLimit == 0,
            "rejected first probe was incorrectly treated as validated");
        const auto* result = harness.diagnostics.last("ramp-result");
        require(result && !result->accepted,
            "rejected probe result was not emitted deterministically");
    }

    void testRejectedFirstProbeBackoffSurvivesFocusReturns() {
        for (const bool confirmedReturn : {false, true}) {
            Harness harness(180, 2);
            harness.start();
            const auto reachProbe = [&] {
                for (size_t frame = 0; frame < 6000; ++frame) {
                    harness.deliveredFrameAtFps(60.0);
                    if (harness.scheduler.snapshot().rampEvaluationActive)
                        return true;
                }
                return false;
            };
            const auto rejectProbe = [&] {
                require(reachProbe(), "first-rung retry did not become eligible");
                while (harness.scheduler.snapshot().rampEvaluationActive)
                    harness.deliveredFrameAtFps(34.0);
                require(harness.scheduler.snapshot().rearmRequired &&
                        harness.scheduler.validatedGenerationLimit() == 0,
                    "harmful first-rung trial was not rejected");
            };

            rejectProbe();
            require(!harness.scheduler.refreshHigherLoadRetry(harness.now),
                "VRR change discarded the rejected native-to-2x safety cooldown");
            const auto ramps = harness.diagnostics.count("ramp");
            harness.now += 500ms;
            harness.scheduler.resumeAfterExternalInterruption(
                harness.now, confirmedReturn
            );
            for (size_t frame = 0; frame < 360; ++frame) {
                harness.deliveredFrameAtFps(60.0);
                require(harness.scheduler.snapshot().rearmRequired &&
                        harness.diagnostics.count("ramp") == ramps,
                    "menu return bypassed a rejected first-rung cooldown");
            }
            rejectProbe();
            const auto* second = harness.diagnostics.last("adaptive-rearm-scheduled");
            require(second && second->previousLimit == 2 && second->duration == 30s,
                "menu return reset first-rung failure escalation");

            harness.now += 120s;
            harness.scheduler.resumeAfterExternalInterruption(
                harness.now, confirmedReturn
            );
            rejectProbe();
            const auto* third = harness.diagnostics.last("adaptive-rearm-scheduled");
            require(third && third->previousLimit == 3 && third->duration == 60s,
                "elapsed menu cooldown erased first-rung failure history");

            require(reachProbe(), "failed first rung never retried after its cooldown");
            while (harness.scheduler.snapshot().rampEvaluationActive)
                harness.deliveredFrameAtFps(58.0);
            require(harness.scheduler.validatedGenerationLimit() == 1,
                "first-rung backoff prevented a newly beneficial workload");
        }
    }

    void testInterruptedProbeRearmsWithoutFailurePenalty() {
        Harness harness(180, 3);
        harness.start();
        for (size_t frame = 0;
                frame < 600 &&
                    !harness.scheduler.snapshot().rampEvaluationActive;
                ++frame) {
            harness.frameAtFps(60.0);
        }
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "precondition failed: multiplier probe did not begin");

        harness.frame(400ms);
        auto snapshot = harness.scheduler.snapshot();
        require(snapshot.rearmRequired,
            "interrupted probe did not enter bounded rearm");
        const auto* scheduled = harness.diagnostics.last(
            "adaptive-rearm-scheduled"
        );
        require(scheduled && scheduled->reason == "probe-interrupted",
            "interrupted probe was recorded as a throughput rejection");

        harness.runAtFps(60.0, 4s);
        snapshot = harness.scheduler.snapshot();
        require(!snapshot.rearmRequired,
            "stable cadence did not rearm an interrupted probe promptly");
        const auto* ready = harness.diagnostics.last("adaptive-rearm-ready");
        require(ready && ready->reason == "probe-interrupted",
            "interrupted probe rearm decision was not observable");
    }

    void testRejectedFirstProbeRebasesAfterPersistentNativeDeficit() {
        Harness harness(120, 3);
        harness.start();
        for (size_t frame = 0;
                frame < 600 &&
                    !harness.scheduler.snapshot().rampEvaluationActive;
                ++frame) {
            harness.frameAtFps(100.0);
        }
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "precondition failed: initial multiplier probe did not begin");

        harness.runAtFps(60.0, 2s);
        require(harness.scheduler.snapshot().rearmRequired,
            "harmful first probe did not enter rearm cooldown");

        harness.runAtFps(75.0, 20s);
        const auto snapshot = harness.scheduler.snapshot();
        require(!snapshot.rearmRequired,
            "stable lower gameplay cadence remained permanently native-only");
        require(snapshot.validatedGenerationLimit >= 1,
            "stable lower gameplay cadence did not retry useful generation");
        require(harness.diagnostics.contains("adaptive-rearm-ready"),
            "lower gameplay baseline rearm was not observable");
    }

    void testCounterproductiveFirstStepNeverEscalates() {
        Harness harness(180, 3);
        harness.start();
        for (size_t frame = 0;
                frame < 600 &&
                    !harness.scheduler.snapshot().rampEvaluationActive;
                ++frame) {
            harness.frameAtFps(60.0);
        }
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "precondition failed: initial multiplier probe did not begin");

        harness.runAtFps(31.0, 3s);
        const auto* result = harness.diagnostics.last("ramp-result");
        require(result && !result->accepted &&
                result->reason == "unpaid-real-frame-cost",
            "counterproductive first workload was not rejected by the common rule");
        require(harness.scheduler.snapshot().validatedGenerationLimit == 0 &&
                harness.scheduler.snapshot().rearmRequired,
            "rejected first workload escalated past the proven native level");
    }

    void testRejectedHigherLevelRetainsProvenLoadAndBacksOff() {
        Harness harness(180, 3);
        harness.start();
        for (size_t frame = 0;
                frame < 900;
                ++frame) {
            harness.frameAtFps(60.0);
            const auto snapshot = harness.scheduler.snapshot();
            if (snapshot.rampEvaluationActive &&
                    snapshot.generationLimit == 2 &&
                    snapshot.validatedGenerationLimit == 1) {
                break;
            }
        }
        auto snapshot = harness.scheduler.snapshot();
        require(snapshot.rampEvaluationActive &&
                snapshot.generationLimit == 2 &&
                snapshot.validatedGenerationLimit == 1,
            "precondition failed: higher-level probe did not begin from proven 2x");

        harness.runAtFps(35.0, 2s);
        snapshot = harness.scheduler.snapshot();
        require(!snapshot.rampEvaluationActive,
            "counterproductive higher-level probe did not finish");
        require(snapshot.validatedGenerationLimit == 1,
            "rejected higher-level probe discarded the proven 2x load");
        const auto* backoff = harness.diagnostics.last("ramp-backoff");
        require(backoff && backoff->testedLimit == 2 &&
                backoff->previousLimit == 1,
            "higher-level rejection did not schedule first bounded retry delay");
    }

    void testOrderedSdrRejectsUnpaidHigherLevelBelowTarget() {
        Harness harness(
            120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();

        while (!harness.scheduler.snapshot().rampEvaluationActive)
            harness.frameAtFps(60.0);
        while (harness.scheduler.snapshot().rampEvaluationActive)
            harness.frameAtFps(40.0);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: useful ordered-SDR 2x level was not accepted");

        while (!harness.scheduler.snapshot().rampEvaluationActive)
            harness.frameAtFps(31.2726);
        require(harness.scheduler.snapshot().generationLimit == 2 &&
                harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "precondition failed: ordered-SDR 3x probe did not begin");

        while (harness.scheduler.snapshot().rampEvaluationActive)
            harness.frameAtFps(22.5732);

        const auto snapshot = harness.scheduler.snapshot();
        const auto* result = harness.diagnostics.last("ramp-result");
        require(result && !result->accepted &&
                result->previousLimit == 1 && result->testedLimit == 2,
            "ordered SDR accepted displayed gain smaller than its real-frame cost");
        require(result->reason == "unpaid-real-frame-cost" &&
                snapshot.validatedGenerationLimit == 1,
            "rejected 3x workload did not retain the proven 2x level");
    }

    void testFirstRungReachingTargetAcceptsNearTie() {
        // Death Stranding at a 120 FPS target ran 97 FPS natively. Its 2x
        // trial delivered 120 FPS at 74 real FPS: 22.7 more outputs for 23.2
        // fewer real frames. A first rung that delivers the target is kept
        // within 2% of target; costlier trades and trials that miss the
        // target still return to native.
        const auto trial = [](const double trialFps,
                const bool fractionalAutomatic = true,
                const bool stableCadence = false,
                const bool steady = false, const double nativeFps = 97.0) {
            Harness harness(120, 3, stableCadence, AdaptiveRecoveryPolicy::OrderedSdr,
                false, ls::dynamicCadenceProbeIntervalDuration(
                    ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds),
                std::nullopt, true, steady, false, fractionalAutomatic);
            harness.start();
            while (!harness.scheduler.snapshot().rampEvaluationActive)
                harness.frameAtFps(nativeFps);
            require(harness.scheduler.snapshot().generationLimit == 1,
                "precondition failed: the first generated rung did not start");
            while (harness.scheduler.snapshot().rampEvaluationActive)
                harness.frameAtFps(trialFps);
            const auto* result = harness.diagnostics.last("ramp-result");
            require(result && result->testedLimit == 1,
                "the first generated rung was not evaluated");
            return std::pair{result->accepted,
                harness.scheduler.snapshot().validatedGenerationLimit};
        };
        const auto [nearTie, nearTieLimit] = trial(74.0);
        require(nearTie && nearTieLimit == 1,
            "a first rung that delivered the target lost on a near tie");
        // 97 -> 70 costs 27 real FPS for 23 outputs: beyond the tolerance.
        const auto [costly, costlyLimit] = trial(70.0);
        require(!costly && costlyLimit == 0,
            "a first rung costing more than the tolerance was accepted");
        // 97 -> 55 delivers 110 FPS, short of the target.
        const auto [short_, shortLimit] = trial(55.0);
        require(!short_ && shortLimit == 0,
            "a first rung that missed the target was accepted");
        // Only Fractional Automatic presents native output instead; Steady
        // and explicit priorities keep the exact real-frame comparison.
        for (const bool stableCadence : {false, true}) {
            const auto [kept, keptLimit] = trial(74.0, false, stableCadence);
            require(!kept && keptLimit == 0,
                "the near tie changed a profile without native presentation");
            // Steady at 91 native FPS: 2x at its 60 FPS cap gains 29 outputs
            // for 31 real frames, inside the tolerance but still rejected.
            const auto [steady, steadyLimit] = trial(60.0, false, stableCadence,
                true, 91.0);
            require(!steady && steadyLimit == 0,
                "the near tie changed Steady's first rung");
        }
    }

    void testFirstRungCountsRealFramesPlannedAlone() {
        // The presentation owner reports a real frame planned alone through
        // reportNativeFramePresented(), not as an empty generated delivery.
        // A Fractional 2x trial from 97 to 74 real FPS presents about two in
        // five real frames that way. Ryse: Son of Rome's 24 Nov trials never
        // completed their target sample, so the near tie could not apply
        // and the game stayed native through 15- and 30-second cooldowns.
        const auto trial = [](const double trialFps, const bool production) {
            Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                false, ls::dynamicCadenceProbeIntervalDuration(
                    ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds),
                std::nullopt, true, false, false, true);
            harness.start();
            while (!harness.scheduler.snapshot().rampEvaluationActive)
                harness.frameAtFps(97.0);
            size_t planned = 0;
            size_t alone = 0;
            while (harness.scheduler.snapshot().rampEvaluationActive) {
                const auto plan = harness.frameAtFps(trialFps, false,
                    !production);
                planned++;
                if (!production)
                    continue;
                if (plan.empty()) {
                    alone++;
                    harness.scheduler.reportNativeFramePresented();
                } else {
                    harness.scheduler.reportGeneratedFrameDelivery({
                        plan.size(), plan.size(),
                    });
                }
            }
            require(!production || alone * 5 >= planned,
                "precondition failed: the trial planned no real frame alone");
            const auto* result = harness.diagnostics.last("ramp-result");
            require(result && result->testedLimit == 1,
                "the first generated rung was not evaluated");
            return result->accepted;
        };
        require(trial(74.0, true) && trial(74.0, false),
            "real frames planned alone kept a Fractional trial incomplete");
        require(!trial(70.0, true),
            "counting real frames planned alone accepted a costlier trial");
    }

    void testHigherPromotionPrefersMeasuredTarget() {
        for (const uint32_t target : {60U, 120U, 144U, 240U}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                for (const bool smooth : {false, true}) {
                    for (const auto policy : {AdaptiveRecoveryPolicy::OrderedSdr,
                            AdaptiveRecoveryPolicy::ConservativeHdr}) {
                        Harness harness(target, multiplier, smooth, policy,
                            false, 2s, target, false);
                        harness.start();
                        const double baseline = static_cast<double>(target) * 0.96 /
                            static_cast<double>(multiplier - 1);
                        harness.runAtFps(baseline, 4s);
                        harness.scheduler.restoreGenerationLimit(harness.now,
                            multiplier - 2, "target-test-lower-rung");
                        for (size_t frame = 0; frame < 1500 &&
                                !harness.scheduler.snapshot().rampEvaluationActive; ++frame)
                            harness.frameAtFps(baseline);
                        require(harness.scheduler.snapshot().rampEvaluationActive &&
                                harness.scheduler.snapshot().generationLimit == multiplier - 1,
                            "target fixture did not begin its adjacent higher trial");
                        const double pacedFps = static_cast<double>(target) /
                            static_cast<double>(multiplier);
                        for (size_t frame = 0; frame < 300 &&
                                harness.scheduler.snapshot().rampEvaluationActive; ++frame)
                            harness.frameAtFps(pacedFps);
                        require(harness.scheduler.validatedGenerationLimit() == multiplier - 1,
                            "delivered target was rejected: target=" + std::to_string(target) +
                                " multiplier=" + std::to_string(multiplier) +
                                " smooth=" + std::to_string(smooth) +
                                " policy=" + std::to_string(static_cast<int>(policy)));
                        const auto ramps = harness.diagnostics.count("ramp");
                        harness.runAtFps(pacedFps, 4s);
                        require(harness.scheduler.validatedGenerationLimit() == multiplier - 1 &&
                                harness.diagnostics.count("ramp") == ramps,
                            "target delivery failed to retain its lowest sufficient workload");
                    }
                }
            }
        }
    }

    void testTargetPreferenceRequiresWholeTrialDelivery() {
        for (const size_t failure : {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U}) {
            Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, false);
            harness.start();
            const double baseline = failure == 4 ? 58.0 : 56.0;
            harness.runAtFps(baseline, 4s);
            harness.scheduler.restoreGenerationLimit(harness.now, 1,
                "target-evidence-lower-rung");
            for (size_t frame = 0; frame < 1200 &&
                    !harness.scheduler.snapshot().rampEvaluationActive; ++frame)
                harness.frameAtFps(baseline);
            require(harness.scheduler.snapshot().rampEvaluationActive,
                "target evidence fixture never started its 3x trial");
            const auto started = harness.now;
            for (size_t frame = 0; frame < 150 &&
                    harness.scheduler.snapshot().rampEvaluationActive; ++frame) {
                if (frame == 20 && failure == 5)
                    harness.frame(1ms, false, false); // Production omits empty-plan delivery reports.
                if (frame == 20 && failure == 6)
                    harness.scheduler.resetTiming(harness.now);
                if (frame == 20 && failure == 7)
                    harness.frameAtFps(40.0, true, false); // Bypassed generated acquisition.
                const double fps = failure == 2
                    ? (harness.now - started < 800ms ? 35.0 : 42.0)
                    : failure == 3 ? 38.0
                    : failure == 4 ? (harness.now - started < 900ms ? 39.0 : 40.0)
                    : 40.0;
                const auto plan = harness.frameAtFps(fps, false, false);
                if (failure == 0 && frame == 3)
                    continue; // Missing observation, even though the projection reaches 120.
                harness.scheduler.reportGeneratedFrameDelivery({plan.size(),
                    failure == 1 && frame == 3 && !plan.empty()
                        ? plan.size() - 1 : plan.size()});
            }
            const auto* result = harness.diagnostics.last("ramp-result");
            require(result && !result->accepted &&
                    result->reason == "unpaid-real-frame-cost" &&
                    harness.scheduler.validatedGenerationLimit() == 1,
                "incomplete delivery, a fast tail, a target deficit, or an unpaid measured margin bypassed the cost guard");
        }
    }

    void testAdaptiveHigherLoadNeedsMeaningfulNetGain() {
        for (const auto [probeFps, shouldAccept] : {
                std::pair{30.0, false}, std::pair{32.0, true}}) {
            Harness harness(
                120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, false
            );
            harness.start();
            for (size_t frame = 0; frame < 900 &&
                    !harness.scheduler.snapshot().rampEvaluationActive;
                    ++frame)
                harness.frameAtFps(60.0);
            require(harness.scheduler.snapshot().rampEvaluationActive,
                "precondition failed: 2x probe did not begin");
            while (harness.scheduler.snapshot().rampEvaluationActive)
                harness.frameAtFps(40.0);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
                "precondition failed: 40 FPS 2x load was not validated");

            for (size_t frame = 0; frame < 900 &&
                    !harness.scheduler.snapshot().rampEvaluationActive;
                    ++frame)
                harness.frameAtFps(40.0);
            require(harness.scheduler.snapshot().rampEvaluationActive &&
                    harness.scheduler.snapshot().generationLimit == 2,
                "precondition failed: 3x probe did not begin");
            while (harness.scheduler.snapshot().rampEvaluationActive)
                harness.frameAtFps(probeFps);

            const auto* result = harness.diagnostics.last("ramp-result");
            require(result && result->accepted == shouldAccept &&
                    harness.scheduler.snapshot().validatedGenerationLimit ==
                        (shouldAccept ? 2u : 1u),
                "3x workload decision did not distinguish a marginal "
                "40-to-30 FPS trade from a useful 40-to-32 FPS trade");
        }
    }

    void testConfirmedFocusReturnRetainsProvenLevel() {
        for (const bool smooth : {false, true}) {
            Harness harness(120, 3, smooth, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            harness.runAtFps(40.0, 15s);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 2,
                "precondition failed: gameplay had no proven 3x level");
            const auto stalls = harness.diagnostics.count("cadence-refresh");
            // No planFrame calls during confirmed menu focus, even if it
            // lasts minutes. Recovery observes fresh frames only on return.
            harness.now += 120s;
            harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 2 &&
                    harness.scheduler.historyWarmupActive(),
                "focus return lost proven capacity or retained stale history");
            const auto plan = harness.runAtFps(40.0, 4s);
            require(harness.scheduler.snapshot().validatedGenerationLimit == 2 &&
                    plan.size() == 2 &&
                    harness.diagnostics.count("cadence-refresh") == stalls,
                "menu time polluted cadence or prevented ordinary 3x recovery");
        }
    }

    void testMenuReturnHoldsTargetProvenLowerMultiplier() {
        for (const bool smooth : {false, true}) {
            for (const bool automaticBaseCap : {false, true}) {
                for (const uint32_t maximumMultiplier : {3u, 4u, 5u}) {
                    Harness harness(
                        120, maximumMultiplier, smooth,
                        AdaptiveRecoveryPolicy::OrderedSdr, false,
                        ls::dynamicCadenceProbeIntervalDuration(
                            ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
                        ),
                        120, true, automaticBaseCap
                    );
                    harness.start();
                    harness.runAtFps(60.0, 12s);
                    auto snapshot = harness.scheduler.snapshot();
                    require(snapshot.validatedGenerationLimit == 1 &&
                            (!smooth || snapshot.stableCadenceLimit == 1),
                        "precondition failed: menu return had no target-proven 2x cadence");
                    const auto ramps = harness.diagnostics.count("ramp");

                    harness.now += 2s;
                    harness.scheduler.resumeAfterExternalInterruption(
                        harness.now, true
                    );
                    for (size_t frame = 0; frame < 3; ++frame) {
                        harness.now += 22ms;
                        harness.scheduler.consumeHistoryWarmupFrame(harness.now);
                    }

                    // Time below target without delivery observations cannot
                    // release the pre-menu baseline; fresh proof is required.
                    const auto degradedPlan = harness.runAtFps(45.0, 12s, false);
                    snapshot = harness.scheduler.snapshot();
                    require(!snapshot.rampEvaluationActive &&
                            snapshot.generationLimit == 1 &&
                            snapshot.validatedGenerationLimit == 1 &&
                            degradedPlan.size() == 1 &&
                            harness.diagnostics.count("ramp") == ramps,
                        "post-menu deficit increased work before the target-proven 2x level recovered");

                    harness.runAtFps(60.0, 4s);
                    snapshot = harness.scheduler.snapshot();
                    require(snapshot.validatedGenerationLimit == 1 &&
                            harness.diagnostics.count("ramp") == ramps,
                        "recovered 2x cadence unnecessarily returned to the higher load");

                    for (size_t frame = 0;
                            frame < 1200 &&
                                !harness.scheduler.snapshot().rampEvaluationActive;
                            ++frame) {
                        harness.frameAtFps(45.0);
                    }
                    snapshot = harness.scheduler.snapshot();
                    require(snapshot.rampEvaluationActive &&
                            snapshot.generationLimit == 2 &&
                            snapshot.validatedGenerationLimit == 1 &&
                            harness.diagnostics.count("ramp") == ramps + 1,
                        "a recovered menu return permanently disabled ordinary Adaptive promotion");
                }
            }
        }
    }

    void testMenuReturnRequalifiesChangedSceneAcrossModes() {
        for (const uint32_t target : {60u, 90u, 120u}) {
            for (const size_t priorMultiplier : {2u, 3u, 4u}) {
                for (const bool steady : {false, true}) {
                    for (const bool smooth : {false, true}) {
                        Harness harness(target, 5, smooth,
                            AdaptiveRecoveryPolicy::OrderedSdr, false,
                            2s, target, true, steady);
                        const double sourceFps = double(target) / priorMultiplier;
                        harness.start();
                        harness.runAtFps(sourceFps, 15s);
                        require(harness.scheduler.validatedGenerationLimit() ==
                                priorMultiplier - 1,
                            "precondition failed: menu test has wrong validated load");
                        const auto ramps = harness.diagnostics.count("ramp");
                        harness.now += 2s;
                        harness.scheduler.resumeAfterExternalInterruption(
                            harness.now, true
                        );
                        const auto returnedAt = harness.now;
                        while (harness.now - returnedAt < 4s)
                            harness.deliveredFrameAtFps(sourceFps * 0.8);
                        require(harness.diagnostics.count("ramp") == ramps,
                            "changed menu scene skipped recovery promotion delay");
                        while (harness.now - returnedAt < 15s)
                            harness.deliveredFrameAtFps(sourceFps * 0.8);
                        require(harness.scheduler.validatedGenerationLimit() >
                                priorMultiplier - 1,
                            "healthy changed scene was stranded at pre-menu multiplier");
                        require(harness.diagnostics.contains("adaptive-rearm-ready"),
                            "fresh lower-load requalification was not observable");
                    }
                }
            }
        }
    }

    void testMenuReturnDoesNotInventTargetProof() {
        Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        for (size_t frame = 0; frame < 1000 &&
                harness.scheduler.validatedGenerationLimit() == 0; ++frame)
            harness.deliveredFrameAtFps(45.0);
        require(harness.scheduler.validatedGenerationLimit() == 1,
            "precondition failed: below-target menu needs validated 2x");
        harness.now += 2s;
        harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
        for (size_t frame = 0; frame < 45 * 12; ++frame)
            harness.deliveredFrameAtFps(45.0);
        require(harness.scheduler.validatedGenerationLimit() == 2,
            "a workload that never met target was treated as target-proven");
        require(!harness.diagnostics.contains("adaptive-rearm-ready"),
            "below-target menu unnecessarily required stale-baseline requalification");
    }

    void testLowerLoadRequalificationCoexistsWithNativeProbes() {
        for (const auto interval : {100ms, 500ms, 1000ms, 1500ms, 2000ms, 3000ms}) {
            Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                true, interval, 120, false);
            harness.start();
            for (size_t frame = 0; frame < 60 * 15; ++frame)
                harness.deliveredFrameAtFps(60.0);
            require(harness.scheduler.validatedGenerationLimit() == 1,
                "precondition failed: native-probe menu test needs proven 2x");
            harness.now += 2s;
            harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
            const auto returnedAt = harness.now;
            auto deliveredEvidence = AdaptiveScheduler::Clock::duration{};
            bool checkedEvidence = false;
            for (size_t frame = 0; frame < 45 * 20; ++frame) {
                const auto previousAt = harness.now;
                const auto plan = harness.deliveredFrameAtFps(45.0);
                const auto frameDuration = harness.now - previousAt;
                // Only delivered 2x work after the existing five-second
                // higher-trial delay may pay for the requalification window.
                if (harness.now >= returnedAt + 5s && plan.size() == 1)
                    deliveredEvidence += frameDuration;
                if (!checkedEvidence &&
                        harness.diagnostics.contains("adaptive-rearm-ready")) {
                    require(deliveredEvidence + 2 * frameDuration >=
                            AdaptiveScheduler::stableRearmDuration(),
                        "intentional native probes counted as delivered lower-load evidence");
                    checkedEvidence = true;
                }
            }
            require(checkedEvidence,
                "native sampling never completed lower-load requalification");
            require(harness.scheduler.validatedGenerationLimit() == 2,
                "periodic native sampling prevented fresh lower-load qualification");
        }
    }

    void testLowerLoadRequalificationNeedsContinuousEvidence() {
        for (const auto delivered : {std::optional<bool>{false},
                std::optional<bool>{}}) {
            Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            harness.runAtFps(60.0, 12s);
            const auto ramps = harness.diagnostics.count("ramp");
            harness.now += 2s;
            harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
            for (size_t frame = 0; frame < 45 * 15; ++frame)
                harness.deliveredFrameAtFps(45.0,
                    frame % 30 == 0 ? delivered : std::optional<bool>{true});
            require(harness.diagnostics.count("ramp") == ramps,
                "missing or failed delivery qualified a stale lower-load baseline");
            // Continually changing load cannot be mistaken for settled evidence.
            const auto changingAt = harness.now;
            while (harness.now - changingAt < 10s) {
                const auto seconds = std::chrono::duration_cast<
                    std::chrono::seconds>(harness.now - changingAt).count();
                harness.deliveredFrameAtFps(seconds % 2 ? 45.0 : 30.0);
            }
            require(harness.diagnostics.count("ramp") == ramps,
                "moving source qualified a stable lower-load baseline");
            for (size_t frame = 0; frame < 45 * 12; ++frame)
                harness.deliveredFrameAtFps(frame % 2 ? 44.0 : 46.0);
            require(harness.scheduler.validatedGenerationLimit() == 2,
                "delivery recovery with normal source jitter remained stuck");
        }
    }

    void testHigherPromotionWaitsForSettledDemandAcrossModes() {
        for (const auto recovery : {AdaptiveRecoveryPolicy::OrderedSdr,
                AdaptiveRecoveryPolicy::ConservativeHdr}) {
            for (const bool steady : {false, true}) {
                for (const bool smooth : {false, true}) {
                    for (const size_t multiplier : {3u, 4u, 5u}) {
                        Harness harness(120, multiplier, smooth, recovery,
                            false, 2s, 120, false, steady);
                        const double sourceFps = 120.0 / (multiplier - 1);
                        harness.start();
                        harness.runAtFps(sourceFps, 20s);
                        require(harness.scheduler.validatedGenerationLimit() ==
                                multiplier - 2,
                            "precondition failed: lower target-proven rung did not settle");
                        const auto ramps = harness.diagnostics.count("ramp");

                        // Each dip exceeds the old one-second deficit guard,
                        // but recovers before proving settled higher demand.
                        for (size_t cycle = 0; cycle < 5; ++cycle) {
                            harness.runAtFps(sourceFps * 0.90, 1500ms);
                            harness.runAtFps(sourceFps, 2s);
                        }
                        require(harness.diagnostics.count("ramp") == ramps &&
                                harness.scheduler.validatedGenerationLimit() ==
                                    multiplier - 2,
                            "transient demand repeatedly promoted the higher workload");

                        // Real sustained demand, including ordinary frame-time
                        // jitter, must still reach every configured higher rung.
                        const auto deficitAt = harness.now;
                        for (size_t frame = 0;
                                harness.now - deficitAt < 10s; ++frame)
                            harness.deliveredFrameAtFps(sourceFps *
                                (frame % 2 ? 0.79 : 0.81));
                        require(harness.scheduler.validatedGenerationLimit() ==
                                multiplier - 1 &&
                                harness.diagnostics.count("ramp") == ramps + 1,
                            "settled noisy demand could not promote the higher workload");
                    }
                }
            }
        }
    }

    void testHigherPromotionNeedsContinuousDeliveredEvidence() {
        for (const bool steady : {false, true}) {
            for (const auto delivered : {std::optional<bool>{false},
                    std::optional<bool>{}}) {
                Harness harness(120, 3, false,
                    AdaptiveRecoveryPolicy::OrderedSdr, false,
                    2s, 120, false, steady);
                harness.start();
                harness.runAtFps(60.0, 12s);
                const auto ramps = harness.diagnostics.count("ramp");
                for (size_t frame = 0; frame < 45 * 15; ++frame)
                    harness.deliveredFrameAtFps(45.0,
                        frame % 30 == 0 ? delivered : std::optional<bool>{true});
                require(harness.diagnostics.count("ramp") == ramps,
                    "missing or failed delivery authorized an ordinary promotion");

                const auto changingAt = harness.now;
                while (harness.now - changingAt < 10s) {
                    const auto seconds = std::chrono::duration_cast<
                        std::chrono::seconds>(harness.now - changingAt).count();
                    harness.deliveredFrameAtFps(seconds % 2 ? 45.0 : 30.0);
                }
                require(harness.diagnostics.count("ramp") == ramps,
                    "a continuously moving source authorized an ordinary promotion");
                for (size_t frame = 0; frame < 45 * 10; ++frame)
                    harness.deliveredFrameAtFps(frame % 2 ? 44.0 : 46.0);
                require(harness.scheduler.validatedGenerationLimit() == 2,
                    "healthy settled demand remained stuck after delivery recovery");
            }
        }
    }

    void testOrdinaryPromotionCoexistsWithNativeProbes() {
        for (const auto interval : {100ms, 500ms, 1000ms, 3000ms}) {
            for (const bool steady : {false, true}) {
                Harness harness(120, 3, false,
                    AdaptiveRecoveryPolicy::OrderedSdr, true,
                    interval, 120, false, steady);
                harness.start();
                harness.runAtFps(45.0, 20s);
                require(harness.scheduler.validatedGenerationLimit() == 2 &&
                        harness.diagnostics.contains("dynamic-cadence-probe-rejected"),
                    "periodic native sampling stranded ordinary higher promotion");
            }
        }
    }

    void testHigherPromotionUsesStrongestQualifiedLowerLoad() {
        Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false);
        harness.start();
        harness.runAtFps(60.0, 12s);
        harness.runAtFps(45.0, 1500ms);
        for (size_t frame = 0; frame < 500 &&
                !harness.scheduler.snapshot().rampEvaluationActive; ++frame)
            harness.deliveredFrameAtFps(44.0);
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "a small settled source variation prevented the higher trial");
        while (harness.scheduler.snapshot().rampEvaluationActive)
            harness.deliveredFrameAtFps(34.0);
        const auto* result = harness.diagnostics.last("ramp-result");
        require(result && !result->accepted &&
                result->previousBaseFps > 44.0 &&
                result->reason == "unpaid-real-frame-cost" &&
                harness.scheduler.validatedGenerationLimit() == 1,
            "the higher trial compared its cost only with the lower-load dip");
    }

    void testFailedHigherLoadRequalifiesChangedScene() {
        for (const uint32_t multiplier : {3u, 4u, 5u}) {
            for (const bool steady : {false, true}) {
                for (const bool smooth : {false, true}) {
                    for (const bool usefulRetry : {false, true}) {
                        Harness harness(120, multiplier, smooth,
                            AdaptiveRecoveryPolicy::OrderedSdr, false,
                            2s, 120, true, steady);
                        const double originalFps = 120.0 / (multiplier - 0.5);
                        harness.start();
                        for (size_t frame = 0; frame < 5000; ++frame) {
                            const auto snapshot = harness.scheduler.snapshot();
                            if (snapshot.rampEvaluationActive &&
                                    snapshot.generationLimit == multiplier - 1)
                                break;
                            harness.deliveredFrameAtFps(originalFps);
                        }
                        require(harness.scheduler.snapshot().rampEvaluationActive &&
                                harness.scheduler.snapshot().generationLimit == multiplier - 1,
                            "precondition failed: final higher-load trial did not start");
                        for (size_t frame = 0; frame < 500 &&
                                harness.scheduler.snapshot().rampEvaluationActive; ++frame)
                            harness.deliveredFrameAtFps(originalFps * 0.65);
                        require(harness.scheduler.validatedGenerationLimit() == multiplier - 2,
                            "precondition failed: harmful higher load was accepted");
                        const auto failedAt = harness.now;
                        const double changedFps = originalFps * 0.8;
                        while (harness.now - failedAt < 4s)
                            harness.deliveredFrameAtFps(changedFps);
                        require(!harness.scheduler.snapshot().rampEvaluationActive,
                            "new scene bypassed failed-probe cooldown");
                        for (size_t frame = 0; frame < 2000 &&
                                !harness.scheduler.snapshot().rampEvaluationActive; ++frame)
                            harness.deliveredFrameAtFps(changedFps);
                        require(harness.scheduler.snapshot().rampEvaluationActive,
                            "new delivered baseline could not retry the higher multiplier");
                        for (size_t frame = 0; frame < 500 &&
                                harness.scheduler.snapshot().rampEvaluationActive; ++frame)
                            harness.deliveredFrameAtFps(
                                changedFps * (usefulRetry ? 1.0 : 0.65));
                        const auto* result = harness.diagnostics.last("ramp-result");
                        require(result && result->accepted == usefulRetry,
                            "rebased retry bypassed adjacent workload comparison");
                        if (!usefulRetry) {
                            const auto* backoff = harness.diagnostics.last("ramp-backoff");
                            require(backoff && backoff->previousLimit == 2,
                                "requalification erased failed-probe backoff history");
                            const auto ramps = harness.diagnostics.count("ramp");
                            const auto retryFailedAt = harness.now;
                            while (harness.now - retryFailedAt < 14s)
                                harness.deliveredFrameAtFps(changedFps);
                            require(harness.diagnostics.count("ramp") == ramps,
                                "rejected fresh trial ignored its longer retry delay");
                        }
                    }
                }
            }
        }
    }

    AdaptiveFramePlan frameAfterFocusReturn(Harness& harness,
            const std::chrono::milliseconds interval) {
        harness.now += interval;
        // Match prepareFramePlan/presentHistoryOnly: warm-up never plans
        // synthetic work and consumes history at the present start boundary.
        if (harness.scheduler.historyWarmupActive()) {
            harness.scheduler.consumeHistoryWarmupFrame(harness.now);
            return {};
        }
        return harness.scheduler.planFrame(harness.now, false);
    }

    void testConfirmedFocusReturnBoundedFastResume() {
        for (const bool smooth : {false, true}) {
            Harness harness(120, 3, smooth, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            harness.runAtFps(40.0, 15s);
            require(harness.scheduler.validatedGenerationLimit() == 2,
                "precondition failed: fast menu return needs proven 3x");
            const auto ramps = harness.diagnostics.count("ramp");
            for (const auto menuDuration : {500ms, 750ms, 30'000ms, 120'000ms,
                    500ms, 500ms, 500ms}) {
                harness.now += menuDuration;
                harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
                const auto returnedAt = harness.now;
                require(harness.scheduler.historyWarmupRemaining() == 3,
                    "fast return skipped three fresh history frames");
                const auto* settling = harness.diagnostics.last("stabilization");
                require(settling && settling->duration == 0ms,
                    "confirmed return invented a time-based settling delay");
                AdaptiveFramePlan plan;
                for (size_t frame = 0; frame < 12; ++frame) {
                    plan = frameAfterFocusReturn(harness, 25ms);
                    if (frame < 3)
                        require(plan.empty(), "menu resume bypassed fresh history");
                    if (!plan.empty())
                        break;
                }
                require(plan.size() == 2 && harness.now - returnedAt <= 100ms,
                    "proven 3x did not return after three fresh history frames");
                harness.runAtFps(40.0, 1s);
                require(harness.scheduler.validatedGenerationLimit() == 2 &&
                        harness.diagnostics.count("ramp") == ramps,
                    "repeated menu returns restarted ordinary 3x qualification");
            }
        }
    }

    void testFocusReturnRetainsConservativeFallbacks() {
        for (const auto policy : {AdaptiveRecoveryPolicy::OrderedSdr,
                AdaptiveRecoveryPolicy::ConservativeHdr}) {
            Harness harness(120, 3, false, policy);
            harness.start();
            harness.runAtFps(40.0, 15s);
            harness.now += 2s;
            // Ordered SDR with uncertain focus and unsupported HDR with a
            // claimed return must both retain the ordinary stabilization.
            harness.scheduler.resumeAfterExternalInterruption(harness.now,
                policy == AdaptiveRecoveryPolicy::ConservativeHdr);
            const auto* settling = harness.diagnostics.last("stabilization");
            require(settling && settling->duration == 1s,
                "unconfirmed/unsupported return enabled fast settling");
            for (size_t frame = 0; frame < 39; ++frame)
                require(frameAfterFocusReturn(harness, 25ms).empty(),
                    "conservative return generated before one second");
        }

        // Live target/ceiling/cap changes and FG re-enable reconstruct the
        // scheduler. A confirmed menu return cannot validate its new policy.
        Harness changed(90, 2, false, AdaptiveRecoveryPolicy::OrderedSdr);
        changed.scheduler.beginStabilization(changed.now, "configuration-update");
        changed.now += 2s;
        changed.scheduler.resumeAfterExternalInterruption(changed.now, true);
        require(changed.scheduler.validatedGenerationLimit() == 0,
            "menu return invented a proven multiplier for a live policy reset");
        const auto* settling = changed.diagnostics.last("stabilization");
        require(settling && settling->duration == 1s,
            "unproven live policy used the short menu delay");
        for (size_t frame = 0; frame < 39; ++frame)
            require(frameAfterFocusReturn(changed, 25ms).empty(),
                "live policy reset bypassed ordinary qualification");
    }

    void testFastFocusReturnCannotBypassHistoryOrTransportSettling() {
        Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(40.0, 15s);
        harness.now += 2s;
        harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
        for (size_t frame = 0; frame < 3; ++frame)
            require(frameAfterFocusReturn(harness, 100ms).empty(),
                "elapsed menu settling bypassed fresh history at low source FPS");
        require(!harness.scheduler.historyWarmupActive(),
            "three slow real frames failed to complete history warm-up");
        harness.scheduler.beginTransportRecovery(harness.now);
        const auto* settling = harness.diagnostics.last("stabilization");
        require(settling && settling->duration == 1s,
            "fast menu return shortened real transport recovery");
        for (size_t frame = 0; frame < 39; ++frame)
            require(frameAfterFocusReturn(harness, 25ms).empty(),
                "fast menu return bypassed transport recovery settling");

        harness.runAtFps(40.0, 15s);
        harness.scheduler.beginTransportRecovery(harness.now);
        const auto transportStarted = harness.now;
        harness.now += 100ms;
        harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
        while (harness.now - transportStarted < 950ms)
            require(frameAfterFocusReturn(harness, 25ms).empty(),
                "menu return shortened an already active transport deadline");

        harness.runAtFps(40.0, 15s);
        harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
        static_cast<void>(frameAfterFocusReturn(harness, 25ms));
        require(harness.scheduler.historyWarmupRemaining() == 2,
            "precondition failed: interrupted warm-up did not retain two frames");
        // The game presents once, then stops immediately for another menu.
        // Reusing the unfinished warm-up could interpolate across that gap.
        harness.now += 2s;
        harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
        require(harness.scheduler.historyWarmupRemaining() == 3,
            "a second menu return reused history from before its interruption");
    }

    void testSmoothCadenceSettlesNearIntegerDemand() {
        Harness harness(90, 2, true);
        harness.start();
        const auto timestamps = harness.runAtFps(47.0, 12s);
        require(timestamps.size() == 1,
            "Smooth Cadence did not settle on constant 2x output");
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::StableCadence,
            "accepted Smooth Cadence was not exposed as scheduler state");
        require(harness.diagnostics.contains(
                "adaptive-stable-cadence-accepted"),
            "Smooth Cadence acceptance was not observable");
    }

    void testSmoothCadenceConvergesFractionalTwoXOnMatchingRefresh() {
        Harness harness(
            120, 2, true, AdaptiveRecoveryPolicy::OrderedSdr, false,
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ),
            120
        );
        harness.start();

        AdaptiveFramePlan plan;
        for (size_t frame = 0; frame < 1200; ++frame) {
            plan = harness.frameAtFps(68.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            const auto* probe = harness.diagnostics.last(
                "adaptive-stable-cadence-probe"
            );
            if (probe && probe->reason == "ordered-2x-convergence")
                break;
        }
        const auto* probe = harness.diagnostics.last(
            "adaptive-stable-cadence-probe"
        );
        require(probe && probe->reason == "ordered-2x-convergence" &&
                harness.scheduler.snapshot().stableCadenceEvaluationActive &&
                plan.size() == 1,
            "target-matched Fractional cadence did not test constant 2x");

        for (size_t frame = 0; frame < 180; ++frame) {
            plan = harness.frameAtFps(60.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            if (harness.diagnostics.contains(
                    "adaptive-stable-cadence-accepted")) {
                break;
            }
        }
        const auto* accepted = harness.diagnostics.last(
            "adaptive-stable-cadence-accepted"
        );
        const auto snapshot = harness.scheduler.snapshot();
        require(accepted && accepted->reason == "ordered-2x-convergence" &&
                snapshot.phase == AdaptiveSchedulerPhase::StableCadence &&
                snapshot.stableCadenceLimit == 1 &&
                !snapshot.stableCadenceEvaluationActive &&
                plan.size() == 1,
            "target-preserving 2x convergence did not become Smooth Cadence");
    }

    void testSmoothCadenceRejectsTwoXThatDoesNotConverge() {
        Harness harness(
            120, 2, true, AdaptiveRecoveryPolicy::OrderedSdr, false,
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ),
            120
        );
        harness.start();

        AdaptiveFramePlan plan;
        for (size_t frame = 0; frame < 1200; ++frame) {
            plan = harness.frameAtFps(68.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            const auto* probe = harness.diagnostics.last(
                "adaptive-stable-cadence-probe"
            );
            if (probe && probe->reason == "ordered-2x-convergence")
                break;
        }
        require(harness.scheduler.snapshot().stableCadenceEvaluationActive,
            "precondition failed: 2x convergence probe did not begin");

        for (size_t frame = 0; frame < 180; ++frame) {
            plan = harness.frameAtFps(68.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            if (harness.diagnostics.contains(
                    "adaptive-stable-cadence-rejected")) {
                break;
            }
        }
        const auto* rejected = harness.diagnostics.last(
            "adaptive-stable-cadence-rejected"
        );
        require(rejected && rejected->reason == "ordered-2x-convergence" &&
                !harness.scheduler.snapshot().stableCadenceLimit,
            "2x cadence that remained above target was not rolled back");

        const size_t probes = harness.diagnostics.count(
            "adaptive-stable-cadence-probe"
        );
        harness.runAtFps(68.0, 10s);
        require(harness.diagnostics.count(
                    "adaptive-stable-cadence-probe") == probes,
            "failed 2x convergence retried before its bounded cooldown");
    }

    void testSmoothCadenceConvergenceRequiresTargetMatchedOrderedFifo() {
        Harness mismatchedRefresh(
            120, 2, true, AdaptiveRecoveryPolicy::OrderedSdr, false,
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ),
            90
        );
        mismatchedRefresh.start();
        mismatchedRefresh.runAtFps(68.0, 12s);
        require(!mismatchedRefresh.diagnostics.contains(
                "adaptive-stable-cadence-probe"),
            "mismatched display refresh allowed a 2x convergence probe");

        Harness hdr(
            120, 2, true, AdaptiveRecoveryPolicy::ConservativeHdr, false,
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ),
            120
        );
        hdr.start();
        hdr.runAtFps(68.0, 12s);
        require(!hdr.diagnostics.contains("adaptive-stable-cadence-probe"),
            "nonblocking HDR transport allowed a 2x convergence probe");
    }

    void testZinkFractionalCadencePacesWithoutFifoHandoff() {
        using Clock = AdaptiveScheduler::Clock;
        const auto at = [](const double seconds) {
            return TimePoint{} + std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(seconds));
        };
        const auto seconds = [](const TimePoint time) {
            return std::chrono::duration<double>(time.time_since_epoch()).count();
        };
        constexpr double refresh = 1.0 / 120.0;
        for (const bool zink : {false, true}) {
            for (const bool vrr : {false, true}) {
                ls::GameConf profile;
                profile.frame_generation_provisioned = true;
                profile.frame_generation_enabled = true;
                profile.adaptive = true;
                profile.adaptive_auto_base_fps_cap = false;
                profile.target_fps = 120;
                profile.adaptive_max_multiplier = 3;
                profile.adaptive_stable_cadence = true;
                const bool applicationWindow = applicationAcquireBudgetApplies(
                    zink ? "mesa zink" : "DXVK", 3, 6, 3);
                Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, 120, true, false, true, true);
                harness.start();
                GamescopePresentationFeedback feedback{
                    .vrrEnabled = vrr, .vrrCapable = true,
                    .vrrActive = vrr, .allowTearing = false,
                };
                SmoothCadencePacerHandoff handoff;
                CappedFifoBacklogDrain drain;
                RealFramePacer pacer;
                std::deque<double> fifo;
                const auto retire = [&](const double now) {
                    while (!fifo.empty() && fifo.front() <= now + 1e-9)
                        fifo.pop_front();
                };
                const auto enqueue = [&](const double now) {
                    retire(now);
                    const double nextRefresh =
                        (std::floor(now / refresh + 1e-8) + 1) * refresh;
                    fifo.push_back(fifo.empty() ? nextRefresh
                        : std::max(nextRefresh, fifo.back() + refresh));
                };
                double now = seconds(harness.now);
                double nativeTick = now;
                double workerDone = now;
                double previousCadence = now;
                Clock::duration lastWait{};
                double lateWait = 0.0;
                double maximumLateCadence = 0.0;
                size_t lateFrames = 0;
                size_t holds = 0;
                size_t frame = 0;
                while (now < 60.0) {
                    nativeTick += 1.0 / 62.5;
                    now = std::max(nativeTick, workerDone);
                    retire(now);
                    while (fifo.size() >= 6) {
                        now = std::max(now, fifo.front());
                        retire(now);
                    }
                    now += 0.00005;
                    // Inject the same occasional worker/producer delay in
                    // both controls, after the integer cadence qualifies.
                    // This models source timing, not Vulkan or visible pixels.
                    if (now > 12.0 && ++frame % 64 == 0)
                        now += refresh;
                    const double arrival = now;
                    const auto snapshot = harness.scheduler.snapshot();
                    const double zinkCap = applicationWindow
                        ? zinkRefreshLimitedBaseFpsCap(
                            profile, 120, snapshot, true, false) : 0.0;
                    auto eligible = smoothCadencePacerHandoffGenerationLimit(
                        profile, true, false, 120, snapshot, feedback,
                        handoff.activeGenerationLimit());
                    if (zinkCap > 0.0)
                        eligible.reset();
                    const auto decision = handoff.update(at(now), eligible,
                        zinkCap > 0.0, 120,
                        applicationWindow ? std::optional{lastWait} : std::nullopt);
                    const double cap = zinkCap > 0.0 ? zinkCap :
                        effectiveBaseFpsCap(profile, snapshot, feedback, 120);
                    auto deadline = pacer.schedule(at(now), cap);
                    if (applicationWindow) {
                        const auto drainDecision = drain.observe(
                            at(now), cap, 120, lastWait);
                        if (drainDecision.hold > Clock::duration::zero()) {
                            ++holds;
                            deadline = pacer.hold(deadline, drainDecision.hold);
                        }
                    }
                    const bool prepare = deadline > at(now) &&
                        baseCapPacesOutputs(profile, cap, true, 120) &&
                        orderedGeneratedBatchCanPrepareBeforeCap(3, 6, 2, false);
                    if (!prepare)
                        now = std::max(now, seconds(deadline));
                    const double cadence = prepare
                        ? std::max(now, seconds(deadline)) : now;
                    const bool warmup = harness.scheduler.historyWarmupActive();
                    AdaptiveFramePlan plan;
                    if (warmup)
                        harness.scheduler.consumeHistoryWarmupFrame(at(cadence));
                    else
                        plan = harness.scheduler.planFrame(at(cadence), false,
                            vrr ? decision.generationLimit : std::nullopt,
                            zinkCap > 0.0 ? snapshot.stableCadenceLimit : std::nullopt);
                    const auto outputs = prepare && !warmup
                        ? pacer.scheduleOutputs(at(now), deadline, 120,
                            plan.size() + 1,
                            harness.scheduler.snapshot().targetOutputClockActive)
                        : std::nullopt;
                    double privateWait = 0.0;
                    for (size_t i = 0; i < plan.size(); ++i) {
                        retire(now);
                        // The application holds the original image while
                        // MAKO acquires each generated output from the pool.
                        if (fifo.size() + 1 >= 6) {
                            const double begin = now;
                            now = std::max(now, fifo.front());
                            retire(now);
                            privateWait += now - begin;
                        }
                        if (outputs)
                            now = std::max(now, seconds(outputs->at(i)));
                        enqueue(now);
                        now += 0.0001;
                    }
                    if (outputs)
                        now = std::max(now, seconds(outputs->at(outputs->count - 1)));
                    else if (prepare)
                        now = std::max(now, seconds(deadline));
                    enqueue(now);
                    now += 0.0001;
                    if (prepare)
                        now = std::max(now, seconds(deadline));
                    workerDone = now + 0.0002;
                    if (!warmup)
                        harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                    if (arrival > 40.0) {
                        lateWait += privateWait;
                        maximumLateCadence = std::max(
                            maximumLateCadence, cadence - previousCadence);
                        ++lateFrames;
                    }
                    previousCadence = cadence;
                    lastWait = std::chrono::duration_cast<Clock::duration>(
                        std::chrono::duration<double>(privateWait));
                }
                require(harness.scheduler.snapshot().stableCadenceLimit == 1 &&
                        harness.scheduler.snapshot().validatedGenerationLimit == 1,
                    "source pacing discarded the accepted 2x workload");
                require(lateFrames > 1000,
                    "the FIFO regression did not reach sustained gameplay");
                if (zink) {
                    require(lateWait / lateFrames < 0.0001 &&
                            maximumLateCadence < 0.017 && holds > 0 && holds <= 4 &&
                            !handoff.active(),
                        "accepted Zink cadence retained FIFO pressure or competed with a handoff");
                } else {
                    require(lateWait / lateFrames > refresh / 2 &&
                            maximumLateCadence > 0.024 && holds == 0,
                        "the non-Zink control was changed or failed to reproduce the uncapped queue");
                }
            }
        }
    }

    struct HeldSourceRun {
        double lateBaseFps{0.0};
        double lateOutputFps{0.0};
        double lateWaitShare{0.0};
        size_t generatedFrames{0};
        size_t heldProbes{0};
        size_t fractionalRecoveries{0};
        size_t acceptedProbes{0};
        size_t rejectedProbes{0};
        size_t otherProbes{0};
        // Native cadence probes started by Fractional held-source evidence,
        // and the outcomes of all native probes.
        size_t nativeProbes{0};
        size_t nativeRecovered{0};
        size_t nativeRejected{0};
        // Of those, probes started only on a window's mean batch timing and
        // their rejections at its stricter confirmation.
        size_t nativeAverageProbes{0};
        size_t nativeAverageRejected{0};
        // Native checks started by the settled first-rung cost check, those
        // that fell back to native output and those that kept the rung.
        size_t settledChecks{0};
        size_t settledFallbacks{0};
        size_t settledRetained{0};
        // Late source time in intervals of at least 45 ms (a 20 FPS rung).
        double lateSlowSeconds{0.0};
        // Late frames presented under the Smooth Cadence FIFO handoff.
        double lateHandoffShare{0.0};
        // Late refreshes that found no queued output (repeated frames).
        size_t lateRepeats{0};
        // Standard deviation of how far the game's content time advances
        // between consecutive refreshes, repeated refreshes counting as no
        // advance: 0 for perfectly even motion.
        double lateMotionStdDevMs{0.0};
        // Fractional held-lift steps and their outcomes.
        size_t lifts{0};
        size_t desktopLifts{0};
        size_t liftsRejected{0};
        size_t liftsSettled{0};
        size_t intervalPlacements{0};
    };

    // Direct ordered FIFO, by default without refresh feedback as on
    // Gamescope with HDR exposure disabled: each private acquire waits for a
    // free image, and the display retires one output per refresh. The source
    // renders at its own rate, then the configured Adaptive cap paces it.
    // A known refresh adds Steady Smooth Cadence's automatic target/N cap.
    // Optionally, Gamescope reports active VRR to the production Smooth
    // Cadence FIFO handoff, and MAKO's owned output timeline reports the
    // last queued presentation deadline. With presentBlocks, each ordered
    // present returns only when its output reaches the display, as through
    // Gamescope, and the application pipelines its next frame like DXVK:
    // it presents at its own rate unless MAKO's batch is still presenting.
    // A nonzero sourcePipelineDepth instead models a game thread that runs
    // that many frames ahead of its presenting thread (DXVK's maximum frame
    // latency): each frame starts once the present that many frames earlier
    // returned, and reaches MAKO when ready and MAKO's previous call is done.
    // With releaseOnDisplay, it starts once that earlier real frame has been
    // displayed instead, as VKD3D-Proton's frame-latency wait does.
    HeldSourceRun runDirectFifoHeldSource(ls::GameConf profile,
            const std::function<double(double)>& sourceFps,
            const double endSeconds, const double lateFromSeconds,
            const bool reportPrivateWait = true,
            const std::optional<bool> fifoHeldSourceRecovery = std::nullopt,
            const std::optional<uint32_t> knownRefreshHz = std::nullopt,
            const bool vrrHandoff = false,
            const bool reportQueuedDeadline = false,
            const bool presentBlocks = false,
            const std::function<double(double)>& renderFenceShare = {},
            const size_t sourcePipelineDepth = 0,
            const double headroomCapFps = 0.0,
            const AdaptiveRecoveryPolicy recoveryPolicy =
                AdaptiveRecoveryPolicy::OrderedSdr,
            const std::optional<uint32_t> displayRefreshHz = std::nullopt,
            const bool reportLayerShare = false,
            const bool releaseOnDisplay = false,
            const double generatedGpuSeconds = 0.0,
            const std::optional<uint32_t> desktopRefreshFps = std::nullopt) {
        using Clock = AdaptiveScheduler::Clock;
        const auto at = [](const double seconds) {
            return TimePoint{} + std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<double>(seconds));
        };
        const auto seconds = [](const TimePoint time) {
            return std::chrono::duration<double>(time.time_since_epoch()).count();
        };
        // The display runs at its own refresh, which MAKO may not know (as
        // on the desktop); by default it is the known refresh or 60 Hz.
        const double refresh = 1.0 / static_cast<double>(
            displayRefreshHz.value_or(knownRefreshHz.value_or(60)));
        constexpr size_t images = 6;
        profile.frame_generation_provisioned = true;
        profile.frame_generation_enabled = true;
        profile.adaptive = true;
        const auto policy = generationSchedulerPolicy(profile, knownRefreshHz);
        require(policy.has_value(), "Adaptive scheduler policy is absent");
        Harness harness(policy->targetFps, policy->maximumMultiplier,
            policy->stableCadence, recoveryPolicy,
            policy->dynamicCadenceRecovery, 2s, knownRefreshHz,
            policy->nearTargetNativePreference,
            profile.adaptive_auto_base_fps_cap,
            policy->stableCadence && adaptiveTargetMatchesRefresh(
                policy->targetFps, knownRefreshHz),
            policy->qualifyTargetNativeCadence,
            fifoHeldSourceRecovery.value_or(policy->fifoHeldSourceRecovery),
            policy->fractionalSourceCapFps, false, desktopRefreshFps);
        harness.start();
        RealFramePacer pacer;
        SmoothCadenceBaseCap integerCap;
        SmoothCadencePacerHandoff handoff;
        GamescopePresentationFeedback vrrFeedback;
        vrrFeedback.vrrEnabled = true;
        vrrFeedback.vrrCapable = true;
        vrrFeedback.vrrActive = true;
        size_t lateHandoffFrames = 0;
        std::deque<double> fifo;
        std::optional<double> lastDisplay;
        size_t lateRepeats = 0;
        // With a generated-frame GPU cost, a pipelined game shares one GPU
        // with MAKO: each generated frame delays the game's next frame and
        // cannot be displayed before it is rendered.
        double gpuFree = 0.0;
        double generatedReady = 0.0;
        const auto retire = [&](const double now) {
            while (!fifo.empty() && fifo.front() <= now + 1e-9)
                fifo.pop_front();
        };
        const auto enqueue = [&](const double now) {
            retire(now);
            const double nextRefresh =
                (std::floor(now / refresh + 1e-8) + 1) * refresh;
            double display = fifo.empty() ? nextRefresh
                : std::max(nextRefresh, fifo.back() + refresh);
            if (generatedReady > display)
                display = std::ceil(generatedReady / refresh - 1e-8) * refresh;
            if (lastDisplay && now >= lateFromSeconds &&
                    display > *lastDisplay + refresh * 1.5)
                lateRepeats += static_cast<size_t>(std::lround(
                    (display - *lastDisplay) / refresh)) - 1;
            lastDisplay = display;
            fifo.push_back(display);
        };
        double now = seconds(harness.now);
        std::deque<double> presentReturns;
        double gameThreadFree = now;
        // The presenting thread's share of each interval inside MAKO, from
        // one present call's entry to the next, as the layer measures it.
        std::optional<double> previousEntry;
        double previousReturn = now;
        // Each late output's display time and the content time it shows.
        std::vector<std::pair<double, double>> motion;
        double previousContent = now;
        std::optional<Clock::duration> lastWait;
        double previousCadence = now;
        HeldSourceRun result;
        size_t lateFrames = 0;
        size_t lateOutputs = 0;
        double lateWait = 0.0;
        double lastSourceCall = now;
        while (now < endSeconds) {
            double frameContent = now;
            if (sourcePipelineDepth > 0) {
                double start = gameThreadFree;
                if (presentReturns.size() >= sourcePipelineDepth)
                    start = std::max(start, presentReturns[
                        presentReturns.size() - sourcePipelineDepth]);
                if (generatedGpuSeconds > 0.0) {
                    gameThreadFree = std::max(start, gpuFree) +
                        1.0 / sourceFps(start);
                    gpuFree = gameThreadFree;
                } else {
                    gameThreadFree = start + 1.0 / sourceFps(start);
                }
                frameContent = start;
                now = std::max(now, gameThreadFree);
            } else if (presentBlocks) {
                now = std::max(now,
                    lastSourceCall + 1.0 / sourceFps(lastSourceCall));
            } else {
                now += 1.0 / sourceFps(now);
            }
            const auto snapshot = harness.scheduler.snapshot();
            // The presentation owner's order: qualify the automatic integer
            // cap, then sleep in whichever cap applies.
            const auto capDecision = integerCap.update(at(now),
                smoothCadenceBaseCapEligible(profile, true, false,
                    knownRefreshHz),
                profile.target_fps, {
                    .validatedGenerationLimit =
                        snapshot.validatedGenerationLimit,
                    .stableCadenceLimit = snapshot.stableCadenceLimit,
                    .smoothedBaseFps = snapshot.smoothedBaseFps,
                    .rampEvaluationActive = snapshot.rampEvaluationActive,
                    .efficiencyProbeGenerationLimit =
                        snapshot.efficiencyProbeGenerationLimit,
                    .rearmRequired = snapshot.rearmRequired,
                    .discontinuityRecoveryActive =
                        snapshot.discontinuityRecoveryActive,
                });
            if (capDecision.changed)
                pacer.reset();
            std::optional<size_t> handoffLimit;
            if (vrrHandoff) {
                const auto eligible = smoothCadencePacerHandoffGenerationLimit(
                    profile, true, false, knownRefreshHz, snapshot,
                    vrrFeedback, handoff.activeGenerationLimit());
                const bool nativeProbePause = !eligible &&
                    fractionalNativeProbeHandoffPause(profile, snapshot,
                        handoff.activeGenerationLimit());
                const auto decision = handoff.update(at(now), eligible,
                    nativeProbePause, knownRefreshHz);
                if (decision.changed)
                    pacer.reset();
                handoffLimit = decision.generationLimit;
            }
            const double arrival = now;
            if (sourcePipelineDepth == 0)
                frameContent = arrival;
            // GPU Headroom lowers any cap, as in the presentation owner.
            double capFps = handoffLimit
                ? 0.0
                : capDecision.framesPerSecond.value_or(effectiveBaseFpsCap(
                    profile, snapshot, knownRefreshHz));
            if (headroomCapFps > 0.0)
                capFps = capFps > 0.0 ? std::min(capFps, headroomCapFps)
                    : headroomCapFps;
            now = std::max(now, seconds(pacer.schedule(at(now), capFps,
                headroomCapFps > 0.0)));
            const auto capWait = capDecision.framesPerSecond
                ? std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double>(now - arrival))
                : Clock::duration::zero();
            const double cadence = now;
            lastSourceCall = cadence;
            std::optional<double> layerShare;
            if (reportLayerShare && previousEntry && arrival > *previousEntry)
                layerShare = (previousReturn - *previousEntry) /
                    (arrival - *previousEntry);
            previousEntry = arrival;
            AdaptiveFramePlan plan;
            const bool warmup = harness.scheduler.historyWarmupActive();
            if (warmup)
                harness.scheduler.consumeHistoryWarmupFrame(at(cadence));
            else
                plan = harness.scheduler.planFrame(at(cadence), false,
                    handoffLimit, integerCap.activeGenerationLimit(),
                    reportQueuedDeadline && !fifo.empty()
                        ? std::optional{at(fifo.back())} : std::nullopt,
                    headroomCapFps, layerShare, lastWait,
                    reportPrivateWait ? capWait : Clock::duration::zero(),
                    renderFenceShare
                        ? std::optional{std::chrono::duration_cast<
                            Clock::duration>(std::chrono::duration<double>(
                                renderFenceShare(cadence) *
                                    (cadence - previousCadence)))}
                        : std::nullopt);
            double privateWait = 0.0;
            double generatedCursor = std::max(gpuFree, cadence);
            for (size_t i = 0; i < plan.size(); ++i) {
                if (generatedGpuSeconds > 0.0) {
                    generatedCursor += generatedGpuSeconds;
                    generatedReady = generatedCursor;
                }
                retire(now);
                // The application holds the original image while MAKO
                // acquires each generated output from the pool.
                if (fifo.size() + 1 >= images) {
                    const double begin = now;
                    now = std::max(now, fifo.front());
                    retire(now);
                    privateWait += now - begin;
                }
                enqueue(now);
                if (cadence >= lateFromSeconds)
                    motion.emplace_back(fifo.back(), previousContent +
                        static_cast<double>(plan[i]) *
                            (frameContent - previousContent));
                if (presentBlocks)
                    now = std::max(now, fifo.back());
                now += 0.0001;
            }
            if (generatedGpuSeconds > 0.0)
                gpuFree = std::max(gpuFree, generatedCursor);
            enqueue(now);
            generatedReady = 0.0;
            const double realDisplay = fifo.back();
            if (cadence >= lateFromSeconds)
                motion.emplace_back(realDisplay, frameContent);
            previousContent = frameContent;
            if (presentBlocks)
                now = std::max(now, fifo.back());
            now += 0.0001;
            // As the presentation owner: a frame planned alone reports only
            // its one-output batch, never a generated delivery.
            if (!warmup && plan.empty())
                harness.scheduler.reportNativeFramePresented();
            else if (!warmup)
                harness.scheduler.reportGeneratedFrameDelivery(
                    {plan.size(), plan.size()});
            previousReturn = now;
            if (sourcePipelineDepth > 0) {
                presentReturns.push_back(releaseOnDisplay ? realDisplay : now);
                if (presentReturns.size() > sourcePipelineDepth)
                    presentReturns.pop_front();
            }
            if (cadence >= lateFromSeconds) {
                if (cadence - previousCadence >= 0.045)
                    result.lateSlowSeconds += cadence - previousCadence;
                ++lateFrames;
                lateHandoffFrames += handoffLimit.has_value();
                lateOutputs += plan.size() + 1;
                lateWait += privateWait;
                result.generatedFrames = std::max(
                    result.generatedFrames, plan.size());
            }
            previousCadence = cadence;
            lastWait = reportPrivateWait
                ? std::optional{std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double>(privateWait))}
                : std::nullopt;
        }
        for (const auto& event : harness.diagnostics.events) {
            if (event.operation == "adaptive-efficiency-probe") {
                if (event.reason == "fifo-held-source" ||
                        event.reason == "cap-held-source")
                    ++result.heldProbes;
                else
                    ++result.otherProbes;
            } else if (event.operation == "adaptive-efficiency-probe-accepted") {
                ++result.acceptedProbes;
            } else if (event.operation == "adaptive-efficiency-probe-fractional") {
                ++result.fractionalRecoveries;
            } else if (event.operation == "adaptive-efficiency-probe-rejected") {
                ++result.rejectedProbes;
            } else if (event.operation == "fractional-held-lift") {
                ++result.lifts;
                if (event.reason == "desktop-2x")
                    ++result.desktopLifts;
            } else if (event.operation == "fractional-held-lift-rejected") {
                ++result.liftsRejected;
            } else if (event.operation == "fractional-held-lift-settled") {
                ++result.liftsSettled;
            } else if (event.operation == "fractional-interval-placement-on") {
                ++result.intervalPlacements;

            }
        }
        for (const auto& probe : harness.diagnostics.nativeProbes) {
            if (probe.reason == "settled-unpaid-real-frame-cost") {
                result.settledChecks +=
                    probe.operation == "dynamic-cadence-probe-start";
                result.settledFallbacks +=
                    probe.operation == "dynamic-cadence-recovered";
                result.settledRetained +=
                    probe.operation == "dynamic-cadence-probe-rejected";
            } else if (probe.operation == "dynamic-cadence-probe-start" &&
                    (probe.reason == "fifo-held-source" ||
                     probe.reason == "fifo-held-average")) {
                ++result.nativeProbes;
                result.nativeAverageProbes +=
                    probe.reason == "fifo-held-average";
            } else if (probe.operation == "dynamic-cadence-recovered") {
                ++result.nativeRecovered;
            } else if (probe.operation == "dynamic-cadence-probe-rejected") {
                ++result.nativeRejected;
                result.nativeAverageRejected +=
                    probe.reason == "fifo-held-average";
            }
        }
        const double lateSeconds = endSeconds - lateFromSeconds;
        result.lateBaseFps = static_cast<double>(lateFrames) / lateSeconds;
        result.lateOutputFps = static_cast<double>(lateOutputs) / lateSeconds;
        result.lateWaitShare = lateWait / lateSeconds;
        result.lateRepeats = lateRepeats;
        std::vector<double> steps;
        for (size_t i = 1; i < motion.size(); ++i) {
            const double refreshes = std::max(1.0, std::round(
                (motion[i].first - motion[i - 1].first) / refresh));
            for (double repeat = 1.0; repeat < refreshes; repeat += 1.0)
                steps.push_back(0.0);
            steps.push_back((motion[i].second - motion[i - 1].second) * 1000.0);
        }
        if (!steps.empty()) {
            double mean = 0.0;
            for (const double step : steps)
                mean += step;
            mean /= static_cast<double>(steps.size());
            double variance = 0.0;
            for (const double step : steps)
                variance += (step - mean) * (step - mean);
            result.lateMotionStdDevMs = std::sqrt(
                variance / static_cast<double>(steps.size()));
        }
        result.lateHandoffShare = lateFrames > 0
            ? static_cast<double>(lateHandoffFrames) /
                static_cast<double>(lateFrames)
            : 0.0;
        return result;
    }

    // Ordinary frame-time variation (+/-20%) lets a scene that uses a
    // validated 3x rung fill FIFO's spare images; a cap hides it at 2x.
    // A heavy scene validates 3x first, as in the issue #117 trace.
    std::function<double(double)> jitteredHeldSourceScenario(
            const double recoveredFps, const double dipFps = 25.0) {
        return [seed = uint32_t{117}, recoveredFps, dipFps](
                const double now) mutable {
            seed = seed * 1664525u + 1013904223u;
            const double jitter = 0.8 + 0.4 *
                static_cast<double>(seed >> 8) / static_cast<double>(1u << 24);
            const double fps = now >= 6.0 && now < 12.0 ? 18.0
                : now >= 24.0 && now < 32.0 ? dipFps : recoveredFps;
            return fps / jitter;
        };
    }

    // MAKO Gym's jitter phase alternates +/-20% intervals around its rate.
    // The steady smoothed rate lets Steady's automatic target/N cap qualify.
    std::function<double(double)> alternatingHeldSourceScenario(
            const double recoveredFps) {
        return [longInterval = false, recoveredFps](const double now) mutable {
            longInterval = !longInterval;
            const double fps = now >= 10.0 && now < 20.0 ? 18.0
                : now >= 50.0 && now < 60.0 ? 25.0 : recoveredFps;
            return fps / (longInterval ? 1.2 : 0.8);
        };
    }

    // After the Gym-style heavy scene, a game whose own absolute-cadence
    // limiter catches up when late, as many in-game FPS caps do.
    std::function<double(double)> selfLimitedHeldSourceScenario(
            const double limitFps) {
        return [limitFps, deadline = 0.0, longInterval = false](
                const double now) mutable {
            longInterval = !longInterval;
            if (now < 30.0) {
                deadline = now;
                const double fps = now >= 10.0 && now < 20.0 ? 18.0 : 40.0;
                return fps / (longInterval ? 1.2 : 0.8);
            }
            deadline += 1.0 / limitFps;
            if (now - deadline > 0.25)
                deadline = now;
            return 1.0 / std::max(0.005, deadline - now);
        };
    }

    ls::GameConf heldSourceProfile(const bool steady, const bool smooth = false) {
        ls::GameConf profile;
        profile.adaptive_auto_base_fps_cap = steady;
        profile.adaptive_fractional_real_frame_priority =
            ls::AdaptiveFractionalRealFramePriority::Auto;
        profile.target_fps = 60;
        profile.adaptive_max_multiplier = 3;
        profile.adaptive_stable_cadence = smooth;
        return profile;
    }

    std::string describeHeldSourceRun(const HeldSourceRun& run) {
        return "base=" + std::to_string(run.lateBaseFps) +
            " output=" + std::to_string(run.lateOutputFps) +
            " wait_share=" + std::to_string(run.lateWaitShare) +
            " held_probes=" + std::to_string(run.heldProbes) +
            " fractional_recoveries=" + std::to_string(run.fractionalRecoveries) +
            " accepted=" + std::to_string(run.acceptedProbes) +
            " rejected=" + std::to_string(run.rejectedProbes) +
            " native_probes=" + std::to_string(run.nativeProbes) +
            " native_recovered=" + std::to_string(run.nativeRecovered) +
            " native_rejected=" + std::to_string(run.nativeRejected) +
            " average_probes=" + std::to_string(run.nativeAverageProbes) +
            " average_rejected=" + std::to_string(run.nativeAverageRejected) +
            " settled_checks=" + std::to_string(run.settledChecks) +
            " settled_fallbacks=" + std::to_string(run.settledFallbacks) +
            " handoff_share=" + std::to_string(run.lateHandoffShare) +
            " repeats=" + std::to_string(run.lateRepeats) +
            " motion_sd=" + std::to_string(run.lateMotionStdDevMs) +
            " lifts=" + std::to_string(run.lifts) +
            " desktop_lifts=" + std::to_string(run.desktopLifts) +
            " lift_rejected=" + std::to_string(run.liftsRejected) +
            " lift_settled=" + std::to_string(run.liftsSettled) +
            " interval_placements=" + std::to_string(run.intervalPlacements);
    }

    // Black Mesa, 18 Nov 2026: a heavy scene settles Fractional at 2x. When
    // it lightens, two outputs per real frame fill ordered FIFO exactly, so
    // the source stays at half refresh and Smooth Cadence accepts that 2x.
    std::function<double(double)> twoXHeldSourceScenario(
            const double recoveredFps, const double heavyFps = 30.0) {
        return [seed = uint32_t{1118}, recoveredFps, heavyFps](
                const double now) mutable {
            seed = seed * 1664525u + 1013904223u;
            const double jitter = 0.95 + 0.1 *
                static_cast<double>(seed >> 8) / static_cast<double>(1u << 24);
            const double fps = now >= 10.0 && now < 25.0
                ? heavyFps : recoveredFps;
            return fps / jitter;
        };
    }

    void testFractionalSmoothRechecksHeldCadence() {
        // At 40 real FPS, 3x fills 120 Hz and an ordinary 2x trial fails.
        // When the game recovers, the FIFO can still hold the source at 40.
        auto profile = heldSourceProfile(false, true);
        profile.target_fps = 120;
        for (const bool vrr : {false, true}) {
            for (const double recovered : {40.0, 50.0, 60.0}) {
                const auto run = runDirectFifoHeldSource(profile,
                    [recovered](const double t) {
                        return t < 16.0 ? 50.0 : t < 29.0 ? 40.0 : recovered;
                    }, 44.0, 39.0, true, std::nullopt, 120, vrr);
                require(run.otherProbes == 1 && run.rejectedProbes == 1 &&
                        run.heldProbes == (recovered == 40.0 ? 0u : 1u) &&
                        run.fractionalRecoveries == (recovered == 50.0 ? 1u : 0u) &&
                        run.acceptedProbes == (recovered == 60.0 ? 1u : 0u) &&
                        std::abs(run.lateBaseFps - recovered) < 1.0 &&
                        run.lateOutputFps >= 117.6 && run.lateOutputFps < 122.0,
                    "held 3x did not select the proven cadence: " +
                        describeHeldSourceRun(run));
            }
        }
    }

    void testFractionalSmoothQueueTurnover() {
        Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, true, false, false, true, true);
        harness.start();
        harness.runAtFps(40.0, 20s);
        size_t trialFrames = 0;
        for (size_t i = 0; i < 400; ++i) {
            const bool trial = harness.scheduler.snapshot()
                .efficiencyProbeGenerationLimit.has_value();
            // The queued frames first drain at 60 FPS. The application
            // itself can sustain 50, so 2x must fail the final half-second.
            if (trial)
                ++trialFrames;
            const auto interval = trialFrames == 0 ? 25000us
                : trialFrames <= 30 ? 16667us : 20000us;
            harness.now += interval;
            const auto plan = harness.scheduler.planFrame(harness.now, false,
                std::nullopt, std::nullopt, std::nullopt, 0.0, std::nullopt,
                trialFrames == 0 ? 5ms : 0ms);
            harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
        }
        require(trialFrames >= 110 &&
                harness.diagnostics.count("adaptive-efficiency-probe-fractional") == 1 &&
                !harness.diagnostics.contains("adaptive-efficiency-probe-accepted") &&
                !harness.scheduler.snapshot().stableCadenceLimit &&
                harness.scheduler.validatedGenerationLimit() == 2,
            "queue turnover qualified 2x or skipped the independent mixed sample");
    }

    void testFractionalSmoothRealOnlyDelivery() {
        enum class Report { Complete, Missing, Duplicate, Unplanned };
        for (const auto report : {Report::Complete, Report::Missing,
                Report::Duplicate, Report::Unplanned}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, false, false, true, true);
            harness.start();
            harness.runAtFps(40.0, 20s);
            size_t trialFrames = 0;
            size_t realOnly = 0;
            for (size_t i = 0; i < 400; ++i) {
                const bool trial = harness.scheduler.snapshot()
                    .efficiencyProbeGenerationLimit.has_value();
                if (trial)
                    ++trialFrames;
                // A brief overshoot while the queue drains calls for one
                // real-only batch before the source settles at 50 FPS.
                harness.now += trialFrames == 0 ? 25ms : trialFrames <= 15
                    ? 17500us : trialFrames <= 26 ? 15ms : 20ms;
                const auto plan = harness.scheduler.planFrame(harness.now, false,
                    std::nullopt, std::nullopt, std::nullopt, 0.0, std::nullopt,
                    trialFrames == 0 ? 5ms : 0ms);
                if (plan.size() == 0 && trial) {
                    ++realOnly;
                    if (report != Report::Missing)
                        harness.scheduler.reportNativeFramePresented();
                    if (report == Report::Duplicate)
                        harness.scheduler.reportNativeFramePresented();
                } else if (report == Report::Unplanned && trial && trialFrames == 32) {
                    harness.scheduler.reportNativeFramePresented();
                } else {
                    harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                }
            }
            require(realOnly > 0 &&
                    harness.diagnostics.contains("adaptive-efficiency-probe-fractional") ==
                        (report == Report::Complete) &&
                    harness.diagnostics.count("adaptive-efficiency-probe-rejected") ==
                        (report == Report::Complete ? 1u : 2u),
                "mixed delivery must match each planned batch exactly once");
        }
    }

    void testFractionalSmoothRejectsUnprovenRecovery() {
        enum class Fault { Burst, Missing, Partial, Fence, Cap };
        for (const auto fault : {Fault::Burst, Fault::Missing, Fault::Partial,
                Fault::Fence, Fault::Cap}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, false, false, true, true,
                fault == Fault::Cap ? 50.0 : 0.0);
            harness.start();
            harness.runAtFps(40.0, 20s);
            require(harness.diagnostics.count("adaptive-efficiency-probe-rejected") == 1,
                "precondition: 2x was not rejected in the slow scene");

            // A sustained queue wait provides new evidence during the retry
            // delay. During the trial either the rise lasts only half a second
            // or one generated batch in the mixed sample is incomplete.
            size_t trialFrames = 0;
            for (size_t i = 0; i < 800; ++i) {
                const bool trial = harness.scheduler.snapshot()
                    .efficiencyProbeGenerationLimit.has_value();
                const bool faster = trial && (fault != Fault::Burst || trialFrames < 30);
                harness.now += faster ? 20ms : 25ms;
                const auto plan = harness.scheduler.planFrame(harness.now, false,
                    std::nullopt, std::nullopt, std::nullopt, 0.0, std::nullopt,
                    trial ? 0ms : 5ms, 0ms, fault == Fault::Fence ? 3ms : 0ms);
                if (trial)
                    ++trialFrames;
                const bool interrupt = trial && trialFrames == 25;
                if (!interrupt || fault != Fault::Missing)
                    harness.scheduler.reportGeneratedFrameDelivery({
                        plan.size(), interrupt && fault == Fault::Partial ? 0 : plan.size(),
                    });
            }
            const bool blocked = fault == Fault::Fence || fault == Fault::Cap;
            require((blocked ? trialFrames == 0 : trialFrames > 50) &&
                    harness.diagnostics.count("adaptive-efficiency-probe") ==
                        (blocked ? 1u : 2u) &&
                    harness.diagnostics.count("adaptive-efficiency-probe-rejected") ==
                        (blocked ? 1u : 2u) &&
                    !harness.diagnostics.contains("adaptive-efficiency-probe-fractional") &&
                    harness.scheduler.snapshot().stableCadenceLimit == 2,
                "an unproven recovery released 3x or bypassed the retry delay repeatedly");
        }
    }

    void testFractionalTwoXHeldSourceProbesNative() {
        // Smooth Cadence accepts the 2x that MAKO's own FIFO holds at half
        // refresh, so no plan change can reveal the recovered game. With
        // known or unknown refresh, one native probe confirms the faster
        // source and rebases the target clock on it.
        for (const std::optional<uint32_t> refresh :
                {std::optional<uint32_t>{}, std::optional<uint32_t>{60}}) {
            for (const double recovered : {45.0, 50.0, 57.0}) {
                const auto run = runDirectFifoHeldSource(
                    heldSourceProfile(false, true),
                    twoXHeldSourceScenario(recovered), 90.0, 45.0, true,
                    std::nullopt, refresh);
                const auto control = runDirectFifoHeldSource(
                    heldSourceProfile(false, true),
                    twoXHeldSourceScenario(recovered), 90.0, 45.0, false,
                    std::nullopt, refresh);
                require(control.lateBaseFps < 30.5 &&
                        control.lateWaitShare > 0.3 &&
                        control.nativeProbes == 0,
                    "the 2x held-source control no longer holds the source: " +
                        describeHeldSourceRun(control));
                require(run.lateBaseFps > recovered * 0.95 &&
                        run.lateOutputFps > 59.5 && run.nativeProbes == 1 &&
                        run.nativeRecovered == 1 && run.nativeRejected == 0,
                    "Fractional kept a recovered source at MAKO's held 2x: " +
                        describeHeldSourceRun(run));
            }
        }

        // Game Mode: Gamescope's queued presentation deadline, with and
        // without the accepted Fractional VRR FIFO handoff, which holds the
        // source the same way.
        for (const double recovered : {45.0, 50.0, 57.0}) {
            for (const bool vrr : {false, true}) {
                const auto run = runDirectFifoHeldSource(
                    heldSourceProfile(false, true),
                    twoXHeldSourceScenario(recovered), 90.0, 45.0, true,
                    std::nullopt, 60, vrr, true);
                require(run.lateBaseFps > recovered * 0.95 &&
                        run.lateOutputFps > 59.5 && run.nativeProbes == 1 &&
                        run.nativeRecovered == 1,
                    "Fractional kept a held source with a queued deadline: " +
                        describeHeldSourceRun(run));
            }
            const auto handoffControl = runDirectFifoHeldSource(
                heldSourceProfile(false, true),
                twoXHeldSourceScenario(recovered), 90.0, 45.0, false,
                std::nullopt, 60, true);
            require(handoffControl.lateBaseFps < 30.5 &&
                    handoffControl.lateHandoffShare > 0.99,
                "the VRR handoff control no longer holds the source: " +
                    describeHeldSourceRun(handoffControl));
        }

        // Without a queued deadline, as under the VRR FIFO handoff when MAKO
        // owns no output timing, a display-paced game two or three frames
        // ahead still waits on outputs queued before the probe for its next
        // intervals. It waits for display outside MAKO, so its presenting
        // thread barely enters MAKO. Those intervals must not reject the probe.
        for (const double recovered : {45.0, 50.0, 57.0}) {
            for (const bool vrr : {false, true}) {
                for (const size_t lead : {size_t{2}, size_t{3}}) {
                    const auto run = runDirectFifoHeldSource(
                        heldSourceProfile(false, true),
                        twoXHeldSourceScenario(recovered), 90.0, 45.0, true,
                        std::nullopt, 60, vrr, false, false, {}, lead, 0.0,
                        AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt,
                        true, true);
                    // A probe on mean batch timing confirms only native
                    // output that beats 30 + 30, so a game able to render
                    // exactly 45 FPS can reject it; the interval probe must
                    // still release it without a rejection of its own.
                    require(run.lateBaseFps > recovered * 0.95 &&
                            run.lateOutputFps > 59.5 &&
                            run.nativeProbes - run.nativeAverageRejected == 1 &&
                            run.nativeRecovered == 1 &&
                            run.nativeRejected == run.nativeAverageRejected &&
                            run.nativeAverageRejected <=
                                (recovered <= 45.0 ? 1U : 0U),
                        "a display-paced game " + std::to_string(lead) +
                            " frames ahead stayed held without a queued deadline: " +
                            describeHeldSourceRun(run));
                }
            }
        }
        // The same at a 120 FPS target on a 120 Hz VRR display, as Ryse: Son
        // of Rome at 2x: held at 60 real FPS while it could render 90 or 100.
        // The heavier 55 FPS scene leaves a mix whose intervals repeat the
        // batch two frames back, so either the native probe or the held lift
        // may release it.
        for (const double recovered : {90.0, 100.0}) {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = 120;
            const auto run = runDirectFifoHeldSource(profile,
                twoXHeldSourceScenario(recovered, 55.0), 90.0, 45.0, true,
                std::nullopt, 120, true, false, false, {}, 2, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true, true);
            require(run.lateBaseFps > recovered * 0.94 &&
                    run.lateOutputFps > 119.5 && run.nativeRejected == 0 &&
                    run.lateRepeats <= 3 &&
                    (run.nativeRecovered == 1 || run.lifts >= 1),
                "a display-paced 120 Hz game stayed held at 60 real FPS: " +
                    describeHeldSourceRun(run));
        }
        // A display-paced game that could exceed the display rate stays on
        // the refresh through the longer confirmation. Its native frames
        // raise the estimate to the target, which must complete the probe
        // with native output, not cancel and restart it.
        for (const uint32_t refresh : {60U, 120U}) {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = refresh;
            const double held = static_cast<double>(refresh) / 2.0;
            const auto run = runDirectFifoHeldSource(profile,
                twoXHeldSourceScenario(refresh * 1.1, held), 90.0, 45.0, true,
                std::nullopt, refresh, true, false, false, {}, 2, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true, true);
            require(run.lateBaseFps > refresh * 0.98 && run.nativeProbes == 1 &&
                    run.nativeRecovered == 1,
                "a display-paced game able to fill the display was not released: " +
                    describeHeldSourceRun(run));
        }

        // A heavier scene first settles 3x; the source still reaches its
        // recovered rate with Smooth Cadence on or off.
        for (const bool smooth : {false, true}) {
            for (const double recovered : {45.0, 57.0}) {
                const auto chain = runDirectFifoHeldSource(
                    heldSourceProfile(false, smooth),
                    twoXHeldSourceScenario(recovered, 19.0), 90.0, 45.0, true,
                    std::nullopt, 60);
                require(chain.lateBaseFps > recovered * 0.95 &&
                        chain.lateOutputFps > 59.5,
                    "Fractional kept a source held after a 3x scene: " +
                        describeHeldSourceRun(chain));
            }
        }

        // The rebased source stays released without further probes.
        const auto long_ = runDirectFifoHeldSource(
            heldSourceProfile(false, true), twoXHeldSourceScenario(50.0),
            600.0, 45.0);
        require(long_.lateBaseFps > 47.5 && long_.nativeProbes == 1,
            "a released source was held again or probed repeatedly: " +
                describeHeldSourceRun(long_));
    }

    void testFractionalDesktopTwoXRecovery() {
        // The game waits for the frame three places back to display. Private
        // acquires are free, even when MAKO's pairs hold it at half refresh.
        auto profile = heldSourceProfile(false);
        profile.target_fps = 120;
        const auto run = [](const ls::GameConf& settings,
                const double recovered, const std::optional<uint32_t> desktopHz,
                const double fenceShare = 0.0, const size_t lead = 3,
                const double heavy = 55.0) {
            return runDirectFifoHeldSource(settings,
                twoXHeldSourceScenario(recovered, heavy), 90.0, 45.0, true,
                std::nullopt, std::nullopt, false, false, false,
                [fenceShare](double) { return fenceShare; }, lead, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, 120, true, true, 0.0015,
                desktopHz);
        };
        for (const double fps : {70.0, 90.0, 100.0}) {
            const auto unknown = run(profile, fps, std::nullopt);
            require(std::abs(unknown.lateBaseFps - 60.0) < 0.5 &&
                    unknown.lateWaitShare < 0.01 && unknown.lifts == 0,
                "desktop control did not reproduce the 2x hold: " +
                    describeHeldSourceRun(unknown));
            const auto released = run(profile, fps, 120);
            require(released.desktopLifts > 0 && released.nativeProbes == 0 &&
                    released.lateBaseFps > fps * 0.90 &&
                    released.lateOutputFps > 119.5 && released.lateRepeats == 0 &&
                    released.lateHandoffShare == 0.0 && released.intervalPlacements == 0,
                "desktop Fractional failed to lift a 2x hold: " +
                    describeHeldSourceRun(released));
        }
        // With two frames in flight an isolated longer batch can break
        // phase for one window while the plan still delivers mostly pairs.
        const auto jitter = run(profile, 90.0, 120, 0.0, 2, 60.0);
        require(jitter.desktopLifts > 0 && jitter.lateBaseFps > 70.0 &&
                jitter.lateOutputFps > 119.5,
            "occasional phase misses pinned desktop Fractional at 2x: " +
                describeHeldSourceRun(jitter));

        auto smooth = profile;
        smooth.adaptive_stable_cadence = true;
        auto capped = profile;
        capped.base_fps_cap = 80;
        for (const auto& guarded : {run(smooth, 100.0, 120),
                run(capped, 100.0, 120), run(profile, 100.0, 90),
                run(profile, 100.0, 120, 0.07)}) {
            require(guarded.desktopLifts == 0 && guarded.nativeProbes == 0 &&
                    std::abs(guarded.lateBaseFps - 60.0) < 0.5,
                "desktop timing overrode a cap, policy or timing guard: " +
                    describeHeldSourceRun(guarded));
        }
    }

    void testFractionalDesktopQueuedPair() {
        // GTA V Enhanced on a 120 Hz desktop started below 63 real FPS,
        // reached 82 with FG on, then spent about 8 ms per pair acquiring
        // generated images. A rejected native probe left pairs filling FIFO
        // for nearly a minute. Model that queue at several refresh rates.
        enum class Scene { recovered, nativeRecovery, neverFaster, limited, gpuBusy, weakWait };
        for (const uint32_t hz : {60U, 90U, 120U, 144U}) {
            const auto run = [hz](const Scene scene, const bool desktop) {
                Harness harness(hz, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, std::nullopt, true, false, false, true, true,
                    0.0, false, desktop ? std::optional{hz} : std::nullopt);
                harness.start();
                auto& scheduler = harness.scheduler;
                const auto start = harness.now;
                const auto tick = std::chrono::duration_cast<TimePoint::duration>(
                    1s / static_cast<double>(hz));
                auto ready = start;
                int outputs = 1;
                HeldSourceRun result;
                while (harness.now < start + 60s) {
                    const auto elapsed = harness.now - start;
                    const bool queued = elapsed >= 12s;
                    // In the second recovery case only the first native probe
                    // sees the faster game. The next probe fails before the
                    // source recovers, so its one-minute delay is in force.
                    const bool faster = scene == Scene::nativeRecovery
                        ? (elapsed < 17s && scheduler.snapshot().nativeCadenceProbeActive) ||
                            elapsed >= 22s
                        : scene != Scene::neverFaster && ((elapsed >= 7s && !queued) ||
                            (elapsed >= 18s && scene != Scene::limited));
                    const double fps = elapsed < 7s ? 62.5 : faster ? 82.0 : 60.0;
                    const auto work = std::chrono::duration_cast<TimePoint::duration>(
                        1s * (120.0 / hz / fps));
                    // The game can work two refresh periods ahead. Once FIFO
                    // fills, each output must retire before another can enter.
                    ready = std::max(ready, harness.now - 2 * tick) + work;
                    harness.now = queued ? std::max(ready, harness.now + outputs * tick)
                        : harness.now + work;
                    const auto wait = queued && outputs == 2
                        ? (scene == Scene::weakWait ? tick / 4 : tick * 95 / 100)
                        : TimePoint::duration::zero();
                    const auto fence = scene == Scene::gpuBusy ? tick / 5 : 5us;
                    const auto plan = scheduler.planFrame(harness.now, false,
                        std::nullopt, std::nullopt, std::nullopt, 0.0, 0.88,
                        wait, TimePoint::duration::zero(), fence);
                    if (plan.empty())
                        scheduler.reportNativeFramePresented();
                    else
                        scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                    outputs = 1 + static_cast<int>(plan.size());
                    if (harness.now >= start + 30s) {
                        result.lateBaseFps += 1.0 / 30.0;
                        result.lateOutputFps += outputs / 30.0;
                    }
                }
                for (const auto& event : harness.diagnostics.events) {
                    result.desktopLifts += event.operation == "fractional-held-lift" &&
                        event.reason == "desktop-queue-2x";
                    result.liftsRejected += event.operation == "fractional-held-lift-rejected";
                }
                for (const auto& probe : harness.diagnostics.nativeProbes) {
                    result.nativeProbes += probe.operation == "dynamic-cadence-probe-start";
                    result.nativeRecovered += probe.operation == "dynamic-cadence-recovered";
                    result.nativeRejected += probe.operation == "dynamic-cadence-probe-rejected";
                }
                return result;
            };

            const auto control = run(Scene::recovered, false);
            require(control.nativeRejected == 1 && control.desktopLifts == 0 &&
                    std::abs(control.lateBaseFps - hz * 0.5) < 0.1,
                "control did not hold pairs after a rejection: " + describeHeldSourceRun(control));
            const auto released = run(Scene::recovered, true);
            require(released.nativeProbes == 1 && released.nativeRejected == 1 &&
                    released.desktopLifts > 0 && released.lateBaseFps > hz * 0.63 &&
                    released.lateOutputFps > hz - 0.5,
                "queued pairs held a faster desktop game: " + describeHeldSourceRun(released));
            const auto relocked = run(Scene::nativeRecovery, true);
            require(relocked.nativeRecovered == 1 && relocked.nativeRejected == 1 &&
                    relocked.desktopLifts > 0 && relocked.lateBaseFps > hz * 0.63 &&
                    relocked.lateOutputFps > hz - 0.5,
                "a native recovery was lost on return to pairs: " + describeHeldSourceRun(relocked));
            for (const auto guard : {Scene::neverFaster, Scene::gpuBusy, Scene::weakWait}) {
                const auto guarded = run(guard, true);
                require(guarded.desktopLifts == 0,
                    "desktop queue step lacked evidence: " + describeHeldSourceRun(guarded));
            }
            const auto limited = run(Scene::limited, true);
            require(limited.desktopLifts == 1 && limited.liftsRejected == 1 &&
                    std::abs(limited.lateBaseFps - hz * 0.5) < 0.1 &&
                    limited.lateOutputFps > hz - 0.1,
                "a game-side limit retriggered a queue step: " + describeHeldSourceRun(limited));
        }
    }

    void testFractionalDesktopTwoXLimiter() {
        auto profile = heldSourceProfile(false);
        profile.target_fps = 120;
        for (const bool initiallyFaster : {false, true}) {
            const auto run = [&](const std::optional<uint32_t> desktopHz) {
                return runDirectFifoHeldSource(profile,
                    [initiallyFaster](const double now) {
                        return initiallyFaster && now < 10.0 ? 100.0 : 60.0;
                    }, 630.0, 10.0, true, std::nullopt, std::nullopt, false,
                    false, false, {}, 3, 0.0, AdaptiveRecoveryPolicy::OrderedSdr,
                    120, true, true, 0.0, desktopHz);
            };
            // Switching on the game's limiter can itself repeat refreshes.
            // Count only the extra repeats a rejected step costs.
            const auto control = run(std::nullopt);
            const auto limited = run(120);
            require((initiallyFaster ? limited.desktopLifts > 0 : limited.lifts == 0) &&
                    limited.lifts <= 5 && limited.liftsRejected == limited.lifts &&
                    limited.nativeProbes == 0 &&
                    limited.lateRepeats <= control.lateRepeats + 3 * limited.lifts &&
                    std::abs(limited.lateBaseFps - control.lateBaseFps) < 0.05 &&
                    limited.lateOutputFps >= control.lateOutputFps - 0.2,
                "a desktop game at its own cap kept losing refreshes: " +
                    describeHeldSourceRun(limited) + " control: " +
                    describeHeldSourceRun(control));
        }
    }

    void testFractionalHeldSourceProbeNeedsHeldEvidence() {
        // A genuinely slow source waits on nothing: no native frame is spent.
        for (const double fps : {29.0, 30.0, 31.0, 33.0}) {
            const auto slow = runDirectFifoHeldSource(
                heldSourceProfile(false, true),
                twoXHeldSourceScenario(fps, fps), 300.0, 30.0);
            require(slow.nativeProbes == 0 && slow.lateOutputFps > 59.0,
                "a genuinely slow Fractional source started a native probe: " +
                    describeHeldSourceRun(slow));
        }

        // Held, but projected below the 25% rise the probe must confirm.
        const auto marginal = runDirectFifoHeldSource(
            heldSourceProfile(false, true), twoXHeldSourceScenario(36.0),
            300.0, 45.0);
        require(marginal.nativeProbes == 0,
            "a projected rise below the probe threshold started a probe: " +
                describeHeldSourceRun(marginal));

        // Steady's half-target cap is a deliberate real-frame limit.
        for (const double recovered : {45.0, 57.0}) {
            const auto steady = runDirectFifoHeldSource(
                heldSourceProfile(true, true),
                twoXHeldSourceScenario(recovered), 90.0, 45.0, true,
                std::nullopt, 60);
            require(steady.nativeProbes == 0 && steady.lateBaseFps < 30.5,
                "Steady's automatic cap started a Fractional held probe: " +
                    describeHeldSourceRun(steady));
        }

        // Steady's VRR FIFO handoff keeps its 2x by design.
        const auto steadyHandoff = runDirectFifoHeldSource(
            heldSourceProfile(true, true), twoXHeldSourceScenario(50.0), 90.0,
            45.0, true, std::nullopt, 60, true);
        require(steadyHandoff.nativeProbes == 0 &&
                steadyHandoff.lateBaseFps < 30.5,
            "Steady's VRR handoff started a Fractional held probe: " +
                describeHeldSourceRun(steadyHandoff));

        // Dynamic Cadence Recovery keeps ownership of its own native probes.
        auto recovery = heldSourceProfile(false, true);
        recovery.dynamic_cadence_recovery = true;
        const auto owned = runDirectFifoHeldSource(recovery,
            twoXHeldSourceScenario(50.0), 90.0, 45.0);
        require(owned.nativeProbes == 0,
            "a held-source probe ran beside Dynamic Cadence Recovery: " +
                describeHeldSourceRun(owned));
    }

    void testFractionalHeldSourceProbeBacksOff() {
        // An in-game limiter that catches up can wait on MAKO's queue but
        // cannot rise. Rejected probes back off one, two, then five minutes
        // and never cost base or output rate. The earlier unlimited scene
        // may spend one probe before the limiter's ladder starts.
        for (const double limit : {25.0, 28.0, 30.0, 31.0}) {
            for (const bool smooth : {false, true}) {
                const auto run = runDirectFifoHeldSource(
                    heldSourceProfile(false, smooth),
                    selfLimitedHeldSourceScenario(limit), 630.0, 30.0, true,
                    std::nullopt, 60);
                const auto control = runDirectFifoHeldSource(
                    heldSourceProfile(false, smooth),
                    selfLimitedHeldSourceScenario(limit), 630.0, 30.0, false,
                    std::nullopt, 60);
                require(run.nativeRecovered == 0 && run.nativeProbes <= 5 &&
                        run.lateBaseFps >= control.lateBaseFps - 0.05 &&
                        run.lateOutputFps >= control.lateOutputFps - 0.2,
                    "a self-limited source repeated native probes or lost rate: " +
                        describeHeldSourceRun(run) + " control: " +
                        describeHeldSourceRun(control));
            }
        }

        // The same limiter in a display-paced game under the VRR handoff
        // without a queued deadline. Once released, a limiter that fell
        // behind catches up at the display rate, which must not pass for a
        // recovery below the 37.5 FPS threshold. The queued-output allowance
        // spends at most two more native frames per rejected probe, and each
        // native frame of a 30 FPS source shows for two 60 Hz refreshes. The
        // held lift may raise such a game toward its limiter; the step it
        // cannot follow costs as much as a rejected probe.
        for (const double limit : {30.0, 31.0, 33.0, 36.5}) {
            for (const size_t lead : {size_t{2}, size_t{3}}) {
                const auto displayPaced = [&](const bool evidence) {
                    return runDirectFifoHeldSource(heldSourceProfile(false, true),
                        selfLimitedHeldSourceScenario(limit), 630.0, 30.0,
                        evidence, std::nullopt, 60, true, false, false, {}, lead,
                        0.0, AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt,
                        true, true);
                };
                const auto run = displayPaced(true);
                const auto control = displayPaced(false);
                require(run.nativeRecovered == 0 && run.nativeProbes <= 5 &&
                        run.lateBaseFps >= control.lateBaseFps - 0.05 &&
                        run.lateOutputFps >= control.lateOutputFps - 0.2 &&
                        run.lateRepeats <= control.lateRepeats +
                            3 * (run.nativeProbes + run.liftsRejected),
                    "a display-paced self-limited source lost rate or repeated "
                        "frames through its queued-output allowance: " +
                        describeHeldSourceRun(run) + " control: " +
                        describeHeldSourceRun(control));
            }
        }

        // With a known queued deadline the catch-up at the display rate is
        // the same. At a 120 FPS target on a 120 Hz VRR display, a limiter at
        // 61.8 or 66 FPS held at 60 used to pass as a recovery and fall back,
        // dozens of times, with hundreds of repeated refreshes.
        for (const double limit : {61.8, 66.0}) {
            for (const size_t lead : {size_t{2}, size_t{3}}) {
                auto profile = heldSourceProfile(false, true);
                profile.target_fps = 120;
                const auto withDeadline = [&](const bool evidence) {
                    return runDirectFifoHeldSource(profile,
                        selfLimitedHeldSourceScenario(limit), 330.0, 30.0,
                        evidence, std::nullopt, 120, true, true, false, {}, lead,
                        0.0, AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt,
                        true, true);
                };
                const auto run = withDeadline(true);
                const auto control = withDeadline(false);
                require(run.nativeRecovered == 0 && run.nativeProbes <= 5 &&
                        run.lateOutputFps >= control.lateOutputFps - 0.2 &&
                        run.lateRepeats <= control.lateRepeats + 3 * run.nativeProbes,
                    "a display-paced limiter with a queued deadline passed as a "
                        "recovery: " + describeHeldSourceRun(run) + " control: " +
                        describeHeldSourceRun(control));
            }
        }

        // A limiter exactly at the held 30 FPS also waits outside MAKO and
        // repeats every 2x batch, so its probes take the display-paced
        // path. The intervals they discard must not make the window read
        // as a mix that starts held lifts, which each cost repeated
        // refreshes for a source that cannot rise.
        for (const bool vrr : {false, true}) {
            for (const bool deadline : {false, true}) {
                auto profile = heldSourceProfile(false, false);
                profile.target_fps = 60;
                const auto run = runDirectFifoHeldSource(profile,
                    selfLimitedHeldSourceScenario(30.0), 330.0, 30.0, true,
                    std::nullopt, 60, vrr, deadline, false, {}, 0, 0.0,
                    AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true);
                require(run.nativeRecovered == 0 && run.lifts == 0 &&
                        run.lateRepeats <= 2 * run.nativeProbes,
                    "rejected probes of a source at the held rate started "
                        "held lifts: " + describeHeldSourceRun(run));
            }
        }
    }

    void testFractionalSelfPacedHalfRefresh() {
        // A game rendering at half refresh before FG can keep that rate
        // through a change of reported Hz. Its two-output batches then
        // match every real interval, even though MAKO is not holding it.
        for (const uint32_t hz : {60U, 90U, 120U}) {
            const auto run = [&](bool changeRefresh, bool fasterStart,
                    bool queueWait) {
                Harness harness(hz, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, hz, true, false, false, true, true);
                harness.start();
                auto& scheduler = harness.scheduler;
                const auto interval = [](double fps) {
                    return std::chrono::duration_cast<TimePoint::duration>(
                        std::chrono::duration<double>(1.0 / fps));
                };
                const auto halfRate = interval(hz * 0.5);
                if (changeRefresh)
                    scheduler.updateGamescopeRefreshRate(harness.now, hz * 3 / 4);
                const auto restore = harness.now + 12s;
                const auto slow = harness.now + 6s;
                bool restored = false;
                while (harness.now < restore + 15s) {
                    if (!restored && harness.now >= restore) {
                        scheduler.updateGamescopeRefreshRate(harness.now, hz);
                        restored = true;
                    }
                    harness.now += fasterStart && harness.now < slow
                        ? interval(hz * 0.75) : halfRate;
                    const bool waiting = queueWait && restored;
                    const auto plan = scheduler.planFrame(harness.now, false,
                        std::nullopt, std::nullopt, std::nullopt, 0.0,
                        waiting ? 0.3 : 0.05,
                        waiting ? halfRate / 4 : TimePoint::duration::zero());
                    if (plan.empty())
                        scheduler.reportNativeFramePresented();
                    else
                        scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                    if (scheduler.snapshot().nativeCadenceProbeActive)
                        return true;
                    if (restored && !fasterStart && !queueWait)
                        require(plan.size() == 1,
                            "half-refresh delivery lost its generated frame");
                }
                return false;
            };
            require(!run(true, false, false) && !run(false, false, false),
                "a self-paced half-refresh source triggered a native probe");
            require(run(true, true, false),
                "half-refresh timing hid a previously faster source");
            require(run(true, false, true),
                "half-refresh timing hid a measured queue wait");
        }
    }

    void testFractionalHeldTwoXMeasurementNoise() {
        // GTA V Enhanced, 18 December 2026: Fractional at a 120 FPS target
        // on 120 Hz Gaming Mode with a 3x ceiling and Smooth Cadence off.
        // MAKO's queue held the game at 60 real FPS: each frame waited about
        // 8.1 ms in generated-image acquires and none on prior GPU work. Its
        // one-second windows averaged 1.998-2.003 outputs per real frame,
        // so a strict 2x check passed fewer than half of them and the
        // native probe came 11-15 seconds late or not at all. That spread
        // must start the probe as promptly as exact timing.
        using namespace std::chrono;
        const auto interval = [](const double seconds) {
            return duration_cast<TimePoint::duration>(
                duration<double>(seconds));
        };
        const auto run = [&](const std::function<double(size_t)>& heldInterval,
                const double queueWaitSeconds) {
            Harness harness(120, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, false, false, true, true);
            harness.start();
            auto& scheduler = harness.scheduler;
            const auto fence = interval(0.00001);
            // Generation settles at 2x on a 60 FPS game, then a 45 FPS
            // scene validates 3x, as GTA V's did before its holds.
            const auto heavyFrom = harness.now + 6s;
            const auto heldFrom = harness.now + 18s;
            std::optional<double> probeAfter;
            for (size_t frame = 0; harness.now < heldFrom + 30s; ++frame) {
                const bool heavy = harness.now >= heavyFrom &&
                    harness.now < heldFrom;
                const double seconds = heavy ? 1.0 / 45.0
                    : heldInterval(frame);
                harness.now += interval(seconds);
                const bool held = harness.now >= heldFrom;
                const auto plan = scheduler.planFrame(harness.now, false,
                    std::nullopt, std::nullopt, std::nullopt, 0.0,
                    std::nullopt,
                    interval(held ? queueWaitSeconds : 0.0),
                    TimePoint::duration::zero(), fence);
                if (plan.empty())
                    scheduler.reportNativeFramePresented();
                else
                    scheduler.reportGeneratedFrameDelivery(
                        {plan.size(), plan.size()});
                if (held && scheduler.snapshot().nativeCadenceProbeActive) {
                    probeAfter = duration<double>(
                        harness.now - heldFrom).count();
                    break;
                }
            }
            require(scheduler.snapshot().validatedGenerationLimit == 2,
                "the heavy scene did not validate 3x before the hold");
            size_t heldProbes = 0;
            for (const auto& probe : harness.diagnostics.nativeProbes)
                heldProbes += probe.operation == "dynamic-cadence-probe-start" &&
                    probe.reason == "fifo-held-source";
            require(!probeAfter || heldProbes == 1,
                "a held 2x started its native probe for another reason");
            return probeAfter;
        };
        const double pair = 2.0 / 120.0;
        // Exact display timing remains the control.
        const auto exact = run([&](size_t) { return pair; }, 0.0081);
        require(exact && *exact <= 5.0,
            "the exact held 2x control no longer probes promptly");
        // GTA V's spread: windows alternate just above and below 2x. A
        // window at or below 2x starts the hold and the next continues it.
        const double framesPerWindow = 60.0;
        const auto straddling = run([&](const size_t frame) {
            const bool above = (static_cast<size_t>(
                static_cast<double>(frame) / framesPerWindow) % 2) == 0;
            return pair * (above ? 1.0012 : 0.9990);
        }, 0.0081);
        require(straddling && *straddling <= *exact + 1.0,
            "measurement noise around 2x delayed the held-source probe");
        // At 2.05 outputs per real frame the source falls short of the
        // 2x rung, so the lower-rung trial, not the native probe, owns it.
        const auto lowerRung = run([&](size_t) { return pair * 1.025; },
            0.0081);
        require(!lowerRung,
            "a held source below the 2x rung started a native probe");
        // Without queue waits only batch timing remains, which a game's own
        // limit just below half refresh matches too: it keeps the strict
        // bound, so a 59.94 FPS limiter never starts a native probe.
        const auto limiter = run([](size_t) { return 1.0 / 59.94; }, 0.0);
        require(!limiter,
            "a game at its own 59.94 FPS limit started a native probe");
    }

    void testFractionalLiveGamescopeRefresh() {
        // The applied target is constant. Real frames wait in ordered
        // present for two outputs, with no private acquire wait. Only
        // the current Gamescope rate can identify this batch lock.
        for (const uint32_t hz : {60U, 90U, 120U}) {
            const auto interval = std::chrono::duration_cast<TimePoint::duration>(
                std::chrono::duration<double>(2.0 / hz));
            for (const auto other : {std::optional<uint32_t>{},
                    std::optional<uint32_t>{72}}) {
                Harness harness(hz, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, other, true, false, false, true, true);
                harness.start();
                auto& scheduler = harness.scheduler;
                const auto reachesProbe = [&](const size_t frames) {
                    for (size_t i = 0; i < frames; ++i) {
                        harness.now += interval;
                        const auto plan = scheduler.planFrame(harness.now, false,
                            std::nullopt, std::nullopt, std::nullopt, 0.0,
                            1.0, TimePoint::duration::zero());
                        scheduler.reportGeneratedFrameDelivery({
                            plan.size(), plan.size()});
                        if (scheduler.snapshot().nativeCadenceProbeActive)
                            return true;
                    }
                    return false;
                };
                require(!reachesProbe(6 * hz),
                    "missing or mismatched refresh authorized a held probe");
                const auto before = scheduler.snapshot();
                scheduler.updateGamescopeRefreshRate(harness.now, hz);
                const auto after = scheduler.snapshot();
                require(before.validatedGenerationLimit == 1 &&
                        after.validatedGenerationLimit == before.validatedGenerationLimit &&
                        after.smoothedBaseFps == before.smoothedBaseFps &&
                        after.targetOutputClockActive == before.targetOutputClockActive &&
                        !scheduler.historyWarmupActive(),
                    "a refresh report restarted the unchanged Fractional plan");
                require(reachesProbe(3 * hz),
                    "late Gamescope refresh did not reach held-source recovery");
                scheduler.updateGamescopeRefreshRate(harness.now, hz);
                require(scheduler.snapshot().nativeCadenceProbeActive,
                    "an identical report interrupted a held probe");
                scheduler.updateGamescopeRefreshRate(harness.now, other);
                require(!scheduler.snapshot().nativeCadenceProbeActive &&
                        !reachesProbe(3 * hz),
                    "held recovery retained stale refresh timing");
                scheduler.updateGamescopeRefreshRate(harness.now, hz);
                require(!reachesProbe(hz / 2) && reachesProbe(3 * hz),
                    "reconnected feedback must collect a fresh timing window");
            }
        }
    }

    void testGameModeBatchLockedHeldSourceProbesNative() {
        // Gamescope blocks each ordered present until its output reaches
        // the display, so a held source waits in present, not in MAKO's
        // acquires: every real interval repeats the previous batch's
        // display time. The heavy scene is GPU-bound, so MAKO waits on its
        // prior GPU work there and that scene is never probed. With known
        // refresh the lock then releases a held 2x and the 40 + 20 mix
        // (80 + 40 at 120 Hz) once the scene lightens.
        const std::function<double(double)> heavyGpuBound =
            [](const double now) { return now >= 10.0 && now < 25.0 ? 0.15 : 0.0; };
        const auto gameMode = [&](const double recovered, const double heavy,
                const std::optional<uint32_t> refresh) {
            return runDirectFifoHeldSource(heldSourceProfile(false, true),
                twoXHeldSourceScenario(recovered, heavy), 90.0, 45.0, true,
                std::nullopt, refresh, false, true, true, heavyGpuBound);
        };
        for (const double heavy : {30.0, 40.0}) {
            for (const double recovered : {65.0, 80.0}) {
                const auto run = gameMode(recovered, heavy, 60);
                const auto control = gameMode(recovered, heavy, std::nullopt);
                require(control.lateBaseFps < heavy + 1.0,
                    "the present-blocking control no longer holds the "
                    "source: " + describeHeldSourceRun(control));
                require(run.lateBaseFps > 57.0 && run.lateOutputFps > 59.5 &&
                        run.nativeProbes == 1 && run.nativeRecovered == 1,
                    "a batch-locked held source stayed at " +
                        std::to_string(heavy) + " FPS: " +
                        describeHeldSourceRun(run));
            }
        }
        const auto nearRefresh = gameMode(57.0, 30.0, 60);
        require(nearRefresh.lateBaseFps > 57.0 * 0.95 &&
                nearRefresh.nativeRecovered == 1,
            "a held source near refresh did not reach native output: " +
                describeHeldSourceRun(nearRefresh));
        // Below near-target, each generated output still takes a refresh
        // from the source, so the released mix settles under its limit.
        const auto mixed = gameMode(50.0, 30.0, 60);
        require(mixed.lateBaseFps > 40.0 && mixed.lateOutputFps > 59.5 &&
                mixed.nativeRecovered == 1,
            "a held 50 FPS source stayed near the 30 FPS hold: " +
                describeHeldSourceRun(mixed));

        // A source at its own limit presents later than the previous
        // batch on its short batches, so it is not locked.
        for (const double fps : {40.0, 45.0, 50.0}) {
            const auto bound = runDirectFifoHeldSource(
                heldSourceProfile(false, true),
                twoXHeldSourceScenario(fps, fps), 300.0, 30.0, true,
                std::nullopt, 60, false, true, true);
            require(bound.nativeProbes == 0 && bound.lateOutputFps > 59.0,
                "a source at its own limit started a batch-locked probe: " +
                    describeHeldSourceRun(bound));
        }

        // A GPU-bound source at exactly half refresh is locked but waits on
        // MAKO's prior GPU work, so it is not probed.
        const std::function<double(double)> gpuBound =
            [](const double) { return 0.15; };
        const auto gpuExact = runDirectFifoHeldSource(
            heldSourceProfile(false, true), twoXHeldSourceScenario(30.0, 30.0),
            300.0, 30.0, true, std::nullopt, 60, false, true, true, gpuBound);
        require(gpuExact.nativeProbes == 0 && gpuExact.lateBaseFps > 29.0,
            "a GPU-bound half-refresh source started a probe: " +
                describeHeldSourceRun(gpuExact));
        // A CPU-limited one cannot be told apart from a held source, so it
        // is probed, rejected and backed off without losing rate.
        const auto cpuExact = runDirectFifoHeldSource(
            heldSourceProfile(false, true), twoXHeldSourceScenario(30.0, 30.0),
            630.0, 30.0, true, std::nullopt, 60, false, true, true);
        require(cpuExact.nativeRecovered == 0 && cpuExact.nativeProbes <= 4 &&
                cpuExact.lateBaseFps > 29.0 && cpuExact.lateOutputFps > 59.0,
            "a CPU-limited half-refresh source repeated probes or lost "
            "rate: " + describeHeldSourceRun(cpuExact));
    }

    void testFractionalHeldLiftRaisesMixedCadence() {
        // DXVK lets a game run up to three frames ahead of its presenting
        // thread. With Gamescope's blocking presents, MAKO's batches then set
        // a held source's frame times: after a heavy scene a mix such as
        // 80 + 40 at 120 Hz (40 + 20 here) keeps its old real rate, and its
        // generated frames land in the short intervals. Held windows raise
        // the planned real rate until the game's own rate sets the mix,
        // including above 2x, and a native-capable game reaches native.
        const auto gameMode = [&](const double recovered, const double heavy,
                const bool recovery, const bool smooth,
                const std::function<double(double)>& renderFence = {}) {
            return runDirectFifoHeldSource(heldSourceProfile(false, smooth),
                twoXHeldSourceScenario(recovered, heavy), 120.0, 60.0, true,
                recovery, 60, false, true, true, renderFence, 3);
        };
        for (const bool smooth : {true, false}) {
            for (const auto& [heavy, recovered] :
                    std::array<std::pair<double, double>, 4>{{
                        {40.0, 44.0}, {40.0, 48.0}, {40.0, 52.0},
                        {24.0, 28.0}}}) {
                const auto run = gameMode(recovered, heavy, true, smooth);
                const auto control = gameMode(recovered, heavy, false, smooth);
                require(control.lateBaseFps < heavy + 0.5,
                    "the pipelined control no longer holds the mix: " +
                        describeHeldSourceRun(control));
                // A queued burst must not pass for a recovered native rate.
                require(run.lateBaseFps > recovered * 0.97 &&
                        run.lateOutputFps > 59.5 && run.lateRepeats <= 1 &&
                        run.nativeRecovered == 0 && run.lifts >= 1,
                    "a held " + std::to_string(heavy) + " FPS mix did not "
                        "rise to its " + std::to_string(recovered) +
                        " FPS source: " + describeHeldSourceRun(run));
            }
            const auto native = gameMode(80.0, 40.0, true, smooth);
            require(native.lateBaseFps > 59.5 && native.lateRepeats == 0,
                "a held mix did not reach native output: " +
                    describeHeldSourceRun(native));

            // A source at its own limit is not held: it keeps its rate, and
            // the few steps it cannot follow end without repeated frames.
            for (const double fps : {40.0, 45.0}) {
                const auto bound = gameMode(fps, fps, true, smooth);
                require(bound.lateBaseFps > fps * 0.98 &&
                        bound.lateOutputFps > 59.5 && bound.lateRepeats <= 1 &&
                        bound.liftsRejected <= 3,
                    "a source at its own limit lost rate or repeated lifts: " +
                        describeHeldSourceRun(bound));
            }
        }

        // A GPU-bound mix waits on MAKO's prior GPU work and is not lifted.
        const std::function<double(double)> gpuBound =
            [](const double) { return 0.15; };
        const auto gpu = gameMode(48.0, 40.0, true, true, gpuBound);
        require(gpu.lifts == 0,
            "a GPU-bound mix was lifted: " + describeHeldSourceRun(gpu));
    }

    void testFractionalHeldLiftReleasesLagLockedMix() {
        // DXVK and VKD3D-Proton let a game start a frame once an earlier one
        // has been displayed. Held in a Fractional mix, its intervals repeat
        // MAKO's batch two or three frames back rather than the previous one,
        // so whatever rate MAKO plans sustains itself. Without Smooth
        // Cadence's single-size rung nothing released it: limiters at 30 and
        // 36 FPS ran at 21 at 60 Hz, and one at 72 ran at 48 or 55 at 120 Hz.
        struct LimitCase {
            uint32_t refresh;
            size_t lead;
            double limit;
        };
        for (const auto& limitCase : std::array<LimitCase, 4>{{
                {60, 2, 30.0}, {60, 2, 36.0}, {120, 2, 72.0}, {120, 3, 72.0}}}) {
            // Named copies: the portable builder's Clang cannot capture
            // structured bindings in the lambda below.
            const auto refresh = limitCase.refresh;
            const auto lead = limitCase.lead;
            const auto limit = limitCase.limit;
            auto profile = heldSourceProfile(false, false);
            profile.target_fps = refresh;
            const auto displayPaced = [&](const bool evidence) {
                return runDirectFifoHeldSource(profile,
                    selfLimitedHeldSourceScenario(limit), 330.0, 30.0, evidence,
                    std::nullopt, refresh, false, false, false, {}, lead, 0.0,
                    AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true, true);
            };
            const auto run = displayPaced(true);
            const auto control = displayPaced(false);
            require(run.lateBaseFps > limit * 0.97 &&
                    control.lateBaseFps < limit * 0.85 &&
                    run.lateOutputFps >= control.lateOutputFps - 0.2 &&
                    run.lateRepeats <= control.lateRepeats +
                        3 * (run.nativeProbes + run.liftsRejected),
                "a lag-locked display-paced mix stayed below its limiter: " +
                    describeHeldSourceRun(run) + " control: " +
                    describeHeldSourceRun(control));
        }

        // After a heavier scene, a game two frames ahead that can render 114
        // FPS at 120 Hz stayed at 80.
        {
            auto profile = heldSourceProfile(false, false);
            profile.target_fps = 120;
            const auto run = runDirectFifoHeldSource(profile,
                twoXHeldSourceScenario(114.0, 60.0), 120.0, 45.0, true,
                std::nullopt, 120, false, false, false, {}, 2, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true, true);
            require(run.lateBaseFps > 114.0 * 0.95 &&
                    run.lateOutputFps > 119.5 && run.lateRepeats <= 2,
                "a lag-locked game recovering to 114 FPS stayed held: " +
                    describeHeldSourceRun(run));
        }

        // A game at its own limit matches every earlier batch equally or
        // none, so it never starts a lag-locked step.
        for (const double limit : {33.0, 36.0}) {
            const auto run = runDirectFifoHeldSource(
                heldSourceProfile(false, false),
                selfLimitedHeldSourceScenario(limit), 330.0, 30.0, true,
                std::nullopt, 60, false, false, false, {}, 0, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true);
            require(run.lifts == 0 && run.lateBaseFps > limit - 0.1,
                "a source at its own limit started a held lift: " +
                    describeHeldSourceRun(run));
        }
    }

    void testFractionalHeldProbeLadderSurvivesOwnCap() {
        // Smooth Cadence's 2x convergence trial holds a game capped at 33 FPS
        // at 30 about once a minute, and each failed trial leaves held windows
        // that start a native probe the 25% rule must reject. For a game that
        // waits for display, each rejected probe repeats refreshes, so sitting
        // at its own cap between trials must not clear the back-off; without
        // that rule a three-frame-lead game took 10 probes in ten minutes.
        for (const bool vrr : {false, true}) {
            for (const size_t lead : {size_t{2}, size_t{3}}) {
                const auto run = runDirectFifoHeldSource(
                    heldSourceProfile(false, true),
                    selfLimitedHeldSourceScenario(33.0), 630.0, 30.0, true,
                    std::nullopt, 60, vrr, false, false, {}, lead, 0.0,
                    AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true, true);
                require(run.nativeProbes <= 5 && run.nativeRecovered == 0 &&
                        run.lateRepeats <= 3 * run.nativeProbes,
                    "a display-paced source at its own cap kept clearing the "
                        "probe back-off: " + describeHeldSourceRun(run));
            }
        }
        // A game with no lead pays nothing for a rejected probe, so it keeps
        // the prompt reset that lets a new scene probe at once.
        for (const bool vrr : {false, true}) {
            const auto run = runDirectFifoHeldSource(
                heldSourceProfile(false, true),
                selfLimitedHeldSourceScenario(33.0), 630.0, 30.0, true,
                std::nullopt, 60, vrr, false, false, {}, 0, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true);
            require(run.nativeRecovered == 0 && run.lateRepeats == 0 &&
                    run.lateBaseFps > 32.9,
                "a capped source paid for its rejected probes: " +
                    describeHeldSourceRun(run));
        }

        // After those rejections, a heavy 22 FPS scene and then a game that
        // can render 55 must not wait out the five-minute back-off, with or
        // without a lead. Without VRR, a catch-up limiter with no lead keeps
        // waiting in MAKO's queue at its own cap, so no window reads as free
        // and its back-off has never reset there; that case is not covered.
        for (const bool vrr : {false, true}) {
          for (const size_t lead : {size_t{0}, size_t{3}}) {
            if (!vrr && lead == 0)
                continue;
            const std::function<double(double)> capped =
                selfLimitedHeldSourceScenario(33.0);
            const std::function<double(double)> recovered =
                twoXHeldSourceScenario(55.0, 22.0);
            const auto run = runDirectFifoHeldSource(
                heldSourceProfile(false, true),
                [capped, recovered](const double now) mutable {
                    return now < 240.0 ? capped(now) : recovered(now - 230.0);
                }, 330.0, 300.0, true,
                std::nullopt, 60, vrr, false, false, {}, lead, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true, lead > 0);
            require(run.lateBaseFps > 55.0 * 0.95 && run.lateOutputFps > 59.5,
                "a new scene waited out the probe back-off of a capped one: " +
                    describeHeldSourceRun(run));
          }
        }
    }

    void testFractionalHeldLiftCoexistsAcrossModes() {
        // The held lift must fit every presentation path and mode around it.
        // Each row replays a heavy scene at two thirds of the target, then a
        // game that can render 80% of it: Black Mesa's 80 + 40 at 120 Hz for
        // a game able to render 96 FPS, and the same ratio at 60 Hz. The game
        // runs three frames ahead of its presenting thread, as with DXVK.
        struct Transport {
            std::string_view name;
            bool knownRefresh{false};
            bool presentBlocks{false};
            bool queuedDeadline{false};
            bool vrrHandoff{false};
            size_t depth{0};
        };
        // Gaming Mode blocks each present until it is shown; MAKO's isolated
        // bridge also reports the deadline of its last queued output; under
        // VRR Smooth Cadence can hand an accepted cadence to FIFO; on the
        // desktop MAKO's acquires wait and the refresh is unknown.
        constexpr std::array transports{
            Transport{"gaming-mode", true, true, false, false, 3},
            Transport{"bridge", true, true, true, false, 3},
            Transport{"vrr", true, true, false, true, 3},
            Transport{"desktop", false, false, false, false, 0},
        };
        enum class Mode { Automatic, High, Headroom, Steady, Recovery, Hdr };
        const auto modeName = [](const Mode mode) {
            switch (mode) {
            case Mode::Automatic: return "fractional-automatic";
            case Mode::High: return "fractional-high-priority";
            case Mode::Headroom: return "fractional-gpu-headroom";
            case Mode::Steady: return "steady";
            case Mode::Recovery: return "fractional-dynamic-recovery";
            case Mode::Hdr: return "fractional-nonblocking-hdr";
            }
            return "";
        };
        const bool print = std::getenv("MAKO_PRINT_LIFT_MATRIX") != nullptr;
        for (const uint32_t hz : {60u, 120u}) {
            const double target = static_cast<double>(hz);
            const double heavy = target * 2.0 / 3.0;
            const double recovered = target * 0.8;
            for (const auto& transport : transports) {
                for (const Mode mode : {Mode::Automatic, Mode::High,
                        Mode::Headroom, Mode::Steady, Mode::Recovery,
                        Mode::Hdr}) {
                    for (const bool smooth : {true, false}) {
                        auto profile = heldSourceProfile(mode == Mode::Steady,
                            smooth);
                        profile.target_fps = hz;
                        if (mode == Mode::High)
                            profile.adaptive_fractional_real_frame_priority =
                                ls::AdaptiveFractionalRealFramePriority::High;
                        if (mode == Mode::Recovery)
                            profile.dynamic_cadence_recovery = true;
                        const double headroomCap = mode == Mode::Headroom
                            ? recovered - target / 15.0 : 0.0;
                        const auto run = [&](const bool recovery,
                                const double sourceHeavy) {
                            return runDirectFifoHeldSource(profile,
                                twoXHeldSourceScenario(recovered, sourceHeavy),
                                120.0,
                                60.0, true, recovery,
                                transport.knownRefresh
                                    ? std::optional<uint32_t>{hz} : std::nullopt,
                                transport.vrrHandoff, transport.queuedDeadline,
                                transport.presentBlocks, {}, transport.depth,
                                headroomCap, mode == Mode::Hdr
                                    ? AdaptiveRecoveryPolicy::ConservativeHdr
                                    : AdaptiveRecoveryPolicy::OrderedSdr,
                                hz, true);
                        };
                        const auto result = run(true, heavy);
                        const auto control = run(false, heavy);
                        // The same game at its own limit throughout.
                        const auto bound = run(true, recovered);
                        const std::string row = std::to_string(hz) + "Hz " +
                            std::string(transport.name) + " " + modeName(mode) +
                            (smooth ? " smooth" : " unsmoothed");
                        if (print) {
                            std::cerr << "MATRIX " << row << " | "
                                      << describeHeldSourceRun(result)
                                      << " | control base="
                                      << control.lateBaseFps << " repeats="
                                      << control.lateRepeats << " | bound "
                                      << describeHeldSourceRun(bound) << '\n';
                        }
                        const std::string detail = row + ": " +
                            describeHeldSourceRun(result) + " control: " +
                            describeHeldSourceRun(control) + " bound: " +
                            describeHeldSourceRun(bound);
                        // No mode may lose real frames, output or add
                        // repeated refreshes against its control.
                        require(result.lateBaseFps >= control.lateBaseFps - 0.5 &&
                                result.lateOutputFps >=
                                    control.lateOutputFps - 0.5 &&
                                result.lateRepeats <= control.lateRepeats + 1,
                            "the held lift harmed a mode: " + detail);
                        const double priorityCap = target * 0.75;
                        const double ownRate = mode == Mode::High
                            ? std::min(recovered, priorityCap) : recovered;
                        if (mode == Mode::Automatic || mode == Mode::High) {
                            // A game at its own limit keeps its rate and
                            // backs off the steps it cannot follow.
                            require(bound.lateBaseFps > ownRate * 0.98 &&
                                    bound.lateRepeats <= 1 &&
                                    bound.liftsRejected <= 4 &&
                                    bound.lateOutputFps > target * 0.99,
                                "a game at its own limit lost rate or "
                                "repeated lift steps: " + detail);
                        } else {
                            require(result.lifts == 0 && bound.lifts == 0,
                                "the held lift ran outside Fractional's "
                                "ordered transport: " + detail);
                        }
                        // A game quick on the CPU that starts each frame once
                        // an earlier one has been displayed, as through
                        // VKD3D-Proton. Placement by measured intervals may
                        // trade a few real FPS for even motion, never add
                        // repeated refreshes or lose output.
                        const auto paced = [&](const bool recovery) {
                            return runDirectFifoHeldSource(profile,
                                twoXHeldSourceScenario(300.0, heavy), 120.0,
                                60.0, true, recovery,
                                transport.knownRefresh
                                    ? std::optional<uint32_t>{hz} : std::nullopt,
                                transport.vrrHandoff, transport.queuedDeadline,
                                transport.presentBlocks, {}, 3, headroomCap,
                                mode == Mode::Hdr
                                    ? AdaptiveRecoveryPolicy::ConservativeHdr
                                    : AdaptiveRecoveryPolicy::OrderedSdr,
                                hz, true, true);
                        };
                        const auto displayPaced = paced(true);
                        const auto displayControl = paced(false);
                        if (print) {
                            std::cerr << "PACED " << row << " | "
                                      << describeHeldSourceRun(displayPaced)
                                      << " | control base="
                                      << displayControl.lateBaseFps
                                      << " motion_sd="
                                      << displayControl.lateMotionStdDevMs
                                      << " repeats="
                                      << displayControl.lateRepeats << '\n';
                        }
                        const std::string pacedDetail = row + " display-paced: " +
                            describeHeldSourceRun(displayPaced) + " control: " +
                            describeHeldSourceRun(displayControl);
                        require(displayPaced.lateOutputFps >=
                                    displayControl.lateOutputFps - 0.5 &&
                                displayPaced.lateRepeats <=
                                    displayControl.lateRepeats + 1 &&
                                displayPaced.lateMotionStdDevMs <=
                                    displayControl.lateMotionStdDevMs + 0.3,
                            "interval placement harmed a display-paced game: " +
                                pacedDetail);
                        if (mode != Mode::Automatic && mode != Mode::High)
                            require(displayPaced.intervalPlacements == 0,
                                "interval placement ran outside Fractional's "
                                "ordered transport: " + pacedDetail);
                        if (!transport.presentBlocks)
                            continue;
                        if (mode == Mode::Automatic) {
                            // A held 80 + 40 (40 + 20) rises to the game's
                            // 96 (48) FPS.
                            require(result.lateBaseFps > recovered * 0.97 &&
                                    result.lateRepeats == 0 &&
                                    result.lifts >= 1 &&
                                    control.lateBaseFps < recovered * 0.9,
                                "a held Fractional mix did not rise: " +
                                    detail);
                        } else if (mode == Mode::High) {
                            // High Real Frame Priority caps real FPS at three
                            // quarters of the target; the held mix rises to
                            // that cap and never above it.
                            require(result.lateBaseFps > priorityCap * 0.98 &&
                                    result.lateBaseFps < priorityCap + 0.5 &&
                                    result.lateRepeats == 0 &&
                                    control.lateBaseFps < priorityCap * 0.9,
                                "a capped held mix did not rise to its Real "
                                "Frame Priority cap: " + detail);
                        }
                    }
                }
            }
        }
    }

    // A display-paced game whose own frame time varies by the given spread,
    // as Ryse: Son of Rome's real intervals did at 1.4-2 ms around 16.7 ms.
    std::function<double(double)> jitteredDisplayPacedScenario(
            const double recoveredFps, const double heavyFps,
            const double spread) {
        return [seed = uint32_t{125}, recoveredFps, heavyFps, spread](
                const double now) mutable {
            seed = seed * 1664525u + 1013904223u;
            const double jitter = 1.0 - spread + 2.0 * spread *
                static_cast<double>(seed >> 8) / static_cast<double>(1u << 24);
            const double fps = now >= 10.0 && now < 25.0
                ? heavyFps : recoveredFps;
            return fps / jitter;
        };
    }

    void testSettledFirstRungFallsBackWhenUnpaid() {
        // Ryse: Son of Rome on 25 Nov was GPU-bound near 100 native FPS. The
        // first rung passed its one-second trial, then settled where the
        // real frames it cost outweighed the outputs it added: 60 + 60
        // against native 98-107. A pipelined game whose generated frames
        // cost 5 ms of GPU time each settles near 75 + 37 here. The settled
        // rung must confirm native output and fall back to it.
        for (const bool vrr : {false, true}) {
            for (const bool smooth : {false, true}) {
                auto profile = heldSourceProfile(false, smooth);
                profile.target_fps = 120;
                profile.adaptive_max_multiplier = 3;
                std::function<double(double)> scenario =
                    [seed = uint32_t{125}](const double now) mutable {
                        const auto next = [&]() {
                            seed = seed * 1664525u + 1013904223u;
                            return static_cast<double>(seed >> 8) /
                                static_cast<double>(1u << 24);
                        };
                        const double u = next();
                        const double v = next();
                        const double scale = u < 0.05
                            ? 1.08 + 0.20 * v : 0.97 + 0.06 * v;
                        return (now < 10.0 ? 160.0 : 100.0) / scale;
                    };
                const auto run = runDirectFifoHeldSource(profile, scenario,
                    240.0, 60.0, true, std::nullopt, 120, vrr, false, false,
                    {}, 2, 0.0, AdaptiveRecoveryPolicy::OrderedSdr, 120, true,
                    true, 0.005);
                require(run.lateBaseFps > 90.0 && run.settledFallbacks >= 1,
                    "an unpaid settled first rung kept generating: " +
                        describeHeldSourceRun(run));
            }
        }
        // Its first native frames can still wait on queued generated work,
        // and its own long frames can fall in the check. Ryse's were 73-88
        // FPS against an eight-frame rate of 85-107 on 25 Nov. A game at 105
        // FPS with one long frame in ten must still fall back on its mean.
        {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = 120;
            profile.adaptive_max_multiplier = 3;
            std::function<double(double)> scenario =
                [seed = uint32_t{125}](const double now) mutable {
                    const auto next = [&]() {
                        seed = seed * 1664525u + 1013904223u;
                        return static_cast<double>(seed >> 8) /
                            static_cast<double>(1u << 24);
                    };
                    const double u = next();
                    const double v = next();
                    const double scale = u < 0.10
                        ? 1.08 + 0.20 * v : 0.97 + 0.06 * v;
                    return (now < 10.0 ? 160.0 : 105.0) / scale;
                };
            const auto run = runDirectFifoHeldSource(profile, scenario,
                240.0, 60.0, true, std::nullopt, 120, true, false, false,
                {}, 2, 0.0, AdaptiveRecoveryPolicy::OrderedSdr, 120, true,
                true, 0.004);
            require(run.lateBaseFps > 95.0 && run.settledFallbacks >= 1,
                "a jittered settled check kept an unpaid rung: " +
                    describeHeldSourceRun(run));
        }
        // A heavier scene, not the rung, can cost the real frames: accepted
        // against native 50 FPS, the game falls to 30 + 30. Native output
        // is no faster there, so the check keeps generation.
        const auto heavier = runDirectFifoHeldSource(
            heldSourceProfile(false, true), twoXHeldSourceScenario(50.0),
            90.0, 45.0, false, std::nullopt, 60);
        require(heavier.settledChecks >= 1 && heavier.settledFallbacks == 0 &&
                heavier.lateOutputFps > 59.5,
            "a heavier scene's settled rung fell back to native output: " +
                describeHeldSourceRun(heavier));
    }

    void testRecoveredSourceRelockBacksOff() {
        // A game limited just above half the refresh recovers on each held
        // probe and slides back into the same Smooth Cadence lock seconds
        // later. Every recovery to a re-lock delays the next probe by 60,
        // 120, then 300 seconds instead of repeating every few seconds.
        for (const auto& [hz, limit, lead] :
                std::array<std::tuple<uint32_t, double, size_t>, 2>{{
                    {120, 61.8, 2}, {144, 74.2, 3}}}) {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = hz;
            const auto run = runDirectFifoHeldSource(profile,
                selfLimitedHeldSourceScenario(limit), 330.0, 30.0, true,
                std::nullopt, hz, true, true, false, {}, lead, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, false,
                true);
            require(run.nativeProbes <= 6 && run.lateRepeats <= 60 &&
                    run.lateOutputFps > static_cast<double>(hz) - 0.5,
                "a recovered limiter kept re-locking at " +
                    std::to_string(hz) + " Hz: " + describeHeldSourceRun(run));
        }
    }

    void testJitteredDisplayPacedTwoXHoldReleases() {
        // Ryse: Son of Rome, 24 Nov 2026: after a heavier scene Smooth
        // Cadence accepted 2x at 60 real FPS under VRR and the game, able to
        // render about 90-105 FPS, stayed there for over 50 seconds. Its
        // intervals jittered beyond the per-interval lock tolerance, so no
        // native probe started. The mean interval and the phase of those
        // intervals still prove MAKO's batches hold it.
        for (const double spread : {0.10, 0.12}) {
            for (const bool vrr : {false, true}) {
                auto profile = heldSourceProfile(false, true);
                profile.target_fps = 120;
                const auto run = runDirectFifoHeldSource(profile,
                    jitteredDisplayPacedScenario(100.0, 55.0, spread), 90.0,
                    45.0, true, std::nullopt, 120, vrr, false, false, {}, 2,
                    0.0, AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt,
                    true, true);
                require(run.lateBaseFps > 90.0 && run.lateOutputFps > 119.5 &&
                        run.nativeAverageProbes >= 1 &&
                        run.nativeRecovered >= 1 &&
                        run.nativeAverageRejected == 0,
                    "a jittered display-paced game stayed at a held 2x: " +
                        describeHeldSourceRun(run));
            }
        }
        // A game that never rendered natively above the probe's stricter
        // confirmation, here a display-paced 60 FPS game with the same
        // jitter, is never probed on mean timing alone.
        for (const double fps : {60.0, 66.0}) {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = 120;
            const auto run = runDirectFifoHeldSource(profile,
                jitteredDisplayPacedScenario(fps, fps, 0.10), 90.0, 45.0,
                true, std::nullopt, 120, true, false, false, {}, 2, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true, true);
            require(run.nativeAverageProbes == 0 && run.lateBaseFps > fps * 0.88,
                "mean batch timing probed a game at its own rate: " +
                    describeHeldSourceRun(run));
        }
    }

    void testDisplayPacedMixFollowsRefreshIntervals() {
        // VKD3D-Proton starts the game's next frame once an earlier one has
        // been displayed, so after a heavy scene a game that is quick on the
        // CPU is paced by MAKO's own output pattern, a few frames late, and
        // never waits inside MAKO. Death Stranding's 70 + 50 then alternated
        // for minutes between even and jagged motion, depending only on
        // whether the budget's generated frames fell in its long or short
        // intervals. Intervals on whole refresh periods that do not repeat
        // MAKO's previous batch take one output per refresh they span.
        // A game whose CPU time nearly fills a refresh lands within half a
        // millisecond of the refresh grid but only sometimes repeats an
        // earlier batch; placement must stay on and round each interval by
        // itself rather than through a carried phase.
        {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = 120;
            const auto run = runDirectFifoHeldSource(profile,
                twoXHeldSourceScenario(115.0, 70.0), 120.0, 60.0, true,
                std::nullopt, 120, false, false, false, {}, 3, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, 120, true, true);
            require(run.intervalPlacements >= 1 && run.intervalPlacements <= 2 &&
                    run.lateMotionStdDevMs < 0.5 &&
                    run.lateOutputFps > 119.5 && run.lateRepeats <= 1,
                "a display-paced mix did not follow its refresh intervals: " +
                    describeHeldSourceRun(run));
        }
        // A game quick enough on the CPU repeats the batch three or four
        // frames back on every frame, which shows MAKO's own output holds
        // it. The held lift releases it to native output instead of placing
        // a 90 + 30 mix.
        for (const auto& [fps, depth] : std::array<std::pair<double, size_t>, 3>{{
                {300.0, 3}, {300.0, 4}, {140.0, 3}}}) {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = 120;
            const auto run = runDirectFifoHeldSource(profile,
                twoXHeldSourceScenario(fps, 70.0), 120.0, 60.0, true,
                std::nullopt, 120, false, false, false, {}, depth, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, 120, true, true);
            require(run.lateBaseFps > 119.0 && run.lateOutputFps > 119.5 &&
                    run.lateMotionStdDevMs < 0.5 && run.lateRepeats <= 1 &&
                    run.lifts >= 1,
                "a display-paced game held by MAKO's output was not released: " +
                    describeHeldSourceRun(run));
        }
        // A game whose own frame times are even is left to the budget.
        for (const double fps : {80.0, 90.0}) {
            auto profile = heldSourceProfile(false, true);
            profile.target_fps = 120;
            const auto run = runDirectFifoHeldSource(profile,
                twoXHeldSourceScenario(fps, fps), 120.0, 60.0, true,
                std::nullopt, 120, false, false, false, {}, 3, 0.0,
                AdaptiveRecoveryPolicy::OrderedSdr, 120, true, true);
            require(run.intervalPlacements == 0 && run.lateBaseFps > fps * 0.98,
                "an evenly paced game changed placement: " +
                    describeHeldSourceRun(run));
        }
    }

    void testCappedFractionalHeldSourceProbesBelowCap() {
        // Explicit Real Frame Priority and manual caps keep their limit, but
        // MAKO's own queue must not hold the source below it. At a 60 FPS
        // target, Medium, High and Very High cap real FPS at 40, 45 and 48,
        // and the source rises to the cap through one probe. Low's 36 FPS
        // cap leaves no room for the 25% rise the probe must confirm.
        using Priority = ls::AdaptiveFractionalRealFramePriority;
        const auto priorityProfile = [](const Priority priority) {
            auto profile = heldSourceProfile(false, true);
            profile.adaptive_fractional_real_frame_priority = priority;
            return profile;
        };
        for (const auto& [priority, cap] : std::array<std::pair<Priority, double>, 3>{{
                {Priority::Medium, 40.0}, {Priority::High, 45.0},
                {Priority::VeryHigh, 48.0}}}) {
            for (const std::optional<uint32_t> refresh :
                    {std::optional<uint32_t>{}, std::optional<uint32_t>{60}}) {
                const auto run = runDirectFifoHeldSource(
                    priorityProfile(priority), twoXHeldSourceScenario(57.0),
                    90.0, 45.0, true, std::nullopt, refresh);
                const auto control = runDirectFifoHeldSource(
                    priorityProfile(priority), twoXHeldSourceScenario(57.0),
                    90.0, 45.0, false, std::nullopt, refresh);
                require(control.lateBaseFps < 30.5,
                    "the capped control no longer holds the source: " +
                        describeHeldSourceRun(control));
                require(run.nativeProbes == 1 && run.nativeRecovered == 1 &&
                        run.lateBaseFps > cap * 0.95 &&
                        run.lateBaseFps < cap + 0.5 &&
                        run.lateOutputFps > 59.5,
                    "a held source did not rise to its Fractional cap of " +
                        std::to_string(cap) + ": " +
                        describeHeldSourceRun(run));
            }
        }
        const auto low = runDirectFifoHeldSource(priorityProfile(Priority::Low),
            twoXHeldSourceScenario(57.0), 90.0, 45.0);
        require(low.nativeProbes == 0 && low.lateOutputFps > 59.5,
            "a cap without room for the confirmed rise started a probe: " +
                describeHeldSourceRun(low));

        // A manual Real FPS Limit below target behaves the same way.
        auto manual = heldSourceProfile(false, true);
        manual.base_fps_cap = 50;
        const auto manualRun = runDirectFifoHeldSource(manual,
            twoXHeldSourceScenario(57.0), 90.0, 45.0);
        require(manualRun.nativeProbes == 1 &&
                manualRun.lateBaseFps > 47.5 && manualRun.lateBaseFps < 50.5,
            "a held source did not rise to its manual cap: " +
                describeHeldSourceRun(manualRun));
    }

    void testSteadyFifoHeldSourceReturnsToTwoX() {
        // Issue #117: after 3x is used, MAKO's own full FIFO holds a source
        // that can again reach Steady's 30 FPS cap below that cap. The target
        // clock must not keep reading the held rate as the game's rate.
        const auto run = runDirectFifoHeldSource(heldSourceProfile(true),
            jitteredHeldSourceScenario(40.0), 75.0, 50.0);
        require(run.lateBaseFps > 29.5 && run.lateOutputFps > 59.0 &&
                run.lateWaitShare < 0.15 && run.generatedFrames == 1,
            "MAKO's FIFO kept a recovered Steady source below its cap: " +
                describeHeldSourceRun(run));
        require(run.heldProbes >= 1 && run.acceptedProbes == run.heldProbes &&
                run.rejectedProbes == 0 && run.otherProbes == 0,
            "the FIFO-held source was not released by one measured trial: " +
                describeHeldSourceRun(run));

        // The same trace without private wait evidence is the unchanged
        // control: the simulation must still reproduce the held source.
        const auto control = runDirectFifoHeldSource(heldSourceProfile(true),
            jitteredHeldSourceScenario(40.0), 75.0, 50.0, false);
        require(control.lateBaseFps < 28.0 && control.lateWaitShare > 0.2 &&
                control.heldProbes == 0,
            "the held-source control no longer reproduces issue #117: " +
                describeHeldSourceRun(control));
    }

    void testFifoHeldSourceIgnoresGenuinelySlowSource() {
        // A source that really runs at 21 FPS waits on nothing: the validated
        // 3x rung keeps the target without any lower-load trial.
        const auto run = runDirectFifoHeldSource(heldSourceProfile(true),
            jitteredHeldSourceScenario(21.0, 21.0), 75.0, 50.0);
        require(run.heldProbes == 0 && run.lateWaitShare < 0.1 &&
                run.lateOutputFps > 58.0 && run.generatedFrames == 2,
            "a genuinely slow source started a held-source trial: " +
                describeHeldSourceRun(run));

        // A fast source already at Steady's cap can wait on a full queue,
        // but the lower rung already meets target: no trial is useful.
        const auto capped = runDirectFifoHeldSource(heldSourceProfile(true),
            jitteredHeldSourceScenario(60.0), 75.0, 50.0);
        require(capped.heldProbes == 0 && capped.lateBaseFps > 29.5,
            "a source already at its cap started a held-source trial: " +
                describeHeldSourceRun(capped));
    }

    void testFifoHeldSourcePartialRecoveryBacksOff() {
        // A source that recovers only to 25 FPS cannot keep 60 at 2x, and its
        // projected unheld rate says so: no output dip is spent on a trial.
        const auto slow = runDirectFifoHeldSource(heldSourceProfile(true),
            jitteredHeldSourceScenario(25.0), 180.0, 60.0);
        require(slow.heldProbes == 0 && slow.lateOutputFps > 58.0,
            "a partial recovery started a trial its projection rejects: " +
                describeHeldSourceRun(slow));

        // Fractional with a jittered 29 FPS mean projects enough headroom but
        // cannot sustain 2x at target. Its held mix rises in measured steps
        // instead; a lower-rung trial, if one starts, is rejected and its
        // retry ladder holds. The remeasured rate is never lower.
        const auto marginal = runDirectFifoHeldSource(heldSourceProfile(false),
            jitteredHeldSourceScenario(29.0), 180.0, 60.0);
        const auto control = runDirectFifoHeldSource(heldSourceProfile(false),
            jitteredHeldSourceScenario(29.0), 180.0, 60.0, false);
        require((marginal.heldProbes >= 1 || marginal.lifts >= 1) &&
                marginal.heldProbes <= 2 &&
                marginal.acceptedProbes == 0 &&
                marginal.rejectedProbes == marginal.heldProbes &&
                marginal.lateBaseFps >= control.lateBaseFps + 2.0 &&
                marginal.lateOutputFps > 58.0,
            "a rejected held-source trial repeated or lost source rate: " +
                describeHeldSourceRun(marginal) + " control: " +
                describeHeldSourceRun(control));
    }

    void testFifoHeldSourceScopesToTargetClock() {
        // Fractional uses the same target clock, so a held 3x rung is also
        // released there: its varying source mixes 2x and 3x, and the held
        // lift raises that mix, or the lower-rung trial takes it to 2x. A
        // held 2x has no lower rung; the native cadence probe releases it
        // (see the Fractional held-probe tests).
        const auto fractional = runDirectFifoHeldSource(
            heldSourceProfile(false), jitteredHeldSourceScenario(34.0),
            75.0, 50.0);
        require(fractional.lateBaseFps > 29.5 &&
                fractional.lateOutputFps > 59.0 &&
                (fractional.heldProbes >= 1 || fractional.liftsSettled >= 1) &&
                fractional.acceptedProbes == fractional.heldProbes,
            "Fractional kept MAKO's FIFO-held 3x rung: " +
                describeHeldSourceRun(fractional));

        // Smooth Cadence that never qualifies a constant cadence through the
        // held, varying source uses the same target-clock trial.
        const auto smooth = runDirectFifoHeldSource(
            heldSourceProfile(true, true), jitteredHeldSourceScenario(40.0),
            75.0, 50.0);
        const auto smoothControl = runDirectFifoHeldSource(
            heldSourceProfile(true, true), jitteredHeldSourceScenario(40.0),
            75.0, 50.0, false);
        require(smooth.lateBaseFps > 29.5 && smooth.heldProbes >= 1 &&
                smooth.acceptedProbes == smooth.heldProbes &&
                smoothControl.lateBaseFps < 28.0,
            "Smooth Cadence kept MAKO's FIFO-held 3x rung: " +
                describeHeldSourceRun(smooth) + " control: " +
                describeHeldSourceRun(smoothControl));
    }

    void testSteadyIntegerCapHeldSourceReleasesPromptly() {
        // With known refresh, Steady Smooth Cadence caps a dip that needs 3x
        // at target/3. After the game recovers, that automatic cap holds it
        // at exactly 20 FPS: a qualified rung waits for the ordinary
        // five-second lower-load hold, an unqualified one has no trial at all.
        // Measured cap waits release it after the short held-source hold.
        const auto run = runDirectFifoHeldSource(heldSourceProfile(true, true),
            alternatingHeldSourceScenario(40.0), 100.0, 60.0, true,
            std::nullopt, 60);
        const auto control = runDirectFifoHeldSource(
            heldSourceProfile(true, true), alternatingHeldSourceScenario(40.0),
            100.0, 60.0, false, std::nullopt, 60);
        require(control.lateSlowSeconds > 3.5,
            "the integer-cap control no longer holds a recovered source: " +
                describeHeldSourceRun(control));
        require(run.lateSlowSeconds < 2.0 && run.lateBaseFps > 29.5 &&
                run.heldProbes == 1 && run.acceptedProbes == 1 &&
                run.rejectedProbes == 0,
            "the automatic integer cap kept a recovered source at 20 FPS for " +
                std::to_string(run.lateSlowSeconds) + " s: " +
                describeHeldSourceRun(run));
    }

    void testSelfLimitedHeldSourceTrialsStayBounded() {
        // A limiter that catches up during a trial can pass it and then fall
        // back, so Steady's automatic cap and lower-load probes cycle. Held
        // evidence may expedite only the first trial per rung each minute.
        for (const double limit : {25.0, 28.0}) {
            const auto run = runDirectFifoHeldSource(
                heldSourceProfile(true, true),
                selfLimitedHeldSourceScenario(limit), 630.0, 30.0, true,
                std::nullopt, 60);
            const auto control = runDirectFifoHeldSource(
                heldSourceProfile(true, true),
                selfLimitedHeldSourceScenario(limit), 630.0, 30.0, false,
                std::nullopt, 60);
            const size_t trials = run.heldProbes + run.otherProbes;
            const size_t controlTrials = control.heldProbes + control.otherProbes;
            require(trials <= controlTrials + 1 &&
                    run.lateOutputFps >= control.lateOutputFps - 0.2,
                "held evidence made a self-limited source trial more often: " +
                    std::to_string(trials) + " vs " +
                    std::to_string(controlTrials) + " at " +
                    std::to_string(limit) + " FPS");
            // Outside Steady's cap a self-limited source is not held at all.
            const auto unheld = runDirectFifoHeldSource(heldSourceProfile(true),
                selfLimitedHeldSourceScenario(limit), 630.0, 30.0);
            require(unheld.heldProbes <= 1 &&
                    unheld.lateBaseFps > limit - 0.5,
                "a self-limited source repeated held-source trials: " +
                    describeHeldSourceRun(unheld));
        }
    }

    void testFifoHeldSourceRecoveryIsAdaptiveOnly() {
        // Only Adaptive target-clock planning may test a lower rung. Fixed
        // Dynamic Cadence Recovery shares the scheduler but keeps its exact
        // user-selected workload apart from its own native probes.
        for (const bool smooth : {false, true}) {
            ls::GameConf adaptive;
            adaptive.frame_generation_provisioned = true;
            adaptive.frame_generation_enabled = true;
            adaptive.adaptive = true;
            adaptive.adaptive_stable_cadence = smooth;
            const auto policy = generationSchedulerPolicy(adaptive, 60);
            require(policy && policy->fifoHeldSourceRecovery,
                "Adaptive held-source recovery was disabled");
        }
        ls::GameConf fixed;
        fixed.frame_generation_provisioned = true;
        fixed.frame_generation_enabled = true;
        fixed.adaptive = false;
        fixed.multiplier = 3;
        fixed.base_fps_cap = 0;
        fixed.dynamic_cadence_recovery = true;
        fixed.adaptive_stable_cadence = false;
        const auto fixedPolicy = generationSchedulerPolicy(fixed, 60);
        require(fixedPolicy && fixedPolicy->dynamicCadenceRecovery &&
                !fixedPolicy->stableCadence &&
                !fixedPolicy->fifoHeldSourceRecovery,
            "Fixed Dynamic Cadence Recovery enabled held-source trials");

        // Fractional's held-source probe stays below its configured cap.
        ls::GameConf fractional;
        fractional.frame_generation_provisioned = true;
        fractional.frame_generation_enabled = true;
        fractional.adaptive = true;
        fractional.adaptive_auto_base_fps_cap = false;
        fractional.target_fps = 120;
        const auto capFor = [](const ls::GameConf& profile) {
            const auto policy = generationSchedulerPolicy(profile, 120);
            require(policy.has_value(), "Adaptive scheduler policy is absent");
            return policy->fractionalSourceCapFps;
        };
        require(capFor(fractional) == 0.0,
            "uncapped Fractional reported a source cap");
        auto high = fractional;
        high.adaptive_fractional_real_frame_priority =
            ls::AdaptiveFractionalRealFramePriority::High;
        require(capFor(high) == 90.0,
            "High Real Frame Priority did not bound the held-source probe");
        auto manual = fractional;
        manual.base_fps_cap = 75;
        require(capFor(manual) == 75.0,
            "a manual Fractional cap did not bound the held-source probe");
        auto steady = manual;
        steady.adaptive_auto_base_fps_cap = true;
        require(capFor(steady) == 0.0,
            "Steady's half-target cap was given to the Fractional probe");

        // The scheduler honours a disabled flag even with held evidence.
        const auto disabled = runDirectFifoHeldSource(heldSourceProfile(true),
            jitteredHeldSourceScenario(40.0), 75.0, 50.0, true, false);
        require(disabled.heldProbes == 0 && disabled.lateBaseFps < 28.0,
            "a disabled scheduler flag still started a held-source trial: " +
                describeHeldSourceRun(disabled));
    }

    void testVrrFullFifoUsesOnlyValidatedHigherRung() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, true
        );
        harness.start();
        harness.runAtFps(60.0, 12s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "3x FIFO precondition unexpectedly skipped its lower rung");
        harness.runAtFps(50.0, 12s);
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.validatedGenerationLimit == 2 &&
                snapshot.phase == AdaptiveSchedulerPhase::Active,
            "3x FIFO precondition did not validate a variable higher rung");

        harness.now += 20ms;
        const auto fifoPlan = harness.scheduler.planFrame(
            harness.now, false, 2
        );
        require(fifoPlan.size() == 2 &&
                harness.scheduler.snapshot().targetOutputClockActive == false,
            "VRR FIFO did not request its complete validated 3x batch");
        requireNear(fifoPlan[0], 1.0F / 3.0F, 0.0001F,
            "VRR FIFO 3x did not evenly space its first generated frame");
        requireNear(fifoPlan[1], 2.0F / 3.0F, 0.0001F,
            "VRR FIFO 3x did not evenly space its second generated frame");

        harness.now += 20ms;
        static_cast<void>(harness.scheduler.planFrame(harness.now, false));
        require(harness.scheduler.snapshot().targetOutputClockActive,
            "leaving VRR FIFO did not resume the Adaptive target clock");

        Harness fractional(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, false
        );
        fractional.start();
        fractional.runAtFps(50.0, 12s);
        require(fractional.scheduler.snapshot().validatedGenerationLimit == 2,
            "fractional control did not validate its higher rung");
        bool fractionalCountObserved = false;
        for (size_t frame = 0; frame < 20; ++frame) {
            fractional.now += 20ms;
            if (fractional.scheduler.planFrame(
                    fractional.now, false, 2).size() == 1) {
                fractionalCountObserved = true;
                break;
            }
        }
        require(fractionalCountObserved,
            "Fractional policy accepted the Steady VRR FIFO override");
    }

    void promoteForPacedLoadTest(Harness& harness, const size_t multiplier,
            const double lowerOutputFps) {
        harness.start();
        const double baseline = lowerOutputFps /
            static_cast<double>(multiplier - 1);
        harness.runAtFps(baseline, 4s);
        harness.scheduler.restoreGenerationLimit(harness.now, multiplier - 2,
            "paced-test-lower-rung");
        for (size_t frame = 0; frame < 1200; ++frame) {
            harness.frameAtFps(baseline);
            if (harness.scheduler.snapshot().rampEvaluationActive)
                break;
        }
        require(harness.scheduler.snapshot().rampEvaluationActive &&
                harness.scheduler.snapshot().generationLimit == multiplier - 1,
            "paced test did not start its adjacent higher-load trial");
        const double trialFps = 144.0 / static_cast<double>(multiplier);
        for (size_t frame = 0; frame < 300; ++frame) {
            harness.frameAtFps(trialFps);
            if (!harness.scheduler.snapshot().rampEvaluationActive)
                break;
        }
        require(harness.scheduler.snapshot().validatedGenerationLimit ==
                multiplier - 1,
            "paced test's ordinary load trial was not accepted");
    }

    AdaptiveFramePlan pacedLoadFrame(Harness& harness, const double fps,
            const size_t generationLimit, const bool fifo,
            const bool completeDelivery = true) {
        harness.now += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::duration<double>{1.0 / fps});
        const auto plan = harness.scheduler.planFrame(harness.now, false,
            fifo ? std::optional{generationLimit} : std::nullopt,
            fifo ? std::nullopt : std::optional{generationLimit});
        harness.scheduler.reportGeneratedFrameDelivery({
            plan.size(), completeDelivery ? plan.size() : 0,
        });
        return plan;
    }

    void testIntegerPacingPrefersDeliveredTargetAcrossMultipliers() {
        for (const bool fifo : {false, true}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                for (const bool paid : {false, true}) {
                    Harness harness(120, multiplier, true,
                        AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                        120, false, true, true);
                    const double lowerOutputFps = multiplier == 3 ? 108.0 : 114.0;
                    promoteForPacedLoadTest(harness, multiplier, lowerOutputFps);
                    require(harness.scheduler.snapshot().pacedLoadValidationPending,
                        "integer pacing lost its recent accepted baseline");
                    const auto initialRamps = harness.diagnostics.count("ramp");
                    const double settledFps = (paid ? 120.0 : lowerOutputFps) /
                        static_cast<double>(multiplier);
                    for (size_t frame = 0; frame < 100; ++frame) {
                        pacedLoadFrame(harness, settledFps, multiplier - 1, fifo);
                        if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                            break;
                    }
                    const auto snapshot = harness.scheduler.snapshot();
                    require(!snapshot.pacedLoadValidationPending,
                        "settled integer pacing did not complete its bounded check");
                    require(snapshot.validatedGenerationLimit ==
                            (paid ? multiplier - 1 : multiplier - 2),
                        "settled pacing did not prefer the delivered target or reject overload");
                    require(snapshot.historyWarmupRemaining == 0 &&
                            !snapshot.automaticBaseCapSuppressed &&
                            !snapshot.discontinuityRecoveryActive,
                        "pacing validation changed history, cap ownership, or recovery");
                    if (paid) {
                        require(harness.diagnostics.contains("adaptive-paced-load-accepted"),
                            "useful settled pacing was not accepted");
                    } else {
                        const auto* result = harness.diagnostics.last("ramp-result");
                        require(result && !result->accepted &&
                                result->reason == "paced-unpaid-real-frame-cost",
                            "unpaid settled pacing lacked a measured rejection");
                        require(snapshot.pacedLoadRollbackGenerationLimit == multiplier - 1,
                            "pacing rollback did not mark its planned FIFO exit");
                        requireNear(static_cast<float>(result->currentBaseFps),
                            static_cast<float>(settledFps), 0.01F,
                            "pacing check used the smoothed pre-handoff FPS");
                        const auto* backoff = harness.diagnostics.last("ramp-backoff");
                        require(backoff && backoff->previousLimit == 1 && backoff->duration == 5s,
                            "pacing rejection did not use the adjacent-rung retry ladder");
                        harness.runAtFps(lowerOutputFps /
                            static_cast<double>(multiplier - 1), 4s);
                        require(harness.diagnostics.count("ramp") == initialRamps,
                            "pacing rejection retried before its cooldown");
                        require(!harness.scheduler.snapshot().pacedLoadRollbackGenerationLimit,
                            "planned rollback marker survived beyond one frame");
                        for (size_t frame = 0; frame < 600; ++frame) {
                            harness.frameAtFps(lowerOutputFps /
                                static_cast<double>(multiplier - 1));
                            if (harness.scheduler.snapshot().rampEvaluationActive)
                                break;
                        }
                        require(harness.scheduler.snapshot().rampEvaluationActive,
                            "fresh lower-load evidence could not retry paced rejection");
                        for (size_t frame = 0; frame < 300; ++frame) {
                            harness.frameAtFps(144.0 / static_cast<double>(multiplier));
                            if (!harness.scheduler.snapshot().rampEvaluationActive)
                                break;
                        }
                        require(harness.scheduler.snapshot().pacedLoadValidationPending,
                            "revalidated load did not recheck its final pacing cost");
                        for (size_t frame = 0; frame < 100; ++frame) {
                            pacedLoadFrame(harness, settledFps, multiplier - 1, fifo);
                            if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                                break;
                        }
                        backoff = harness.diagnostics.last("ramp-backoff");
                        require(backoff && backoff->previousLimit == 2 &&
                                backoff->duration == 15s,
                            "provisional acceptance erased completed paced rejection backoff");
                    }
                }
            }
        }
    }

    void testPacedLoadRequiresFreshContinuousEvidence() {
        for (const size_t multiplier : {3U, 4U, 5U}) {
            for (size_t interruption = 0; interruption < 6; ++interruption) {
                Harness harness(120, multiplier, true,
                    AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                    120, false, true, true);
                promoteForPacedLoadTest(harness, multiplier,
                    multiplier == 3 ? 108.0 : 114.0);
                const double settledFps = 120.0 / static_cast<double>(multiplier);
                for (size_t frame = 0; frame < static_cast<size_t>(
                        std::ceil(settledFps * 0.8)); ++frame)
                    pacedLoadFrame(harness, settledFps, multiplier - 1, true);
                switch (interruption) {
                case 0:
                    harness.frameAtFps(settledFps); // VRR handoff ended.
                    break;
                case 1:
                    pacedLoadFrame(harness, settledFps, multiplier - 1, false);
                    break;
                case 2:
                    pacedLoadFrame(harness, settledFps, multiplier - 1, true, false);
                    pacedLoadFrame(harness, settledFps, multiplier - 1, true);
                    break;
                case 3:
                    harness.frameAtFps(settledFps, true);
                    break;
                case 4:
                    harness.scheduler.beginStabilization(harness.now, "test-menu");
                    break;
                case 5:
                    for (size_t frame = 0; frame < 20; ++frame)
                        pacedLoadFrame(harness, settledFps * 0.75,
                            multiplier - 1, true);
                    break;
                }
                require(!harness.scheduler.snapshot().pacedLoadValidationPending,
                    "interrupted pacing kept stale comparison authority: " +
                        std::to_string(multiplier) + "x case " +
                        std::to_string(interruption));
                const auto* result = harness.diagnostics.last("ramp-result");
                require(result && result->accepted,
                    "interrupted pacing demoted a previously accepted workload");
                require(harness.diagnostics.contains("adaptive-paced-load-cancelled"),
                    "interrupted pacing did not explain discarded evidence");
            }
        }

        Harness expired(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, true, true);
        promoteForPacedLoadTest(expired, 3, 108.0);
        expired.runAtFps(48.0, 9s);
        require(!expired.scheduler.snapshot().pacedLoadValidationPending &&
                !expired.diagnostics.contains("adaptive-paced-load-start"),
            "an unapplied pacing policy retained its baseline indefinitely");
        for (size_t frame = 0; frame < 80; ++frame) {
            pacedLoadFrame(expired, 40.0, 2, true);
            if (expired.scheduler.snapshot().efficiencyProbeGenerationLimit)
                break;
        }
        require(expired.diagnostics.contains("adaptive-paced-load-baseline-probe") &&
                expired.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
            "later integer pacing did not obtain fresh adjacent-load evidence");

        Harness unpaced(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, true, false);
        promoteForPacedLoadTest(unpaced, 3, 108.0);
        unpaced.runAtFps(48.0, 16s);
        for (size_t frame = 0; frame < 100; ++frame)
            pacedLoadFrame(unpaced, 40.0, 2, true);
        require(!unpaced.scheduler.snapshot().pacedLoadValidationPending,
            "a policy without automatic integer pacing armed a comparison");
        require(!unpaced.diagnostics.contains("adaptive-paced-load-baseline-probe"),
            "an ineligible policy entered delayed pacing validation");
    }

    void testDelayedIntegerPacingRefreshesAdjacentBaseline() {
        for (const bool fifo : {false, true}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                for (const auto delay : {16s, 27s}) {
                    for (const bool paid : {false, true}) {
                        Harness harness(120, multiplier, true,
                            AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                            120, false, true, true);
                        // The old deficit cannot authorize a higher load when
                        // the fresh lower workload already reaches the target.
                        const double lowerOutput = paid
                            ? (multiplier == 3 ? 108.0 : 114.0) : 120.0;
                        promoteForPacedLoadTest(harness, multiplier, 100.0);
                        harness.runAtFps(144.0 / static_cast<double>(multiplier), delay);
                        require(!harness.scheduler.snapshot().pacedLoadValidationPending,
                            "unapplied pacing blocked gameplay past its bounded watch");
                        const double pacedFps = 120.0 / static_cast<double>(multiplier);
                        for (size_t frame = 0; frame < 120; ++frame) {
                            pacedLoadFrame(harness, pacedFps, multiplier - 1, fifo);
                            if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                                break;
                        }
                        require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit ==
                                multiplier - 2 &&
                                harness.diagnostics.contains("adaptive-paced-load-baseline-probe"),
                            "delayed pacing failed to start its fresh adjacent-load probe");
                        const double freshLowerFps = lowerOutput /
                            static_cast<double>(multiplier - 1);
                        for (size_t frame = 0; frame < 150; ++frame) {
                            if (fifo)
                                harness.frameAtFps(freshLowerFps);
                            else
                                pacedLoadFrame(harness, freshLowerFps, multiplier - 2, false);
                            if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                                break;
                        }
                        const auto snapshot = harness.scheduler.snapshot();
                        require(!snapshot.pacedLoadValidationPending &&
                                !snapshot.efficiencyProbeGenerationLimit &&
                                snapshot.validatedGenerationLimit ==
                                    (paid ? multiplier - 1 : multiplier - 2),
                            "delayed pacing did not use its freshly measured lower workload");
                        require(snapshot.historyWarmupRemaining == 0 &&
                                !snapshot.discontinuityRecoveryActive &&
                                !snapshot.rearmRequired,
                            "fresh pacing comparison entered transport or history recovery");
                        if (paid) {
                            require(harness.diagnostics.contains("adaptive-paced-load-accepted"),
                                "paid delayed integer pacing was not retained");
                            for (size_t frame = 0; frame < 70; ++frame)
                                pacedLoadFrame(harness, pacedFps, multiplier - 1, fifo);
                            require(harness.diagnostics.count("adaptive-paced-load-baseline-probe") == 1 &&
                                    !harness.scheduler.snapshot().pacedLoadValidationPending,
                                "planned probe return recursively revalidated the same pacing owner");
                        } else {
                            const auto* result = harness.diagnostics.last("ramp-result");
                            require(result && !result->accepted &&
                                    result->reason == "paced-unpaid-real-frame-cost",
                                "unpaid delayed pacing lacked its measured rejection");
                            requireNear(static_cast<float>(result->previousBaseFps),
                                static_cast<float>(freshLowerFps), 0.01F,
                                "delayed pacing reused the expired promotion baseline");
                            const auto* backoff = harness.diagnostics.last("ramp-backoff");
                            require(backoff && backoff->duration == 5s &&
                                    snapshot.pacedLoadRollbackGenerationLimit == multiplier - 1,
                                "fresh rejection lost adjacent retry or planned handoff exit");
                        }
                    }
                }
            }
        }
    }

    void testFixedRefreshHandoffUsesSustainedSchedulerExit() {
        for (const uint32_t target : {60U, 90U, 120U}) {
            Harness harness(target, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, target, false, true);
            harness.start();
            harness.runAtFps(target / 2.0, 12s);
            require(harness.scheduler.snapshot().stableCadenceLimit == 1,
                "fixed-refresh retention fixture never qualified 2x");
            ls::GameConf profile;
            profile.active_in = {"game"};
            profile.frame_generation_enabled = true;
            profile.adaptive = true;
            profile.adaptive_auto_base_fps_cap = true;
            profile.adaptive_stable_cadence = true;
            profile.adaptive_max_multiplier = 3;
            profile.target_fps = target;
            SmoothCadencePacerHandoff handoff;
            const auto step = [&](const double fps) {
                harness.now += std::chrono::duration_cast<TimePoint::duration>(
                    std::chrono::duration<double>{1.0 / fps});
                const auto decision = handoff.update(harness.now,
                    smoothCadencePacerHandoffGenerationLimit(profile,
                        true, false, target, harness.scheduler.snapshot(), {},
                        handoff.activeGenerationLimit()));
                const auto plan = harness.scheduler.planFrame(harness.now,
                    false, decision.generationLimit);
                harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                return decision.active;
            };
            require(step(target / 2.0), "qualified FIFO handoff did not enter");
            // Jitter both after initial turnover and much later must not
            // restart a minute-long cooldown while useful cadence is retained.
            for (size_t cycle = 0; cycle < 5; ++cycle) {
                for (size_t frame = 0; frame < 12; ++frame)
                    require(step(target * 0.485), "small cadence dip released FIFO");
                for (size_t frame = 0; frame < target; ++frame)
                    require(step(target / 2.0), "recovered cadence released FIFO");
            }
            bool released = false;
            for (size_t frame = 0; frame < target; ++frame) {
                if (!step(target * 0.42)) {
                    released = true;
                    break;
                }
            }
            require(released && !harness.scheduler.snapshot().stableCadenceLimit,
                "sustained cadence loss retained a fixed-refresh handoff");
            require(harness.diagnostics.contains("adaptive-stable-cadence-disabled"),
                "FIFO exit bypassed the scheduler's sustained cadence owner");
        }
    }

    void testPlannedPacingReturnKeepsValidatedLifetime() {
        for (const bool fifo : {false, true}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                for (const auto delay : {100ms, 300ms, 1000ms, 3000ms}) {
                    Harness harness(120, multiplier, true,
                        AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                        120, false, true, true);
                    promoteForPacedLoadTest(harness, multiplier, 100.0);
                    const double unpacedFps = 144.0 / multiplier;
                    const double pacedFps = 120.0 / multiplier;
                    const double lowerFps = 108.0 / (multiplier - 1);
                    harness.runAtFps(unpacedFps, 16s);
                    for (size_t frame = 0; frame < 150; ++frame) {
                        pacedLoadFrame(harness, pacedFps, multiplier - 1, fifo);
                        if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                            break;
                    }
                    require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit ==
                            multiplier - 2, "return fixture never started its lower probe");
                    for (size_t frame = 0; frame < 150; ++frame) {
                        if (fifo)
                            harness.frameAtFps(lowerFps);
                        else
                            pacedLoadFrame(harness, lowerFps, multiplier - 2, false);
                        if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                            break;
                    }
                    require(harness.diagnostics.count("adaptive-paced-load-accepted") == 1,
                        "return fixture failed to accept its useful higher workload");
                    // The estimator may delay FIFO re-entry, and the automatic
                    // cap may still be qualifying its retained higher rung.
                    const auto resumeAt = harness.now + delay;
                    while (harness.now < resumeAt) {
                        if (fifo)
                            harness.frameAtFps(unpacedFps);
                        else
                            pacedLoadFrame(harness, unpacedFps, multiplier - 2, false);
                    }
                    for (size_t frame = 0; frame < 150; ++frame)
                        pacedLoadFrame(harness, pacedFps, multiplier - 1, fifo);
                    require(harness.diagnostics.count("adaptive-paced-load-baseline-probe") == 1 &&
                            !harness.scheduler.snapshot().pacedLoadValidationPending,
                        "delayed planned return restarted its accepted comparison: FIFO=" +
                            std::to_string(fifo) + ", multiplier=" +
                            std::to_string(multiplier) + ", delay=" +
                            std::to_string(delay.count()));
                }
            }
        }
    }

    void testPlannedPacingReturnInvalidatesOnRealChanges() {
        for (size_t interruption = 0; interruption < 5; ++interruption) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, false, true, true);
            promoteForPacedLoadTest(harness, 3, 100.0);
            harness.runAtFps(48.0, 16s);
            for (size_t frame = 0; frame < 100; ++frame) {
                pacedLoadFrame(harness, 40.0, 2, true);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            for (size_t frame = 0; frame < 150; ++frame) {
                harness.frameAtFps(54.0);
                if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                    break;
            }
            require(harness.diagnostics.count("adaptive-paced-load-accepted") == 1,
                "invalidation fixture did not accept the higher workload");
            switch (interruption) {
            case 0:
                harness.scheduler.resetTiming(harness.now);
                break;
            case 1:
                harness.scheduler.restoreGenerationLimit(harness.now, 1, "changed-workload");
                harness.scheduler.restoreGenerationLimit(harness.now, 2, "restored-workload");
                break;
            case 2:
                // Once the planned return finishes, a later unrelated release
                // must not inherit that comparison's exemption.
                pacedLoadFrame(harness, 40.0, 2, true);
                break;
            case 3:
                pacedLoadFrame(harness, 48.0, 1, false);
                break;
            case 4:
                harness.frameAtFps(48.0, true);
                break;
            }
            harness.runAtFps(48.0, 1s);
            for (size_t frame = 0; frame < 100; ++frame) {
                pacedLoadFrame(harness, 40.0, 2, true);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            require(harness.diagnostics.count("adaptive-paced-load-baseline-probe") == 2,
                "real pacing change retained an obsolete comparison: " +
                    std::to_string(interruption));
        }
    }

    void testPacingProbeSurvivesBoundedTurnoverBurst() {
        for (const bool fifo : {false, true}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                for (const auto burstDuration : {1ms, 50ms, 249ms, 250ms}) {
                    for (const bool higherPays : {false, true}) {
                        Harness harness(120, multiplier, true,
                            AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                            120, false, true, true);
                        promoteForPacedLoadTest(harness, multiplier, 100.0);
                        harness.runAtFps(144.0 / multiplier, 16s);
                        for (size_t frame = 0; frame < 150; ++frame) {
                            pacedLoadFrame(harness, 120.0 / multiplier,
                                multiplier - 1, fifo);
                            if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                                break;
                        }
                        require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit ==
                                multiplier - 2,
                            "burst fixture did not start its lower-load comparison");
                        const auto lowerFrame = [&](const double fps) {
                            return fifo ? harness.frameAtFps(fps)
                                : pacedLoadFrame(harness, fps, multiplier - 2, false);
                        };
                        const auto burstEnd = harness.now + burstDuration;
                        while (harness.now < burstEnd) {
                            require(lowerFrame(1000.0).empty(),
                                "turnover burst manufactured generated work");
                            require(harness.scheduler.snapshot().pacedLoadValidationPending,
                                "excluded turnover burst cancelled the lower-load comparison");
                        }
                        const double lowerFps = (higherPays ? 108.0 : 120.0) /
                            static_cast<double>(multiplier - 1);
                        for (size_t frame = 0; frame < 10; ++frame)
                            lowerFrame(lowerFps);
                        require(harness.scheduler.snapshot().pacedLoadValidationPending,
                            "turnover burst counted as a full measured lower-load sample");
                        for (size_t frame = 0; frame < 150; ++frame) {
                            lowerFrame(lowerFps);
                            if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                                break;
                        }
                        require(!harness.scheduler.snapshot().pacedLoadValidationPending &&
                                harness.scheduler.snapshot().validatedGenerationLimit ==
                                    multiplier - (higherPays ? 1 : 2),
                            "turnover exemption changed the measured workload decision");
                        if (higherPays) {
                            for (size_t frame = 0; frame < 200; ++frame)
                                pacedLoadFrame(harness, 120.0 / multiplier,
                                    multiplier - 1, fifo);
                            require(harness.diagnostics.count("adaptive-paced-load-accepted") == 1 &&
                                    harness.diagnostics.count("adaptive-paced-load-baseline-probe") == 1,
                                "turnover burst restarted the completed comparison");
                        }
                    }
                }
            }
        }
    }

    void testPacingProbeTurnoverBurstCannotExtendSettling() {
        for (const bool fifo : {false, true}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, false, true, true);
            promoteForPacedLoadTest(harness, 3, 100.0);
            harness.runAtFps(48.0, 16s);
            for (size_t frame = 0; frame < 100; ++frame) {
                pacedLoadFrame(harness, 40.0, 2, fifo);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
                "bounded-burst fixture did not start its lower-load comparison");
            for (size_t frame = 0; frame < 251; ++frame) {
                if (fifo) harness.frameAtFps(1000.0);
                else pacedLoadFrame(harness, 1000.0, 1, false);
            }
            require(!harness.scheduler.snapshot().pacedLoadValidationPending &&
                    !harness.scheduler.snapshot().efficiencyProbeGenerationLimit &&
                    harness.scheduler.snapshot().validatedGenerationLimit == 2 &&
                    !harness.diagnostics.contains("adaptive-paced-load-accepted"),
                "persistent burst extended settling or validated stale lower-load evidence");
        }
    }

    void testPacingProbeTurnoverPreservesInvalidation() {
        for (const bool fifo : {false, true}) {
            for (size_t interruption = 0; interruption < 4; ++interruption) {
                Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, 120, false, true, true);
                promoteForPacedLoadTest(harness, 3, 100.0);
                harness.runAtFps(48.0, 16s);
                for (size_t frame = 0; frame < 100; ++frame) {
                    pacedLoadFrame(harness, 40.0, 2, fifo);
                    if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                        break;
                }
                const auto lowerFrame = [&](const double fps) {
                    return fifo ? harness.frameAtFps(fps)
                        : pacedLoadFrame(harness, fps, 1, false);
                };
                lowerFrame(1000.0);
                require(harness.scheduler.snapshot().pacedLoadValidationPending,
                    "invalidation fixture lost the turnover probe");
                switch (interruption) {
                case 0: pacedLoadFrame(harness, 1000.0, 1, !fifo); break;
                case 1: harness.scheduler.resetTiming(harness.now); break;
                case 2: harness.frameAtFps(1000.0, true); break;
                case 3:
                    for (size_t frame = 0; frame < 35; ++frame)
                        lowerFrame(54.0);
                    lowerFrame(1000.0); // A burst in measured data is not turnover.
                    break;
                }
                require(!harness.scheduler.snapshot().pacedLoadValidationPending &&
                        !harness.scheduler.snapshot().efficiencyProbeGenerationLimit &&
                        harness.scheduler.snapshot().validatedGenerationLimit == 2 &&
                        !harness.diagnostics.contains("adaptive-paced-load-accepted"),
                    "turnover exemption hid a real interruption: " +
                        std::to_string(interruption));
            }
        }
    }

    void testFreshPacingProbeDiscardsInterruptedLowerEvidence() {
        for (const bool fifo : {false, true}) {
            for (size_t interruption = 0; interruption < 4; ++interruption) {
                Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, 120, false, true, true);
                promoteForPacedLoadTest(harness, 3, 100.0);
                harness.runAtFps(48.0, 16s);
                for (size_t frame = 0; frame < 100; ++frame) {
                    pacedLoadFrame(harness, 40.0, 2, fifo);
                    if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                        break;
                }
                require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
                    "fresh interruption fixture never entered its lower-load probe");
                for (size_t frame = 0; frame < 35; ++frame) {
                    if (fifo)
                        harness.frameAtFps(54.0);
                    else
                        pacedLoadFrame(harness, 54.0, 1, false);
                }
                switch (interruption) {
                case 0:
                    if (fifo) {
                        harness.frameAtFps(54.0, false, false);
                        harness.scheduler.reportGeneratedFrameDelivery({1, 0});
                        harness.frameAtFps(54.0);
                    } else {
                        pacedLoadFrame(harness, 54.0, 1, false, false);
                        pacedLoadFrame(harness, 54.0, 1, false);
                    }
                    break;
                case 1:
                    pacedLoadFrame(harness, 54.0, 1, fifo);
                    break; // FIFO must remain released; cap must remain applied.
                case 2:
                    harness.scheduler.resetTiming(harness.now);
                    break;
                case 3:
                    for (size_t frame = 0; frame < 20; ++frame) {
                        if (fifo)
                            harness.frameAtFps(35.0);
                        else
                            pacedLoadFrame(harness, 35.0, 1, false);
                    }
                    break;
                }
                // For a cap owner, explicit loss is the interruption.
                if (interruption == 1 && !fifo)
                    harness.frameAtFps(54.0);
                const auto snapshot = harness.scheduler.snapshot();
                require(!snapshot.pacedLoadValidationPending &&
                        !snapshot.efficiencyProbeGenerationLimit &&
                        snapshot.validatedGenerationLimit == 2 &&
                        !harness.diagnostics.contains("adaptive-paced-load-accepted"),
                    "interrupted fresh lower-load sample changed a validated workload: " +
                        std::to_string(fifo) + " owner, case " +
                        std::to_string(interruption) + ", pending=" +
                        std::to_string(snapshot.pacedLoadValidationPending) + ", limit=" +
                        std::to_string(snapshot.validatedGenerationLimit));
                require(harness.diagnostics.contains("adaptive-paced-load-cancelled"),
                    "interrupted fresh comparison lacked a discard reason");
            }
        }
    }

    void testHandoffAtBaselineExpiryStartsFreshComparison() {
        Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, true, true);
        promoteForPacedLoadTest(harness, 3, 100.0);
        const auto acceptedAt = harness.now;
        while (harness.now + 24ms < acceptedAt + 8s)
            harness.frameAtFps(48.0);
        require(harness.scheduler.snapshot().pacedLoadValidationPending,
            "expiry-boundary fixture expired before the applied handoff");
        pacedLoadFrame(harness, 40.0, 2, true);
        require(harness.scheduler.snapshot().pacedLoadValidationPending &&
                harness.diagnostics.contains("adaptive-paced-load-cancelled") &&
                harness.diagnostics.contains("adaptive-paced-load-start"),
            "handoff coinciding with baseline expiry lost its fresh validation");
        for (size_t frame = 0; frame < 100; ++frame) {
            pacedLoadFrame(harness, 40.0, 2, true);
            if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                break;
        }
        require(harness.diagnostics.contains("adaptive-paced-load-baseline-probe"),
            "expiry-boundary handoff reused the expired comparison baseline");
    }

    void testDelayedCapReturnStartsAnotherFreshComparison() {
        Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, true, true);
        promoteForPacedLoadTest(harness, 3, 100.0);
        harness.runAtFps(48.0, 16s);
        for (size_t frame = 0; frame < 100; ++frame) {
            pacedLoadFrame(harness, 40.0, 2, false);
            if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                break;
        }
        for (size_t frame = 0; frame < 150; ++frame) {
            pacedLoadFrame(harness, 60.0, 1, false);
            if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                break;
        }
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "delayed cap return fixture did not restore its adjacent lower load");
        for (size_t frame = 0; frame < 1000; ++frame) {
            pacedLoadFrame(harness, 48.0, 1, false);
            if (harness.scheduler.snapshot().rampEvaluationActive)
                break;
        }
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "delayed cap return fixture never retried its higher workload");
        for (size_t frame = 0; frame < 150; ++frame) {
            pacedLoadFrame(harness, 48.0, 1, false);
            if (!harness.scheduler.snapshot().rampEvaluationActive)
                break;
        }
        require(harness.scheduler.snapshot().validatedGenerationLimit == 2,
            "delayed cap return fixture did not accept its higher workload");
        for (size_t frame = 0; frame < 800; ++frame)
            pacedLoadFrame(harness, 48.0, 1, false);
        require(!harness.scheduler.snapshot().pacedLoadValidationPending,
            "delayed cap return fixture kept its expired promotion baseline");
        for (size_t frame = 0; frame < 100; ++frame) {
            pacedLoadFrame(harness, 40.0, 2, false);
            if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                break;
        }
        require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1 &&
                harness.diagnostics.count("adaptive-paced-load-baseline-probe") == 2,
            "a later 3x cap return was mistaken for its already checked lifetime");
    }

    void testFreshPacingProbeKeepsCadenceQualificationSeparate() {
        Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, true, true);
        promoteForPacedLoadTest(harness, 3, 100.0);
        harness.runAtFps(48.0, 16s);
        // Start qualification shortly before the applied cap. It must not
        // enter its own trial while the pacing comparison owns delivery.
        harness.runAtFps(40.0, 1800ms);
        require(!harness.scheduler.snapshot().stableCadenceEvaluationActive,
            "fresh pacing fixture qualified a cadence before its handoff");
        for (size_t frame = 0; frame < 100; ++frame) {
            pacedLoadFrame(harness, 40.0, 2, false);
            const auto snapshot = harness.scheduler.snapshot();
            require(!snapshot.stableCadenceEvaluationActive,
                "constant-cadence qualification overlapped applied-pacing evidence");
            if (snapshot.efficiencyProbeGenerationLimit)
                break;
        }
        require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
            "separate cadence qualification prevented the fresh lower-load probe");
        for (size_t frame = 0; frame < 150; ++frame) {
            pacedLoadFrame(harness, 50.0, 1, false);
            if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                break;
        }
        require(harness.diagnostics.contains("adaptive-paced-load-accepted") &&
                !harness.scheduler.snapshot().pacedLoadValidationPending,
            "fresh pacing comparison did not finish without a cadence trial");
    }

    void testDelayedFractionalHandoffUsesFreshProbe() {
        for (const bool paid : {false, true}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, false, false, true);
            promoteForPacedLoadTest(harness, 3, 100.0);
            harness.runAtFps(48.0, 16s);
            for (size_t frame = 0; frame < 500; ++frame) {
                harness.frameAtFps(40.0);
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.stableCadenceLimit == 2 &&
                        !snapshot.stableCadenceEvaluationActive)
                    break;
            }
            require(harness.scheduler.snapshot().stableCadenceLimit == 2 &&
                    !harness.scheduler.snapshot().stableCadenceEvaluationActive,
                "delayed Fractional fixture never qualified a constant cadence");
            for (size_t frame = 0; frame < 100; ++frame) {
                pacedLoadFrame(harness, 40.0, 2, true);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
                "delayed accepted Fractional handoff skipped its fresh comparison");
            for (size_t frame = 0; frame < 150; ++frame) {
                harness.frameAtFps(paid ? 54.0 : 60.0);
                if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                    break;
            }
            require(!harness.scheduler.snapshot().efficiencyProbeGenerationLimit &&
                    !harness.scheduler.snapshot().pacedLoadValidationPending &&
                    harness.scheduler.snapshot().validatedGenerationLimit == (paid ? 2U : 1U),
                "fresh Fractional comparison did not retain or restore its validated workload");
        }
    }

    void testAcceptedFractionalCadenceChecksVrrPacingCost() {
        for (const size_t multiplier : {3U, 4U, 5U}) {
            Harness harness(120, multiplier, true,
                AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                120, false, false, true);
            promoteForPacedLoadTest(harness, multiplier, 100.0);
            const double settledFps = 120.0 / static_cast<double>(multiplier);
            for (size_t frame = 0; frame < 500; ++frame) {
                harness.frameAtFps(settledFps);
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.stableCadenceLimit == multiplier - 1 &&
                        !snapshot.stableCadenceEvaluationActive)
                    break;
            }
            require(harness.scheduler.snapshot().pacedLoadValidationPending &&
                    harness.scheduler.snapshot().stableCadenceLimit == multiplier - 1 &&
                    !harness.scheduler.snapshot().stableCadenceEvaluationActive,
                "Fractional constant cadence could not qualify within the recent trial window");
            for (size_t frame = 0; frame < 100; ++frame) {
                pacedLoadFrame(harness, settledFps, multiplier - 1, true);
                if (!harness.scheduler.snapshot().pacedLoadValidationPending)
                    break;
            }
            require(harness.diagnostics.contains("adaptive-paced-load-accepted"),
                "accepted uncapped Fractional cadence did not validate its FIFO pacing cost");
        }
    }

    void testZinkCadencePreservesIntegerPacingCostValidation() {
        for (const size_t multiplier : {3U, 4U, 5U}) {
            for (const bool delayed : {false, true}) {
                for (const bool paid : {false, true}) {
                    if (!delayed && !paid)
                        continue;
                    Harness harness(120, multiplier, true,
                        AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                        120, false, false, true);
                    promoteForPacedLoadTest(harness, multiplier, 100.0);
                    const double settledFps = 120.0 / multiplier;
                    for (size_t frame = 0; frame < 500; ++frame) {
                        harness.frameAtFps(settledFps);
                        const auto snapshot = harness.scheduler.snapshot();
                        if (snapshot.stableCadenceLimit == multiplier - 1 &&
                                !snapshot.stableCadenceEvaluationActive)
                            break;
                    }
                    require(harness.scheduler.snapshot().stableCadenceLimit == multiplier - 1 &&
                            !harness.scheduler.snapshot().stableCadenceEvaluationActive,
                        "Zink pacing fixture did not qualify its constant cadence");
                    if (delayed)
                        harness.runAtFps(settledFps, 12s);
                    ls::GameConf profile;
                    profile.frame_generation_provisioned = true;
                    profile.frame_generation_enabled = true;
                    profile.adaptive = true;
                    profile.adaptive_auto_base_fps_cap = false;
                    profile.target_fps = 120;
                    profile.adaptive_max_multiplier = multiplier;
                    profile.adaptive_stable_cadence = true;
                    const auto rejected = [&] {
                        const auto* result = harness.diagnostics.last("ramp-result");
                        return result && !result->accepted &&
                            result->reason == "paced-unpaid-real-frame-cost";
                    };
                    bool lowerProbeObserved = false;
                    for (size_t frame = 0; frame < 300; ++frame) {
                        const auto snapshot = harness.scheduler.snapshot();
                        const double cap = zinkRefreshLimitedBaseFpsCap(
                            profile, 120, snapshot, true, false);
                        require(cap > 0.0,
                            "Zink pacing lost its source cap during applied workload comparison");
                        const auto pacedLimit = snapshot.efficiencyProbeGenerationLimit
                            ? snapshot.efficiencyProbeGenerationLimit : snapshot.stableCadenceLimit;
                        const bool lower = snapshot.efficiencyProbeGenerationLimit.has_value();
                        lowerProbeObserved |= lower;
                        const double sourceFps = lower
                            ? std::min(cap, (paid ? 108.0 : 120.0) / (multiplier - 1))
                            : cap;
                        harness.now += std::chrono::duration_cast<TimePoint::duration>(
                            std::chrono::duration<double>(1.0 / sourceFps));
                        const auto plan = harness.scheduler.planFrame(
                            harness.now, false, std::nullopt, pacedLimit);
                        harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                        if (harness.diagnostics.contains("adaptive-paced-load-accepted") ||
                                rejected())
                            break;
                    }
                    require((paid ? harness.diagnostics.contains("adaptive-paced-load-accepted")
                            : rejected()) &&
                            harness.scheduler.snapshot().validatedGenerationLimit ==
                                (paid ? multiplier - 1 : multiplier - 2),
                        "Zink source pacing bypassed the existing accepted/rejected workload-cost decision");
                    require(!delayed || lowerProbeObserved,
                        "Delayed Zink pacing skipped its fresh adjacent-load comparison");
                }
            }
        }
    }

    void testUnreachableIntegerPacingDoesNotDelayHigherWorkloads() {
        Harness harness(120, 5, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, false, true, true);
        harness.start();
        harness.runAtFps(20.0, 18s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 4 &&
                !harness.scheduler.snapshot().pacedLoadValidationPending,
            "unreachable integer pacing delayed useful 4x/5x qualification");
        require(!harness.diagnostics.contains("adaptive-paced-load-start"),
            "a target-deficit source invented an integer pacing experiment");
    }

    void testHeadroomReleaseRechecksFractionalGeneratedLoad() {
        for (const size_t multiplier : {size_t{3}, size_t{5}}) {
            for (const bool sourceCanRecover : {false, true}) {
                Harness harness(90, multiplier, false, AdaptiveRecoveryPolicy::OrderedSdr);
                harness.start();
                harness.runAtFps(100.0 / multiplier, 30s);
                require(harness.scheduler.validatedGenerationLimit() == multiplier - 1 &&
                        !harness.diagnostics.contains("adaptive-efficiency-probe"),
                    "precondition: Fractional must retain its qualified higher load without unsolicited trials");
                harness.scheduler.requestHeadroomRecovery(harness.now, 45);
                auto plan = harness.frameAtFps(100.0 / multiplier);
                require(plan.size() == 1 && harness.diagnostics.contains("adaptive-efficiency-probe"),
                    "released Headroom cap did not test the existing cheaper workload");
                for (size_t frame = 0; frame < 180; ++frame)
                    plan = harness.frameAtFps(sourceCanRecover && plan.size() == 1 ? 45.0 : 100.0 / multiplier);
                require(harness.diagnostics.count("adaptive-efficiency-probe") == 1,
                    "one Headroom release became repeated lower-load probes");
                require(harness.scheduler.validatedGenerationLimit() == (sourceCanRecover ? 1 : multiplier - 1),
                    "Headroom recovery did not retain exactly the workload proven by sustained output");
                require(harness.diagnostics.contains(sourceCanRecover
                        ? "adaptive-efficiency-probe-accepted" : "adaptive-efficiency-probe-rejected"),
                    "Headroom recovery did not preserve the existing accept/rollback contract");
            }
        }
    }

    void testHeadroomReleaseHandlesLowAndInvalidSourceEvidence() {
        for (const double sourceCeiling : {20.0, 21.5}) {
            for (const bool sourceCanRecover : {false, true}) {
                Harness harness(90, 5, false, AdaptiveRecoveryPolicy::OrderedSdr);
                harness.start();
                harness.runAtFps(20.0, 30s);
                require(harness.scheduler.validatedGenerationLimit() == 4,
                    "precondition: heavy gameplay qualified 5x before Headroom release");
                harness.scheduler.requestHeadroomRecovery(harness.now, sourceCeiling);
                auto plan = harness.frameAtFps(20.0);
                require(plan.size() == 3 && harness.diagnostics.contains("adaptive-efficiency-probe"),
                    "a heavy scene's low source ceiling must not prevent a bounded adjacent recovery trial");
                // The lighter scene can sustain the target at the lower
                // workload. Observe this release trial before ordinary
                // efficiency probing becomes eligible several seconds later.
                for (size_t frame = 0; frame < 60; ++frame)
                    plan = harness.frameAtFps(sourceCanRecover && plan.size() <= 3 ? 25.0 : 20.0);
                require(harness.diagnostics.count("adaptive-efficiency-probe") == 1 &&
                        harness.scheduler.validatedGenerationLimit() == (sourceCanRecover ? 3 : 4),
                    "low-ceiling recovery must retain only a workload proven by current delivery");
                require(harness.diagnostics.contains(sourceCanRecover
                        ? "adaptive-efficiency-probe-accepted" : "adaptive-efficiency-probe-rejected"),
                    "low-ceiling recovery must preserve the bounded accept/rollback contract");
            }
        }
        for (const double sourceCeiling : {0.0, -1.0,
                std::numeric_limits<double>::infinity(),
                std::numeric_limits<double>::quiet_NaN()}) {
            Harness harness(90, 5, false, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            harness.runAtFps(20.0, 30s);
            require(harness.scheduler.validatedGenerationLimit() == 4,
                "precondition: the slow source needs its qualified 5x workload");
            harness.scheduler.requestHeadroomRecovery(harness.now, sourceCeiling);
            harness.runAtFps(20.0, 3s);
            require(!harness.diagnostics.contains("adaptive-efficiency-probe") &&
                    harness.scheduler.validatedGenerationLimit() == 4,
                "invalid source evidence must not request a Headroom recovery trial");
        }
    }

    void testHeadroomRecoveryDoesNotSurviveHistoryReset() {
        Harness harness(90, 5, false, AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        harness.runAtFps(20.0, 30s);
        require(harness.scheduler.validatedGenerationLimit() == 4,
            "precondition: history reset starts from a qualified higher workload");
        harness.scheduler.requestHeadroomRecovery(harness.now, 45);
        harness.scheduler.beginHistoryWarmup(2, false);
        for (size_t frame = 0; frame < 2; ++frame) {
            harness.now += 50ms;
            harness.scheduler.consumeHistoryWarmupFrame(harness.now);
        }
        harness.runAtFps(20.0, 3s);
        require(!harness.diagnostics.contains("adaptive-efficiency-probe"),
            "fresh source history must invalidate a pending Headroom trial from the old scene");
        harness.scheduler.requestHeadroomRecovery(harness.now - 3s, 45);
        harness.runAtFps(20.0, 3s);
        require(!harness.diagnostics.contains("adaptive-efficiency-probe"),
            "expired Headroom hints must not trigger a delayed workload trial");
        harness.scheduler.requestHeadroomRecovery(harness.now, 45);
        require(harness.frameAtFps(20).size() == 1 &&
                harness.diagnostics.count("adaptive-efficiency-probe") == 1,
            "invalidating stale hints must still allow a later fresh release trial");
    }

    void testHeadroomCapDefersImpossibleEfficiencyProbe() {
        for (const uint32_t target : {90U, 120U, 144U}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                const double sourceFps = static_cast<double>(target) / multiplier;
                if (sourceFps < 20.0)
                    continue;
                Harness harness(target, multiplier, true, AdaptiveRecoveryPolicy::OrderedSdr);
                harness.headroomSourceCapFps = sourceFps;
                harness.start();
                harness.runAtFps(sourceFps, 45s);
                require(harness.scheduler.validatedGenerationLimit() == multiplier - 1 &&
                        harness.scheduler.snapshot().stableCadenceLimit == multiplier - 1,
                    "Headroom-capped fixture did not qualify the target-rate workload");
                require(!harness.diagnostics.contains("adaptive-efficiency-probe"),
                    "active Headroom cap allowed a downshift that cannot reach target");

                // The same scene can recover when Headroom releases its cap.
                // A skipped trial must not create rejection history or prevent
                // the existing release hint from testing a useful lower load.
                harness.headroomSourceCapFps = 0.0;
                const double recoveredFps = static_cast<double>(target) / (multiplier - 1);
                harness.scheduler.requestHeadroomRecovery(harness.now, recoveredFps);
                auto plan = harness.frameAtFps(sourceFps);
                require(plan.size() == multiplier - 2,
                    "Headroom cap release did not permit a useful downshift");
                harness.runAtFps(recoveredFps, 2s);
                require(harness.scheduler.validatedGenerationLimit() == multiplier - 2 &&
                        harness.diagnostics.contains("adaptive-efficiency-probe-accepted"),
                    "Headroom cap release could not retain a proven lower workload");
            }
        }
    }

    void testHeadroomCapCancelsImpossibleActiveEfficiencyProbe() {
        for (const bool sampling : {false, true}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            for (size_t frame = 0; frame < 2400; ++frame) {
                harness.frameAtFps(40.0);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
                "cap-change fixture did not start a lower-load trial");
            if (sampling)
                harness.runAtFps(60.0, 300ms);
            harness.headroomSourceCapFps = 40.0;
            const auto plan = harness.frameAtFps(40.0);
            require(plan.size() == 2 &&
                    !harness.scheduler.snapshot().efficiencyProbeGenerationLimit &&
                    harness.scheduler.validatedGenerationLimit() == 2,
                "tightened Headroom cap did not restore the proven workload immediately");
            require(harness.diagnostics.contains("adaptive-efficiency-probe-cancelled") &&
                    !harness.diagnostics.contains("adaptive-efficiency-probe-rejected"),
                "intentional Headroom cap was recorded as a workload failure");
            harness.headroomSourceCapFps = 0.0;
            harness.scheduler.requestHeadroomRecovery(harness.now, 60.0);
            harness.frameAtFps(40.0);
            harness.runAtFps(60.0, 2s);
            require(harness.scheduler.validatedGenerationLimit() == 1,
                "cancelled Headroom trial prevented later target-preserving recovery");
        }
    }

    void testHeadroomCapAllowsReachableEfficiencyProbe() {
        for (const double cap : {60.0, 0.0, -1.0,
                std::numeric_limits<double>::infinity(),
                std::numeric_limits<double>::quiet_NaN()}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.headroomSourceCapFps = cap;
            harness.start();
            for (size_t frame = 0; frame < 2400; ++frame) {
                harness.frameAtFps(40.0);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
                "nonbinding or invalid Headroom cap blocked an ordinary downshift");
            harness.runAtFps(60.0, 2s);
            require(harness.scheduler.validatedGenerationLimit() == 1,
                "reachable downshift could not retain a proven lower workload");
        }
    }

    void testSmoothCadenceDownshiftsWhenLowerLoadPreservesTarget() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();

        AdaptiveFramePlan plan;
        for (size_t frame = 0; frame < 2400; ++frame) {
            plan = harness.frameAtFps(40.0);
            if (harness.diagnostics.contains("adaptive-efficiency-probe"))
                break;
        }
        const auto* probe = harness.diagnostics.last(
            "adaptive-efficiency-probe"
        );
        require(probe && probe->testedLimit == 1 && plan.size() == 1,
            "qualified 3x cadence did not test the cheaper 2x policy");

        for (size_t frame = 0; frame < 120; ++frame) {
            plan = harness.frameAtFps(60.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
        }
        const auto snapshot = harness.scheduler.snapshot();
        const auto* accepted = harness.diagnostics.last(
            "adaptive-efficiency-probe-accepted"
        );
        require(accepted && accepted->testedLimit == 1,
            "target-preserving 2x efficiency probe was not accepted");
        require(snapshot.stableCadenceLimit == 1 &&
                snapshot.validatedGenerationLimit == 1 &&
                snapshot.generationLimit == 1,
            "accepted efficiency probe did not make 2x the qualified policy");
        require(plan.size() == 1,
            "accepted 2x efficiency probe resumed the previous 3x workload");
    }

    void testSmoothCadenceDownshiftRequiresSustainedTarget() {
        const auto check = [](const uint32_t target, const size_t multiplier,
                const bool automaticCap, const bool preservesTarget) {
            Harness harness(target, multiplier, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, target, false, automaticCap);
            harness.start();
            for (size_t frame = 0; frame < 2400; ++frame) {
                harness.frameAtFps(static_cast<double>(target) / multiplier);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            const auto lowerLimit = multiplier - 2;
            require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == lowerLimit,
                "sustained downshift fixture did not enter its adjacent lower probe");

            // A brief release of queued work can look target-capable. The
            // marginal workload then falls six percent short, while the
            // healthy control sustains the target with less generated work.
            const double lowerTargetFps = static_cast<double>(target) / (multiplier - 1);
            harness.runAtFps(lowerTargetFps, 300ms);
            require(!harness.diagnostics.contains("adaptive-efficiency-probe-accepted"),
                "a brief target-rate burst permanently accepted the lower workload");
            const auto decisionDeadline = harness.now + 2s;
            while (harness.now < decisionDeadline &&
                    harness.scheduler.snapshot().efficiencyProbeGenerationLimit) {
                harness.frameAtFps(lowerTargetFps * (preservesTarget ? 1.0 : 0.94));
            }
            const auto snapshot = harness.scheduler.snapshot();
            if (!preservesTarget) {
                require(!harness.diagnostics.contains("adaptive-efficiency-probe-accepted") &&
                        harness.diagnostics.contains("adaptive-efficiency-probe-rejected") &&
                        snapshot.validatedGenerationLimit == multiplier - 1 &&
                        snapshot.stableCadenceLimit == multiplier - 1,
                    "transient target-rate burst displaced the proven cadence at " +
                        std::to_string(target) + " FPS / " + std::to_string(multiplier) + "x");
            } else {
                const auto* rejected = harness.diagnostics.last("adaptive-efficiency-probe-rejected");
                require(harness.diagnostics.contains("adaptive-efficiency-probe-accepted") &&
                        snapshot.validatedGenerationLimit == lowerLimit &&
                        snapshot.stableCadenceLimit == lowerLimit,
                    "sustained target-rate downshift did not retain its cheaper workload at " +
                        std::to_string(target) + " FPS / " + std::to_string(multiplier) +
                        "x auto=" + std::to_string(automaticCap) + " accepted=" +
                        std::to_string(harness.diagnostics.contains("adaptive-efficiency-probe-accepted")) +
                        " rejected=" + (rejected ? rejected->reason + " fps=" +
                            std::to_string(rejected->currentBaseFps) : "none"));
            }
        };
        constexpr std::array rates{
            std::pair{90U, 3U}, std::pair{90U, 4U},
            std::pair{120U, 3U}, std::pair{120U, 4U}, std::pair{120U, 5U},
            std::pair{144U, 3U}, std::pair{144U, 4U}, std::pair{144U, 5U},
        };
        for (const auto [target, multiplier] : rates)
            for (const bool automaticCap : {false, true})
                for (const bool preservesTarget : {false, true})
                    check(target, multiplier, automaticCap, preservesTarget);
    }

    void testSmoothCadenceDownshiftNeedsCompleteSampleDelivery() {
        for (const std::string_view interruption :
                {"missing", "partial", "duplicate", "backoff", "burst", "reset"}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            for (size_t frame = 0; frame < 2400; ++frame) {
                harness.frameAtFps(40.0);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
                "interrupted downshift fixture did not enter its 2x probe");
            harness.runAtFps(60.0, 500ms);
            if (interruption == "reset") {
                harness.scheduler.resetTiming(harness.now);
            } else if (interruption == "backoff") {
                harness.frameAtFps(60.0, true);
            } else if (interruption == "burst") {
                harness.frameAtFps(500.0);
            } else {
                const auto plan = harness.frameAtFps(60.0, false, false);
                if (interruption != "missing") {
                    harness.scheduler.reportGeneratedFrameDelivery({
                        plan.size(), interruption == "partial" ? 0 : plan.size(),
                    });
                    if (interruption == "duplicate")
                        harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                }
            }
            harness.runAtFps(60.0, 1s);
            require(!harness.diagnostics.contains("adaptive-efficiency-probe-accepted"),
                "incomplete downshift evidence accepted after " + std::string(interruption));
        }
    }

    void testSmoothCadenceDownshiftCannotUseRecoveredEndpointAlone() {
        Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
        harness.start();
        for (size_t frame = 0; frame < 2400; ++frame) {
            harness.frameAtFps(40.0);
            if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                break;
        }
        require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
            "endpoint downshift fixture did not enter its 2x probe");
        harness.runAtFps(60.0, 300ms);
        harness.runAtFps(56.0, 650ms);
        const auto deadline = harness.now + 1s;
        while (harness.now < deadline &&
                harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
            harness.frameAtFps(60.0);
        const auto snapshot = harness.scheduler.snapshot();
        const auto* rejected = harness.diagnostics.last("adaptive-efficiency-probe-rejected");
        require(snapshot.smoothedBaseFps >= 58.8,
            "endpoint fixture did not recover its final FPS estimate");
        require(rejected && rejected->reason == "target-deficit" &&
                rejected->currentBaseFps < 58.8 && snapshot.validatedGenerationLimit == 2 &&
                !harness.diagnostics.contains("adaptive-efficiency-probe-accepted"),
            "fast endpoint concealed a below-target measured downshift");
    }

    void testSmoothCadenceDownshiftAllowsPromisingRecoveryToSettle() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();

        for (size_t frame = 0; frame < 2400; ++frame) {
            harness.frameAtFps(40.0);
            if (harness.diagnostics.contains("adaptive-efficiency-probe"))
                break;
        }
        require(harness.diagnostics.contains("adaptive-efficiency-probe"),
            "precondition failed: 3x efficiency probe did not begin");

        AdaptiveFramePlan plan;
        for (size_t frame = 0; frame < 120; ++frame) {
            plan = harness.frameAtFps(56.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            if (harness.diagnostics.contains(
                    "adaptive-efficiency-probe-extended")) {
                break;
            }
        }
        const auto* extended = harness.diagnostics.last(
            "adaptive-efficiency-probe-extended"
        );
        require(extended && extended->reason == "base-recovering",
            "strong near-target base recovery did not receive settling grace");
        require(!harness.diagnostics.contains(
                "adaptive-efficiency-probe-rejected"),
            "promising lower-load recovery rolled back at the first deadline");
        require(plan.size() == 1,
            "settling grace did not retain the cheaper 2x workload");

        for (size_t frame = 0; frame < 120; ++frame) {
            plan = harness.frameAtFps(60.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            if (harness.diagnostics.contains(
                    "adaptive-efficiency-probe-accepted")) {
                break;
            }
        }
        const auto snapshot = harness.scheduler.snapshot();
        require(harness.diagnostics.contains(
                "adaptive-efficiency-probe-accepted"),
            "settled target-preserving 2x recovery was not accepted");
        require(snapshot.stableCadenceLimit == 1 &&
                snapshot.validatedGenerationLimit == 1 &&
                snapshot.generationLimit == 1 && plan.size() == 1,
            "accepted settling grace did not retain the qualified 2x policy");
    }

    void testSmoothCadenceRejectsInsufficientDownshiftAndBacksOff() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();

        for (size_t frame = 0; frame < 2400; ++frame) {
            harness.frameAtFps(40.0);
            if (harness.diagnostics.contains("adaptive-efficiency-probe"))
                break;
        }
        require(harness.diagnostics.contains("adaptive-efficiency-probe"),
            "precondition failed: 3x efficiency probe did not begin");

        const auto plan = harness.runAtFps(40.0, 2s);
        const auto snapshot = harness.scheduler.snapshot();
        const auto* rejected = harness.diagnostics.last(
            "adaptive-efficiency-probe-rejected"
        );
        require(rejected && rejected->reason == "target-deficit",
            "2x probe that could not preserve target was not rejected");
        require(snapshot.stableCadenceLimit == 2 &&
                snapshot.validatedGenerationLimit == 2 &&
                plan.size() == 2,
            "rejected efficiency probe did not immediately restore 3x");

        const size_t probes = harness.diagnostics.count(
            "adaptive-efficiency-probe"
        );
        harness.scheduler.beginHistoryWarmup(3, true);
        for (size_t frame = 0; frame < 3; ++frame) {
            harness.now += 33ms;
            harness.scheduler.consumeHistoryWarmupFrame(harness.now);
        }
        require(!harness.scheduler.historyWarmupActive(),
            "recovery history warm-up did not complete");
        harness.runAtFps(40.0, 59s);
        require(harness.diagnostics.count("adaptive-efficiency-probe") == probes,
            "recovery warm-up discarded the severe one-minute backoff");
        harness.runAtFps(40.0, 7s);
        require(harness.diagnostics.count("adaptive-efficiency-probe") > probes,
            "severe efficiency deficit did not retry after one-minute backoff");
    }

    // Runs until the next rejected lower-load trial and returns its time.
    TimePoint awaitNextDownshiftRejection(Harness& harness, const double fps,
            const std::chrono::seconds timeout) {
        const size_t rejections = harness.diagnostics.count(
            "adaptive-efficiency-probe-rejected");
        const auto deadline = harness.now + timeout;
        while (harness.now < deadline) {
            const auto plan = harness.frameAtFps(fps, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            if (harness.diagnostics.count("adaptive-efficiency-probe-rejected") >
                    rejections)
                return harness.now;
        }
        throw TestFailure{"precondition failed: downshift was not rejected"};
    }

    TimePoint rejectSmoothCadenceDownshift(Harness& harness, const double fps) {
        harness.start();
        return awaitNextDownshiftRejection(harness, fps, 80s);
    }

    // Repeats the same rejected trial until its retry reaches the ladder's
    // cap for that deficit: 60, 120 or 300 seconds.
    TimePoint rejectCappedSmoothCadenceDownshift(Harness& harness,
            const double fps) {
        rejectSmoothCadenceDownshift(harness, fps);
        awaitNextDownshiftRejection(harness, fps, 100s);
        return awaitNextDownshiftRejection(harness, fps, 160s);
    }

    void testSmoothCadenceDownshiftBackoffSurvivesRepeatedDips() {
        for (const uint32_t target : {60U, 90U, 120U}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                for (const bool automaticCap : {false, true}) {
                    Harness harness(target, multiplier, true,
                        AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                        target, true, automaticCap);
                    // Keep the 4x -> 3x result above the exact 75% boundary
                    // so floating-point source intervals cannot select 300s.
                    // Three rejections climb to the capped retry, which
                    // outlasts the three dips below.
                    const double fps = 1.01 * target / multiplier;
                    const auto rejectedAt =
                        rejectCappedSmoothCadenceDownshift(harness, fps);
                    const auto retryDelay = multiplier == 3 ? 300s : 120s;
                    const auto probes = harness.diagnostics.count("adaptive-efficiency-probe");
                    for (size_t dip = 0; dip < 3; ++dip) {
                        harness.runAtFps(fps * 0.85, 3s);
                        require(!harness.scheduler.snapshot().stableCadenceLimit,
                            "precondition failed: source dip retained constant cadence");
                        harness.runAtFps(fps, 27s);
                        require(harness.scheduler.snapshot().stableCadenceLimit == multiplier - 1,
                            "source recovery did not requalify its useful multiplier");
                        require(harness.diagnostics.count("adaptive-efficiency-probe") == probes,
                            "cadence dip discarded rejected downshift backoff: target=" +
                                std::to_string(target) + " multiplier=" + std::to_string(multiplier) +
                                " automatic_cap=" + std::to_string(automaticCap));
                    }
                    const auto beforeRetry = rejectedAt + retryDelay - 1s;
                    harness.runAtFps(fps, beforeRetry - harness.now);
                    require(harness.diagnostics.count("adaptive-efficiency-probe") == probes,
                        "downshift retried before its original deadline");
                    harness.runAtFps(fps, 8s);
                    require(harness.diagnostics.count("adaptive-efficiency-probe") > probes,
                        "cadence recovery extended the original retry deadline indefinitely");
                }
            }
        }
    }

    void testSmoothCadenceDownshiftBackoffSurvivesInterruptions() {
        for (const bool automaticCap : {false, true}) {
            for (const auto interruption : {"stall", "focus", "transport"}) {
                Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, 120, true, automaticCap);
                rejectSmoothCadenceDownshift(harness, 40.0);
                const auto probes = harness.diagnostics.count("adaptive-efficiency-probe");
                if (std::string_view(interruption) == "stall") {
                    harness.frame(300ms);
                } else if (std::string_view(interruption) == "focus") {
                    harness.now += 1s;
                    harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
                } else {
                    harness.scheduler.beginTransportRecovery(harness.now, false);
                }
                while (harness.scheduler.historyWarmupActive()) {
                    harness.now += 25ms;
                    harness.scheduler.consumeHistoryWarmupFrame(harness.now);
                }
                harness.runAtFps(40.0, 40s);
                require(harness.scheduler.snapshot().stableCadenceLimit == 2,
                    "interruption did not recover the useful 3x cadence");
                require(harness.diagnostics.count("adaptive-efficiency-probe") == probes,
                    "interruption cleared rejected downshift backoff: " +
                        std::string(interruption));
            }
        }
    }

    void testSmoothCadenceDownshiftBackoffIsScopedToMultiplier() {
        for (const bool automaticCap : {false, true}) {
            Harness harness(120, 5, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, automaticCap);
            // The capped 300s retry outlasts the independent probe below.
            const auto rejectedAt =
                rejectCappedSmoothCadenceDownshift(harness, 40.4);
            const auto originalProbes = harness.diagnostics.count("adaptive-efficiency-probe");
            require(harness.diagnostics.last("adaptive-efficiency-probe-rejected")->testedLimit == 1,
                "precondition failed: initial rejection was not 3x -> 2x");
            harness.runAtFps(24.24, 60s);
            const auto* nextProbe = harness.diagnostics.last("adaptive-efficiency-probe");
            require(nextProbe && nextProbe->testedLimit == 3,
                "failed 3x -> 2x probe blocked an independent 5x -> 4x probe");
            require(harness.now - rejectedAt < 300s,
                "independent probe check outlasted the original cooldown");
            harness.runAtFps(40.4, 40s);
            require(harness.scheduler.snapshot().stableCadenceLimit == 2,
                "source improvement did not recover a useful 3x cadence");
            size_t twoXProbes = 0;
            for (const auto& event : harness.diagnostics.events) {
                if (event.operation == "adaptive-efficiency-probe" && event.testedLimit == 1)
                    ++twoXProbes;
            }
            require(twoXProbes == originalProbes,
                "probing a different multiplier erased the previous rung's rejection");
        }
    }

    void testSmoothCadenceDownshiftBackoffAllowsProvenSourceRecovery() {
        for (const bool automaticCap : {false, true}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, automaticCap);
            const auto rejectedAt =
                rejectCappedSmoothCadenceDownshift(harness, 40.0);
            const auto probes = harness.diagnostics.count("adaptive-efficiency-probe");
            // Ordinary constant-cadence requalification keeps its existing
            // 15s retry; it must not inherit the failed experiment's 300s.
            const auto recoveredPlan = harness.runAtFps(60.0, 25s);
            require(harness.scheduler.snapshot().stableCadenceLimit == 1 &&
                    recoveredPlan.size() == 1,
                "rejected experiment prevented independently qualified 2x recovery");
            require(harness.diagnostics.count("adaptive-efficiency-probe") == probes,
                "source recovery unnecessarily launched another lower-load experiment");
            harness.runAtFps(119.0, 8s);
            require(harness.scheduler.snapshot().nearTargetNativePreference,
                "precondition failed: sustained native source did not reach target");
            harness.runAtFps(40.0, 40s);
            require(harness.now - rejectedAt < 300s &&
                    harness.diagnostics.count("adaptive-efficiency-probe") > probes,
                "proven native recovery retained obsolete lower-load rejection");
        }
    }

    void testSmoothCadenceModerateDownshiftDeficitBacksOff() {
        Harness harness(
            120, 5, true, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();

        for (size_t frame = 0; frame < 2400; ++frame) {
            harness.frameAtFps(24.0);
            if (harness.diagnostics.contains("adaptive-efficiency-probe"))
                break;
        }
        require(harness.diagnostics.contains("adaptive-efficiency-probe"),
            "precondition failed: moderate-deficit probe did not begin");

        for (size_t frame = 0; frame < 120; ++frame) {
            const auto plan = harness.frameAtFps(24.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
            if (harness.diagnostics.contains(
                    "adaptive-efficiency-probe-rejected")) {
                break;
            }
        }
        const auto* rejected = harness.diagnostics.last(
            "adaptive-efficiency-probe-rejected"
        );
        require(rejected && rejected->reason == "target-deficit",
            "moderate 4x target deficit was not rejected");

        const size_t probes = harness.diagnostics.count(
            "adaptive-efficiency-probe"
        );
        harness.runAtFps(24.0, 29s);
        require(harness.diagnostics.count("adaptive-efficiency-probe") == probes,
            "moderate efficiency deficit retried before 30s backoff");
        harness.runAtFps(24.0, 7s);
        require(harness.diagnostics.count("adaptive-efficiency-probe") > probes,
            "moderate efficiency deficit did not retry after 30s backoff");
    }

    void testSmoothCadenceDownshiftRejectsDeliveryPressure() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();

        for (size_t frame = 0; frame < 2400; ++frame) {
            harness.frameAtFps(40.0);
            if (harness.diagnostics.contains("adaptive-efficiency-probe"))
                break;
        }
        require(harness.diagnostics.contains("adaptive-efficiency-probe"),
            "precondition failed: delivery-pressure probe did not begin");

        AdaptiveFramePlan plan;
        for (size_t frame = 0; frame < 60; ++frame) {
            plan = harness.frameAtFps(60.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = 0,
            });
            if (harness.diagnostics.contains(
                    "adaptive-efficiency-probe-rejected")) {
                break;
            }
        }
        const auto* rejected = harness.diagnostics.last(
            "adaptive-efficiency-probe-rejected"
        );
        require(rejected && rejected->reason == "delivery-pressure",
            "delivery loss did not reject the cheaper cadence probe");
        require(harness.scheduler.snapshot().stableCadenceLimit == 2 &&
                plan.size() == 2,
            "delivery-pressure rejection did not restore qualified 3x");

        const size_t probes = harness.diagnostics.count(
            "adaptive-efficiency-probe"
        );
        harness.runAtFps(40.0, 14s);
        require(harness.diagnostics.count("adaptive-efficiency-probe") == probes,
            "delivery-pressure probe retried before 15s backoff");
        harness.runAtFps(40.0, 7s);
        require(harness.diagnostics.count("adaptive-efficiency-probe") > probes,
            "delivery-pressure probe did not retry after 15s backoff");
    }

    // Repeats lower-load trials and returns the time from each rejection to
    // the next trial. Between trials the source keeps the higher rung; during
    // one it runs at trialFps and, without trialDelivered, reports no
    // delivered generated frames.
    std::vector<std::chrono::milliseconds> downshiftRetryGaps(
            Harness& harness, const double heldFps, const double trialFps,
            const bool trialDelivered, const size_t gaps) {
        std::vector<std::chrono::milliseconds> result;
        std::optional<TimePoint> rejectedAt;
        size_t seenEvents = harness.diagnostics.events.size();
        const auto deadline = harness.now + 30min;
        while (result.size() < gaps && harness.now < deadline) {
            const bool trial = harness.scheduler.snapshot()
                .efficiencyProbeGenerationLimit.has_value();
            const auto plan = harness.frameAtFps(
                trial ? trialFps : heldFps, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation =
                    trial && !trialDelivered ? 0 : plan.size(),
            });
            const auto& events = harness.diagnostics.events;
            for (; seenEvents < events.size(); ++seenEvents) {
                const auto& operation = events[seenEvents].operation;
                if (operation == "adaptive-efficiency-probe-rejected") {
                    rejectedAt = harness.now;
                } else if (operation == "adaptive-efficiency-probe" &&
                        rejectedAt) {
                    result.push_back(std::chrono::duration_cast<
                        std::chrono::milliseconds>(harness.now - *rejectedAt));
                    rejectedAt.reset();
                }
            }
        }
        return result;
    }

    std::string describeRetryGaps(
            const std::vector<std::chrono::milliseconds>& gaps) {
        std::string result;
        for (const auto gap : gaps)
            result += (result.empty() ? "" : ", ") +
                std::to_string(gap.count()) + " ms";
        return result;
    }

    void testSmoothCadenceDownshiftRetryLadderEscalates() {
        // A near miss or delivery pressure retries after 15 seconds, a trial
        // below 90% of target after 30 and one below 75% after 60. Each
        // consecutive rejection climbs one step, at most two, to the former
        // fixed delay for that deficit. Every retry then waits the ordinary
        // five-second hold.
        struct Case {
            std::string_view name;
            size_t maximumMultiplier;
            double heldFps;
            double trialFps;
            bool trialDelivered;
            std::array<std::chrono::seconds, 4> retries;
        };
        const std::array cases{
            Case{"delivery pressure", 3, 40.0, 60.0, false,
                {15s, 30s, 60s, 60s}},
            Case{"moderate deficit", 5, 24.0, 24.0, true,
                {30s, 60s, 120s, 120s}},
            Case{"severe deficit", 3, 40.0, 40.0, true,
                {60s, 120s, 300s, 300s}},
        };
        for (const auto& test : cases) {
            Harness harness(120, test.maximumMultiplier, true,
                AdaptiveRecoveryPolicy::OrderedSdr);
            harness.start();
            const auto gaps = downshiftRetryGaps(harness, test.heldFps,
                test.trialFps, test.trialDelivered, test.retries.size());
            bool expected = gaps.size() == test.retries.size();
            for (size_t i = 0; expected && i < gaps.size(); ++i) {
                const auto earliest = test.retries[i] + 5s;
                expected = gaps[i] >= earliest && gaps[i] < earliest + 1s;
            }
            require(expected, "lower-load retry ladder for " +
                std::string(test.name) + " was " + describeRetryGaps(gaps));
        }
    }

    void testSmoothCadenceDownshiftRetryLadderRestartsAfterAcceptance() {
        // Three severe rejections leave the next retry five minutes away. A
        // trial that then passes restarts the ladder, so when a heavy scene
        // later rejects the same rung again it retries after one minute.
        Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
        rejectCappedSmoothCadenceDownshift(harness, 40.0);
        const auto deadline = harness.now + 400s;
        while (!harness.diagnostics.contains(
                    "adaptive-efficiency-probe-accepted") &&
                harness.now < deadline) {
            const bool trial = harness.scheduler.snapshot()
                .efficiencyProbeGenerationLimit.has_value();
            harness.frameAtFps(trial ? 60.0 : 40.0);
        }
        require(harness.diagnostics.contains(
                "adaptive-efficiency-probe-accepted"),
            "precondition failed: the lighter scene did not pass its trial");
        harness.runAtFps(60.0, 10s);
        require(harness.scheduler.snapshot().stableCadenceLimit == 1,
            "precondition failed: accepted 2x was not retained");

        const auto gaps = downshiftRetryGaps(harness, 40.0, 40.0, true, 1);
        require(gaps.size() == 1 && gaps.front() >= 65s &&
                gaps.front() < 66s,
            "accepted trial did not restart the retry ladder: " +
                describeRetryGaps(gaps));
    }

    void testSmoothCadenceDownshiftPausesDuringAcquireBackoff() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr
        );
        harness.start();

        for (size_t frame = 0; frame < 2400; ++frame) {
            harness.frameAtFps(40.0);
            if (harness.diagnostics.contains("adaptive-efficiency-probe"))
                break;
        }
        require(harness.diagnostics.contains("adaptive-efficiency-probe"),
            "precondition failed: acquire-backoff probe did not begin");

        for (size_t frame = 0; frame < 120; ++frame)
            harness.frameAtFps(60.0, true);
        require(!harness.diagnostics.contains(
                "adaptive-efficiency-probe-accepted") &&
                !harness.diagnostics.contains(
                    "adaptive-efficiency-probe-rejected"),
            "generated-image backoff advanced the efficiency evaluation");

        AdaptiveFramePlan plan;
        for (size_t frame = 0; frame < 120; ++frame) {
            plan = harness.frameAtFps(60.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = plan.size(),
            });
        }
        require(harness.diagnostics.contains(
                "adaptive-efficiency-probe-accepted") &&
                harness.scheduler.snapshot().stableCadenceLimit == 1,
            "paused efficiency probe did not resume and accept healthy 2x");
    }

    // A game reaches the top rung through progressively heavier scenes before
    // MAKO's VRR FIFO handoff holds it at exactly its target share: Steady
    // hands off the validated full rung, Fractional an accepted integer.
    size_t rampToHeldTopRung(Harness& harness, const size_t maximumMultiplier,
            const bool steady) {
        harness.start();
        harness.runAtFps(60.0, 12s);
        const size_t top = maximumMultiplier - 1;
        for (size_t limit = 2; limit <= top; ++limit) {
            const auto ramped = [&] {
                const auto* ramp = harness.diagnostics.last("ramp");
                return ramp && ramp->testedLimit == limit;
            };
            const auto accepted = [&] {
                const auto* result = harness.diagnostics.last("ramp-result");
                return result && result->accepted && result->testedLimit == limit;
            };
            const double heavyFps = 120.0 / static_cast<double>(limit) * 0.87;
            for (size_t frame = 0; frame < 2000 && !ramped(); ++frame)
                harness.frameAtFps(heavyFps);
            const double trialFps = 120.0 / static_cast<double>(limit + 1) * 1.03;
            for (size_t frame = 0; frame < 600 && !accepted(); ++frame)
                harness.frameAtFps(trialFps);
            require(harness.scheduler.snapshot().validatedGenerationLimit >= limit,
                "held-rung fixture did not validate its next higher rung");
        }
        if (!steady) {
            const double heldFps = 120.0 / static_cast<double>(top + 1);
            for (size_t frame = 0; frame < 2000 &&
                    harness.scheduler.snapshot().stableCadenceLimit != top; ++frame)
                harness.frameAtFps(heldFps);
            require(harness.scheduler.snapshot().stableCadenceLimit == top,
                "Fractional held-rung fixture did not accept its integer cadence");
        }
        return top;
    }

    struct HeldRungSource {
        // Source rate as a share of the rung's exact target share.
        double rateRatio{1.0};
        // One frame this much later every latePeriod; MAKO's queue then
        // returns the next frame early, keeping the rung's spacing.
        std::chrono::milliseconds latePeriod{0};
        double lateRatio{1.12};
        // An optional slower stretch, as a share of the target share.
        std::chrono::milliseconds dipStart{0};
        std::chrono::milliseconds dipDuration{0};
        double dipRatio{1.0};
        // False presents every frame through the ordinary target clock,
        // without MAKO's FIFO handoff holding the rung.
        bool handoff{true};
        // Report no generated delivery during each Smooth Cadence evaluation,
        // so its cadence is rejected and retried instead of accepted.
        bool failSmoothCadenceEvaluation{false};
    };

    // Presents a held top rung until its lower-load trial starts. Returns
    // the seconds from the start of the held phase, or nullopt by the limit.
    std::optional<double> heldRungTrialDelay(Harness& harness, const size_t top,
            const bool steady, const HeldRungSource& source,
            const std::chrono::seconds limit, bool* smoothCadenceAccepted = nullptr) {
        const double shareMs = 1000.0 * static_cast<double>(top + 1) / 120.0;
        const size_t trialsBefore = harness.diagnostics.count("adaptive-efficiency-probe");
        const auto start = harness.now;
        auto nextLate = start + source.latePeriod;
        bool catchUp = false;
        while (harness.now - start < limit) {
            const auto snapshot = harness.scheduler.snapshot();
            const bool held = source.handoff && !snapshot.efficiencyProbeGenerationLimit &&
                (steady
                    ? snapshot.validatedGenerationLimit >= top && !snapshot.rampEvaluationActive
                    : snapshot.stableCadenceLimit == top && !snapshot.stableCadenceEvaluationActive);
            const auto elapsed = harness.now - start;
            const bool dipping = source.dipDuration.count() > 0 &&
                elapsed >= source.dipStart && elapsed < source.dipStart + source.dipDuration;
            double intervalMs = shareMs / (dipping ? source.dipRatio : source.rateRatio);
            if (catchUp) {
                intervalMs *= 2.0 - source.lateRatio;
                catchUp = false;
            } else if (source.latePeriod.count() > 0 && harness.now >= nextLate) {
                intervalMs *= source.lateRatio;
                catchUp = held;
                nextLate += source.latePeriod;
            }
            harness.now += std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::duration<double, std::milli>(intervalMs));
            if (harness.scheduler.historyWarmupActive()) {
                harness.scheduler.consumeHistoryWarmupFrame(harness.now);
                continue;
            }
            const auto plan = harness.scheduler.planFrame(harness.now, false,
                held ? std::optional<size_t>{top} : std::nullopt);
            const bool failDelivery = source.failSmoothCadenceEvaluation &&
                harness.scheduler.snapshot().stableCadenceEvaluationActive;
            harness.scheduler.reportGeneratedFrameDelivery({
                plan.size(), failDelivery ? 0 : plan.size(),
            });
            if (smoothCadenceAccepted && harness.scheduler.snapshot().stableCadenceLimit == top &&
                    !harness.scheduler.snapshot().stableCadenceEvaluationActive)
                *smoothCadenceAccepted = true;
            if (harness.diagnostics.count("adaptive-efficiency-probe") > trialsBefore) {
                const auto* trial = harness.diagnostics.last("adaptive-efficiency-probe");
                require(trial->testedLimit == top - 1,
                    "held-rung trial skipped its adjacent lower rung");
                return std::chrono::duration<double>(harness.now - start).count();
            }
        }
        return std::nullopt;
    }

    void testHeldHigherRungDownshiftToleratesLateFrames() {
        // MAKO's FIFO holds the top rung at exactly target / multiplier, so
        // each late frame used to restart the five-second hold and a held
        // game that could run faster stayed on the higher rung.
        for (const bool steady : {true, false}) {
            for (const size_t multiplier : {3U, 4U, 5U}) {
                for (const auto period : {1000ms, 2000ms, 3000ms}) {
                    Harness harness(120, multiplier, true, AdaptiveRecoveryPolicy::OrderedSdr,
                        false, 2s, 120, true, steady, true, !steady, true);
                    const size_t top = rampToHeldTopRung(harness, multiplier, steady);
                    const auto delay = heldRungTrialDelay(harness, top, steady,
                        {.latePeriod = period}, 60s);
                    require(delay && *delay <= 15.0,
                        std::string(steady ? "Steady" : "Fractional") + " held " +
                            std::to_string(multiplier) + "x with a late frame every " +
                            std::to_string(period.count()) + " ms delayed its trial to " +
                            (delay ? std::to_string(*delay) + " s" : "never"));
                }
            }
        }
    }

    void testHeldHigherRungDownshiftWaitsForSustainedShortfall() {
        const auto run = [](const HeldRungSource& source) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, true, true, false, true);
            const size_t top = rampToHeldTopRung(harness, 3, true);
            return heldRungTrialDelay(harness, top, true, source, 40s);
        };
        // A rung short of target cannot gain anything from less work.
        require(!run({.rateRatio = 0.96}),
            "a held rung below target started a lower-load trial");
        // A short slower stretch pauses the hold; a sustained one restarts it.
        const auto brief = run({.dipStart = 6000ms, .dipDuration = 300ms, .dipRatio = 0.94});
        require(brief && *brief < 6.3 + 5.0,
            "a 300 ms slow stretch restarted the held-rung hold");
        const auto sustained = run({.dipStart = 6000ms, .dipDuration = 700ms, .dipRatio = 0.94});
        require(sustained && *sustained >= 6.7 + 5.0,
            "a sustained 700 ms shortfall did not restart the held-rung hold");
    }

    void testSteadyHeldRungDownshiftNeedsNoSmoothCadenceAcceptance() {
        // Smooth Cadence keeps rejecting and retrying the held rung, while the
        // VRR handoff keeps holding it: the handoff does not wait for an
        // acceptance, so the lower-load trial must not either.
        Harness held(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, true, true, true, false, true);
        size_t top = rampToHeldTopRung(held, 3, true);
        bool accepted = false;
        const auto delay = heldRungTrialDelay(held, top, true,
            {.failSmoothCadenceEvaluation = true}, 30s, &accepted);
        require(!accepted && delay && *delay <= 10.0,
            "the held Steady rung waited for a Smooth Cadence acceptance");
        // Without MAKO's handoff a game's own 40 FPS is its real rate.
        Harness unheld(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 120, true, true, true, false, true);
        top = rampToHeldTopRung(unheld, 3, true);
        require(!heldRungTrialDelay(unheld, top, true,
                {.handoff = false, .failSmoothCadenceEvaluation = true}, 30s),
            "an unheld rung without Smooth Cadence started a lower-load trial");
    }

    void testSmoothCadenceAcceptsTargetShareWithLateFrames() {
        // A game capped exactly at a rung's target share (60, 40 or 30 FPS at
        // a 120 FPS target) sits on Smooth Cadence's 98% floor. One late frame
        // used to restart its two-second candidate, or reject its evaluation
        // at the endpoint, so occasional late frames delayed it for minutes.
        const auto acceptedAfter = [](const bool steady, const size_t generated,
                const std::chrono::milliseconds latePeriod,
                const std::chrono::milliseconds lateOffset, const double rateRatio,
                const bool catchUp) -> std::optional<double> {
            Harness harness(120, generated + 1, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, steady, true, !steady, true);
            harness.start();
            const double shareMs = 1000.0 * static_cast<double>(generated + 1) / 120.0 /
                rateRatio;
            const auto start = harness.now;
            auto nextLate = start + lateOffset;
            bool returnEarly = false;
            while (harness.now - start < 60s) {
                double intervalMs = shareMs;
                if (returnEarly) {
                    intervalMs *= 2.0 - 1.25;
                    returnEarly = false;
                } else if (latePeriod.count() > 0 && harness.now >= nextLate) {
                    intervalMs *= 1.25;
                    returnEarly = catchUp;
                    nextLate += latePeriod;
                }
                harness.now += std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::duration<double, std::milli>(intervalMs));
                if (harness.scheduler.historyWarmupActive()) {
                    harness.scheduler.consumeHistoryWarmupFrame(harness.now);
                    continue;
                }
                const auto plan = harness.scheduler.planFrame(harness.now, false);
                harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.stableCadenceLimit == generated &&
                        !snapshot.stableCadenceEvaluationActive)
                    return std::chrono::duration<double>(harness.now - start).count();
            }
            return std::nullopt;
        };
        for (const bool steady : {true, false}) {
            for (const size_t generated : {1U, 2U, 3U}) {
                const auto even = acceptedAfter(steady, generated, 0ms, 0ms, 1.0, false);
                require(even.has_value(), "late-frame acceptance fixture did not qualify");
                for (const bool catchUp : {false, true}) {
                    for (auto offset = 0ms; offset < 1000ms; offset += 125ms) {
                        const auto late = acceptedAfter(steady, generated, 1000ms, offset,
                            1.0, catchUp);
                        require(late && *late <= *even + 1.0,
                            std::string(steady ? "Steady" : "Fractional") + " " +
                                std::to_string(generated + 1) + "x on its target share with " +
                                "a late frame every second accepted after " +
                                (late ? std::to_string(*late) + " s" : "never") +
                                " instead of " + std::to_string(*even) + " s");
                    }
                }
                // A source three percent short of the share stays below the
                // floor, so the candidate is never kept for the top rung.
                require(!acceptedAfter(steady, generated, 0ms, 0ms, 0.97, false),
                    "a source short of the rung's target share qualified that rung");
            }
        }
    }

    void testSmoothCadenceEvaluationLeavesOutOneHitch() {
        // One hitch, such as a shader compile, inside Smooth Cadence's
        // one-second evaluation pulled the measured mean below the 98% floor
        // of a game exactly on a rung's share and delayed it by a 15-second
        // retry.
        const auto acceptedAfter = [](const bool steady, const size_t generated,
                const std::function<double(double, double)>& intervalScale)
                -> std::optional<double> {
            Harness harness(120, generated + 1, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, true, steady, true, !steady, true);
            harness.start();
            const double shareMs = 1000.0 * static_cast<double>(generated + 1) / 120.0;
            const auto start = harness.now;
            while (harness.now - start < 60s) {
                const double elapsed =
                    std::chrono::duration<double>(harness.now - start).count();
                const double intervalMs = shareMs * intervalScale(elapsed, shareMs);
                harness.now += std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::duration<double, std::milli>(intervalMs));
                if (harness.scheduler.historyWarmupActive()) {
                    harness.scheduler.consumeHistoryWarmupFrame(harness.now);
                    continue;
                }
                const auto plan = harness.scheduler.planFrame(harness.now, false);
                harness.scheduler.reportGeneratedFrameDelivery({plan.size(), plan.size()});
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.stableCadenceLimit == generated &&
                        !snapshot.stableCadenceEvaluationActive)
                    return std::chrono::duration<double>(harness.now - start).count();
            }
            return std::nullopt;
        };
        for (const bool steady : {true, false}) {
            for (const size_t generated : {1U, 2U, 3U}) {
                const auto even = acceptedAfter(steady, generated,
                    [](double, double) { return 1.0; });
                require(even.has_value(), "hitch fixture did not qualify");
                const std::string label = std::string(steady ? "Steady" : "Fractional") +
                    " " + std::to_string(generated + 1) + "x";
                // A 100 ms hitch every four seconds, at any phase.
                for (double offset = 0.0; offset < 4.0; offset += 0.5) {
                    double nextHitch = offset;
                    const auto hitched = acceptedAfter(steady, generated,
                        [&nextHitch](const double elapsed, const double shareMs) {
                            if (elapsed < nextHitch)
                                return 1.0;
                            nextHitch += 4.0;
                            return 100.0 / shareMs;
                        });
                    // The smoothed rate's recovery from each hitch is a dip
                    // that delays qualification a little; a rejected
                    // evaluation would cost a 15-second retry.
                    require(hitched && *hitched <= *even + 2.5,
                        label + " with a hitch every four seconds accepted after " +
                            (hitched ? std::to_string(*hitched) + " s" : "never") +
                            " instead of " + std::to_string(*even) + " s");
                }
            }
        }
    }

    // GTA V Enhanced, 2 December 2026: Steady at a 120 FPS target with
    // Smooth Cadence under the VRR handoff. The game shares the GPU with
    // MAKO's generated frames, 4 ms each. A heavy scene (15 ms per game
    // frame) leaves 2x at 105 FPS, so 3x holds the game at exactly 40 FPS
    // and its 2x trial fails; then the scene lightens to 9.5 ms. While held,
    // the faster game looks the same, so the retry is the only way down.
    HeldSourceRun runGpuBoundHeavySceneReturn(const double heavyUntil,
            const double endSeconds, const double lateFromSeconds) {
        auto profile = heldSourceProfile(true, true);
        profile.target_fps = 120;
        const auto scene = [heavyUntil](const double now) {
            return now >= 20.0 && now < heavyUntil ? 1000.0 / 15.0
                : 1000.0 / 9.5;
        };
        return runDirectFifoHeldSource(profile, scene, endSeconds,
            lateFromSeconds, true, std::nullopt, 120, true, false, false, {},
            3, 0.0, AdaptiveRecoveryPolicy::OrderedSdr, std::nullopt, true,
            false, 0.004);
    }

    void testHeldRungReturnsPromptlyAfterHeavyScene() {
        // The first retry after this moderate deficit comes 30 seconds
        // later, so the lighter scene is back at 2x within about ten
        // seconds. With the former two-minute retry it stayed at 3x and
        // 40 FPS for 98 seconds.
        const auto lighter = runGpuBoundHeavySceneReturn(60.0, 100.0, 75.0);
        require(lighter.lateBaseFps > 59.5 && lighter.lateOutputFps > 119.0 &&
                lighter.lateRepeats == 0 && lighter.acceptedProbes == 1,
            "a lighter scene kept the held 3x rung: " +
                describeHeldSourceRun(lighter));

        // A scene that stays heavy for ten minutes climbs the ladder to the
        // former two-minute retry: at most two more short trials than
        // before, none accepted, and the held 3x rung keeps its output.
        const auto heavy = runGpuBoundHeavySceneReturn(700.0, 640.0, 40.0);
        const size_t trials = heavy.heldProbes + heavy.otherProbes;
        require(trials <= 7 && heavy.rejectedProbes == trials &&
                heavy.acceptedProbes == 0 && heavy.lateOutputFps > 119.0,
            "a persistently heavy scene retried its failed 2x trial too often: " +
                describeHeldSourceRun(heavy) + " trials=" +
                std::to_string(trials));
    }

    void testSampledDownshiftUsesMeasuredFinalHalfSecond() {
        const auto enterTrial = [](Harness& harness) {
            harness.start();
            for (size_t frame = 0; frame < 2400; ++frame) {
                harness.frameAtFps(40.0);
                if (harness.scheduler.snapshot().efficiencyProbeGenerationLimit)
                    break;
            }
            require(harness.scheduler.snapshot().efficiencyProbeGenerationLimit == 1,
                "sampled downshift fixture did not enter its 2x trial");
        };
        const auto resolved = [](const Harness& harness) {
            return harness.diagnostics.contains("adaptive-efficiency-probe-accepted") ||
                harness.diagnostics.contains("adaptive-efficiency-probe-rejected");
        };
        // A game that runs exactly at the 2x share accepts even when one of
        // its final frames is late: the decision uses measured intervals, not
        // the smoothed rate of the last few frames.
        for (size_t lateFrame = 60; lateFrame <= 80; ++lateFrame) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
            enterTrial(harness);
            for (size_t frame = 0; frame < 150 && !resolved(harness); ++frame)
                harness.frameAtFps(frame == lateFrame ? 48.0 : 60.0);
            require(harness.diagnostics.contains("adaptive-efficiency-probe-accepted"),
                "one late frame at " + std::to_string(lateFrame) +
                    " rejected a target-capable 2x trial");
        }
        // One hitch in the sampled second is left out of both rates.
        for (const size_t hitchFrame : {30U, 45U, 60U, 70U}) {
            Harness harness(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
            enterTrial(harness);
            for (size_t frame = 0; frame < 150 && !resolved(harness); ++frame)
                harness.frameAtFps(frame == hitchFrame ? 10.0 : 60.0);
            require(harness.diagnostics.contains("adaptive-efficiency-probe-accepted"),
                "one hitch at frame " + std::to_string(hitchFrame) +
                    " rejected a target-capable 2x trial");
        }
        // A workload that looked fast while queued work drained and then
        // settled short of target still fails on its final half-second.
        Harness settled(120, 3, true, AdaptiveRecoveryPolicy::OrderedSdr);
        enterTrial(settled);
        settled.runAtFps(64.0, 650ms);
        for (size_t frame = 0; frame < 120 && !resolved(settled); ++frame)
            settled.frameAtFps(56.0);
        require(settled.diagnostics.contains("adaptive-efficiency-probe-rejected") &&
                !settled.diagnostics.contains("adaptive-efficiency-probe-accepted"),
            "a trial that settled below target passed on its early frames");
    }

    void testSmoothCadenceDownshiftProbeIsOrderedSdrOnly() {
        Harness harness(
            120, 3, true, AdaptiveRecoveryPolicy::ConservativeHdr
        );
        harness.start();
        harness.runAtFps(40.0, 30s);
        require(harness.scheduler.snapshot().stableCadenceLimit == 2,
            "precondition failed: HDR cadence did not qualify 3x");
        require(!harness.diagnostics.contains("adaptive-efficiency-probe"),
            "nonblocking HDR transport performed a 3x-to-2x efficiency probe");
    }

    void testSmoothCadenceRetainsValidatedTwoXThroughMildDip() {
        Harness harness(120, 2, true);
        harness.start();
        harness.runAtFps(60.0, 12s);
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::StableCadence,
            "precondition failed: 60 FPS did not settle on 2x for a 120 FPS target");

        const auto plan = harness.runAtFps(57.1, 3s);
        const auto snapshot = harness.scheduler.snapshot();
        require(snapshot.phase == AdaptiveSchedulerPhase::StableCadence &&
                snapshot.stableCadenceLimit == 1,
            "validated 2x cadence was discarded during a mild base-rate dip");
        require(plan.size() == 1,
            "mild base-rate dip resumed fractional generated-frame counts");
    }

    void testSmoothCadenceExitsBelowRetentionRange() {
        Harness harness(120, 2, true);
        harness.start();
        harness.runAtFps(60.0, 12s);
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::StableCadence,
            "precondition failed: 60 FPS did not settle on 2x for a 120 FPS target");

        harness.runAtFps(56.5, 3s);
        require(harness.scheduler.snapshot().phase !=
                AdaptiveSchedulerPhase::StableCadence,
            "Smooth Cadence remained locked below its retention range");
        const auto* disabled = harness.diagnostics.last(
            "adaptive-stable-cadence-disabled"
        );
        require(disabled && disabled->reason == "outside-useful-range",
            "retention-range exit did not report the expected reason");
    }

    void testPersistentDeliveryLossRejectsSmoothCadenceProbe() {
        Harness harness(90, 2, true);
        harness.start();
        bool reportedPressure = false;
        for (size_t frame = 0; frame < 1000; ++frame) {
            const auto plan = harness.frameAtFps(47.0, false, false);
            const bool probeStarted = harness.diagnostics.contains(
                "adaptive-stable-cadence-probe"
            );
            if (probeStarted && !plan.empty()) {
                harness.scheduler.reportGeneratedFrameDelivery({
                    .requested = plan.size(),
                    .acceptedForPresentation = 0,
                });
                reportedPressure = true;
            } else {
                harness.scheduler.reportGeneratedFrameDelivery({
                    .requested = plan.size(),
                    .acceptedForPresentation = plan.size(),
                });
            }
            if (reportedPressure && harness.diagnostics.contains(
                    "adaptive-stable-cadence-rejected"))
                break;
        }
        require(reportedPressure && harness.diagnostics.contains(
                "adaptive-stable-cadence-rejected"),
            "persistent display admission loss did not reject Smooth Cadence");
        require(harness.scheduler.snapshot().phase !=
                AdaptiveSchedulerPhase::StableCadence,
            "Smooth Cadence retained a persistently delivery-late multiplier");
    }

    void testSmoothCadenceReturnsToTargetAfterBaseRecovery() {
        Harness harness(100, 2, true);
        harness.start();
        harness.runAtFps(50.0, 12s);
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::StableCadence,
            "precondition failed: 50 FPS did not settle on 2x for a 100 FPS target");

        harness.runAtFps(60.0, 3s);
        require(harness.scheduler.snapshot().phase !=
                AdaptiveSchedulerPhase::StableCadence,
            "Smooth Cadence retained stale 2x output after native cadence recovered");
        const auto* disabled = harness.diagnostics.last(
            "adaptive-stable-cadence-disabled"
        );
        require(disabled && disabled->reason == "outside-useful-range",
            "native cadence recovery did not report a bounded Smooth Cadence exit");

        size_t outputs = 0;
        constexpr size_t sampleFrames = 600;
        for (size_t frame = 0; frame < sampleFrames; ++frame)
            outputs += 1 + harness.frameAtFps(60.0).size();
        const double estimatedOutputFps =
            static_cast<double>(outputs) / 10.0;
        require(std::abs(estimatedOutputFps - 100.0) <= 0.2,
            "strict scheduling did not return recovered cadence to the 100 FPS target");
    }

    void testFractionalRefreshGuardAcrossCutsceneGameplayTransitions() {
        for (const bool smooth : {false, true}) {
            for (const bool recovery : {false, true}) {
                for (const bool fifoFeedback : {false, true}) {
                    for (const double gameplayFps : {55.0, 58.0, 60.0}) {
                        ls::GameConf profile;
                        profile.adaptive = true;
                        profile.adaptive_auto_base_fps_cap = false;
                        profile.adaptive_max_multiplier = 2;
                        profile.adaptive_stable_cadence = smooth;
                        profile.dynamic_cadence_recovery = recovery;
                        profile.frame_generation_refresh_threshold = 50;
                        profile.adaptive_target_refresh_rate = true;
                        profile.target_fps = adaptiveTargetFpsForDisplay(
                            90, profile.adaptive,
                            profile.adaptive_target_refresh_rate, 60);
                        require(effectiveFrameGenerationEnabled(profile, 60) &&
                                effectiveBaseFpsCap(profile, 60) == 0.0,
                            "50 Hz guard changed uncapped Fractional policy on a 60 Hz display");
                        const auto policy = generationSchedulerPolicy(profile, 60);
                        require(policy && policy->targetFps == 60 &&
                                policy->dynamicCadenceRecovery == recovery,
                            "display matching or refresh guard changed native recovery selection");
                        Harness harness(policy->targetFps, policy->maximumMultiplier,
                            policy->stableCadence, AdaptiveRecoveryPolicy::OrderedSdr,
                            policy->dynamicCadenceRecovery,
                            ls::dynamicCadenceProbeIntervalDuration(
                                policy->dynamicCadenceProbeIntervalSeconds),
                            60, policy->nearTargetNativePreference);
                        harness.start();
                        AdaptiveFramePlan previous;
                        const auto phase = [&](const double sourceFps) {
                            const auto started = harness.now;
                            size_t settledGenerated = 0;
                            while (harness.now - started < 8s) {
                                // Model the application interval with and without
                                // generated FIFO work hiding a faster native rate.
                                const double observedFps = fifoFeedback && !previous.empty()
                                    ? std::min(sourceFps, 60.0 / (previous.size() + 1))
                                    : sourceFps;
                                previous = harness.deliveredFrameAtFps(observedFps);
                                requireValidTimestamps(previous, 1);
                                if (harness.now - started >= 6s)
                                    settledGenerated += previous.size();
                            }
                            return settledGenerated;
                        };
                        const auto context = " (smooth=" + std::to_string(smooth) +
                            ", recovery=" + std::to_string(recovery) +
                            ", fifo=" + std::to_string(fifoFeedback) +
                            ", gameplay=" + std::to_string(gameplayFps) + ")";
                        require(phase(30.0) > 50,
                            "30 FPS cutscene did not sustain 2x generation" + context);
                        const size_t gameplayGenerated = phase(gameplayFps);
                        if (gameplayFps >= 58.0 && (!fifoFeedback || recovery)) {
                            require(gameplayGenerated == 0,
                                "near-target gameplay retained generated frames" + context);
                        } else {
                            require(gameplayGenerated > 0,
                                "refresh guard became a native-FPS cutoff or enabled hidden recovery" + context);
                        }
                        require(phase(30.0) > 50,
                            "return to a 30 FPS cutscene did not resume generation" + context);
                    }
                }
            }
        }
    }

    void testDynamicCadenceRecoversSelfHiddenNativeRateIncrease() {
        Harness harness(
            60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true
        );
        harness.start();
        AdaptiveFramePlan previousPlan = harness.runAtFps(30.0, 8s);
        require(previousPlan.size() == 1,
            "precondition failed: 30 FPS gameplay did not settle at 2x");

        for (size_t frame = 0;
                frame < 600 &&
                    !harness.diagnostics.contains(
                        "dynamic-cadence-recovered"
                    );
                ++frame) {
            const double observedFps = previousPlan.empty() ? 60.0 : 30.0;
            previousPlan = harness.frameAtFps(observedFps, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = previousPlan.size(),
                .acceptedForPresentation = previousPlan.size(),
            });
        }

        require(harness.diagnostics.contains(
                "dynamic-cadence-probe-start"),
            "dynamic cadence recovery never exposed native cadence");
        require(harness.diagnostics.contains(
                "dynamic-cadence-recovered"),
            "native 60 FPS menu cadence remained hidden behind generated FIFO work");
        require(harness.frameAtFps(60.0).empty(),
            "recovered native target cadence continued generating frames");
    }

    void testDynamicCadenceQualifiesNearTargetWithoutGeneratedFeedback() {
        for (const uint32_t target : {60U, 90U, 120U, 144U}) {
            Harness harness(target, 2, false,
                AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
            harness.start();
            auto previous = harness.runAtFps(target / 2.0, 8s);
            const auto recoveredAt = harness.now;
            // A single sparse generated output can put the next application
            // frame back on FIFO's two-refresh ladder. Native qualification
            // must finish while measuring the source without that feedback.
            while (harness.now - recoveredAt < 5s) {
                previous = harness.deliveredFrameAtFps(
                    previous.empty() ? target * (119.0 / 120.0) : target / 2.0);
            }
            require(harness.scheduler.snapshot().nearTargetNativePreference &&
                    previous.empty(),
                "native probe reintroduced sparse FIFO work before near-target qualification");
            require(harness.diagnostics.count(
                    "adaptive-near-target-native-enabled") == 1,
                "near-target native probe did not settle exactly once");
            harness.runAtFps(target / 2.0, 4s);
            require(!harness.scheduler.snapshot().nearTargetNativePreference &&
                    harness.scheduler.snapshot().validatedGenerationLimit == 1,
                "qualified native cadence stranded a later genuine source drop");
        }
    }

    void testDynamicCadenceQualifiesAcrossTargetBoundary() {
        for (const bool steady : {false, true}) {
            for (const size_t multiplier : {2U, 3U, 4U, 5U}) {
                Harness harness(120, multiplier, steady,
                    AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
                harness.start();
                auto previous = harness.runAtFps(120.0 / multiplier, 22s);
                require(harness.scheduler.snapshot().validatedGenerationLimit == multiplier - 1,
                    "precondition failed: higher workload was not validated");
                const auto recoveredAt = harness.now;
                size_t nativeFrames = 0;
                while (harness.now - recoveredAt < 5s) {
                    // Queue turnover first measures just above target. The same
                    // recovered source then settles just below it. Any generated
                    // output hides that native rate behind ordered FIFO again.
                    const double nativeFps = nativeFrames < 6 ? 120.1 : 119.0;
                    const double fps = previous.empty() ? nativeFps :
                        120.0 / static_cast<double>(previous.size() + 1);
                    nativeFrames = previous.empty() ? nativeFrames + 1 : 0;
                    previous = harness.deliveredFrameAtFps(fps);
                }
                require(harness.scheduler.snapshot().nearTargetNativePreference &&
                        previous.empty(),
                    "recovered cadence crossing the target fell back into FIFO generation");
                harness.runAtFps(120.0 / multiplier, 22s);
                require(!harness.scheduler.snapshot().nearTargetNativePreference &&
                        harness.scheduler.snapshot().validatedGenerationLimit == multiplier - 1,
                    "native recovery suppressed a later genuine GPU-load increase");
            }
        }
    }

    void testDynamicCadenceQualificationSurvivesQueueTurnover() {
        for (const bool steady : {false, true}) {
            for (const bool bursty : {false, true}) {
                Harness harness(120, 3, steady,
                    AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
                harness.start();
                auto previous = harness.runAtFps(40.0, 15s);
                const auto recoveredAt = harness.now;
                size_t recoveries = 0;
                size_t nativeFrames = 0;
                while (harness.now - recoveredAt < 5s) {
                    const size_t observed = harness.diagnostics.count("dynamic-cadence-recovered");
                    // One queued two-refresh frame may retire just after the
                    // three fast native samples. Later 1.25/15.42 ms intervals
                    // still deliver 120 real FPS; ignoring the fast half must
                    // not misclassify that native stream as about 65 FPS.
                    const bool turnover = observed > recoveries;
                    recoveries = observed;
                    nativeFrames = previous.empty() ? nativeFrames + 1 : 0;
                    const double nativeFps = bursty && nativeFrames > 6
                        ? 120.0 / (nativeFrames % 2 ? 0.15 : 1.85) : 119.0;
                    const double fps = !previous.empty()
                        ? 120.0 / static_cast<double>(previous.size() + 1)
                        : turnover ? 60.0 : nativeFps;
                    previous = harness.deliveredFrameAtFps(fps);
                }
                require(harness.scheduler.snapshot().nearTargetNativePreference && previous.empty(),
                    "queue-turnover intervals aborted proven native recovery");
                const auto deficitAt = harness.now;
                size_t frames = 0;
                size_t generated = 0;
                while (harness.now - deficitAt < 3s) {
                    const double fps = bursty
                        ? 100.0 / (++frames % 2 ? 0.15 : 1.85) : 100.0;
                    generated += harness.deliveredFrameAtFps(fps).size();
                }
                require(!harness.scheduler.snapshot().nearTargetNativePreference && generated > 0,
                    "native measurement concealed a real below-target source rate");
            }
        }
    }

    void testDynamicCadenceDrainsPreviouslyQueuedOutput() {
        for (const bool steady : {false, true}) {
            for (const uint32_t target : {60U, 120U, 240U}) {
                for (const size_t queuedRefreshes : {2U, 3U, 4U}) {
                    Harness harness(target, 3, steady,
                        AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
                    harness.start();
                    auto previous = harness.runAtFps(target / 3.0, 15s);
                    const auto recoveredAt = harness.now;
                    const auto queueLead = std::chrono::duration_cast<AdaptiveScheduler::Clock::duration>(
                        std::chrono::duration<double>(
                            static_cast<double>(queuedRefreshes) / target));
                    auto generatedTail = harness.now + queueLead;
                    while (harness.now - recoveredAt < 5s) {
                        if (!previous.empty())
                            generatedTail = harness.now + queueLead;
                        // New real-only presents also advance the transport
                        // clock. They must not extend a probe's captured drain.
                        harness.queuedPresentationDeadline = harness.now + queueLead;
                        const double fps = harness.now < generatedTail
                            ? target / 2.0 : target * .99;
                        previous = harness.deliveredFrameAtFps(fps);
                    }
                    require(harness.scheduler.snapshot().nearTargetNativePreference &&
                            previous.empty(),
                        "native probe rejected queued bridge intervals before native cadence was observable");
                }
            }
        }
    }

    void testDynamicCadenceQueuedDrainRejectsTrueLowRate() {
        for (const bool steady : {false, true}) {
            Harness harness(120, 2, steady,
                AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
            harness.start();
            harness.runAtFps(60.0, 8s);
            size_t nativeFrames = 0;
            size_t maximumNativeFrames = 0;
            for (size_t frame = 0; frame < 600; ++frame) {
                harness.queuedPresentationDeadline = harness.now + 34ms;
                const auto plan = harness.deliveredFrameAtFps(60.0);
                nativeFrames = plan.empty() ? nativeFrames + 1 : 0;
                maximumNativeFrames = std::max(maximumNativeFrames, nativeFrames);
            }
            require(maximumNativeFrames >= 2 && maximumNativeFrames <= 4,
                "queued-output drain was absent or extended by new real-only output");
            require(!harness.diagnostics.contains("dynamic-cadence-recovered") &&
                    harness.scheduler.snapshot().validatedGenerationLimit == 1,
                "queue drain falsely qualified a genuinely slower source or lost accepted work");
        }
    }

    void testDynamicCadenceBurstCanFinishQueuedDrain() {
        for (const bool steady : {false, true}) {
            for (const uint32_t target : {60U, 120U, 240U}) {
                for (const size_t multiplier : {2U, 3U, 5U}) {
                    for (const auto [recovers, burstFinishesDrain] : {
                            std::pair{false, false}, std::pair{false, true},
                            std::pair{true, false}, std::pair{true, true}}) {
                        Harness harness(target, multiplier, steady,
                            AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
                        harness.start();
                        const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                            std::chrono::duration<double>(1.0 / target));
                        const double base = static_cast<double>(target) / multiplier;
                        harness.runAtFps(base, 15s);
                        for (size_t frame = 0; frame < 100 &&
                                harness.scheduler.snapshot().nativeCadenceProbeActive; ++frame)
                            harness.deliveredFrameAtFps(base);
                        require(!harness.scheduler.snapshot().nativeCadenceProbeActive,
                            "precondition failed: earlier native probe did not end");
                        const auto probes = harness.diagnostics.count("dynamic-cadence-probe-start");
                        for (size_t frame = 0; frame < 2000 &&
                                harness.diagnostics.count("dynamic-cadence-probe-start") == probes;
                                ++frame) {
                            harness.queuedPresentationDeadline = harness.now + 6 * interval;
                            harness.deliveredFrameAtFps(base);
                        }
                        require(harness.scheduler.snapshot().nativeCadenceProbeActive,
                            "precondition failed: queued native probe did not begin");
                        const auto horizon = *harness.queuedPresentationDeadline;
                        const auto recoveries = harness.diagnostics.count("dynamic-cadence-recovered");
                        const auto rejected = harness.diagnostics.count("dynamic-cadence-probe-rejected");
                        do {
                            require(harness.frameAtFps(target * 4.0).empty(),
                                "queue drain generated work during an untrusted source burst");
                        } while (burstFinishesDrain && harness.now < horizon);
                        require(harness.diagnostics.count("dynamic-cadence-recovered") == recoveries,
                            "an untrusted burst qualified native recovery");
                        if (!burstFinishesDrain) {
                            require(harness.now < horizon,
                                "precondition failed: short burst exhausted queue drain");
                            require(harness.frame(horizon - harness.now).empty() &&
                                    harness.diagnostics.count("dynamic-cadence-probe-rejected") == rejected &&
                                    harness.diagnostics.count("dynamic-cadence-recovered") == recoveries,
                                "short burst prematurely cleared the drain or counted its crossing sample");
                        }
                        if (!recovers) {
                            const auto restored = harness.deliveredFrameAtFps(base);
                            require(!restored.empty() &&
                                    harness.diagnostics.count("dynamic-cadence-probe-rejected") == rejected + 1,
                                "a burst-cleared queue discarded an entirely post-drain slow sample");
                        } else {
                            for (size_t sample = 0; sample < 3; ++sample) {
                                harness.deliveredFrameAtFps(base * 1.5);
                                require(harness.diagnostics.count("dynamic-cadence-recovered") ==
                                        recoveries + (sample == 2 ? 1 : 0),
                                    "burst-cleared drain changed the three-valid-sample recovery boundary");
                            }
                        }
                    }
                }
            }
        }
    }

    void testDynamicCadenceProbeCannotSpanGeneratedAcquireBackoff() {
        for (const bool steady : {false, true}) {
            for (const uint32_t target : {30U, 60U, 90U, 120U, 240U}) {
                Harness harness(target, 2, steady,
                    AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
                harness.start();
                harness.runAtFps(target / 2.0, 8s);
                const auto started = harness.now;
                while (!harness.scheduler.snapshot().nativeCadenceProbeActive) {
                    harness.deliveredFrameAtFps(target / 2.0);
                    require(harness.now - started < 1s, "native probe never started");
                }
                harness.deliveredFrameAtFps(target);
                const auto recovered = harness.diagnostics.count("dynamic-cadence-recovered");
                const auto validated = harness.scheduler.snapshot().validatedGenerationLimit;
                harness.frameAtFps(target / 2.0, true);
                harness.deliveredFrameAtFps(target);
                harness.deliveredFrameAtFps(target);
                require(harness.diagnostics.count("dynamic-cadence-recovered") == recovered,
                    "native recovery combined samples across an intervening generated-image probe");
                require(harness.scheduler.snapshot().validatedGenerationLimit == validated,
                    "discarding interrupted native evidence lost the accepted generated workload");

                // Cancellation must allow a later fresh probe, rather than
                // leaving the source trapped behind the previous FIFO batch.
                auto previous = harness.deliveredFrameAtFps(target / 2.0);
                const auto resumedAt = harness.now;
                while (harness.now - resumedAt < 5s) {
                    previous = harness.deliveredFrameAtFps(
                        previous.empty() ? target * .99 : target / 2.0);
                }
                require(harness.diagnostics.count("dynamic-cadence-recovered") > recovered &&
                        harness.scheduler.snapshot().nearTargetNativePreference && previous.empty(),
                    "native recovery did not resume after generated-acquire pressure cleared");
            }
        }
    }

    void testDynamicCadenceAbortsUnqualifiedNearTargetRise() {
        Harness harness(120, 2, false,
            AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
        harness.start();
        auto previous = harness.runAtFps(60.0, 8s);
        const auto riseAt = harness.now;
        while (!harness.diagnostics.contains("dynamic-cadence-recovered")) {
            previous = harness.deliveredFrameAtFps(previous.empty() ? 119.0 : 60.0);
            require(harness.now - riseAt < 1s,
                "near-target abort test never obtained a native sample");
        }
        harness.runAtFps(119.0, 200ms);
        require(harness.scheduler.snapshot().nativeCadenceProbeActive &&
                !harness.scheduler.snapshot().nearTargetNativePreference,
            "short native sample bypassed the existing preference hold");
        harness.runAtFps(60.0, 500ms);
        require(!harness.scheduler.snapshot().nearTargetNativePreference &&
                !harness.diagnostics.contains("adaptive-near-target-native-enabled") &&
                harness.frameAtFps(60.0).size() == 1,
            "failed native qualification suppressed a genuinely slower source");
    }

    void testDynamicCadenceBoundsSelfHiddenRecoveryLatency() {
        Harness harness(
            60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true
        );
        harness.start();
        constexpr auto recoveryLatencyBound =
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ) + 100ms;

        while (!harness.diagnostics.contains(
                "dynamic-cadence-probe-rejected")) {
            harness.frameAtFps(30.0);
        }

        const auto transitionAt = harness.now;
        AdaptiveFramePlan previousPlan =
            AdaptiveFramePlan::evenlySpaced(1);
        while (!harness.diagnostics.contains("dynamic-cadence-recovered")) {
            const double observedFps = previousPlan.empty() ? 60.0 : 30.0;
            previousPlan = harness.frameAtFps(observedFps, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = previousPlan.size(),
                .acceptedForPresentation = previousPlan.size(),
            });
            require(harness.now - transitionAt <= recoveryLatencyBound,
                "self-hidden native cadence recovery exceeded its latency bound");
        }

        require(harness.now - transitionAt <= recoveryLatencyBound,
            "self-hidden native cadence recovery did not complete promptly");
    }

    void testDynamicCadenceProbeIntervalUpdatesLive() {
        Harness harness(
            60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, 3s
        );
        harness.start();

        while (!harness.diagnostics.contains(
                "dynamic-cadence-probe-rejected")) {
            harness.frameAtFps(30.0);
        }

        const auto generationLimit =
            harness.scheduler.snapshot().generationLimit;
        const size_t stabilizationEvents =
            harness.diagnostics.count("stabilization");
        harness.scheduler.updateDynamicCadenceProbeInterval(harness.now, 100ms);
        require(harness.scheduler.snapshot().generationLimit == generationLimit,
            "live probe interval update reset the validated generation limit");
        require(harness.diagnostics.count("stabilization") ==
                stabilizationEvents,
            "live probe interval update restarted scheduler stabilization");

        const auto transitionAt = harness.now;
        AdaptiveFramePlan previousPlan =
            AdaptiveFramePlan::evenlySpaced(1);
        while (!harness.diagnostics.contains("dynamic-cadence-recovered")) {
            const double observedFps = previousPlan.empty() ? 60.0 : 30.0;
            previousPlan = harness.frameAtFps(observedFps, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = previousPlan.size(),
                .acceptedForPresentation = previousPlan.size(),
            });
            require(harness.now - transitionAt <= 200ms,
                "live probe interval update did not reschedule the next probe");
        }
    }

    void testDynamicCadenceRepeatedRejectionsKeepConfiguredInterval() {
        // Emulators and games that switch native rates rely on the configured
        // interval to bound how long a hidden rise stays behind FIFO work.
        // Without layer-share evidence that interval must never stretch.
        for (const auto interval : {100ms, 500ms, 2000ms, 3000ms}) {
            Harness harness(
                60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, interval
            );
            harness.start();
            std::optional<TimePoint> rejectedAt;
            size_t rejections = 0;
            const auto until = harness.now + 25s;
            while (harness.now < until) {
                const size_t recorded = harness.diagnostics.nativeProbes.size();
                harness.deliveredFrameAtFps(30.0);
                for (size_t index = recorded;
                        index < harness.diagnostics.nativeProbes.size(); ++index) {
                    const auto& probe = harness.diagnostics.nativeProbes[index];
                    if (probe.operation == "dynamic-cadence-probe-start" && rejectedAt) {
                        const auto waited = harness.now - *rejectedAt;
                        require(waited >= interval && waited < interval + 34ms,
                            "a rejected native probe did not retry at its configured interval");
                    } else if (probe.operation == "dynamic-cadence-probe-rejected") {
                        rejections++;
                        rejectedAt = harness.now;
                    }
                }
            }
            require(rejections >= 5,
                "precondition failed: true 30 FPS cadence produced too few rejected probes");
            require(!harness.diagnostics.contains("dynamic-cadence-recovered"),
                "repeated probes mistook a true 30 FPS source for recovery");
        }
    }

    void testDynamicCadenceProbeReportsNativeOnlyCost() {
        for (const bool bridged : {false, true}) {
            // Unbridged probes cost one native frame. A captured bridge
            // horizon also keeps its drain frames native.
            Harness harness(bridged ? 120 : 60, 2, false,
                AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms);
            const double fps = bridged ? 60.0 : 30.0;
            harness.start();
            harness.runAtFps(fps, 8s);
            size_t nativeRun = 0;
            std::optional<TimePoint> nativeRunStartedAt;
            // A probe that began before this loop has an unobserved prefix.
            bool startObserved = false;
            size_t rejections = 0;
            for (size_t frame = 0; frame < 1200; ++frame) {
                if (bridged)
                    harness.queuedPresentationDeadline = harness.now + 34ms;
                const size_t recorded = harness.diagnostics.nativeProbes.size();
                const auto plan = harness.deliveredFrameAtFps(fps);
                for (size_t index = recorded;
                        index < harness.diagnostics.nativeProbes.size(); ++index) {
                    const auto& probe = harness.diagnostics.nativeProbes[index];
                    if (probe.operation == "dynamic-cadence-probe-start")
                        startObserved = true;
                    if (probe.operation != "dynamic-cadence-probe-rejected" ||
                            !std::exchange(startObserved, false))
                        continue;
                    rejections++;
                    require(!plan.empty() && nativeRunStartedAt &&
                            probe.nativeFrames == nativeRun &&
                            probe.nativeDuration == harness.now - *nativeRunStartedAt,
                        "rejected native probe misreported its native-only frames");
                    require(bridged ? nativeRun >= 2 && nativeRun <= 4 : nativeRun == 1,
                        "rejected native probe cost differed from its transport drain");
                }
                if (plan.empty()) {
                    if (nativeRun++ == 0)
                        nativeRunStartedAt = harness.now;
                } else {
                    nativeRun = 0;
                    nativeRunStartedAt.reset();
                }
            }
            require(rejections >= 3, "precondition failed: too few rejected native probes");
        }
    }

    // Probe operations after the first, as "operation/reason".
    std::vector<std::string> nativeProbeSequence(const Harness& harness, size_t from) {
        std::vector<std::string> sequence;
        for (size_t index = from; index < harness.diagnostics.nativeProbes.size(); ++index) {
            const auto& probe = harness.diagnostics.nativeProbes[index];
            if (probe.operation == "dynamic-cadence-probe-start" ||
                    probe.operation == "dynamic-cadence-probe-skipped")
                sequence.push_back(probe.operation + "/" + probe.reason);
        }
        return sequence;
    }

    // Runs a capped source until the timer has just skipped a probe, so the
    // next timer decision is a whole interval away.
    AdaptiveFramePlan runCappedUntilProbeSkipped(Harness& harness) {
        harness.applicationLayerShare = 0.02;
        const size_t skipped = harness.diagnostics.count("dynamic-cadence-probe-skipped");
        const auto deadline = harness.now + 20s;
        AdaptiveFramePlan plan;
        while (harness.diagnostics.count("dynamic-cadence-probe-skipped") == skipped) {
            plan = harness.deliveredFrameAtFps(30.0);
            require(harness.now < deadline,
                "precondition failed: a capped source never skipped a probe");
        }
        return plan;
    }

    void testDynamicCadenceSkipsProbesForSelfCappedSource() {
        for (const auto interval : {100ms, 500ms, 2000ms}) {
            Harness harness(
                60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, interval
            );
            harness.start();
            harness.applicationLayerShare = 0.02;
            while (!harness.diagnostics.contains("dynamic-cadence-probe-rejected"))
                harness.deliveredFrameAtFps(30.0);
            const size_t recorded = harness.diagnostics.nativeProbes.size();
            const auto until = harness.now + 12 * interval;
            while (harness.now < until)
                harness.deliveredFrameAtFps(30.0);

            const auto sequence = nativeProbeSequence(harness, recorded);
            require(sequence.size() >= 8,
                "precondition failed: too few native-probe decisions");
            for (size_t index = 0; index < sequence.size(); ++index) {
                const bool safetyProbe = index % 4 == 3;
                require(sequence[index] == (safetyProbe
                        ? "dynamic-cadence-probe-start/skip-limit"
                        : "dynamic-cadence-probe-skipped/capped"),
                    "a self-capped source did not skip three probes before each safety probe");
            }
            for (size_t index = recorded; index < harness.diagnostics.nativeProbes.size(); ++index) {
                const auto& probe = harness.diagnostics.nativeProbes[index];
                if (probe.operation == "dynamic-cadence-probe-skipped")
                    require(probe.maximumLayerShare && *probe.maximumLayerShare < 0.03,
                        "a skipped probe did not report the capped layer share");
            }
            require(!harness.diagnostics.contains("dynamic-cadence-recovered"),
                "skipping probes mistook a true 30 FPS source for recovery");
        }
    }

    void testDynamicCadenceKeepsItsTimerUnderAntiLag() {
        // Anti-Lag can make a game MAKO holds wait before presenting, so the
        // same short stay inside MAKO no longer skips probes as a cap.
        constexpr auto interval = 500ms;
        Harness harness(
            60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, interval,
            std::nullopt, true, false, false, false, false, 0.0, true
        );
        harness.start();
        harness.applicationLayerShare = 0.02;
        while (!harness.diagnostics.contains("dynamic-cadence-probe-rejected"))
            harness.deliveredFrameAtFps(30.0);
        const size_t recorded = harness.diagnostics.nativeProbes.size();
        const auto until = harness.now + 12 * interval;
        while (harness.now < until)
            harness.deliveredFrameAtFps(30.0);

        const auto sequence = nativeProbeSequence(harness, recorded);
        require(sequence.size() >= 4,
            "precondition failed: too few native-probe decisions under Anti-Lag");
        for (const auto& decision : sequence)
            require(decision == "dynamic-cadence-probe-start/interval",
                "Anti-Lag still read a short stay inside MAKO as a self-capped source");
        require(!harness.diagnostics.contains("dynamic-cadence-recovered"),
            "probing under Anti-Lag mistook a true 30 FPS source for recovery");
    }

    void testDynamicCadenceProbesHeldSourceImmediately() {
        Harness harness(60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true);
        harness.start();
        auto previous = runCappedUntilProbeSkipped(harness);
        require(previous.size() == 1,
            "precondition failed: capped 30 FPS cadence did not settle at 2x");

        // The source can now run at 60 FPS. Generated FIFO work holds it at
        // 30 while it waits inside MAKO; a native frame releases it.
        const auto transitionAt = harness.now;
        while (!harness.diagnostics.contains("dynamic-cadence-recovered")) {
            harness.applicationLayerShare = previous.empty() ? 0.02 : 0.95;
            previous = harness.deliveredFrameAtFps(previous.empty() ? 60.0 : 30.0);
            require(harness.now - transitionAt <= 300ms,
                "a held source waited for the probe interval instead of probing at once");
        }
        const auto& probes = harness.diagnostics.nativeProbes;
        const auto started = std::find_if(probes.rbegin(), probes.rend(),
            [](const auto& probe) { return probe.operation == "dynamic-cadence-probe-start"; });
        require(started != probes.rend() && started->reason == "held",
            "the immediate native probe did not report its held trigger");
    }

    void testDynamicCadenceHeldTriggerYieldsToVisibleRise() {
        // A 60 to 119 FPS rise that ordinary Fractional planning can already
        // observe must not be interrupted by a probe measured against the
        // risen baseline; its rejection would restore the FIFO hold.
        Harness harness(120, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, 3000ms);
        harness.start();
        harness.applicationLayerShare = 0.02;
        const size_t skipped = harness.diagnostics.count("dynamic-cadence-probe-skipped");
        while (harness.diagnostics.count("dynamic-cadence-probe-skipped") == skipped)
            harness.deliveredFrameAtFps(60.0);
        const size_t recorded = harness.diagnostics.nativeProbes.size();
        harness.applicationLayerShare = 0.6;
        double fps = 60.0;
        const auto until = harness.now + 1500ms;
        while (harness.now < until) {
            fps = std::min(119.0, fps + 6.0);
            harness.deliveredFrameAtFps(fps);
        }
        require(nativeProbeSequence(harness, recorded).empty() &&
                !harness.diagnostics.contains("dynamic-cadence-probe-rejected"),
            "the held trigger probed a source whose rise was already visible");
        require(harness.deliveredFrameAtFps(119.0).empty(),
            "a visible native rise did not reach native output without a probe");
    }

    void testDynamicCadenceHeldTriggerYieldsToRiseBeginningWhileCapped() {
        // Gym's 60 to 119 FPS step first renders a few frames faster before
        // FIFO work makes the source wait inside MAKO. Those capped frames
        // must not carry the trigger's reference up with the rise.
        Harness harness(120, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, 3000ms);
        harness.start();
        harness.applicationLayerShare = 0.02;
        const size_t skipped = harness.diagnostics.count("dynamic-cadence-probe-skipped");
        while (harness.diagnostics.count("dynamic-cadence-probe-skipped") == skipped)
            harness.deliveredFrameAtFps(60.0);
        const size_t recorded = harness.diagnostics.nativeProbes.size();
        double fps = 60.0;
        const auto risen = harness.now + 250ms;
        while (harness.now < risen) {
            fps = std::min(119.0, fps + 8.0);
            harness.deliveredFrameAtFps(fps);
        }
        harness.applicationLayerShare = 0.6;
        harness.runAtFps(119.0, 1500ms);
        require(nativeProbeSequence(harness, recorded).empty() &&
                !harness.diagnostics.contains("dynamic-cadence-probe-rejected"),
            "capped frames at the start of a rise moved the held trigger's reference");
        require(harness.deliveredFrameAtFps(119.0).empty(),
            "a rise that began while capped did not reach native output without a probe");
    }

    void testDynamicCadenceRejectionResumesOrdinaryPlan() {
        // Ordinary planning runs a 119 FPS source at a 120 FPS target almost
        // natively. A rejected probe there must resume that plan unchanged:
        // an added generated frame fills the FIFO slot that holds the source,
        // as Gym's 60 to 119 FPS step showed.
        Harness harness(120, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, 100ms,
            std::nullopt, false);
        harness.start();
        harness.runAtFps(60.0, 8s);
        harness.runAtFps(119.0, 2s);
        const size_t rejected = harness.diagnostics.count("dynamic-cadence-probe-rejected");
        size_t generated = 0;
        const auto until = harness.now + 2s;
        while (harness.now < until)
            generated += harness.deliveredFrameAtFps(119.0).size();
        require(harness.diagnostics.count("dynamic-cadence-probe-rejected") >= rejected + 10,
            "precondition failed: the near-native source was not probed");
        require(generated <= 4,
            "rejected native-cadence probes added generated frames to a near-native plan");
    }

    void testDynamicCadenceKeepsIntervalWithoutCappedEvidence() {
        constexpr auto interval = 500ms;
        // Mid-band, held from the start, or partially unknown evidence must
        // not skip a probe or retrigger one before the configured interval.
        const std::vector<std::vector<std::optional<double>>> patterns{
            {0.15},
            {0.6},
            {0.02, 0.02, std::nullopt},
        };
        for (const auto& pattern : patterns) {
            Harness harness(
                60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true, interval
            );
            harness.start();
            size_t frame = 0;
            std::optional<TimePoint> rejectedAt;
            size_t starts = 0;
            const auto until = harness.now + 20s;
            while (harness.now < until) {
                harness.applicationLayerShare = pattern[frame++ % pattern.size()];
                const size_t recorded = harness.diagnostics.nativeProbes.size();
                harness.deliveredFrameAtFps(30.0);
                for (size_t index = recorded;
                        index < harness.diagnostics.nativeProbes.size(); ++index) {
                    const auto& probe = harness.diagnostics.nativeProbes[index];
                    require(probe.operation != "dynamic-cadence-probe-skipped",
                        "a probe was skipped without capped evidence");
                    if (probe.operation == "dynamic-cadence-probe-start") {
                        starts++;
                        require(probe.reason == "interval",
                            "a probe without a capped-to-held transition did not use the interval");
                        if (rejectedAt) {
                            const auto waited = harness.now - *rejectedAt;
                            require(waited >= interval && waited < interval + 34ms,
                                "a probe without capped evidence left its configured interval");
                        }
                    } else if (probe.operation == "dynamic-cadence-probe-rejected") {
                        rejectedAt = harness.now;
                    }
                }
            }
            require(starts >= 10, "precondition failed: too few native probes");
        }
    }

    void testDynamicCadenceHeldTriggerRearmsOnlyAfterCappedFrames() {
        // A held source that cannot rise, such as one limited by its own
        // GPU load, must not convert the trigger into repeated probing.
        Harness harness(60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true);
        harness.start();
        runCappedUntilProbeSkipped(harness);
        const size_t recorded = harness.diagnostics.nativeProbes.size();
        harness.applicationLayerShare = 0.9;
        harness.runAtFps(30.0, 1500ms);
        auto sequence = nativeProbeSequence(harness, recorded);
        require(sequence == std::vector<std::string>{"dynamic-cadence-probe-start/held"},
            "a held source that cannot rise probed more than once before its interval");

        const size_t rearmed = harness.diagnostics.nativeProbes.size();
        harness.applicationLayerShare = 0.02;
        harness.runAtFps(30.0, 150ms);
        harness.applicationLayerShare = 0.9;
        harness.runAtFps(30.0, 150ms);
        sequence = nativeProbeSequence(harness, rearmed);
        require(sequence == std::vector<std::string>{"dynamic-cadence-probe-start/held"},
            "a fresh capped period did not re-arm the held trigger");
    }

    void testDynamicCadenceProbeRejectsTrueThirtyFpsCadence() {
        Harness harness(
            60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, true
        );
        harness.start();
        require(harness.runAtFps(30.0, 7s).size() == 1,
            "precondition failed: true 30 FPS cadence did not settle at 2x");

        size_t consecutiveNativeFrames = 0;
        size_t maximumConsecutiveNativeFrames = 0;
        for (size_t frame = 0; frame < 420; ++frame) {
            const auto plan = harness.frameAtFps(30.0);
            consecutiveNativeFrames = plan.empty()
                ? consecutiveNativeFrames + 1
                : 0;
            maximumConsecutiveNativeFrames = std::max(
                maximumConsecutiveNativeFrames, consecutiveNativeFrames
            );
        }

        require(harness.diagnostics.contains(
                "dynamic-cadence-probe-rejected"),
            "a true 30 FPS cadence did not reject the native-only probe");
        require(!harness.diagnostics.contains(
                "dynamic-cadence-recovered"),
            "a true 30 FPS cadence was mistaken for native recovery");
        require(maximumConsecutiveNativeFrames == 1,
            "a rejected native-cadence probe suppressed generation for multiple frames");
        require(harness.frameAtFps(30.0).size() == 1,
            "a rejected native-cadence probe did not resume 2x generation");
    }

    void testFractionalAutomaticDoesNotProbeWithoutHeldEvidence() {
        // Without Dynamic Cadence Recovery, only measured waits on MAKO's
        // own queue may start a native probe. A source without that evidence
        // keeps its generated workload.
        for (const uint32_t target : {50U, 60U, 90U, 120U}) {
            for (const size_t multiplier : {2U, 3U, 5U}) {
                const double baseFps = double(target) / multiplier;
                if (baseFps < 12.0)
                    continue;
                for (const bool smooth : {false, true}) {
                    for (const uint32_t cap : {0U, target, target * 2}) {
                        ls::GameConf profile;
                        profile.adaptive = true;
                        profile.target_fps = target;
                        profile.adaptive_max_multiplier = multiplier;
                        profile.adaptive_auto_base_fps_cap = false;
                        profile.adaptive_fractional_real_frame_priority =
                            ls::AdaptiveFractionalRealFramePriority::Auto;
                        profile.adaptive_stable_cadence = smooth;
                        profile.base_fps_cap = cap;
                        profile.dynamic_cadence_recovery = false;
                        const auto policy = generationSchedulerPolicy(profile, target);
                        require(policy && policy->qualifyTargetNativeCadence &&
                                !policy->dynamicCadenceRecovery,
                            "precondition failed: Fractional Automatic did not qualify native output");
                        Harness harness(target, multiplier, smooth,
                            AdaptiveRecoveryPolicy::OrderedSdr, false, 2s, target,
                            policy->nearTargetNativePreference, false, false,
                            policy->qualifyTargetNativeCadence);
                        harness.start();
                        const auto until = harness.now + 30s;
                        while (harness.now < until) {
                            harness.deliveredFrameAtFps(baseFps);
                            require(!harness.scheduler.snapshot().nativeCadenceProbeActive,
                                "Fractional Automatic interrupted generation for an unrequested native probe");
                        }
                        require(harness.scheduler.snapshot().validatedGenerationLimit > 0,
                            "slow Fractional Automatic source lost its generated workload");
                    }
                }
            }
        }
    }

    void testDynamicCadenceRecoveryIsOptInAndSdrOnly() {
        Harness disabled(
            60, 2, false, AdaptiveRecoveryPolicy::OrderedSdr, false
        );
        disabled.start();
        disabled.runAtFps(30.0, 12s);
        require(!disabled.diagnostics.contains(
                "dynamic-cadence-probe-start"),
            "default Adaptive policy performed a native-cadence probe");

        Harness hdr(
            60, 2, false, AdaptiveRecoveryPolicy::ConservativeHdr, true
        );
        hdr.start();
        hdr.runAtFps(30.0, 12s);
        require(!hdr.diagnostics.contains(
                "dynamic-cadence-probe-start"),
            "nonblocking HDR transport performed an ordered-cadence probe");
    }

    void testSmoothCadenceDoesNotChatterOnOscillatingLoad() {
        Harness harness(110, 3, true);
        harness.start();
        harness.runAtFps(55.0, 10s);
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::StableCadence,
            "precondition failed: stable 55 FPS did not settle on Smooth Cadence");

        harness.runAtFps(68.0, 2s);
        require(harness.scheduler.snapshot().phase !=
                AdaptiveSchedulerPhase::StableCadence,
            "native cadence recovery did not leave Smooth Cadence");

        const size_t probesBeforeOscillation = harness.diagnostics.count(
            "adaptive-stable-cadence-probe"
        );
        for (size_t cycle = 0; cycle < 6; ++cycle) {
            harness.runAtFps(55.0, 4s);
            harness.runAtFps(68.0, 2s);
        }
        const size_t probesAfterOscillation = harness.diagnostics.count(
            "adaptive-stable-cadence-probe"
        );
        require(probesAfterOscillation - probesBeforeOscillation <= 2,
            "oscillating load repeatedly toggled Smooth Cadence workload");
    }

    void testValidatedWorkloadIgnoresOrdinaryGameplaySlowdown() {
        for (const uint32_t multiplier : {2u, 3u, 4u, 5u}) {
            const double provenBaseFps = 120.0 /
                static_cast<double>(multiplier);
            Harness harness(
                120, multiplier, false, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 120, false
            );
            harness.start();
            harness.runAtFps(provenBaseFps, 20s);
            require(harness.scheduler.snapshot().validatedGenerationLimit ==
                    multiplier - 1,
                "precondition failed: configured workload was not validated");

            harness.runAtFps(provenBaseFps * 0.70, 10s);
            const auto snapshot = harness.scheduler.snapshot();
            require(snapshot.validatedGenerationLimit == multiplier - 1 &&
                    snapshot.phase != AdaptiveSchedulerPhase::RescueMeasurement,
                "ordinary gameplay cadence changed an already validated workload");
        }
    }

    void testCommonWorkloadRuleCoversTwoXThroughFiveX() {
        for (const uint32_t multiplier : {2u, 3u, 4u, 5u}) {
            Harness harness(
                60 * multiplier, multiplier, false,
                AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 60 * multiplier, false
            );
            harness.start();
            for (size_t frame = 0; frame < 5000; ++frame) {
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.rampEvaluationActive &&
                        snapshot.generationLimit == multiplier - 1) {
                    break;
                }
                harness.frameAtFps(60.0);
            }
            require(harness.scheduler.snapshot().rampEvaluationActive &&
                    harness.scheduler.snapshot().generationLimit ==
                        multiplier - 1,
                "precondition failed: final configured workload probe did not begin");

            while (harness.scheduler.snapshot().rampEvaluationActive)
                harness.frameAtFps(31.0);
            const auto* result = harness.diagnostics.last("ramp-result");
            require(result && !result->accepted &&
                    result->testedLimit == multiplier - 1 &&
                    result->reason == "unpaid-real-frame-cost" &&
                    harness.scheduler.snapshot().validatedGenerationLimit ==
                        multiplier - 2,
                "a 2x-5x workload bypassed the common adjacent-load rule at " +
                    std::to_string(multiplier) + "x: accepted=" +
                    std::to_string(result ? result->accepted : false) +
                    ", tested=" + std::to_string(
                        result ? result->testedLimit : 0
                    ) + ", retained=" + std::to_string(
                        harness.scheduler.snapshot().validatedGenerationLimit
                    ));
        }
    }

    void testFailedHigherLoadCannotRatchetToDegradedBaseline() {
        Harness harness(
            100, 3, false, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 100, false
        );
        harness.start();
        for (size_t frame = 0; frame < 2000; ++frame) {
            const auto snapshot = harness.scheduler.snapshot();
            if (snapshot.rampEvaluationActive &&
                    snapshot.generationLimit == 2) {
                break;
            }
            harness.frameAtFps(47.7504);
        }
        require(harness.scheduler.snapshot().rampEvaluationActive &&
                harness.scheduler.snapshot().generationLimit == 2,
            "precondition failed: FF7-style 3x probe did not begin");

        while (harness.scheduler.snapshot().rampEvaluationActive)
            harness.frameAtFps(31.5);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "counterproductive below-target 3x probe was accepted");
        const size_t rampsAfterFailure = harness.diagnostics.count("ramp");

        // A lower source alone cannot rebase the failed trial without
        // continuous delivered evidence, even after the cooldown expires.
        harness.runAtFps(33.4459, 60s, false);
        require(harness.diagnostics.count("ramp") == rampsAfterFailure &&
                harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "failed 3x probe retried against a degraded 2x baseline");

        for (size_t frame = 0; frame < 1000 &&
                !harness.scheduler.snapshot().rampEvaluationActive; ++frame) {
            harness.frameAtFps(48.0);
        }
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "recovered 2x baseline did not permit a fresh adjacent probe");
        while (harness.scheduler.snapshot().rampEvaluationActive)
            harness.frameAtFps(23.8233);
        const auto* result = harness.diagnostics.last("ramp-result");
        require(result && !result->accepted &&
                result->reason == "unpaid-real-frame-cost" &&
                harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "recovered retry forgot the original proven 2x baseline");
    }

    void testSmoothCadenceCollapseUsesRealOnlyMeasurement() {
        Harness harness(90, 2, true);
        harness.start();
        harness.runAtFps(47.0, 12s);
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::StableCadence,
            "precondition failed: Smooth Cadence did not settle");

        for (size_t frame = 0;
                frame < 120 && !harness.diagnostics.contains("rescue-start");
                ++frame) {
            harness.frameAtFps(30.0);
        }
        const auto* rescueStart = harness.diagnostics.last("rescue-start");
        require(rescueStart &&
                rescueStart->reason == "stable-cadence-collapse",
            "collapsed Smooth Cadence did not start real-only measurement");
        require(harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::RescueMeasurement,
            "Smooth Cadence rescue was not exposed as scheduler state");
        require(harness.frameAtFps(30.0).empty(),
            "Smooth Cadence rescue generated during real-only measurement");
    }

    void testOrderedSdrSmoothCollapseRestoresAutomaticCap() {
        Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 90, true, true);
        harness.start();
        harness.runAtFps(45.0, 12s);
        for (size_t frame = 0; frame < 120 &&
                !harness.diagnostics.contains("rescue-start"); ++frame)
            harness.frameAtFps(30.0);
        require(harness.scheduler.snapshot().phase ==
                    AdaptiveSchedulerPhase::RescueMeasurement &&
                harness.scheduler.snapshot().automaticBaseCapSuppressed,
            "collapse did not temporarily release the automatic cap");
        const auto started = harness.now;
        while (harness.scheduler.snapshot().phase ==
                AdaptiveSchedulerPhase::RescueMeasurement &&
                harness.now - started < 2s)
            harness.frameAtFps(60.0);
        const auto* restored = harness.diagnostics.last("automatic-base-cap-restored");
        const auto* measured = harness.diagnostics.last("rescue-complete");
        require(!harness.scheduler.snapshot().automaticBaseCapSuppressed &&
                harness.now - started <= AdaptiveScheduler::rescueMeasurementDuration() + 17ms &&
                restored && restored->reason == "rescue-measurement-complete" &&
                measured && measured->reason == "verify-restored-policy",
            "native measurement did not restore the cap before verification");
        harness.runAtFps(45.0, 2s);
        const auto* verified = harness.diagnostics.last("rescue-complete");
        require(verified && verified->reason == "restored-policy-recovered" &&
                !harness.scheduler.snapshot().automaticBaseCapSuppressed,
            "healthy capped output did not complete bounded recovery");
    }

    void testSmoothRescueRestoresCapRegardlessOfNativeHeadroom() {
        for (const double measuredFps : {30.0, 45.0, 90.0}) {
            Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 90, true, true);
            harness.start();
            harness.runAtFps(45.0, 12s);
            for (size_t frame = 0; frame < 120 &&
                    !harness.diagnostics.contains("rescue-start"); ++frame)
                harness.frameAtFps(30.0);
            require(harness.diagnostics.contains("rescue-start"),
                "precondition failed: collapse did not start rescue");
            for (size_t frame = 0; frame < 180 &&
                    harness.scheduler.snapshot().phase ==
                        AdaptiveSchedulerPhase::RescueMeasurement; ++frame)
                harness.frameAtFps(measuredFps);
            require(!harness.scheduler.snapshot().automaticBaseCapSuppressed,
                "native measurement left the automatic cap released");
            harness.runAtFps(30.0, 2s);
            const auto* result = harness.diagnostics.last("rescue-complete");
            require(result && (result->reason == "restored-policy-not-recovered" ||
                    result->reason == "timing-reset"),
                "persistent slowdown verification decision: " +
                    std::string(result ? result->reason : "missing") +
                    " native_fps=" + std::to_string(measuredFps));
            harness.runAtFps(30.0, 35s);
            require(harness.diagnostics.count("rescue-start") == 1 &&
                    !harness.scheduler.snapshot().automaticBaseCapSuppressed,
                "an unchanged heavy scene repeatedly started rescue or released its cap");
        }
    }

    void testSmoothRescueVerifiesRestoredGeneratedLoad() {
        Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 90, true, true);
        harness.start();
        harness.runAtFps(45.0, 12s);
        for (size_t frame = 0; frame < 120 &&
                !harness.diagnostics.contains("rescue-start"); ++frame)
            harness.frameAtFps(30.0);
        require(harness.diagnostics.contains("rescue-start"),
            "precondition failed: collapse did not start rescue");
        for (size_t frame = 0; frame < 120 &&
                harness.scheduler.snapshot().phase ==
                    AdaptiveSchedulerPhase::RescueMeasurement; ++frame)
            harness.frameAtFps(60.0);
        require(!harness.scheduler.snapshot().automaticBaseCapSuppressed,
            "verification started without restoring the configured cap");
        harness.runAtFps(35.0, 2s);
        const auto* result = harness.diagnostics.last("rescue-complete");
        require(!harness.scheduler.snapshot().automaticBaseCapSuppressed &&
                result && result->reason == "restored-policy-not-recovered",
            "native-only improvement was accepted after generated load lost the benefit");
    }

    void testSmoothRescueRecoversAtTargetWithConfiguredCap() {
        for (const uint32_t targetFps : {90U, 120U}) {
            for (const bool nativeHeadroom : {false, true}) {
                Harness harness(targetFps, 2, true,
                    AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                    targetFps, true, true);
                const double healthyBaseFps = targetFps / 2.0;
                harness.start();
                harness.runAtFps(healthyBaseFps, 12s);
                for (size_t frame = 0; frame < 120 &&
                        !harness.diagnostics.contains("rescue-start"); ++frame)
                    harness.frameAtFps(healthyBaseFps * 2.0 / 3.0);
                require(harness.diagnostics.contains("rescue-start"),
                    "precondition failed: collapse did not start rescue");
                for (size_t frame = 0; frame < 240 &&
                        harness.scheduler.snapshot().phase ==
                            AdaptiveSchedulerPhase::RescueMeasurement; ++frame)
                    harness.frameAtFps(nativeHeadroom ? targetFps : healthyBaseFps);
                const auto* nativeResult = harness.diagnostics.last("rescue-complete");
                require(nativeResult && nativeResult->reason == "verify-restored-policy" &&
                        !harness.scheduler.snapshot().automaticBaseCapSuppressed,
                    "measurement did not restore the cap before checking recovery");
                harness.runAtFps(healthyBaseFps, 2s);
                const auto* verified = harness.diagnostics.last("rescue-complete");
                require(!harness.scheduler.snapshot().automaticBaseCapSuppressed &&
                        verified && verified->reason == "restored-policy-recovered" &&
                        harness.scheduler.snapshot().generationLimit == 1,
                    "full-target capped output was rejected or left a cap override");
            }
        }
    }

    void testSmoothRescueCannotLeaveCapDisabledAfterSceneRecovery() {
        enum class Cause { SceneChange, ResettableCollapse, NeedsContinuousUncapping };
        for (const uint32_t targetFps : {90U, 120U}) {
            for (const auto cause : {Cause::SceneChange, Cause::ResettableCollapse,
                    Cause::NeedsContinuousUncapping}) {
                Harness harness(targetFps, 2, true,
                    AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                    targetFps, true, true);
                ls::GameConf profile;
                profile.adaptive = true;
                profile.target_fps = targetFps;
                profile.adaptive_auto_base_fps_cap = true;
                profile.frame_generation_enabled = true;
                profile.frame_generation_provisioned = true;
                const double healthyFps = targetFps / 2.0;
                const double collapsedFps = targetFps / 3.0;
                // Apply the real presentation cap owner to the model's source
                // demand instead of merely checking the suppression flag.
                const auto step = [&](const double potentialFps) {
                    const double cap = effectiveBaseFpsCap(
                        profile, harness.scheduler.snapshot(), targetFps);
                    harness.frameAtFps(cap > 0.0
                        ? std::min(cap, potentialFps) : potentialFps);
                    const auto snapshot = harness.scheduler.snapshot();
                    if (snapshot.phase != AdaptiveSchedulerPhase::RescueMeasurement)
                        require(effectiveBaseFpsCap(profile, snapshot, targetFps) == healthyFps,
                            "recovery overrode the configured cap outside its native sample");
                };
                harness.start();
                harness.runAtFps(healthyFps, 12s);
                for (size_t frame = 0; frame < 180 &&
                        !harness.diagnostics.contains("rescue-start"); ++frame)
                    step(collapsedFps);
                require(harness.diagnostics.contains("rescue-start"),
                    "precondition failed: modeled collapse did not start rescue");
                const auto rescueStarted = harness.now;
                bool recovered = false;
                while (harness.now - rescueStarted < 5min) {
                    const bool nativeSample = harness.scheduler.snapshot().phase ==
                        AdaptiveSchedulerPhase::RescueMeasurement;
                    if (cause == Cause::SceneChange && harness.now - rescueStarted >= 250ms)
                        recovered = true; // Improvement is independent of cap policy.
                    if (cause == Cause::ResettableCollapse && nativeSample)
                        recovered = true; // A short break clears the modeled feedback loop.
                    const double potentialFps = nativeSample &&
                            (recovered || cause == Cause::NeedsContinuousUncapping)
                        ? targetFps : recovered ? healthyFps : collapsedFps;
                    step(potentialFps);
                }
                const auto* result = harness.diagnostics.last("rescue-complete");
                const bool expectedRecovery = cause != Cause::NeedsContinuousUncapping;
                const bool expectedDecision = result && (expectedRecovery
                    ? result->reason == "restored-policy-recovered"
                    : (result->reason == "restored-policy-not-recovered" ||
                        result->reason == "timing-reset"));
                require(expectedDecision &&
                        harness.diagnostics.count("rescue-start") == 1 &&
                        !harness.scheduler.snapshot().automaticBaseCapSuppressed,
                    "modeled recovery decision: " +
                        std::string(result ? result->reason : "missing") +
                        " expected_recovery=" + std::to_string(expectedRecovery) + " attempts=" +
                        std::to_string(harness.diagnostics.count("rescue-start")));
                require(profile.adaptive_auto_base_fps_cap && profile.target_fps == targetFps,
                    "recovery altered the saved cap policy");
            }
        }
    }

    void testSmoothRescueRequiresGeneratedDeliveryForVerification() {
        enum class Delivery { Complete, Missing, Partial, OneMissing };
        for (const auto delivery : {Delivery::Complete, Delivery::Missing,
                Delivery::Partial, Delivery::OneMissing}) {
            Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 90, true, true);
            harness.start();
            harness.runAtFps(45.0, 12s);
            for (size_t frame = 0; frame < 120 &&
                    !harness.diagnostics.contains("rescue-start"); ++frame)
                harness.frameAtFps(30.0);
            require(harness.diagnostics.contains("rescue-start"),
                "precondition failed: collapse did not start rescue");
            for (size_t frame = 0; frame < 120 &&
                    harness.scheduler.snapshot().phase ==
                        AdaptiveSchedulerPhase::RescueMeasurement; ++frame)
                harness.frameAtFps(60.0);
            size_t generatedPlans = 0;
            for (size_t frame = 0; frame < 90; ++frame) {
                const auto plan = harness.frameAtFps(45.0, false, false);
                if (!plan.empty())
                    ++generatedPlans;
                if (delivery == Delivery::Missing ||
                        (delivery == Delivery::OneMissing && generatedPlans == 5))
                    continue;
                harness.scheduler.reportGeneratedFrameDelivery({
                    plan.size(), delivery == Delivery::Partial ? 0 : plan.size()});
            }
            const auto* result = harness.diagnostics.last("rescue-complete");
            require(generatedPlans >= 5 && result &&
                    result->reason == (delivery == Delivery::Complete
                        ? "restored-policy-recovered" : "restored-policy-not-recovered") &&
                    !harness.scheduler.snapshot().automaticBaseCapSuppressed,
                "restored-policy verification ignored incomplete generated delivery");
        }
    }

    void testSmoothRescueRestoresCapAcrossRepeatedCollapses() {
        Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 90, true, true);
        harness.start();
        for (size_t episode = 1; episode <= 3; ++episode) {
            harness.runAtFps(45.0, 20s);
            for (size_t frame = 0; frame < 120 &&
                    harness.diagnostics.count("rescue-start") < episode; ++frame)
                harness.frameAtFps(30.0);
            require(harness.diagnostics.count("rescue-start") == episode,
                "newly qualified healthy cadence did not permit another bounded rescue");
            for (size_t frame = 0; frame < 120 &&
                    harness.scheduler.snapshot().phase ==
                        AdaptiveSchedulerPhase::RescueMeasurement; ++frame)
                harness.frameAtFps(60.0);
            harness.runAtFps(45.0, 2s);
            require(!harness.scheduler.snapshot().automaticBaseCapSuppressed &&
                    harness.diagnostics.count("automatic-base-cap-restored") == episode,
                "a later recovery inherited or retained an earlier cap override");
        }
    }

    void testSmoothRescueHandlesCollapseAfterStableExit() {
        Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 90, true, true);
        harness.start();
        harness.runAtFps(45.0, 12s);
        harness.runAtFps(38.0, 800ms);
        require(harness.diagnostics.last("adaptive-stable-cadence-disabled") &&
                harness.diagnostics.last("adaptive-stable-cadence-disabled")->reason ==
                    "outside-useful-range" &&
                !harness.diagnostics.contains("rescue-start"),
            "precondition failed: ordinary cadence exit unexpectedly started rescue");
        // The reported late-session signature: five normal source frames,
        // then one with an additional 50 ms stall (about 33 FPS on average).
        for (size_t frame = 0; frame < 120 &&
                !harness.diagnostics.contains("rescue-start"); ++frame)
            harness.frame(frame % 6 == 5 ? 72222us : 22222us);
        require(harness.diagnostics.contains("rescue-start"),
            "bursty collapse after cadence exit lost its accepted baseline");
        for (size_t frame = 0; frame < 120; ++frame)
            harness.frame(frame % 6 == 5 ? 72222us : 22222us);
        require(!harness.scheduler.snapshot().automaticBaseCapSuppressed,
            "external-style stalls without native improvement left cap suppression active");
        require(harness.diagnostics.count("rescue-start") == 1,
            "bursty unrecovered source repeatedly started rescue");
    }

    void testSmoothRescueRollsBackInterruptedMeasurement() {
        enum class Interruption { TimingReset, FastBurst, AcquireBackoff, Stabilization };
        for (const bool duringVerification : {false, true}) {
            for (const auto interruption : {Interruption::TimingReset,
                    Interruption::FastBurst, Interruption::AcquireBackoff,
                    Interruption::Stabilization}) {
                Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, 90, true, true);
                harness.start();
                harness.runAtFps(47.0, 12s);
                for (size_t frame = 0; frame < 120 &&
                        !harness.diagnostics.contains("rescue-start"); ++frame)
                    harness.frameAtFps(30.0);
                require(harness.diagnostics.contains("rescue-start"),
                    "precondition failed: collapse did not start rescue");
                if (duringVerification) {
                    for (size_t frame = 0; frame < 120 &&
                            harness.scheduler.snapshot().phase ==
                                AdaptiveSchedulerPhase::RescueMeasurement; ++frame)
                        harness.frameAtFps(60.0);
                    const auto* nativeResult = harness.diagnostics.last("rescue-complete");
                    require(nativeResult && nativeResult->reason == "verify-restored-policy" &&
                            !harness.scheduler.snapshot().automaticBaseCapSuppressed,
                        "precondition failed: native sample did not start verification");
                }
                if (interruption == Interruption::FastBurst)
                    harness.frame(1ms);
                else if (interruption == Interruption::AcquireBackoff)
                    harness.frameAtFps(30.0, true);
                else if (interruption == Interruption::Stabilization)
                    harness.scheduler.beginStabilization(harness.now, "policy-change");
                else
                    harness.scheduler.resetTiming(harness.now);
                require(!harness.scheduler.snapshot().automaticBaseCapSuppressed,
                    "interrupted rescue retained temporary automatic-cap suppression");
                harness.runAtFps(30.0, 2s);
                const auto* completed = harness.diagnostics.last("rescue-complete");
                require(!harness.scheduler.snapshot().automaticBaseCapSuppressed &&
                        (!completed || completed->reason != "restored-policy-recovered"),
                    "cancelled rescue later committed stale verification evidence");
            }
        }
    }

    void testSmoothRescueRejectsBriefNativeHeadroom() {
        for (const auto [peakFps, remainingFps] :
                {std::pair{90.0, 30.0}, std::pair{60.0, 40.0}}) {
            Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
                false, 2s, 90, true, true);
            harness.start();
            harness.runAtFps(45.0, 12s);
            for (size_t frame = 0; frame < 120 &&
                    !harness.diagnostics.contains("rescue-start"); ++frame)
                harness.frameAtFps(30.0);
            require(harness.diagnostics.contains("rescue-start"),
                "precondition failed: collapse did not start rescue");
            // A short lighter interval must not outweigh the rest of a heavy
            // scene merely because it contains more frames per unit time.
            harness.runAtFps(peakFps, 100ms);
            harness.runAtFps(remainingFps, 2s);
            const auto* restored = harness.diagnostics.last("automatic-base-cap-restored");
            const auto* completed = harness.diagnostics.last("rescue-complete");
            require(!harness.scheduler.snapshot().automaticBaseCapSuppressed &&
                    restored && (!completed || completed->reason != "restored-policy-recovered"),
                "brief native headroom was mistaken for sustained cap benefit");
        }
    }

    void testSmoothRescueIgnoresBriefSceneDips() {
        for (const uint32_t targetFps : {60U, 90U, 120U}) {
            Harness harness(targetFps, 2, true,
                AdaptiveRecoveryPolicy::OrderedSdr, false, 2s,
                targetFps, true, true);
            harness.start();
            harness.runAtFps(targetFps / 2.0, 12s);
            for (size_t dip = 0; dip < 5; ++dip) {
                harness.runAtFps(targetFps / 3.0, 100ms);
                harness.runAtFps(targetFps / 2.0, 3s);
            }
            require(!harness.diagnostics.contains("rescue-start") &&
                    !harness.scheduler.snapshot().automaticBaseCapSuppressed,
                "brief ordinary scene dips unnecessarily started recovery");
        }
    }

    void testSmoothRescueWatchExpiresWithoutCollapse() {
        Harness harness(90, 2, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 90, true, true);
        harness.start();
        harness.runAtFps(45.0, 12s);
        harness.runAtFps(38.0, 4s);
        harness.runAtFps(30.0, 4s);
        require(!harness.diagnostics.contains("rescue-start") &&
                !harness.scheduler.snapshot().automaticBaseCapSuppressed,
            "expired cadence-exit proof triggered rescue in a later heavy scene");
    }

    void testSmoothRescueFailurePreservesSceneAdaptation() {
        Harness harness(90, 4, true, AdaptiveRecoveryPolicy::OrderedSdr,
            false, 2s, 90, true, true);
        harness.start();
        harness.runAtFps(30.0, 15s);
        require(harness.scheduler.snapshot().stableCadenceLimit == 2,
            "precondition failed: 3x cadence was not accepted");
        // The restored-policy check reserves one second before ordinary
        // adjacent-workload adaptation can resume its existing probe.
        harness.runAtFps(20.0, 6s);
        require(harness.diagnostics.contains("rescue-start") &&
                !harness.scheduler.snapshot().automaticBaseCapSuppressed &&
                harness.scheduler.snapshot().validatedGenerationLimit == 3 &&
                !harness.scheduler.snapshot().rampEvaluationActive,
            "failed rescue blocked ordinary Adaptive workload trial: limit=" +
                std::to_string(harness.scheduler.snapshot().validatedGenerationLimit) +
                " evaluating=" + std::to_string(harness.scheduler.snapshot().rampEvaluationActive));
    }

    void testGeneratedImageRecoveryFallsBackToProvenLoad() {
        Harness harness(110, 3);
        harness.start();
        harness.runAtFps(50.0, 10s);
        const size_t recoveredLimit =
            harness.scheduler.snapshot().validatedGenerationLimit;
        const auto loadBaseline =
            harness.scheduler.generationLoadBaseline();
        require(recoveredLimit == 2 &&
                loadBaseline.fallbackGenerationLimit == 1 &&
                loadBaseline.baseFps > 0.0,
            "precondition failed: higher load had no lower-level baseline");

        harness.scheduler.beginTransportRecovery(harness.now);
        const auto recovery = harness.scheduler.snapshot();
        require(recovery.phase == AdaptiveSchedulerPhase::Stabilizing &&
                recovery.generationLimit == 1 &&
                recovery.validatedGenerationLimit == 1,
            "image pressure did not select the proven lower load for recovery");
        const auto* resume = harness.diagnostics.last(
            "adaptive-recovery-resume-scheduled"
        );
        require(resume &&
                resume->reason == "generated-image-pressure-fallback" &&
                resume->testedLimit == 1 &&
                resume->duration == 5s,
            "image-pressure fallback did not delay the next higher probe");

        harness.runAtFps(50.0, 5s);
        require(harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "image recovery retried the failed higher load before its backoff");
    }

    void testTransportFailureDuringAnyMultiplierProbeRetainsProvenLoad() {
        struct ProbeCase {
            uint32_t targetFps;
            size_t maximumMultiplier;
            double baseFps;
            size_t testedGenerationLimit;
            size_t provenGenerationLimit;
        };
        constexpr std::array cases{
            ProbeCase{120, 3, 50.0, 2, 1},
            ProbeCase{180, 4, 50.0, 3, 2},
            ProbeCase{240, 5, 50.0, 4, 3},
        };

        for (const auto& test : cases) {
            Harness harness(
                test.targetFps,
                test.maximumMultiplier,
                false,
                AdaptiveRecoveryPolicy::OrderedSdr,
                false,
                ls::dynamicCadenceProbeIntervalDuration(
                    ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
                ),
                std::nullopt,
                false
            );
            harness.start();

            bool probeStarted = false;
            for (size_t frame = 0; frame < 3000; ++frame) {
                harness.frameAtFps(test.baseFps);
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.rampEvaluationActive &&
                        snapshot.generationLimit ==
                            test.testedGenerationLimit &&
                        snapshot.validatedGenerationLimit ==
                            test.provenGenerationLimit) {
                    probeStarted = true;
                    break;
                }
            }
            require(probeStarted,
                "precondition failed: generic higher-multiplier probe did not begin");

            require(harness.scheduler.rejectActiveRampForTransportMiss(
                    harness.now),
                "ordered transport miss did not reject the active multiplier probe");
            const auto recovery = harness.scheduler.snapshot();
            require(recovery.phase == AdaptiveSchedulerPhase::Stabilizing &&
                    recovery.generationLimit ==
                        test.provenGenerationLimit &&
                    recovery.validatedGenerationLimit ==
                        test.provenGenerationLimit,
                "transport failure discarded the last proven multiplier");
            const auto* resume = harness.diagnostics.last(
                "adaptive-recovery-resume-scheduled"
            );
            require(resume &&
                    resume->reason == "generated-image-pressure-fallback" &&
                    resume->testedLimit == test.provenGenerationLimit,
                "transport recovery did not resume its generic proven fallback");
            const auto* backoff = harness.diagnostics.last("ramp-backoff");
            require(backoff &&
                    backoff->testedLimit == test.testedGenerationLimit &&
                    backoff->previousLimit == 1,
                "transport-failed probe did not start bounded retry backoff");
        }
    }

    void testNonblockingAdmissionMissKeepsAcceptedLoad() {
        // A game-minimum pool can normally deliver 30 real + 30 generated
        // frames, yet occasionally have no image ready for a zero-wait poll.
        // Exercise the admission classifier together with real scheduler
        // delivery accounting so one missed output cannot create seconds of
        // native-only plans. Refresh and Smooth Cadence do not qualify a miss.
        for (const bool stableCadence : {false, true}) {
            for (const uint32_t refresh : {60U, 90U, 120U, 144U}) {
                Harness harness(60, 3, stableCadence,
                    AdaptiveRecoveryPolicy::OrderedSdr, false,
                    ls::dynamicCadenceProbeIntervalDuration(
                        ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
                    ), refresh, false, true);
                harness.start();
                harness.runAtFps(30.0, 12s);
                require(harness.scheduler.snapshot().validatedGenerationLimit == 1 &&
                        !harness.scheduler.snapshot().rampEvaluationActive,
                    "precondition failed: 30-to-60 FPS load was not qualified");
                require(orderedGeneratedBatchNeedsNonblockingAdmission(3, 3, 1),
                    "game-minimum pool did not use zero-wait admission");
                const size_t backoffs = harness.diagnostics.count("ramp-backoff");
                const size_t recoveries = harness.diagnostics.count(
                    "adaptive-recovery-resume-scheduled");
                for (size_t miss = 0; miss < 3; ++miss) {
                    const auto plan = harness.frameAtFps(30.0, false, false);
                    require(plan.size() == 1,
                        "qualified 30-to-60 FPS plan lost its generated output");
                    require(!adaptiveOrderedDeliveryMissRequiresFallback(
                            true, true, plan.size(), 0,
                            harness.scheduler.snapshot().rampEvaluationActive),
                        "isolated zero-wait miss requested generated-load recovery");
                    harness.scheduler.reportGeneratedFrameDelivery({
                        .requested = plan.size(),
                        .acceptedForPresentation = 0,
                    });
                    require(harness.frameAtFps(30.0).size() == 1 &&
                            harness.scheduler.snapshot().validatedGenerationLimit == 1,
                        "generated output did not resume on the next real frame");
                    harness.runAtFps(30.0, 3s);
                }
                require(harness.diagnostics.count("ramp-backoff") == backoffs &&
                        harness.diagnostics.count(
                            "adaptive-recovery-resume-scheduled") == recoveries,
                    "isolated zero-wait misses started a scheduler cooldown");
            }
        }
    }

    void testQualifiedTransportFailureBacksOffAcceptedLoad() {
        Harness harness(
            100,
            3,
            true,
            AdaptiveRecoveryPolicy::OrderedSdr,
            false,
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ),
            120,
            false
        );
        harness.start();
        harness.runAtFps(50.0, 10s);
        const auto before = harness.scheduler.snapshot();
        const auto baseline = harness.scheduler.generationLoadBaseline();
        require(before.validatedGenerationLimit == 1 &&
                baseline.fallbackGenerationLimit == 0 &&
                baseline.baseFps > 0.0,
            "precondition failed: accepted 2x had no native load baseline");

        harness.scheduler.beginTransportRecovery(harness.now, true);
        const auto recovery = harness.scheduler.snapshot();
        require(recovery.phase == AdaptiveSchedulerPhase::Stabilizing &&
                recovery.generationLimit == 0 &&
                recovery.validatedGenerationLimit == 0,
            "qualified generated-image pressure retried the failed 2x load");
        const auto* backoff = harness.diagnostics.last("ramp-backoff");
        require(backoff && backoff->testedLimit == 1 &&
                backoff->previousLimit == 1,
            "qualified 2x delivery failure did not retain retry backoff");
    }

    void testQualifiedTransportFailureDemotesAcceptedThreeXToTwoX() {
        Harness harness(
            120,
            3,
            false,
            AdaptiveRecoveryPolicy::OrderedSdr,
            false,
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ),
            120,
            false
        );
        harness.start();
        harness.runAtFps(45.0, 10s);

        const auto before = harness.scheduler.snapshot();
        const auto baseline = harness.scheduler.generationLoadBaseline();
        require(before.validatedGenerationLimit == 2 &&
                baseline.fallbackGenerationLimit == 1 &&
                baseline.baseFps > 0.0,
            "precondition failed: accepted 3x had no proven 2x fallback");

        harness.scheduler.beginTransportRecovery(harness.now, true);
        const auto recovery = harness.scheduler.snapshot();
        require(recovery.phase == AdaptiveSchedulerPhase::Stabilizing &&
                recovery.generationLimit == 1 &&
                recovery.validatedGenerationLimit == 1,
            "qualified 3x admission pressure did not fall back to proven 2x");
        const auto* resume = harness.diagnostics.last(
            "adaptive-recovery-resume-scheduled"
        );
        require(resume &&
                resume->reason == "generated-image-pressure-fallback" &&
                resume->testedLimit == 1,
            "qualified 3x admission pressure lost its proven 2x resume level");
        const auto* backoff = harness.diagnostics.last("ramp-backoff");
        require(backoff && backoff->testedLimit == 2 &&
                backoff->previousLimit == 1,
            "qualified 3x admission pressure did not back off the failed load");
    }

    void testDeliveryPressureCannotBridgeToHigherMultiplier() {
        Harness harness(180, 3);
        harness.start();
        for (size_t frame = 0;
                frame < 600 &&
                    !harness.scheduler.snapshot().rampEvaluationActive;
                ++frame) {
            harness.frameAtFps(60.0);
        }
        require(harness.scheduler.snapshot().rampEvaluationActive,
            "precondition failed: initial multiplier probe did not begin");

        const size_t bridgesBefore = harness.diagnostics.count("bridge");
        for (size_t frame = 0; frame < 120; ++frame) {
            const auto plan = harness.frameAtFps(31.0, false, false);
            harness.scheduler.reportGeneratedFrameDelivery({
                .requested = plan.size(),
                .acceptedForPresentation = 0,
            });
            if (!harness.scheduler.snapshot().rampEvaluationActive)
                break;
        }

        const auto after = harness.scheduler.snapshot();
        const auto* result = harness.diagnostics.last("ramp-result");
        require(harness.diagnostics.count("bridge") == bridgesBefore &&
                result && !result->accepted && after.rearmRequired &&
                after.validatedGenerationLimit == 0,
            "failed generated delivery escalated into a higher bridge load");
    }

    void testOrdinaryTransportRecoveryDoesNotRejectMultiplierProbe() {
        struct SchedulerCase {
            bool dynamicCadenceRecovery;
            std::optional<uint32_t> displayRefreshFps;
            std::string_view mode;
        };
        constexpr std::array cases{
            SchedulerCase{false, std::nullopt, "Adaptive"},
            SchedulerCase{true, 120, "Fixed Dynamic Cadence Recovery"},
        };

        for (const auto& test : cases) {
            Harness harness(
                120,
                3,
                false,
                AdaptiveRecoveryPolicy::OrderedSdr,
                test.dynamicCadenceRecovery,
                ls::dynamicCadenceProbeIntervalDuration(
                    ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
                ),
                test.displayRefreshFps,
                false
            );
            harness.start();

            bool probeStarted = false;
            for (size_t frame = 0; frame < 3000; ++frame) {
                harness.frameAtFps(50.0);
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.rampEvaluationActive &&
                        snapshot.generationLimit == 2 &&
                        snapshot.validatedGenerationLimit == 1) {
                    probeStarted = true;
                    break;
                }
            }
            require(probeStarted,
                std::string(test.mode) +
                    " did not begin the higher-multiplier test precondition");

            const size_t abortedBefore =
                harness.diagnostics.count("probe-aborted");
            const size_t backoffsBefore =
                harness.diagnostics.count("ramp-backoff");
            harness.scheduler.beginTransportRecovery(harness.now, false);
            require(harness.scheduler.snapshot().phase ==
                    AdaptiveSchedulerPhase::Stabilizing,
                std::string(test.mode) +
                    " ordinary timeout did not retain transport stabilization");
            require(harness.diagnostics.count("probe-aborted") ==
                        abortedBefore + 1 &&
                    harness.diagnostics.count("ramp-backoff") ==
                        backoffsBefore,
                std::string(test.mode) +
                    " ordinary timeout did not retain the 3.3 interrupted-probe semantics");
        }
    }

    void testTransportProbeBackoffSurvivesCadenceRefresh() {
        Harness harness(
            120,
            3,
            false,
            AdaptiveRecoveryPolicy::OrderedSdr,
            false,
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            ),
            std::nullopt,
            false
        );
        harness.start();

        const auto reachThreeXProbe = [&] {
            for (size_t frame = 0; frame < 1200; ++frame) {
                harness.frameAtFps(50.0);
                const auto snapshot = harness.scheduler.snapshot();
                if (snapshot.rampEvaluationActive &&
                        snapshot.generationLimit == 2 &&
                        snapshot.validatedGenerationLimit == 1) {
                    return true;
                }
            }
            return false;
        };

        require(reachThreeXProbe(),
            "precondition failed: first 3x probe did not begin");
        harness.scheduler.beginTransportRecovery(harness.now, true);
        const auto* firstBackoff = harness.diagnostics.last("ramp-backoff");
        require(firstBackoff && firstBackoff->previousLimit == 1,
            "first transport failure did not record its retry history");

        harness.frame(200ms);
        require(harness.diagnostics.contains("cadence-refresh") &&
                harness.scheduler.snapshot().validatedGenerationLimit == 1,
            "cadence refresh discarded the proven 2x fallback");

        require(reachThreeXProbe(),
            "3x probe did not retry after its bounded cooldown");
        harness.scheduler.beginTransportRecovery(harness.now, true);
        const auto recovery = harness.scheduler.snapshot();
        const auto* secondBackoff = harness.diagnostics.last("ramp-backoff");
        require(recovery.validatedGenerationLimit == 1 &&
                secondBackoff && secondBackoff->testedLimit == 2 &&
                secondBackoff->previousLimit == 2,
            "cadence refresh reset transport-failure backoff escalation");
    }

    void testHigherLoadBackoffSurvivesFocusReturns() {
        for (const bool smooth : {false, true}) {
            for (const bool confirmedReturn : {false, true}) {
                Harness harness(
                    120, 3, smooth, AdaptiveRecoveryPolicy::OrderedSdr,
                    false, 2s, 120, false
                );
                harness.start();
                const auto reachThreeXProbe = [&] {
                    for (size_t frame = 0; frame < 4500; ++frame) {
                        harness.deliveredFrameAtFps(50.0);
                        const auto snapshot = harness.scheduler.snapshot();
                        if (snapshot.rampEvaluationActive &&
                                snapshot.generationLimit == 2 &&
                                snapshot.validatedGenerationLimit == 1)
                            return true;
                    }
                    return false;
                };
                const auto rejectThreeXProbe = [&] {
                    require(reachThreeXProbe(),
                        "precondition failed: 3x workload was never tested");
                    while (harness.scheduler.snapshot().rampEvaluationActive)
                        harness.deliveredFrameAtFps(30.0);
                    require(harness.scheduler.validatedGenerationLimit() == 1,
                        "costly 3x trial discarded the proven 2x fallback");
                };

                rejectThreeXProbe();
                // A menu must not erase the first failure, even after its
                // deadline has elapsed. The next rejection still escalates.
                harness.now += 8s;
                harness.scheduler.resumeAfterExternalInterruption(
                    harness.now, confirmedReturn
                );
                rejectThreeXProbe();
                const auto* second = harness.diagnostics.last("ramp-backoff");
                require(second && second->previousLimit == 2 &&
                        second->duration == 15s,
                    "focus return reset higher-load failure escalation");
                const auto rejectedAt = harness.now;
                const auto ramps = harness.diagnostics.count("ramp");

                // Repeated short menus neither shorten the original failed
                // trial's deadline nor invent another failure.
                for (size_t visit = 0; visit < 2; ++visit) {
                    harness.now += 500ms;
                    harness.scheduler.resumeAfterExternalInterruption(
                        harness.now, confirmedReturn
                    );
                    require(harness.scheduler.historyWarmupRemaining() == 3,
                        "backoff preservation bypassed fresh menu history");
                    for (size_t frame = 0; frame < 300; ++frame) {
                        harness.deliveredFrameAtFps(50.0);
                        require(harness.scheduler.validatedGenerationLimit() == 1 &&
                                harness.diagnostics.count("ramp") == ramps,
                            "menu return retried 3x before its failed-load deadline");
                    }
                }
                require(harness.now - rejectedAt < 15s,
                    "test failed to exercise an unexpired retry deadline");
                rejectThreeXProbe();
                const auto* third = harness.diagnostics.last("ramp-backoff");
                require(third && third->previousLimit == 3 &&
                        third->duration == 30s,
                    "repeated menu returns erased or inflated failure history");

                // A long menu cannot permanently suppress useful work in a
                // changed scene. The next trial can succeed after fresh proof.
                harness.now += 120s;
                harness.scheduler.resumeAfterExternalInterruption(
                    harness.now, confirmedReturn
                );
                require(reachThreeXProbe(),
                    "expired menu backoff prevented a bounded retry");
                while (harness.scheduler.snapshot().rampEvaluationActive)
                    harness.deliveredFrameAtFps(43.0);
                require(harness.scheduler.validatedGenerationLimit() == 2,
                    "preserved backoff rejected a newly beneficial 3x workload");
            }
        }
    }

    void testHigherLoadRetryAfterPacingChange() {
        for (const bool smooth : {false, true}) {
            for (const bool menuReturn : {false, true}) {
                for (const size_t multiplier : {3u, 4u, 5u}) {
                    Harness harness(120, multiplier, smooth, AdaptiveRecoveryPolicy::OrderedSdr,
                        false, 2s, 120, false);
                    harness.start();
                    const size_t testedLimit = multiplier - 1;
                    const double lowerFps = 100.0 / static_cast<double>(testedLimit);
                    harness.scheduler.restoreGenerationLimit(harness.now,
                        testedLimit - 1, "test-qualified-lower-load");
                    const auto reachProbe = [&] {
                        for (size_t frame = 0; frame < 4500; ++frame) {
                            harness.deliveredFrameAtFps(lowerFps);
                            const auto snapshot = harness.scheduler.snapshot();
                            if (snapshot.rampEvaluationActive && snapshot.generationLimit == testedLimit)
                                return;
                        }
                        require(false, "higher-load retry never reached its trial");
                    };
                    for (size_t failure = 0; failure < 3; ++failure) {
                        reachProbe();
                        require(!harness.scheduler.refreshHigherLoadRetry(harness.now),
                            "pacing change altered an active workload trial");
                        while (harness.scheduler.snapshot().rampEvaluationActive)
                            harness.deliveredFrameAtFps(lowerFps * 0.6);
                    }
                    require(harness.diagnostics.last("ramp-backoff")->duration == 30s,
                        "precondition failed: repeated rejections did not reach 30 seconds");
                    const auto before = harness.scheduler.snapshot();
                    const auto warmup = harness.scheduler.historyWarmupRemaining();
                    const auto ramps = harness.diagnostics.count("ramp");
                    require(harness.scheduler.refreshHigherLoadRetry(harness.now),
                        "confirmed pacing change retained the stale higher-load cooldown");
                    const auto after = harness.scheduler.snapshot();
                    require(after.generationLimit == before.generationLimit &&
                            after.validatedGenerationLimit == before.validatedGenerationLimit &&
                            after.smoothedBaseFps == before.smoothedBaseFps &&
                            harness.scheduler.historyWarmupRemaining() == warmup &&
                            harness.diagnostics.count("ramp") == ramps,
                        "pacing change reset cadence/history or promoted a workload");
                    require(!harness.scheduler.refreshHigherLoadRetry(harness.now),
                        "repeated notification restarted the refreshed retry");
                    if (menuReturn)
                        harness.scheduler.resumeAfterExternalInterruption(harness.now, true);
                    const auto changedAt = harness.now;
                    while (harness.now - changedAt < 5s) {
                        harness.deliveredFrameAtFps(lowerFps);
                        require(harness.diagnostics.count("ramp") == ramps,
                            "pacing change skipped the ordinary higher-probe settling delay");
                    }
                    // No delivery cannot qualify a fresh trial, even after the delay.
                    for (size_t frame = 0; frame < static_cast<size_t>(lowerFps * 3.0); ++frame) {
                        harness.deliveredFrameAtFps(lowerFps, std::nullopt);
                        require(harness.diagnostics.count("ramp") == ramps,
                            "pacing change reused old lower-load delivery evidence");
                    }
                    reachProbe();
                    require(harness.now - changedAt < 12s,
                        "pacing change kept the old 30-second retry deadline");
                    while (harness.scheduler.snapshot().rampEvaluationActive)
                        harness.deliveredFrameAtFps(120.0 / static_cast<double>(multiplier));
                    require(harness.scheduler.validatedGenerationLimit() == testedLimit,
                        "fresh beneficial higher trial could not qualify after pacing change");
                    require(!harness.scheduler.refreshHigherLoadRetry(harness.now),
                        "pacing change disturbed a qualified workload without a failed retry");
                }
            }
        }
    }


    void testDeterministicReplay() {
        Harness first(120, 4, true);
        Harness second(120, 4, true);
        first.start();
        second.start();

        const std::vector<std::chrono::nanoseconds> trace{
            17ms, 16ms, 17ms, 16ms, 50ms, 16ms, 17ms, 200ms,
            16ms, 16ms, 17ms, 1ms, 1ms, 16ms, 33ms, 34ms,
        };
        for (size_t replay = 0; replay < 40; ++replay) {
            for (const auto interval : trace) {
                const auto firstPlan = first.frame(interval);
                const auto secondPlan = second.frame(interval);
                require(firstPlan == secondPlan,
                    "identical cadence trace produced different plans");
                requireValidTimestamps(firstPlan, 3);
            }
        }

        const auto firstSnapshot = first.scheduler.snapshot();
        const auto secondSnapshot = second.scheduler.snapshot();
        require(firstSnapshot.phase == secondSnapshot.phase &&
                firstSnapshot.generationLimit ==
                    secondSnapshot.generationLimit &&
                firstSnapshot.validatedGenerationLimit ==
                    secondSnapshot.validatedGenerationLimit &&
                firstSnapshot.historyWarmupRemaining ==
                    secondSnapshot.historyWarmupRemaining,
            "identical cadence trace produced different final state");
    }

    struct TestCase {
        std::string_view name;
        void (*run)();
    };
}

int main() {
    const std::vector<TestCase> tests{
        {"startup warm-up is explicit", testStartupWarmupIsExplicit},
        {"swapchain recreation settles promptly", testSwapchainRecreationUsesBoundedSettlingGuard},
        {"transport recovery invalidates stable cadence", testTransportRecoveryInvalidatesStableCadence},
        {"explicit acquire timeout preserves validated cadence", testExplicitAcquireTimeoutPreservesValidatedCadence},
        {"busy warm-up notification is idempotent", testBusyWarmupNotificationIsIdempotent},
        {"transient busy frame does not rearm warm-up", testTransientBusyFrameDoesNotRearmCompletedWarmup},
        {"invalid configuration is rejected", testInvalidConfigurationIsRejectedAtBoundary},
        {"generated delivery window contract", testGeneratedDeliveryWindowContract},
        {"replacement backend stabilization is bounded", testReplacementBackendStabilizationIsBounded},
        {"scheduler characterization corpus", testCharacterizationTraceCorpus},
        {"60 to 120 settles at 2x", testSteadySixtyRampsToTwoXFor120Target},
        {"fractional target clock follows raw intervals", testFractionalTargetClockAssignsWorkToLongIntervals},
        {"fractional target clock starts center aligned", testFractionalTargetClockStartsCenterAligned},
        {"ordered fractional clock does not defer FIFO work", testOrderedFractionalClockDoesNotDeferFifoWork},
        {"fractional target clock ignores marginal placement", testFractionalTargetClockIgnoresMarginalPlacementBenefit},
        {"target clock covers steady and noisy cadence matrix", testTargetClockCoversSteadyAndNoisyCadenceMatrix},
        {"Automatic preserves native presentation above target", testAdaptiveNativePresentationAboveTarget},
        {"Fractional Automatic probes only on held evidence", testFractionalAutomaticDoesNotProbeWithoutHeldEvidence},
        {"target-native qualification is Fractional only", testTargetNativeQualificationIsFractionalOnly},
        {"near-target native preference covers steady sweep", testNearTargetNativePreferenceCoversSteadySweep},
        {"near-target native preference scales across targets", testNearTargetNativePreferenceScalesAcrossTargets},
        {"near-target native preference tolerates boundary measurement noise", testNearTargetNativePreferenceToleratesBoundaryMeasurementNoise},
        {"near-target native preference covers noisy sweep", testNearTargetNativePreferenceCoversNoisySweep},
        {"near-target native preference has hysteresis", testNearTargetNativePreferenceHasHysteresisAndNoChatter},
        {"near-target native exit waits for presentation lead", testNearTargetNativeExitWaitsForPresentationLead},
        {"near-target native preference resumes across noisy high excursions", testNearTargetNativePreferenceResumesAcrossNoisyHighExcursions},
        {"near-target native preference bypasses marginal ramp", testNearTargetNativePreferenceBypassesOnlyMarginalRamp},
        {"near-target native preference preserves Fixed recovery", testNearTargetNativePreferenceDoesNotChangeFixedRecoveryPolicy},
        {"target clock handles multi-level fractional cadence", testTargetClockHandlesMultiLevelFractionalCadence},
        {"target clock preserves noisy integer ceiling", testTargetClockPreservesNoisyIntegerCeiling},
        {"target clock recovers noisy 3x ceiling after throttle", testTargetClockRecoversNoisyThreeXCeilingAfterThrottle},
        {"deferred output repayment preserves pacing benefit", testDeferredOutputRepaymentPreservesPacingBenefit},
        {"target clock reset clears deferred output", testTargetClockResetClearsDeferredOutput},
        {"raw placement cannot mint generated work", testRawPlacementCannotMintGeneratedWork},
        {"target clock discards unreachable ceiling debt", testTargetClockDiscardsUnreachableCeilingDebt},
        {"pacing diagnostics restart after policy gap", testPacingDiagnosticsRestartAfterPolicyGap},
        {"isolated delivery miss keeps ramp", testIsolatedGeneratedFrameMissDoesNotRejectRamp},
        {"persistent delivery loss rejects ramp", testPersistentGeneratedFrameMissesRejectRamp},
        {"escalation closes 95-percent target gap", testEscalationClosesNinetyFivePercentTargetGap},
        {"near-target Adaptive rung does not probe higher multiplier", testNearTargetRungDoesNotProbeHigherMultiplier},
        {"multiplier ceiling deficit is reported once", testMultiplierCeilingDeficitIsReportedOnce},
        {"4x timestamps remain evenly spaced", testFourXPlanUsesEvenInterpolationTimestamps},
        {"5x timestamps remain evenly spaced", testFiveXPlanUsesEvenInterpolationTimestamps},
        {"above-target cadence remains real-only", testSchedulerCannotReduceAboveTargetCadence},
        {"acquire backoff freezes policy", testAcquireBackoffDoesNotAdvancePolicy},
        {"validated 2x uses common cadence-stall policy", testValidatedTwoXUsesCommonCadenceStallPolicy},
        {"HDR long hitch uses conservative recovery", testHdrLongHitchUsesConservativeDiscontinuityRecovery},
        {"healthy cadence restores validated level", testRecoveredCadenceRestoresValidatedLevel},
        {"discontinuity timeout restarts from zero", testDiscontinuityRecoveryTimesOutToFreshRamp},
        {"gameplay cadence drop rebases", testSustainedCadenceDropRebasesWithoutMenuRecovery},
        {"SDR long hitch keeps validated level", testSdrLongHitchRefreshesHistoryWithoutDroppingValidatedLevel},
        {"unconfirmed cadence drop retains slow samples", testUnconfirmedCadenceDropRetainsSlowSamples},
        {"bursty cadence retains both interval populations", testBurstySourceCadenceDoesNotLockOntoFastSamples},
        {"SDR cadence drop uses short refresh", testSdrCadenceDropRefreshesHistoryWithoutFullStabilization},
        {"history warm-up retains the present-start clock", testHistoryWarmupUsesPresentStartDespitePrivateWork},
        {"SDR hard stall avoids refresh loop", testSdrSustainedHardStallDoesNotRestartHistoryRefresh},
        {"fast-present burst preserves cadence", testImpossibleFastBurstDoesNotCorruptCadence},
        {"harmful first probe enters rearm", testRejectedFirstProbeEntersBoundedRearm},
        {"first-probe backoff survives focus returns", testRejectedFirstProbeBackoffSurvivesFocusReturns},
        {"interrupted probe rearms promptly", testInterruptedProbeRearmsWithoutFailurePenalty},
        {"rejected first probe rebases stable native deficit", testRejectedFirstProbeRebasesAfterPersistentNativeDeficit},
        {"counterproductive first step cannot escalate", testCounterproductiveFirstStepNeverEscalates},
        {"rejected higher level backs off", testRejectedHigherLevelRetainsProvenLoadAndBacksOff},
        {"ordered SDR rejects unpaid below-target 3x", testOrderedSdrRejectsUnpaidHigherLevelBelowTarget},
        {"Adaptive higher load needs meaningful net gain", testAdaptiveHigherLoadNeedsMeaningfulNetGain},
        {"higher promotion prefers measured target", testHigherPromotionPrefersMeasuredTarget},
        {"target preference needs whole-trial delivery", testTargetPreferenceRequiresWholeTrialDelivery},
        {"confirmed focus return has bounded fast resume", testConfirmedFocusReturnBoundedFastResume},
        {"menu return holds target-proven lower load", testMenuReturnHoldsTargetProvenLowerMultiplier},
        {"menu return requalifies changed scene across modes", testMenuReturnRequalifiesChangedSceneAcrossModes},
        {"menu return does not invent target proof", testMenuReturnDoesNotInventTargetProof},
        {"lower-load requalification coexists with native probes", testLowerLoadRequalificationCoexistsWithNativeProbes},
        {"lower-load requalification needs continuous evidence", testLowerLoadRequalificationNeedsContinuousEvidence},
        {"higher promotion waits for settled demand across modes", testHigherPromotionWaitsForSettledDemandAcrossModes},
        {"higher promotion needs continuous delivered evidence", testHigherPromotionNeedsContinuousDeliveredEvidence},
        {"ordinary promotion coexists with native probes", testOrdinaryPromotionCoexistsWithNativeProbes},
        {"higher promotion retains strongest lower-load baseline", testHigherPromotionUsesStrongestQualifiedLowerLoad},
        {"failed higher load requalifies changed scene", testFailedHigherLoadRequalifiesChangedScene},
        {"focus return retains conservative fallbacks", testFocusReturnRetainsConservativeFallbacks},
        {"fast focus return retains history and transport settling", testFastFocusReturnCannotBypassHistoryOrTransportSettling},
        {"confirmed focus return retains proven generation", testConfirmedFocusReturnRetainsProvenLevel},
        {"Smooth Cadence settles near integer demand", testSmoothCadenceSettlesNearIntegerDemand},
        {"Smooth Cadence converges Fractional 2x on matching refresh", testSmoothCadenceConvergesFractionalTwoXOnMatchingRefresh},
        {"Smooth Cadence rejects unproven 2x convergence", testSmoothCadenceRejectsTwoXThatDoesNotConverge},
        {"Smooth Cadence convergence requires matching ordered FIFO", testSmoothCadenceConvergenceRequiresTargetMatchedOrderedFifo},
        {"Zink Fractional cadence paces without a FIFO handoff", testZinkFractionalCadencePacesWithoutFifoHandoff},
        {"Steady FIFO-held source returns to 2x", testSteadyFifoHeldSourceReturnsToTwoX},
        {"FIFO-held trigger ignores a slow source", testFifoHeldSourceIgnoresGenuinelySlowSource},
        {"FIFO-held partial recovery backs off", testFifoHeldSourcePartialRecoveryBacksOff},
        {"FIFO-held trigger is target-clock only", testFifoHeldSourceScopesToTargetClock},
        {"FIFO-held recovery is Adaptive only", testFifoHeldSourceRecoveryIsAdaptiveOnly},
        {"Fractional Smooth Cadence rechecks a held multiplier", testFractionalSmoothRechecksHeldCadence},
        {"Fractional Smooth Cadence measures queue turnover separately", testFractionalSmoothQueueTurnover},
        {"Fractional Smooth Cadence checks real-only delivery", testFractionalSmoothRealOnlyDelivery},
        {"Fractional Smooth Cadence rejects unproven recoveries", testFractionalSmoothRejectsUnprovenRecovery},
        {"Fractional 2x held source probes native cadence", testFractionalTwoXHeldSourceProbesNative},
        {"Fractional releases a desktop 2x hold", testFractionalDesktopTwoXRecovery},
        {"Fractional releases queued desktop pairs", testFractionalDesktopQueuedPair},
        {"Fractional respects a desktop game limiter", testFractionalDesktopTwoXLimiter},
        {"Fractional held probe needs held evidence", testFractionalHeldSourceProbeNeedsHeldEvidence},
        {"Fractional held probe backs off", testFractionalHeldSourceProbeBacksOff},
        {"capped Fractional held probe stays below its cap", testCappedFractionalHeldSourceProbesBelowCap},
        {"Fractional respects self-paced half refresh", testFractionalSelfPacedHalfRefresh},
        {"Fractional held 2x tolerates measurement noise", testFractionalHeldTwoXMeasurementNoise},
        {"Fractional follows live Gamescope refresh", testFractionalLiveGamescopeRefresh},
        {"Game Mode batch-locked held source probes native", testGameModeBatchLockedHeldSourceProbesNative},
        {"Fractional held lift raises a mixed cadence", testFractionalHeldLiftRaisesMixedCadence},
        {"Fractional held lift releases a lag-locked mix", testFractionalHeldLiftReleasesLagLockedMix},
        {"Fractional held probe ladder survives its own cap", testFractionalHeldProbeLadderSurvivesOwnCap},
        {"first rung reaching target accepts a near tie", testFirstRungReachingTargetAcceptsNearTie},
        {"first rung counts real frames planned alone", testFirstRungCountsRealFramesPlannedAlone},
        {"Fractional held lift coexists across modes", testFractionalHeldLiftCoexistsAcrossModes},
        {"display-paced mix follows refresh intervals", testDisplayPacedMixFollowsRefreshIntervals},
        {"jittered display-paced 2x hold releases", testJitteredDisplayPacedTwoXHoldReleases},
        {"settled first rung falls back when unpaid", testSettledFirstRungFallsBackWhenUnpaid},
        {"recovered source re-lock backs off", testRecoveredSourceRelockBacksOff},
        {"Steady integer-cap hold releases promptly", testSteadyIntegerCapHeldSourceReleasesPromptly},
        {"self-limited held trials stay bounded", testSelfLimitedHeldSourceTrialsStayBounded},
        {"VRR FIFO uses only a validated higher rung", testVrrFullFifoUsesOnlyValidatedHigherRung},
        {"integer pacing prefers delivered target at 3x through 5x", testIntegerPacingPrefersDeliveredTargetAcrossMultipliers},
        {"paced load needs fresh continuous evidence", testPacedLoadRequiresFreshContinuousEvidence},
        {"delayed integer pacing refreshes its adjacent baseline", testDelayedIntegerPacingRefreshesAdjacentBaseline},
        {"fixed-refresh handoff uses sustained scheduler exit", testFixedRefreshHandoffUsesSustainedSchedulerExit},
        {"planned pacing return preserves accepted lifetime", testPlannedPacingReturnKeepsValidatedLifetime},
        {"planned pacing return invalidates on real changes", testPlannedPacingReturnInvalidatesOnRealChanges},
        {"pacing probes survive bounded turnover bursts", testPacingProbeSurvivesBoundedTurnoverBurst},
        {"pacing probe turnover preserves invalidation", testPacingProbeTurnoverPreservesInvalidation},
        {"pacing turnover bursts cannot extend settling", testPacingProbeTurnoverBurstCannotExtendSettling},
        {"fresh pacing probes discard interrupted lower evidence", testFreshPacingProbeDiscardsInterruptedLowerEvidence},
        {"handoff at baseline expiry starts fresh comparison", testHandoffAtBaselineExpiryStartsFreshComparison},
        {"delayed cap return starts another fresh comparison", testDelayedCapReturnStartsAnotherFreshComparison},
        {"fresh pacing probe keeps cadence qualification separate", testFreshPacingProbeKeepsCadenceQualificationSeparate},
        {"delayed Fractional handoff uses fresh probe", testDelayedFractionalHandoffUsesFreshProbe},
        {"accepted Fractional cadence checks VRR pacing cost", testAcceptedFractionalCadenceChecksVrrPacingCost},
        {"Zink cadence preserves integer pacing cost validation", testZinkCadencePreservesIntegerPacingCostValidation},
        {"unreachable integer pacing does not delay higher loads", testUnreachableIntegerPacingDoesNotDelayHigherWorkloads},
        {"Headroom release rechecks Fractional generated load", testHeadroomReleaseRechecksFractionalGeneratedLoad},
        {"Headroom release handles low and invalid source evidence", testHeadroomReleaseHandlesLowAndInvalidSourceEvidence},
        {"Headroom recovery expires with source history", testHeadroomRecoveryDoesNotSurviveHistoryReset},
        {"Headroom cap defers impossible downshifts", testHeadroomCapDefersImpossibleEfficiencyProbe},
        {"Headroom cap cancels impossible active downshifts", testHeadroomCapCancelsImpossibleActiveEfficiencyProbe},
        {"Headroom cap permits reachable downshifts", testHeadroomCapAllowsReachableEfficiencyProbe},
        {"Smooth Cadence accepts target-preserving downshift", testSmoothCadenceDownshiftsWhenLowerLoadPreservesTarget},
        {"Smooth Cadence downshift requires sustained target", testSmoothCadenceDownshiftRequiresSustainedTarget},
        {"Smooth Cadence downshift requires complete delivery", testSmoothCadenceDownshiftNeedsCompleteSampleDelivery},
        {"Smooth Cadence downshift rejects endpoint-only recovery", testSmoothCadenceDownshiftCannotUseRecoveredEndpointAlone},
        {"Smooth Cadence lets promising downshift recovery settle", testSmoothCadenceDownshiftAllowsPromisingRecoveryToSettle},
        {"Smooth Cadence rejects insufficient downshift", testSmoothCadenceRejectsInsufficientDownshiftAndBacksOff},
        {"Smooth Cadence downshift backoff survives repeated dips", testSmoothCadenceDownshiftBackoffSurvivesRepeatedDips},
        {"Smooth Cadence downshift backoff survives interruptions", testSmoothCadenceDownshiftBackoffSurvivesInterruptions},
        {"Smooth Cadence downshift backoff is scoped to multiplier", testSmoothCadenceDownshiftBackoffIsScopedToMultiplier},
        {"Smooth Cadence downshift backoff allows proven source recovery", testSmoothCadenceDownshiftBackoffAllowsProvenSourceRecovery},
        {"Smooth Cadence moderate downshift deficit backs off", testSmoothCadenceModerateDownshiftDeficitBacksOff},
        {"Smooth Cadence downshift rejects delivery pressure", testSmoothCadenceDownshiftRejectsDeliveryPressure},
        {"Smooth Cadence downshift retry ladder escalates", testSmoothCadenceDownshiftRetryLadderEscalates},
        {"Smooth Cadence downshift retry ladder restarts after acceptance", testSmoothCadenceDownshiftRetryLadderRestartsAfterAcceptance},
        {"held rung returns promptly after a heavy scene", testHeldRungReturnsPromptlyAfterHeavyScene},
        {"Smooth Cadence downshift pauses during acquire backoff", testSmoothCadenceDownshiftPausesDuringAcquireBackoff},
        {"held higher rung downshift tolerates late frames", testHeldHigherRungDownshiftToleratesLateFrames},
        {"Smooth Cadence evaluation leaves out one hitch", testSmoothCadenceEvaluationLeavesOutOneHitch},
        {"held higher rung downshift waits for sustained shortfall", testHeldHigherRungDownshiftWaitsForSustainedShortfall},
        {"held Steady rung downshift needs no Smooth Cadence acceptance", testSteadyHeldRungDownshiftNeedsNoSmoothCadenceAcceptance},
        {"sampled downshift uses measured final half-second", testSampledDownshiftUsesMeasuredFinalHalfSecond},
        {"Smooth Cadence accepts a target share with late frames", testSmoothCadenceAcceptsTargetShareWithLateFrames},
        {"Smooth Cadence downshift is ordered-SDR only", testSmoothCadenceDownshiftProbeIsOrderedSdrOnly},
        {"Smooth Cadence retains validated 2x through mild dip", testSmoothCadenceRetainsValidatedTwoXThroughMildDip},
        {"Smooth Cadence exits below retention range", testSmoothCadenceExitsBelowRetentionRange},
        {"persistent loss rejects Smooth Cadence", testPersistentDeliveryLossRejectsSmoothCadenceProbe},
        {"Smooth Cadence exits after native recovery", testSmoothCadenceReturnsToTargetAfterBaseRecovery},
        {"Fractional refresh guard survives cutscene/gameplay transitions", testFractionalRefreshGuardAcrossCutsceneGameplayTransitions},
        {"dynamic cadence recovers a self-hidden native rate", testDynamicCadenceRecoversSelfHiddenNativeRateIncrease},
        {"dynamic cadence discards interrupted native samples", testDynamicCadenceProbeCannotSpanGeneratedAcquireBackoff},
        {"dynamic cadence drains only previously queued output", testDynamicCadenceDrainsPreviouslyQueuedOutput},
        {"dynamic cadence finishes drain across untrusted bursts", testDynamicCadenceBurstCanFinishQueuedDrain},
        {"dynamic cadence queued drain rejects true low rates", testDynamicCadenceQueuedDrainRejectsTrueLowRate},
        {"dynamic cadence tolerates native qualification turnover", testDynamicCadenceQualificationSurvivesQueueTurnover},
        {"dynamic cadence qualifies across the target boundary", testDynamicCadenceQualifiesAcrossTargetBoundary},
        {"dynamic cadence aborts unqualified near-target rise", testDynamicCadenceAbortsUnqualifiedNearTargetRise},
        {"dynamic cadence qualifies near-target without generated feedback", testDynamicCadenceQualifiesNearTargetWithoutGeneratedFeedback},
        {"dynamic cadence bounds self-hidden recovery latency", testDynamicCadenceBoundsSelfHiddenRecoveryLatency},
        {"dynamic cadence probe interval updates live", testDynamicCadenceProbeIntervalUpdatesLive},
        {"dynamic cadence rejects true 30 FPS", testDynamicCadenceProbeRejectsTrueThirtyFpsCadence},
        {"dynamic cadence repeated rejections keep the configured interval", testDynamicCadenceRepeatedRejectionsKeepConfiguredInterval},
        {"dynamic cadence reports native-only probe cost", testDynamicCadenceProbeReportsNativeOnlyCost},
        {"dynamic cadence skips probes for a self-capped source", testDynamicCadenceSkipsProbesForSelfCappedSource},
        {"dynamic cadence keeps its timer under Anti-Lag", testDynamicCadenceKeepsItsTimerUnderAntiLag},
        {"dynamic cadence probes a held source immediately", testDynamicCadenceProbesHeldSourceImmediately},
        {"dynamic cadence held trigger yields to a visible rise", testDynamicCadenceHeldTriggerYieldsToVisibleRise},
        {"dynamic cadence held trigger yields to a rise that begins while capped", testDynamicCadenceHeldTriggerYieldsToRiseBeginningWhileCapped},
        {"dynamic cadence rejection resumes the ordinary plan", testDynamicCadenceRejectionResumesOrdinaryPlan},
        {"dynamic cadence keeps its interval without capped evidence", testDynamicCadenceKeepsIntervalWithoutCappedEvidence},
        {"dynamic cadence held trigger re-arms only after capped frames", testDynamicCadenceHeldTriggerRearmsOnlyAfterCappedFrames},
        {"dynamic cadence remains opt-in and SDR-only", testDynamicCadenceRecoveryIsOptInAndSdrOnly},
        {"Smooth Cadence resists oscillating-load chatter", testSmoothCadenceDoesNotChatterOnOscillatingLoad},
        {"validated workloads ignore ordinary gameplay slowdown", testValidatedWorkloadIgnoresOrdinaryGameplaySlowdown},
        {"common workload rule covers 2x through 5x", testCommonWorkloadRuleCoversTwoXThroughFiveX},
        {"failed higher load cannot ratchet to degraded baseline", testFailedHigherLoadCannotRatchetToDegradedBaseline},
        {"Smooth Cadence collapse measures real-only", testSmoothCadenceCollapseUsesRealOnlyMeasurement},
        {"Ordered SDR rescue bounds automatic-cap release", testOrderedSdrSmoothCollapseRestoresAutomaticCap},
        {"Smooth rescue restores cap regardless of headroom", testSmoothRescueRestoresCapRegardlessOfNativeHeadroom},
        {"Smooth rescue verifies generated load", testSmoothRescueVerifiesRestoredGeneratedLoad},
        {"Smooth rescue verifies full-target capped recovery", testSmoothRescueRecoversAtTargetWithConfiguredCap},
        {"Smooth rescue bounds overrides across scene outcomes", testSmoothRescueCannotLeaveCapDisabledAfterSceneRecovery},
        {"Smooth rescue verifies generated delivery", testSmoothRescueRequiresGeneratedDeliveryForVerification},
        {"Smooth rescue restores cap across repeated collapses", testSmoothRescueRestoresCapAcrossRepeatedCollapses},
        {"Smooth rescue catches post-exit collapse", testSmoothRescueHandlesCollapseAfterStableExit},
        {"Smooth rescue rolls back interruption", testSmoothRescueRollsBackInterruptedMeasurement},
        {"Smooth rescue rejects brief native headroom", testSmoothRescueRejectsBriefNativeHeadroom},
        {"Smooth rescue ignores brief scene dips", testSmoothRescueIgnoresBriefSceneDips},
        {"Smooth rescue watch expires", testSmoothRescueWatchExpiresWithoutCollapse},
        {"Smooth rescue preserves scene adaptation", testSmoothRescueFailurePreservesSceneAdaptation},
        {"image recovery uses proven lower load", testGeneratedImageRecoveryFallsBackToProvenLoad},
        {"transport-failed multiplier probes keep proven load", testTransportFailureDuringAnyMultiplierProbeRetainsProvenLoad},
        {"zero-wait admission misses keep accepted load", testNonblockingAdmissionMissKeepsAcceptedLoad},
        {"qualified transport failure backs off accepted load", testQualifiedTransportFailureBacksOffAcceptedLoad},
        {"qualified transport failure demotes accepted 3x to 2x", testQualifiedTransportFailureDemotesAcceptedThreeXToTwoX},
        {"delivery pressure cannot bridge upward", testDeliveryPressureCannotBridgeToHigherMultiplier},
        {"ordinary transport recovery keeps 3.3 multiplier semantics", testOrdinaryTransportRecoveryDoesNotRejectMultiplierProbe},
        {"transport probe backoff survives cadence refresh", testTransportProbeBackoffSurvivesCadenceRefresh},
        {"higher-load backoff survives focus returns", testHigherLoadBackoffSurvivesFocusReturns},
        {"higher-load retry refreshes after pacing change", testHigherLoadRetryAfterPacingChange},
        {"cadence replay is deterministic", testDeterministicReplay},
    };

    size_t failures = 0;
    for (const auto& test : tests) {
        try {
            test.run();
            std::cout << "PASS: " << test.name << '\n';
        } catch (const TestFailure& failure) {
            failures++;
            std::cerr << "FAIL: " << test.name << ": "
                      << failure.message << '\n';
        } catch (const std::exception& error) {
            failures++;
            std::cerr << "FAIL: " << test.name
                      << ": unexpected exception: " << error.what() << '\n';
        }
    }

    if (failures) {
        std::cerr << failures << " adaptive scheduler test(s) failed\n";
        return EXIT_FAILURE;
    }

    std::cout << tests.size() << " adaptive scheduler tests passed\n";
    return EXIT_SUCCESS;
}

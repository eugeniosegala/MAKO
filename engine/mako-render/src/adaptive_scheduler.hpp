/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "generated_frame_delivery.hpp"
#include "generated_frame_plan.hpp"
#include "mako-common/configuration/config.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace mako::layer {

    struct AdaptiveGenerationLoadBaseline {
        size_t fallbackGenerationLimit{0};
        double baseFps{0.0};
    };

    /// Cadence recovery follows the presentation transport selected when the
    /// swapchain was created; it is not selected from live HDR feedback.
    ///
    /// Ordered SDR has FIFO ordering/backpressure under MAKO's control, so a
    /// discontinuity only needs a short temporal-history refresh and can keep
    /// the last multiplier that was proven stable. The Gamescope HDR bridge
    /// preserves Gamescope's lower transport and admits synthetic images
    /// opportunistically. A discontinuity there can also mean compositor or
    /// colour-pipeline pressure, so it deliberately remeasures more cautiously.
    enum class AdaptiveRecoveryPolicy : uint8_t {
        OrderedSdr,
        ConservativeHdr,
    };

    struct AdaptiveSchedulerConfig {
        uint32_t targetFps{ls::GameConfDefaults::targetFps};
        size_t maximumMultiplier{ls::GameConfDefaults::adaptiveMaxMultiplier};
        size_t generatedFrameCapacity{0};
        bool stableCadence{ls::GameConfDefaults::adaptiveStableCadence};
        bool automaticBaseFpsCap{
            ls::GameConfDefaults::adaptiveAutoBaseFpsCap
        };
        bool nearTargetNativePreference{false};
        // Fractional Automatic may qualify native output at/above target.
        // Other modes retain their existing near-target and recovery rules.
        bool qualifyTargetNativeCadence{false};
        // Derived by the presentation owner; never a persisted setting.
        bool validateIntegerPacing{false};
        // Adaptive target-clock planning only; Fixed recovery never sets it.
        // Smooth Cadence keeps its own probes once a constant cadence exists,
        // except that Fractional may probe native cadence from a held 2x
        // without Dynamic Cadence Recovery.
        bool fifoHeldSourceRecovery{false};
        // Fractional's explicit Real Frame Priority or manual Real FPS Limit;
        // 0 without one. Derived by the presentation owner.
        double fractionalSourceCapFps{0.0};
        bool dynamicCadenceRecovery{
            ls::GameConfDefaults::dynamicCadenceRecovery
        };
        std::chrono::milliseconds dynamicCadenceProbeInterval{
            ls::dynamicCadenceProbeIntervalDuration(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            )
        };
        // The launch applied Anti-Lag to a DXVK or VKD3D-Proton game: its
        // queue is capped and DXVK sleeps before each frame, so a game MAKO
        // holds can wait outside MAKO's calls. Derived by the presentation
        // owner; never a persisted setting.
        bool antiLagApplied{false};
        std::optional<uint32_t> displayRefreshFps;
        // X11 RandR can identify a display-paced 2x hold. It cannot authorize
        // a Gamescope pacing handoff or change mixed-frame placement.
        std::optional<uint32_t> desktopRefreshFps;
        AdaptiveRecoveryPolicy recoveryPolicy{
            AdaptiveRecoveryPolicy::ConservativeHdr
        };
    };

    using AdaptiveFramePlan = GeneratedFramePlan;

    enum class AdaptiveSchedulerPhase : uint8_t {
        Uninitialized,
        HistoryWarmup,
        Stabilizing,
        DiscontinuityRecovery,
        RescueMeasurement,
        RearmCooldown,
        RampEvaluation,
        StableCadence,
        Active,
        NativeCadenceProbe,
        NearTargetNative,
    };

    struct AdaptiveSchedulerSnapshot {
        AdaptiveSchedulerPhase phase{AdaptiveSchedulerPhase::Uninitialized};
        size_t generationLimit{0};
        size_t validatedGenerationLimit{0};
        std::optional<size_t> stableCadenceLimit;
        bool stableCadenceEvaluationActive{false};
        size_t historyWarmupRemaining{0};
        double smoothedBaseFps{0.0};
        bool rampEvaluationActive{false};
        bool pacedLoadValidationPending{false};
        std::optional<size_t> pacedLoadRollbackGenerationLimit;
        std::optional<size_t> efficiencyProbeGenerationLimit;
        bool rearmRequired{false};
        bool discontinuityRecoveryActive{false};
        bool nativeCadenceProbeActive{false};
        bool nearTargetNativePreference{false};
        // Leaving native preference waits while real frames rebuild the
        // presentation lead that generated output needs.
        bool nearTargetNativeExitPending{false};
        bool automaticBaseCapSuppressed{false};
        bool targetOutputClockActive{false};
        double targetOutputBudgetCreditOutputs{0.0};
        double targetOutputPhaseErrorOutputs{0.0};
        bool targetOutputDeferredBudgetOutput{false};
        // Fractional places generated output by each measured source
        // interval rather than by its smoothed budget.
        bool intervalPlacementActive{false};
    };

    struct AdaptivePlanDiagnostic {
        double baseFps{0.0};
        uint32_t targetFps{0};
        size_t generatedFrames{0};
        size_t maximumGeneratedFrames{0};
        size_t configuredMaximumGeneratedFrames{0};
        bool stableCadence{false};
        bool nearTargetNativePreference{false};
        double predictedNativeIntervalRmsMilliseconds{0.0};
        double predictedFractionalIntervalRmsMilliseconds{0.0};
        std::string_view phase;
        size_t recoveryGenerationLimit{0};
        size_t consecutiveFailures{0};
        std::string_view rearmReason;
        std::chrono::steady_clock::duration rearmCooldownRemaining{};
        double rearmBaselineBaseFps{0.0};
        bool targetOutputClockActive{false};
        double targetOutputBudgetCreditOutputs{0.0};
        double targetOutputPhaseErrorMilliseconds{0.0};
        bool targetOutputDeferredBudgetOutput{false};
        size_t pacingSourceSamples{0};
        double sourceIntervalMeanMilliseconds{0.0};
        double sourceIntervalStdDevMilliseconds{0.0};
        double sourceIntervalP95Milliseconds{0.0};
        double sourceIntervalP99Milliseconds{0.0};
        size_t generatedCountChanges{0};
        size_t requestedIntervalSamples{0};
        double requestedIntervalMeanMilliseconds{0.0};
        double requestedIntervalStdDevMilliseconds{0.0};
        double requestedIntervalP95Milliseconds{0.0};
        double requestedIntervalP99Milliseconds{0.0};
        size_t targetPhaseErrorSamples{0};
        double targetPhaseErrorRmsMilliseconds{0.0};
        double targetPhaseErrorMaximumMilliseconds{0.0};
    };

    struct AdaptiveNativeCadenceProbeDiagnostic {
        std::string_view operation;
        size_t generationLimit{0};
        double baselineBaseFps{0.0};
        double measuredBaseFps{0.0};
        size_t confirmedSamples{0};
        // Plans this probe emitted without generated frames, and the source
        // time from its start to the decision. A rejecting frame already
        // resumes generation and is not counted.
        size_t nativeFrames{0};
        std::chrono::steady_clock::duration nativeDuration{};
        // Why the probe started or was skipped, and the largest share of a
        // source interval the application spent inside MAKO beforehand.
        std::string_view reason;
        std::optional<double> maximumLayerShare;
    };

    class AdaptiveSchedulerDiagnostics {
    public:
        virtual ~AdaptiveSchedulerDiagnostics() = default;

        [[nodiscard]] virtual bool enabled() const { return false; }
        virtual void plan(const AdaptivePlanDiagnostic&) {}
        virtual void stabilization(std::string_view,
            std::chrono::steady_clock::duration) {}
        virtual void ramp(size_t, size_t, double) {}
        virtual void rampResult(bool, size_t, size_t, double, double,
            double, double, std::string_view = {}) {}
        virtual void probeAborted(std::string_view, size_t) {}
        virtual void rearm(std::string_view, std::string_view, size_t, size_t,
            std::chrono::steady_clock::duration, double, double = 0.0,
            std::string_view = {}) {}
        virtual void fastCadenceBurst(double, double, double, size_t, size_t,
            std::chrono::steady_clock::duration) {}
        virtual void fastCadenceBurstComplete(size_t,
            std::chrono::steady_clock::duration) {}
        virtual void rampBackoff(size_t, size_t, double,
            std::chrono::steady_clock::duration) {}
        virtual void targetConstrained(uint32_t, size_t, double, double) {}
        virtual void recoveryResume(size_t,
            std::chrono::steady_clock::duration, std::string_view) {}
        virtual void stableCadence(std::string_view, size_t, double, double,
            std::string_view = {}) {}
        virtual void rescueStart(size_t, double, double, double,
            std::string_view = "stable-cadence-collapse") {}
        virtual void rescueComplete(size_t, size_t, size_t, size_t, double,
            double, std::string_view) {}
        virtual void discontinuityRecoveryStart(size_t, double,
            std::string_view, std::chrono::steady_clock::duration) {}
        virtual void discontinuityRecoveryComplete(size_t, double, double,
            std::string_view) {}
        virtual void cadenceRefresh(std::string_view, size_t, size_t) {}
        virtual void automaticBaseCapSuppressed(size_t, double, double,
            std::string_view) {}
        virtual void automaticBaseCapRestored(size_t, double, double,
            std::string_view) {}
        virtual void nativeCadenceProbe(
            const AdaptiveNativeCadenceProbeDiagnostic&) {}
        virtual void nearTargetNativePreference(std::string_view, uint32_t,
            double, double, double, std::chrono::steady_clock::duration,
            std::string_view) {}
    };

    /// Pure adaptive frame-generation policy.
    ///
    /// All time enters through method arguments. The scheduler owns no Vulkan
    /// resources and performs no wall-clock reads, which makes a recorded frame
    /// cadence exactly replayable in unit tests.
    class AdaptiveScheduler {
    public:
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;

        explicit AdaptiveScheduler(AdaptiveSchedulerConfig config,
            AdaptiveSchedulerDiagnostics* diagnostics = nullptr);

        // The presentation owner supplies its existing queue horizon. Native
        // probes capture it once; the scheduler never queries the transport.
        // An active Headroom source cap bounds reachable lower-load output;
        // zero leaves ordinary workload qualification unchanged. The layer
        // share is the previous source interval's fraction spent inside
        // MAKO's application acquire and present calls; unknown retains the
        // configured native-probe timer. The output-queue wait is the
        // previous present's wait for MAKO's own ordered output images, and
        // the integer-cap wait is this frame's sleep in Steady's automatic
        // target/N cap. Both separate a source held by MAKO from a slow one.
        [[nodiscard]] AdaptiveFramePlan planFrame(TimePoint now,
            bool generatedImageAcquireBackoff,
            std::optional<size_t> orderedFifoGenerationLimit = std::nullopt,
            std::optional<size_t> integerBaseCapGenerationLimit = std::nullopt,
            std::optional<TimePoint> queuedPresentationDeadline = std::nullopt,
            double headroomSourceCapFps = 0.0,
            std::optional<double> applicationLayerShare = std::nullopt,
            std::optional<Clock::duration> outputQueueWait = std::nullopt,
            Clock::duration integerCapWait = Clock::duration::zero(),
            std::optional<Clock::duration> renderFenceWait = std::nullopt);

        void resetTiming(TimePoint now);
        // For a retained scheduler. Changes to the target or Smooth
        // Cadence qualification still rebuild it at the presentation owner.
        void updateGamescopeRefreshRate(TimePoint now,
            std::optional<uint32_t> refreshHz);
        // A released Headroom cap is fresh evidence that the old paced source
        // rate may be self-limiting. Request one existing lower-load trial;
        // acceptance still requires sustained target-rate delivery.
        void requestHeadroomRecovery(TimePoint now, double restoredSourceFps);
        void updateDynamicCadenceProbeInterval(
            TimePoint now, std::chrono::milliseconds interval);
        void beginStabilization(TimePoint now, std::string_view reason);
        void beginTransportRecovery(
            TimePoint now, bool classifyGeneratedLoadFailure = false);
        [[nodiscard]] bool rejectActiveRampForTransportMiss(TimePoint now);
        void resumeAfterExternalInterruption(TimePoint now, bool confirmedReturn);
        // The presentation owner calls only for a confirmed policy change.
        // Preserve the qualified rung and remeasure before another trial.
        [[nodiscard]] bool refreshHigherLoadRetry(TimePoint now);
        void restoreGenerationLimit(TimePoint now, size_t generationLimit,
            std::string_view reason,
            std::optional<size_t> monitoredFallbackLimit = std::nullopt,
            double monitoredBaselineBaseFps = 0.0,
            bool preserveRampBackoff = false);
        void beginDiscontinuityRecovery(TimePoint now, size_t generationLimit,
            size_t fallbackGenerationLimit, double baselineBaseFps,
            std::optional<TimePoint> deadline,
            bool softRecoveryAttempted, std::string_view reason);

        [[nodiscard]] size_t validatedGenerationLimit() const;
        [[nodiscard]] AdaptiveSchedulerSnapshot snapshot() const;

        [[nodiscard]] bool historyWarmupActive() const {
            return this->state.historyWarmup.remaining > 0;
        }
        [[nodiscard]] size_t historyWarmupRemaining() const {
            return this->state.historyWarmup.remaining;
        }
        [[nodiscard]] bool historyWarmupIsRecovery() const {
            return this->state.historyWarmup.recovery;
        }
        void beginHistoryWarmup(size_t frames, bool recovery);
        void ensureHistoryWarmup(size_t frames, bool recovery);
        void cancelHistoryWarmup();
        // Use the same application-present start boundary as planFrame(),
        // never a clock sampled after history scheduling or GPU waits.
        void consumeHistoryWarmupFrame(TimePoint frameStarted);
        void reportGeneratedFrameDelivery(GeneratedFrameDelivery delivery);
        /// A real frame planned without generated output was presented
        /// alone: the next interval is compared with that one-output batch.
        void reportNativeFramePresented();
        /// Whether presentation's owned queue already gives a generated batch
        /// its full readiness lead; nullopt means presentation has no owned
        /// output clock, so nothing needs rebuilding.
        void observeGeneratedLeadReady(std::optional<bool> ready) {
            this->state.generatedLeadReady = ready;
        }

        [[nodiscard]] bool discontinuityRecoveryActive() const {
            return this->state.discontinuityRecovery.deadline.has_value();
        }
        [[nodiscard]] size_t discontinuityGenerationLimit() const {
            return this->state.discontinuityRecovery.generationLimit;
        }
        [[nodiscard]] double discontinuityBaselineBaseFps() const {
            return this->state.discontinuityRecovery.baselineBaseFps;
        }
        [[nodiscard]] size_t discontinuityFallbackGenerationLimit() const {
            return this->state.discontinuityRecovery.fallbackGenerationLimit;
        }
        [[nodiscard]] AdaptiveGenerationLoadBaseline generationLoadBaseline()
                const {
            if (this->state.acceptedLoadBaseline.baseFps <= 0.0 ||
                    this->validatedGenerationLimit() <=
                        this->state.acceptedLoadBaseline.generationLimit) {
                return {};
            }
            return {
                .fallbackGenerationLimit =
                    this->state.acceptedLoadBaseline.generationLimit,
                .baseFps = this->state.acceptedLoadBaseline.baseFps,
            };
        }
        [[nodiscard]] std::optional<TimePoint> discontinuityDeadline() const {
            return this->state.discontinuityRecovery.deadline;
        }
        [[nodiscard]] bool discontinuitySoftRecoveryAttempted() const {
            return this->state.discontinuityRecovery.softRecoveryAttempted;
        }

        static size_t historyWarmupFrameCount();
        static Clock::duration rescueMeasurementDuration();
        static Clock::duration rescueCooldown();
        static Clock::duration stableRearmDuration();

    private:
        void beginStabilization(TimePoint now, std::string_view reason,
            Clock::duration stabilizationDuration);

        struct CadenceObservation {
            bool planningReady{false};
            AdaptiveFramePlan terminalPlan;
            double baseFps{0.0};
            double instantaneousBaseFps{0.0};
            double rawIntervalSeconds{0.0};
        };

        struct PlanningStageResult {
            bool planningReady{false};
            AdaptiveFramePlan terminalPlan;
        };

        // These named stages are still one per-present hot path. Their
        // definitions remain inline in adaptive_scheduler.cpp so optimized
        // flattening does not retain duplicate out-of-line implementations.
        [[nodiscard]] inline CadenceObservation observeCadence(
            TimePoint now, bool generatedImageAcquireBackoff);
        [[nodiscard]] inline PlanningStageResult advanceDiscontinuityRecovery(
            TimePoint now, double baseFps);
        [[nodiscard]] inline PlanningStageResult advanceRescueMeasurement(
            TimePoint now, double baseFps, double rawIntervalSeconds);
        void startRescueMeasurement(TimePoint now, size_t generationLimit,
            double baselineBaseFps, double currentBaseFps);
        void restoreRescueAutomaticBaseCap(std::string_view reason);
        void cancelRescueMeasurement(std::string_view reason);
        [[nodiscard]] inline PlanningStageResult advanceStableCadence(
            TimePoint now, double baseFps, double rawIntervalSeconds,
            double desiredOutputsPerRealFrame,
            size_t maximumGeneratedFrameCount);
        // One real interval's held-source observation: whether it completed
        // an evidence window, and whether the source arrived after the
        // previous batch had already been displayed.
        struct FifoHeldObservation {
            bool windowCompleted{false};
            bool shortfall{false};
            double rawIntervalSeconds{0.0};
        };
        [[nodiscard]] inline FifoHeldObservation observeFifoHeldSource(
            double rawIntervalSeconds,
            std::optional<Clock::duration> outputQueueWait,
            Clock::duration integerCapWait,
            std::optional<Clock::duration> renderFenceWait,
            std::optional<double> applicationLayerShare,
            bool orderedFifoHandoff,
            double desiredOutputsPerRealFrame,
            size_t maximumGeneratedFrameCount);
        inline void advanceEfficiencyProbe(TimePoint now, double baseFps,
            double rawIntervalSeconds, double headroomSourceCapFps,
            std::optional<size_t> heldHandoffLimit);
        [[nodiscard]] inline size_t selectGeneratedFrameCount(
            double desiredOutputsPerRealFrame,
            double rawIntervalSeconds,
            size_t maximumGeneratedFrameCount);
        [[nodiscard]] inline PlanningStageResult advanceNativeCadenceProbe(
            TimePoint now, double baseFps, double instantaneousBaseFps,
            double desiredOutputsPerRealFrame,
            size_t maximumGeneratedFrameCount,
            size_t& generatedFrameCount,
            std::optional<TimePoint> queuedPresentationDeadline,
            std::optional<double> applicationLayerShare,
            double headroomSourceCapFps);
        [[nodiscard]] PlanningStageResult advanceSettledRungCheck(
            TimePoint now, double instantaneousBaseFps,
            size_t& generatedFrameCount);
        [[nodiscard]] bool fractionalHeldSourceProbeEnabled() const;
        [[nodiscard]] double fractionalHeldSourceConfirmFps(
            double baselineBaseFps) const;
        // The stricter threshold of a probe started only on a window whose
        // mean interval matches its single batch: native output must also
        // beat the held trade of real frames for output.
        [[nodiscard]] double fractionalHeldAverageConfirmFps(
            double baselineBaseFps, double outputsPerRealFrame) const;
        // Batch-timing locks of the last complete held-source window: the
        // MAKO prior-GPU-work gate, the previous-batch lock, the lock on a
        // batch two to four frames back, and the larger of the two shares.
        struct HeldBatchLocks {
            bool gpuIdle{false};
            bool previousBatch{false};
            bool laggedBatch{false};
            double share{0.0};
        };
        [[nodiscard]] bool queueProjectsNativeRecovery() const;
        [[nodiscard]] HeldBatchLocks heldBatchLocks() const;
        [[nodiscard]] inline bool advanceFractionalHeldSourceTrigger(
            TimePoint now, double headroomSourceCapFps);
        inline void advanceFractionalHeldLift(TimePoint now,
            FifoHeldObservation observation, double headroomSourceCapFps);
        inline void advanceSettledRungCost(TimePoint now,
            double rawIntervalSeconds);
        [[nodiscard]] double settledRungNativeConfirmFps(
            double settledBaseFps) const;
        [[nodiscard]] double fractionalHeldLiftOutputsPerRealFrame(
            double desiredOutputsPerRealFrame) const;
        void resetHeldSourceTiming(TimePoint now, std::string_view reason);
        void endFractionalHeldLift(TimePoint now, std::string_view operation,
            double measuredBaseFps, std::string_view reason);
        void setFractionalIntervalPlacement(bool active,
            std::string_view reason);
        void reportNativeCadenceProbe(TimePoint now,
            std::string_view operation, double measuredBaseFps);
        [[nodiscard]] inline bool advanceNearTargetNativePreference(
            TimePoint now, double baseFps, size_t configuredGenerationLimit);
        void suppressAutomaticBaseCap(size_t generationLimit,
            double baselineBaseFps, double currentBaseFps,
            std::string_view reason);
        void beginCadenceRefresh(TimePoint now, std::string_view reason);
        void scheduleRearm(TimePoint now, std::string_view reason,
            size_t fallbackLimit = 0, double baselineBaseFps = 0.0);
        // This larger multiplier-validation stage follows the same inline
        // contract as the per-present stages above.
        inline void updateGenerationLimit(TimePoint now, double baseFps,
            double rawIntervalSeconds);
        inline void advancePacedLoadValidation(TimePoint now,
            double rawIntervalSeconds,
            std::optional<size_t> orderedFifoGenerationLimit,
            std::optional<size_t> integerBaseCapGenerationLimit);
        void cancelPacedLoadValidation(std::string_view reason);
        [[nodiscard]] size_t configuredGenerationLimit() const;

        struct SchedulerState {
            struct HistoryWarmup {
                size_t remaining{0};
                bool recovery{false};
            } historyWarmup;

            struct Cadence {
                std::optional<TimePoint> lastRealFrame;
                double smoothedIntervalSeconds{0.0};
                size_t dropFrames{0};
                // Shadow estimate while a sustained drop is unconfirmed.
                // Read only when dropFrames is nonzero; a rejected candidate
                // must not discard the slower half of a bursty source stream.
                double pendingDropIntervalSeconds{0.0};
                // Ordered SDR keeps updating temporal history while native
                // frames are presented. Once a hard cadence stall has already
                // requested that refresh, do not restart the same warm-up on
                // every sub-10-FPS frame. Resume normal policy only after
                // several clearly viable intervals.
                bool sdrStallBypass{false};
                size_t sdrResumeFrames{0};
            } cadence;

            // Without a qualified constant cadence, the target clock can fill
            // ordered FIFO exactly at refresh, and Steady's automatic target/N
            // cap holds a source at its rung. A recovered source then waits on
            // MAKO, and its held rate keeps the higher rung. Whole windows of
            // measured queue and cap waits expose that hold. Fractional's
            // accepted 2x, with or without its VRR FIFO handoff, can hold the
            // source the same way.
            struct FifoHeldSource {
                double windowSeconds{0.0};
                double waitSeconds{0.0};
                double capWaitSeconds{0.0};
                double outputsPerRealFrame{0.0};
                size_t frames{0};
                bool handoffObserved{false};
                // Gamescope's ordered presents block each output until its
                // refresh, so a held source's interval equals the previous
                // batch's display time. Frames with a known previous batch,
                // and those whose interval matched it.
                size_t batchFrames{0};
                size_t batchLockedFrames{0};
                double renderFenceWaitSeconds{0.0};
                // Frames by the previous batch's output count (one to five
                // outputs).
                std::array<size_t, 5> batchSizeFrames{};
                // Frames whose interval lay within the lock tolerance of a
                // whole number of refresh periods.
                size_t quantizedFrames{0};
                // Frames whose presenting thread reported its share of the
                // interval inside MAKO's present and acquire calls, and those
                // that spent nearly all of it there.
                size_t layerFrames{0};
                size_t layerHeldFrames{0};
                double layerShareSum{0.0};
                // Outputs presented for the previous real frame, set by its
                // delivery report and consumed by the next observation.
                std::optional<size_t> previousBatchOutputs;
                // Outputs for the two, three and four real frames before this
                // one, 0 where unknown. A game that waits for an earlier
                // frame's display repeats the batch its lead behind; frames
                // whose interval matched each of those batches.
                std::array<size_t, 3> earlierBatchOutputs{};
                std::array<size_t, 3> laggedLockedFrames{};
                // Running sum of each interval's difference from its previous
                // batch's display time, its range and squared differences. A
                // display-held game's sum stays within its own frame-time
                // jitter, while a self-paced game's drifts like a random walk.
                double phaseSeconds{0.0};
                double phaseMinimumSeconds{0.0};
                double phaseMaximumSeconds{0.0};
                double phaseSquaredSeconds{0.0};
                // Last complete window.
                bool complete{false};
                bool capHeld{false};
                // Included Fractional's accepted-cadence FIFO handoff, which
                // only the native probe may release.
                bool handoff{false};
                double waitShare{0.0};
                double heldBaseFps{0.0};
                double unheldBaseFps{0.0};
                double meanOutputsPerRealFrame{0.0};
                // Share of the window's real frames paced exactly by the
                // previous batch; 0 without known refresh.
                double batchLockedShare{0.0};
                // The best such share for a batch two to four real frames
                // back; 0 without known refresh.
                double laggedLockedShare{0.0};
                // Share of the window spent waiting on MAKO's prior GPU
                // work: a saturated GPU, not MAKO's batches, then paces it.
                double renderFenceShare{0.0};
                // At least two batch sizes each paced a tenth of the
                // window's frames: a mixed cadence such as 80 + 40.
                bool mixedBatches{false};
                // A desktop game can wait for its earlier frame to reach
                // scanout, leaving no private acquire wait to measure.
                double desktopTwoXSeconds{0.0};
                // Direct queue waits have their own consecutive windows.
                // A completed source window or a successful native probe
                // can show room for a step while this timing history lasts.
                double desktopQueueSeconds{0.0};
                double fastestDesktopSourceFps{0.0};
                // Share of the window's frames that spent nearly all of their
                // interval inside MAKO's calls; 0 when most did not report.
                double layerHeldShare{0.0};
                // Mean share of each interval inside MAKO's calls, known only
                // when most of the window's frames reported it.
                std::optional<double> meanLayerShare;
                // Share of the window's frames on whole refresh periods; 0
                // without known refresh.
                double quantizedShare{0.0};
                // The window's intervals stayed in phase with their batches:
                // the running difference spanned at most a few times their
                // own deviation, or the interval tolerance. False without
                // known refresh or when most frames lacked a known batch.
                bool phaseLocked{false};

                void reset() { *this = {}; }
            } fifoHeldSource;

            struct DiagnosticThrottle {
                std::optional<TimePoint> lastPlanAt;
            } diagnosticThrottle;

            struct PacingWindow {
                struct Distribution {
                    static constexpr size_t histogramBinCount = 101;
                    static constexpr double histogramBinWidthMilliseconds = 1.0;

                    std::array<uint32_t, histogramBinCount> histogram{};
                    size_t samples{0};
                    double mean{0.0};
                    double squaredDeviation{0.0};

                    void record(const double milliseconds) {
                        const double bounded = std::max(0.0, milliseconds);
                        const size_t bin = std::min(
                            histogramBinCount - 1,
                            static_cast<size_t>(
                                bounded / histogramBinWidthMilliseconds
                            )
                        );
                        this->histogram[bin]++;
                        this->samples++;
                        const double delta = bounded - this->mean;
                        this->mean += delta / static_cast<double>(this->samples);
                        this->squaredDeviation +=
                            delta * (bounded - this->mean);
                    }

                    [[nodiscard]] double standardDeviation() const {
                        return this->samples > 1
                            ? std::sqrt(
                                std::max(0.0, this->squaredDeviation) /
                                static_cast<double>(this->samples)
                            )
                            : 0.0;
                    }

                    [[nodiscard]] double percentile(
                            const double quantile) const {
                        if (this->samples == 0)
                            return 0.0;
                        const size_t rank = static_cast<size_t>(std::ceil(
                            std::clamp(quantile, 0.0, 1.0) *
                            static_cast<double>(this->samples)
                        ));
                        size_t cumulative = 0;
                        for (size_t bin = 0;
                                bin < this->histogram.size(); ++bin) {
                            cumulative += this->histogram[bin];
                            if (cumulative >= std::max<size_t>(rank, 1)) {
                                return (static_cast<double>(bin) + 0.5) *
                                    histogramBinWidthMilliseconds;
                            }
                        }
                        return static_cast<double>(histogramBinCount) *
                            histogramBinWidthMilliseconds;
                    }

                    void reset() {
                        this->histogram.fill(0);
                        this->samples = 0;
                        this->mean = 0.0;
                        this->squaredDeviation = 0.0;
                    }
                } sourceIntervals, requestedIntervals;

                std::optional<size_t> previousGeneratedFrameCount;
                size_t generatedCountChanges{0};
                size_t phaseErrorSamples{0};
                double phaseErrorSquaredMilliseconds{0.0};
                double maximumAbsolutePhaseErrorMilliseconds{0.0};
                size_t frameSequence{0};
                std::optional<size_t> lastRecordedFrameSequence;
                std::optional<bool> recordedTargetClockActive;
                std::optional<bool> recordedStableCadence;
                std::optional<size_t> recordedGenerationLimit;
                std::optional<size_t> recordedTargetClockEpoch;

                void beginFrame() {
                    this->frameSequence++;
                }

                void record(const double rawIntervalSeconds,
                        const size_t generatedFrameCount,
                        const bool targetClockActive,
                        const double targetPhaseErrorOutputs,
                        const uint32_t targetFps,
                        const bool stableCadence,
                        const size_t generationLimit,
                        const size_t targetClockEpoch) {
                    const bool skippedPolicyFrame =
                        this->lastRecordedFrameSequence &&
                        this->frameSequence !=
                            *this->lastRecordedFrameSequence + 1;
                    const bool policyChanged =
                        (this->recordedTargetClockActive &&
                         *this->recordedTargetClockActive !=
                            targetClockActive) ||
                        (this->recordedStableCadence &&
                         *this->recordedStableCadence != stableCadence) ||
                        (this->recordedGenerationLimit &&
                         *this->recordedGenerationLimit != generationLimit) ||
                        (this->recordedTargetClockEpoch &&
                         *this->recordedTargetClockEpoch != targetClockEpoch);
                    if (skippedPolicyFrame || policyChanged) {
                        this->resetWindow();
                        this->previousGeneratedFrameCount.reset();
                    }
                    this->lastRecordedFrameSequence = this->frameSequence;
                    this->recordedTargetClockActive = targetClockActive;
                    this->recordedStableCadence = stableCadence;
                    this->recordedGenerationLimit = generationLimit;
                    this->recordedTargetClockEpoch = targetClockEpoch;

                    const double sourceIntervalMilliseconds =
                        rawIntervalSeconds * 1000.0;
                    this->sourceIntervals.record(sourceIntervalMilliseconds);
                    const size_t outputCount = generatedFrameCount + 1;
                    const double requestedIntervalMilliseconds =
                        sourceIntervalMilliseconds /
                        static_cast<double>(outputCount);
                    for (size_t output = 0; output < outputCount; ++output)
                        this->requestedIntervals.record(
                            requestedIntervalMilliseconds
                        );
                    if (this->previousGeneratedFrameCount &&
                            *this->previousGeneratedFrameCount !=
                                generatedFrameCount) {
                        this->generatedCountChanges++;
                    }
                    this->previousGeneratedFrameCount = generatedFrameCount;

                    if (!targetClockActive || targetFps == 0)
                        return;
                    const double phaseErrorMilliseconds =
                        targetPhaseErrorOutputs * 1000.0 /
                        static_cast<double>(targetFps);
                    this->phaseErrorSamples++;
                    this->phaseErrorSquaredMilliseconds +=
                        phaseErrorMilliseconds * phaseErrorMilliseconds;
                    this->maximumAbsolutePhaseErrorMilliseconds = std::max(
                        this->maximumAbsolutePhaseErrorMilliseconds,
                        std::abs(phaseErrorMilliseconds)
                    );
                }

                void resetWindow() {
                    this->sourceIntervals.reset();
                    this->requestedIntervals.reset();
                    this->generatedCountChanges = 0;
                    this->phaseErrorSamples = 0;
                    this->phaseErrorSquaredMilliseconds = 0.0;
                    this->maximumAbsolutePhaseErrorMilliseconds = 0.0;
                }

                void reset() {
                    this->resetWindow();
                    this->previousGeneratedFrameCount.reset();
                    this->frameSequence = 0;
                    this->lastRecordedFrameSequence.reset();
                    this->recordedTargetClockActive.reset();
                    this->recordedStableCadence.reset();
                    this->recordedGenerationLimit.reset();
                    this->recordedTargetClockEpoch.reset();
                }
            } pacingWindow;

            struct FastBurst {
                std::optional<TimePoint> startedAt;
                std::optional<TimePoint> lastDiagnosticAt;
                size_t frames{0};
                size_t framesSinceDiagnostic{0};
            } fastBurst;

            struct OutputPlanner {
                // Smoothed cadence owns the generated-work budget, preserving
                // the established long-term load envelope. Its one-time
                // half-output phase seed rounds prefix demand to the nearest
                // output instead of always trailing it. Raw cadence owns only
                // the bounded placement phase and may defer one
                // already-budgeted output from a clearly short interval.
                double budgetCreditOutputs{0.0};
                double targetPhaseErrorOutputs{0.0};
                bool deferredBudgetOutput{false};
                double deferredPlacementBenefit{0.0};
                double maximumBaselineSpacingOutputs{0.0};
                bool targetClockActive{false};
                size_t targetClockEpoch{0};
                size_t generationLimit{0};
                // A Gaming Mode source whose intervals land on whole refresh
                // periods, without MAKO holding it, takes one output per
                // refresh it spans: each generated frame then fills a long
                // interval instead of a short one. Set by the held-source
                // stage; a target-clock reset keeps it.
                bool intervalPlacement{false};

                void resetTargetClock() {
                    if (this->budgetCreditOutputs != 0.0 ||
                            this->targetPhaseErrorOutputs != 0.0 ||
                            this->deferredBudgetOutput ||
                            this->deferredPlacementBenefit != 0.0 ||
                            this->maximumBaselineSpacingOutputs != 0.0 ||
                            this->targetClockActive) {
                        this->targetClockEpoch++;
                    }
                    this->budgetCreditOutputs = 0.0;
                    this->targetPhaseErrorOutputs = 0.0;
                    this->deferredBudgetOutput = false;
                    this->deferredPlacementBenefit = 0.0;
                    this->maximumBaselineSpacingOutputs = 0.0;
                    this->targetClockActive = false;
                }
            } outputPlanner;

            struct NativeCadenceProbe {
                std::optional<TimePoint> nextAt;
                std::optional<TimePoint> drainUntil;
                std::optional<TimePoint> startedAt;
                bool active{false};
                bool qualifyingNearTarget{false};
                // Started by Fractional held-source evidence, not by Dynamic
                // Cadence Recovery; a rejection backs off that trigger.
                bool fifoHeldSource{false};
                double baselineBaseFps{0.0};
                double minimumMeasuredBaseFps{0.0};
                size_t confirmedSamples{0};
                // Held probes: source time of the confirmations after the
                // first three, which a game's queued frames can supply.
                double confirmedTailSeconds{0.0};
                // Held probes without a known queued deadline: intervals that
                // may still fall short while outputs queued before the probe
                // pace a display-paced source.
                size_t unmeasuredDrainFrames{0};
                // Started on display-paced evidence, with or without a queued
                // deadline: such a source waits for display itself, so a
                // limiter that fell behind can confirm at the display rate.
                // Confirmations on one refresh period, and the source time of
                // all of them.
                bool displayPaced{false};
                size_t refreshPinnedConfirmations{0};
                double confirmedSeconds{0.0};
                // A held probe started only on a window's mean batch timing
                // confirms this stricter rate instead; zero otherwise.
                double averageConfirmFps{0.0};
                // Started by the settled first-rung cost check: native output
                // is judged on its mean rate over the check's frames, leaving
                // out its longest interval, after a short drain.
                bool settledCost{false};
                double settledLongestSeconds{0.0};
                size_t nativeFrames{0};
                std::string_view reason;
                std::optional<double> reasonLayerShare;
                // Application time inside MAKO since the probe was scheduled.
                double maximumLayerShare{0.0};
                size_t layerShareSamples{0};
                bool layerShareUnknown{false};
                size_t cappedFrames{0};
                size_t heldFrames{0};
                bool heldTriggerArmed{false};
                // Disarmed by a rise during the current capped period.
                bool heldTriggerSpent{false};
                double heldTriggerBaseFps{0.0};
                size_t skippedProbes{0};

                void resetLayerShareWindow() {
                    this->maximumLayerShare = 0.0;
                    this->layerShareSamples = 0;
                    this->layerShareUnknown = false;
                }

                // Clears one probe's measurement, keeping its schedule,
                // trigger and near-target state. A rejected or confirmed
                // probe and a new one all start from here.
                void resetMeasurement() {
                    this->startedAt.reset();
                    this->baselineBaseFps = 0.0;
                    this->minimumMeasuredBaseFps = 0.0;
                    this->confirmedSamples = 0;
                    this->confirmedTailSeconds = 0.0;
                    this->unmeasuredDrainFrames = 0;
                    this->displayPaced = false;
                    this->refreshPinnedConfirmations = 0;
                    this->confirmedSeconds = 0.0;
                    this->averageConfirmFps = 0.0;
                    this->settledCost = false;
                    this->settledLongestSeconds = 0.0;
                    this->nativeFrames = 0;
                    this->resetLayerShareWindow();
                }

                void reset() {
                    this->nextAt.reset();
                    this->drainUntil.reset();
                    this->active = false;
                    this->qualifyingNearTarget = false;
                    this->fifoHeldSource = false;
                    this->resetMeasurement();
                    this->reason = {};
                    this->reasonLayerShare.reset();
                    this->cappedFrames = 0;
                    this->heldFrames = 0;
                    this->heldTriggerArmed = false;
                    this->heldTriggerSpent = false;
                    this->heldTriggerBaseFps = 0.0;
                    this->skippedProbes = 0;
                }
            } nativeCadenceProbe;

            // Fractional's 2x or lighter plan can fill ordered FIFO exactly
            // at refresh, and Smooth Cadence can accept that 2x. A source
            // that recovers then stays at its old rate. Sustained held
            // windows start the native cadence probe without Dynamic Cadence
            // Recovery's timer; a rejected probe keeps its retry deadline and
            // consecutive rejections through timing resets.
            struct FractionalHeldProbe {
                std::optional<TimePoint> heldSince;
                // Sustained windows without any hold clear old rejections:
                // the scene changed since they were measured.
                std::optional<TimePoint> freeSince;
                std::optional<TimePoint> retryAt;
                size_t consecutiveRejections{0};
                // Held rate of the last rejected batch-locked probe. A free
                // scene within 15% of it and below that probe's threshold,
                // such as a game at its cap, has not changed what a probe
                // would measure.
                double rejectedBaseFps{0.0};
                // The window that started the probe followed MAKO's batches,
                // rather than only waiting in its queue.
                bool batchLocked{false};
                // The window that started the probe followed MAKO's batches
                // while its presenting thread barely entered MAKO: the game
                // waits for display itself, so outputs MAKO queued before the
                // probe can still pace its next intervals.
                bool displayPaced{false};
                // Only the window's mean interval matched its single batch,
                // whose output count is kept for the stricter confirmation.
                // Those probes back off separately, so one rejected in a
                // heavy scene never delays a probe on interval evidence.
                bool averageLocked{false};
                double averageOutputsPerRealFrame{0.0};
                std::optional<TimePoint> averageRetryAt;
                size_t averageRejections{0};
                // Highest native rate a first generated rung started from.
                // Mean batch timing counts only for a game that has shown it
                // can render faster than its probe's stricter confirmation.
                double provenNativeBaseFps{0.0};
                // When the last held probe recovered native output, and
                // recoveries that Smooth Cadence locked again soon after.
                std::optional<TimePoint> recoveredAt;
                size_t relocks{0};
            } fractionalHeldProbe;

            struct SettledRungCost {
                // Native rate Fractional Automatic's first generated rung was
                // accepted against, or that a held-source probe last proved;
                // zero when no watch is armed.
                double nativeBaseFps{0.0};
                std::optional<TimePoint> settlesAt;
                double windowSeconds{0.0};
                size_t windowFrames{0};
                size_t unpaidWindows{0};
                // Paid time since the last unpaid window and the settled
                // fallbacks since, which lengthen each native cooldown.
                double paidSeconds{0.0};
                size_t fallbacks{0};
                // An unpaid settled rung asks the native probe to measure
                // native output before it falls back: a heavier scene, not
                // the rung, may have cost the real frames.
                bool checkRequested{false};
                double settledBaseFps{0.0};
                // Checks this armed comparison kept the rung; each doubles the
                // wait before the next one.
                size_t retainedChecks{0};

                void arm(const double native, const TimePoint settles) {
                    this->retainedChecks = 0;
                    this->retain(native, settles);
                }
                void retain(const double native, const TimePoint settles) {
                    this->nativeBaseFps = native;
                    this->settlesAt = settles;
                    this->windowSeconds = 0.0;
                    this->windowFrames = 0;
                    this->unpaidWindows = 0;
                    this->checkRequested = false;
                    this->settledBaseFps = 0.0;
                }
                void disarm() {
                    this->arm(0.0, {});
                    this->settlesAt.reset();
                }
            } settledRungCost;

            // MAKO's batches can hold a mixed Fractional plan or a desktop
            // 2x cadence. Each step raises the planned real rate until the
            // game stops following. A failed step delays the next attempt.
            struct FractionalHeldLift {
                // Planned real rate; zero when no lift is active.
                double offerFps{0.0};
                // Measured rate when the current step began.
                double baselineFps{0.0};
                // Batch-locked steps judge each interval against its batch;
                // other steps judge the rate the game reaches after a
                // queued burst.
                bool batchLockedStep{false};
                // With a lag lock or desktop 2x hold the game can wait on an
                // earlier batch. Offer the next step while its rate follows
                // even once the original lock disappears.
                bool laggedChain{false};
                // A native probe would interrupt this queue-backed step.
                bool desktopQueueChain{false};
                size_t shortfalls{0};
                size_t stepFrames{0};
                size_t rateFrames{0};
                double rateSeconds{0.0};
                std::optional<TimePoint> retryAt;
                size_t consecutiveFailures{0};
                // Sustained unheld windows clear the back-off: the source
                // reached its own rate, so a later hold is a new scene.
                std::optional<TimePoint> freeSince;

                void clearOffer() {
                    this->offerFps = 0.0;
                    this->baselineFps = 0.0;
                    this->batchLockedStep = false;
                    this->laggedChain = false;
                    this->desktopQueueChain = false;
                    this->shortfalls = 0;
                    this->stepFrames = 0;
                    this->rateFrames = 0;
                    this->rateSeconds = 0.0;
                }
            } fractionalHeldLift;

            struct NearTargetNativePreference {
                bool active{false};
                std::optional<bool> candidateActive;
                Clock::duration candidateEvidence{};
                std::optional<TimePoint> lastEvaluationAt;
                // A qualified exit that waits for presentation's lead.
                std::optional<TimePoint> exitHeldSince;
                // Only confirmed Dynamic Cadence Recovery owns this native
                // measurement. Count every source interval, including bursts,
                // so queue turnover cannot bias it toward the slower frames.
                double nativeSampleSeconds{0.0};
                size_t nativeSampleFrames{0};
                std::optional<double> nativeBaseFps;

                void resetNativeSample() {
                    this->nativeSampleSeconds = 0.0;
                    this->nativeSampleFrames = 0;
                    this->nativeBaseFps.reset();
                }

                void resetCandidate() {
                    this->candidateActive.reset();
                    this->candidateEvidence = Clock::duration{};
                    this->lastEvaluationAt.reset();
                    this->exitHeldSince.reset();
                }

                void reset() {
                    this->active = false;
                    this->resetCandidate();
                    this->resetNativeSample();
                }
            } nearTargetNativePreference;

            struct Stabilization {
                std::optional<TimePoint> until;
            } stabilization;

            struct Ramp {
                // Recent trials use their adjacent baseline. A later applied
                // pacing owner obtains a fresh baseline through EfficiencyProbe.
                struct PacedLoad {
                    std::optional<TimePoint> until;
                    std::optional<TimePoint> settlingUntil;
                    size_t testedLimit{0};
                    size_t previousLimit{0};
                    double baselineBaseFps{0.0};
                    size_t previousFailures{0};
                    bool fifo{false};
                    bool refreshBaseline{false};
                    bool lowerLoadProbe{false};
                    bool discardTurnoverInterval{false};
                    double pacedBaseFps{0.0};
                    double pacedOutputFps{0.0};
                    bool deliveryObserved{false};
                    size_t deliveredOutputs{0};
                    double sampleSeconds{0.0};
                    size_t sampleFrames{0};
                    size_t sampleOutputs{0};
                    double windowSeconds{0.0};
                    size_t windowFrames{0};
                    double minimumWindowFps{0.0};
                    double maximumWindowFps{0.0};

                    void reset() { *this = {}; }
                    void resetSamples() {
                        this->discardTurnoverInterval = false;
                        this->deliveryObserved = false;
                        this->deliveredOutputs = 0;
                        this->sampleSeconds = 0.0;
                        this->sampleFrames = 0;
                        this->sampleOutputs = 0;
                        this->windowSeconds = 0.0;
                        this->windowFrames = 0;
                        this->minimumWindowFps = 0.0;
                        this->maximumWindowFps = 0.0;
                    }
                } pacedLoad;
                std::optional<size_t> observedPacingLimit;
                bool observedPacingFifo{false};
                // A planned probe return belongs to the observed pacing
                // lifetime until its workload/owner changes, not a timeout.
                bool pacingResumePending{false};
                void resetPacingObservation() {
                    this->observedPacingLimit.reset();
                    this->pacingResumePending = false;
                }
                std::optional<size_t> pacedLoadRollbackLimit;
                // Higher promotions and stale-baseline replacement require
                // a continuous, delivered sample of the current lower load.
                struct LowerLoadSample {
                    std::optional<TimePoint> since;
                    double minimumBaseFps{0.0};
                    double maximumBaseFps{0.0};
                    double intervalSecondsSum{0.0};
                    size_t frames{0};
                    bool deliveryObserved{false};

                    void reset() { *this = {}; }
                } lowerLoadSample;
                std::optional<TimePoint> nextAt;
                std::optional<TimePoint> evaluationAt;
                std::optional<TimePoint> targetDeficitSince;
                std::optional<TimePoint> targetConstraintSince;
                bool targetConstraintReported{false};
                GeneratedDeliveryWindow delivery;
                size_t previousLimit{0};
                double targetSampleSeconds{0.0};
                TimePoint targetSampleStartsAt{};
                size_t targetSampleFrames{0};
                size_t targetDeliveryReports{0};
                size_t targetTrialFrames{0};
                size_t targetGeneratedBeforeSample{0};
                bool targetSampleComplete{false};
                double baselineBaseFps{0.0};
                size_t lastFailedLimit{0};
                size_t consecutiveFailures{0};
                double failedBaselineBaseFps{0.0};
            } ramp;

            struct Rearm {
                bool required{false};
                std::optional<TimePoint> notBefore;
                std::optional<TimePoint> stableSince;
                std::string reason;
                double baselineBaseFps{0.0};
                size_t fallbackLimit{0};
                size_t consecutiveProbeFailures{0};
            } rearm;

            struct StableCadence {
                struct Candidate {
                    std::optional<size_t> limit;
                    std::optional<TimePoint> since;
                    // Start of the current dip below this candidate's floor.
                    std::optional<TimePoint> mismatchSince;
                    double minimumBaseFps{0.0};
                    double maximumBaseFps{0.0};
                    bool convergenceProbe{false};

                    void reset() {
                        this->limit.reset();
                        this->since.reset();
                        this->mismatchSince.reset();
                        this->minimumBaseFps = 0.0;
                        this->maximumBaseFps = 0.0;
                        this->convergenceProbe = false;
                    }
                } candidate;

                std::optional<size_t> limit;
                std::optional<TimePoint> evaluationAt;
                std::optional<TimePoint> outsideRangeSince;
                std::optional<TimePoint> retryAt;
                double baselineBaseFps{0.0};
                // Raw source intervals measured during the evaluation, and
                // the longest, which may be one hitch left out of the rate.
                double evaluationSeconds{0.0};
                size_t evaluationFrames{0};
                double evaluationLongestSeconds{0.0};
                GeneratedDeliveryWindow delivery;
                bool convergenceProbe{false};
                bool convergedTwoX{false};
            } stableCadence;

            struct EfficiencyProbe {
                std::optional<TimePoint> headroomRequestUntil;
                size_t headroomTestLimit{};
                std::optional<TimePoint> eligibleSince;
                // Start of the current shortfall below the trial's entry floor.
                std::optional<TimePoint> belowTargetSince;
                std::optional<TimePoint> evaluationAt;
                // A rejected lower load remains rejected through cadence
                // interruptions, independently of experiments at other rungs.
                std::array<std::optional<TimePoint>,
                    GeneratedFramePlan::capacity> retryAt{};
                // Consecutive rejections at each tested rung since its last
                // acceptance; each lengthens the next retry by one step.
                std::array<size_t, GeneratedFramePlan::capacity> rejections{};
                // Start of the latest held-source trial at each tested rung.
                std::array<std::optional<TimePoint>,
                    GeneratedFramePlan::capacity> heldTrialAt{};
                GeneratedDeliveryWindow delivery;
                size_t testedLimit{0};
                double baselineBaseFps{0.0};
                bool settlingGraceUsed{false};
                // A promising endpoint must survive a continuous delivered
                // sample before replacing the retained higher workload.
                bool sampling{false};
                bool sampleComplete{true};
                bool deliveryObserved{false};
                double sampleSeconds{0.0};
                size_t sampleFrames{0};
                // The sample's final half-second, where a workload that only
                // looked fast while queued work drained settles.
                double finalSampleSeconds{0.0};
                size_t finalSampleFrames{0};
                // Longest sampled intervals, each possibly one hitch.
                double sampleLongestSeconds{0.0};
                double finalSampleLongestSeconds{0.0};
                // A held target-clock trial remeasures the source. It never
                // qualifies a constant cadence; Smooth Cadence may do so later.
                bool fifoHeldSource{false};
                // A failed unheld trial may be retried once if the queue
                // subsequently starts holding a qualified Fractional cadence.
                size_t retryOnHoldLimit{0};
                bool fractionalHold{false};
                // Confirm a partial recovery on the ordinary target clock.
                // Retain the accepted constant cadence for immediate rollback.
                bool mixedSample{false};
                size_t mixedRequested{0};
                size_t mixedOutputs{0};
                size_t finalMixedOutputs{0};

                void recordSampleDelivery(const GeneratedFrameDelivery delivery) {
                    if (!this->sampling)
                        return;
                    const size_t expected = this->mixedSample
                        ? this->mixedRequested : this->testedLimit;
                    this->sampleComplete = this->sampleComplete &&
                        !this->deliveryObserved &&
                        delivery.requested == expected &&
                        delivery.acceptedForPresentation == expected;
                    this->deliveryObserved = true;
                }

                void resetEvaluation() {
                    this->eligibleSince.reset();
                    this->belowTargetSince.reset();
                    this->evaluationAt.reset();
                    this->delivery.reset();
                    this->testedLimit = 0;
                    this->baselineBaseFps = 0.0;
                    this->settlingGraceUsed = false;
                    this->fifoHeldSource = false;
                    this->fractionalHold = false;
                    this->resetSample();
                }

                void resetSample() {
                    this->mixedSample = false;
                    this->mixedRequested = 0;
                    this->mixedOutputs = 0;
                    this->finalMixedOutputs = 0;
                    this->sampling = false;
                    this->sampleComplete = true;
                    this->deliveryObserved = false;
                    this->sampleSeconds = 0.0;
                    this->sampleFrames = 0;
                    this->finalSampleSeconds = 0.0;
                    this->finalSampleFrames = 0;
                    this->sampleLongestSeconds = 0.0;
                    this->finalSampleLongestSeconds = 0.0;
                }

                void reset() {
                    this->resetEvaluation();
                    this->headroomRequestUntil.reset();
                    this->retryOnHoldLimit = 0;
                    this->retryAt.fill(std::nullopt);
                    this->rejections.fill(0);
                    this->heldTrialAt.fill(std::nullopt);
                }
            } efficiencyProbe;

            struct Rescue {
                // A stable-cadence exit can precede the actual collapse.
                // Retain its proof briefly, without probing every heavy scene.
                std::optional<TimePoint> watchUntil;
                std::optional<TimePoint> until;
                std::optional<TimePoint> verificationUntil;
                std::optional<TimePoint> cooldownUntil;
                size_t previousLimit{0};
                double baselineBaseFps{0.0};
                double collapsedBaseFps{0.0};
                size_t pendingGeneratedFrames{0};
                size_t deliveredGeneratedFrames{0};
                bool deliveryHealthy{true};
                double sampleSeconds{0.0};
                size_t sampleFrames{0};
                bool skipNextSample{true};

                void resetSamples(const bool skipFirst = true) {
                    this->sampleSeconds = 0.0;
                    this->sampleFrames = 0;
                    this->skipNextSample = skipFirst;
                }

                void observe(const double intervalSeconds) {
                    if (this->skipNextSample) {
                        this->skipNextSample = false;
                        return;
                    }
                    this->sampleSeconds += intervalSeconds;
                    this->sampleFrames++;
                }

                [[nodiscard]] double measuredBaseFps() const {
                    return this->sampleSeconds > 0.0
                        ? static_cast<double>(this->sampleFrames) /
                            this->sampleSeconds
                        : 0.0;
                }

                void resetAttempt() {
                    this->watchUntil.reset();
                    this->until.reset();
                    this->verificationUntil.reset();
                    this->previousLimit = 0;
                    this->baselineBaseFps = 0.0;
                    this->collapsedBaseFps = 0.0;
                    this->pendingGeneratedFrames = 0;
                    this->deliveredGeneratedFrames = 0;
                    this->deliveryHealthy = true;
                    this->resetSamples();
                }
            } rescue;

            struct AutomaticBaseCap {
                bool suppressed{false};
            } automaticBaseCap;

            struct AcceptedLoadBaseline {
                size_t generationLimit{0};
                double baseFps{0.0};
            } acceptedLoadBaseline;

            struct DiscontinuityRecovery {
                std::optional<TimePoint> deadline;
                std::optional<TimePoint> stableSince;
                size_t generationLimit{0};
                size_t fallbackGenerationLimit{0};
                double baselineBaseFps{0.0};
                bool softRecoveryAttempted{false};

                void reset() {
                    this->deadline.reset();
                    this->stableSince.reset();
                    this->generationLimit = 0;
                    this->fallbackGenerationLimit = 0;
                    this->baselineBaseFps = 0.0;
                    this->softRecoveryAttempted = false;
                }
            } discontinuityRecovery;

            struct MenuReturnLoadGuard {
                bool active{false};
                size_t provenGenerationLimit{0};
                double baselineBaseFps{0.0};

                void reset() {
                    this->active = false;
                    this->provenGenerationLimit = 0;
                    this->baselineBaseFps = 0.0;
                }
            } menuReturnLoadGuard;

            // Reported by presentation before each plan; see
            // observeGeneratedLeadReady().
            std::optional<bool> generatedLeadReady;
        };

        AdaptiveSchedulerConfig config;
        AdaptiveSchedulerDiagnostics* diagnostics;
        bool diagnosticsActive;
        SchedulerState state;
    };

}

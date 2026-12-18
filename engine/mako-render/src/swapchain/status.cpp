/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "../anti_lag.hpp"
#include "swapchain/swapchain.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include <vulkan/vulkan_core.h>

using namespace mako;
using namespace mako::layer;

Swapchain::LiveStatusFacts Swapchain::liveStatusFacts() const {
    LiveStatusFacts facts;
    facts.generationStopped = this->recoveryState.lostBackendStopped;
    facts.frameGenerationActive = effectiveFrameGenerationEnabled(
        this->profile, this->gamescopeRefreshHz
    ) && !this->destinationImages.empty() && !facts.generationStopped;
    if (this->info.variableSurface &&
            this->info.gamescopePresentationTarget &&
            this->info.applicationExtent.width > 0 &&
            this->info.applicationExtent.height > 0) {
        facts.nonSupersamplingFactorCeiling = std::clamp(
            std::min(
                static_cast<double>(
                    this->info.gamescopePresentationTarget->width
                ) / this->info.applicationExtent.width,
                static_cast<double>(
                    this->info.gamescopePresentationTarget->height
                ) / this->info.applicationExtent.height
            ),
            static_cast<double>(ls::GameConfLimits::minimumScalingFactor),
            static_cast<double>(ls::GameConfLimits::maximumScalingFactor)
        );
    }
    facts.effectiveSpatialFactor =
        this->info.applicationExtent.width > 0 &&
            this->info.applicationExtent.height > 0
        ? std::min(
            static_cast<double>(this->info.extent.width) /
                this->info.applicationExtent.width,
            static_cast<double>(this->info.extent.height) /
                this->info.applicationExtent.height
        )
        : 1.0;
    // A queued one-shot recreation applies the multiplier within a second; name it only while it still waits.
    facts.frameGenerationPolicyPending = this->liveProfileResourceRecreation.armed()
        ? std::nullopt
        : pendingFrameGenerationPolicy(
            this->runtimeStatusState.requestedProfile, this->profile,
            this->runtimeStatusState.swapchainRecreationPending || this->runtimeStatusState.processRestartPending);
    facts.supersamplingActive = this->spatialScaler &&
        this->profile.scaling_supersampling &&
        this->info.gamescopePresentationTarget &&
        (this->info.extent.width >
            this->info.gamescopePresentationTarget->width ||
         this->info.extent.height >
            this->info.gamescopePresentationTarget->height);
    const auto& requestedSpatialProfile =
        this->runtimeStatusState.requestedProfile;
    const bool scalingRequested = requestedSpatialProfile.scaling_enabled;
    facts.spatialInactiveReason =
        spatialScalingRuntimeInactiveReason(
            this->spatialScaler.has_value(),
            scalingRequested,
            requestedSpatialProfile.scaling_factor,
            this->info.spatialScalingInactiveReason
        );
    constexpr double factorComparisonTolerance = 0.005;
    facts.displayCeilingOwnsConstraint =
        !requestedSpatialProfile.scaling_supersampling &&
        facts.nonSupersamplingFactorCeiling &&
        requestedSpatialProfile.scaling_factor >
            *facts.nonSupersamplingFactorCeiling + factorComparisonTolerance;
    facts.memoryConstraintApplies = this->spatialScaler &&
        scalingRequested &&
        this->info.spatialScalingMemoryConstrained &&
        requestedSpatialProfile.scaling_factor >
            facts.effectiveSpatialFactor + factorComparisonTolerance &&
        !facts.displayCeilingOwnsConstraint;
    return facts;
}

void Swapchain::publishRuntimeStatus(const std::string_view reason) noexcept {
    const auto frameGenerationPhase = this->frameGenerationTransition.phase();
    const auto spatialPhase = this->spatialTransition.phase();
    const auto eitherPhase = [&](const PrivateResourceTransitionPhase phase) {
        return frameGenerationPhase == phase || spatialPhase == phase;
    };

    const bool generationStopped = this->recoveryState.lostBackendStopped;
    const auto& state = this->runtimeStatusState;
    const bool generationRequested = state.requestedProfile.frame_generation_provisioned &&
        state.requestedProfile.frame_generation_enabled;
    const auto& error = generationRequested && !state.error ? state.backendInitializationError : state.error;
    RuntimeApplicationPhase phase = RuntimeApplicationPhase::Active;
    if (error || generationStopped ||
            eitherPhase(PrivateResourceTransitionPhase::Failed)) {
        phase = RuntimeApplicationPhase::Failed;
    } else if (this->runtimeStatusState.processRestartPending) {
        phase = RuntimeApplicationPhase::ProcessRestart;
    } else if (this->runtimeStatusState.swapchainRecreationPending) {
        phase = RuntimeApplicationPhase::SwapchainRecreation;
    } else if (eitherPhase(PrivateResourceTransitionPhase::Draining)) {
        phase = RuntimeApplicationPhase::Draining;
    } else if (eitherPhase(PrivateResourceTransitionPhase::Preparing)) {
        phase = RuntimeApplicationPhase::Preparing;
    } else if (eitherPhase(PrivateResourceTransitionPhase::Debouncing)) {
        phase = RuntimeApplicationPhase::Debouncing;
    }

    const auto facts = this->liveStatusFacts();
    const auto& policyPending = facts.frameGenerationPolicyPending;
    RuntimeStatusRecord record{
        .phase = phase,
        .reason = std::string(reason),
        .stateRevision = this->runtimeStatusState.stateRevision,
        .requestedProfile = this->runtimeStatusState.requestedProfile,
        .appliedProfile = this->profile,
        .appliedGeneratedCapacity = this->destinationImages.size(),
        .frameGenerationActive = facts.frameGenerationActive,
        // Only a profile that asked for Frame Generation needs the reason.
        .frameGenerationUnavailableReason =
            this->info.frameGenerationSurfaceUnavailable &&
                this->runtimeStatusState.requestedProfile.frame_generation_provisioned
                ? std::optional<std::string_view>{"offscreen-x11-window"}
                : std::nullopt,
        .gpuHeadroomState = this->gpuHeadroomResult.state,
        // Publish only a plausible rate; MAKO Decky reads anything else as unknown.
        .displayRefreshHz = [&]() -> std::optional<uint32_t> {
            const auto refreshHz = this->displayTargetRefreshHz();
            return refreshHz && *refreshHz >= 1 && *refreshHz <= 1000 ? refreshHz : std::nullopt;
        }(),
        .partitionedOutputLimitFps = this->partitionedOutputLimitFps,
        .frameGenerationPrivatePending =
            this->frameGenerationTransition.pendingRequest(),
        .spatialPrivatePending = this->spatialTransition.pendingRequest(),
        .swapchainRecreationPending =
            this->runtimeStatusState.swapchainRecreationPending,
        .processRestartPending =
            this->runtimeStatusState.processRestartPending,
        .pendingFrameGenerationMultiplier =
            policyPending ? std::optional{policyPending->multiplier} : std::nullopt,
        .pendingFrameGenerationAdaptive = policyPending && policyPending->adaptive,
        .pendingFrameGenerationPartitionedRealFps = policyPending ? policyPending->partitionedRealFps : 0,
        .spatialScalingActive = this->spatialScaler.has_value(),
        .spatialScalingActivationSupported =
            this->info.spatialScalingActivationSupported,
        .spatialScalingInactiveReason =
            facts.spatialInactiveReason
                ? std::optional<std::string>{facts.spatialInactiveReason}
                : std::nullopt,
        .spatialScalingConstraintReason =
            facts.memoryConstraintApplies
            ? std::optional<std::string>{
                spatialScalingInactiveReasonName(
                    SpatialScalingInactiveReason::
                        VariableSurfaceMemoryBudget
                )
            }
            : std::nullopt,
        .spatialSourceWidth = this->info.applicationExtent.width,
        .spatialSourceHeight = this->info.applicationExtent.height,
        .spatialPresentationWidth = this->info.extent.width,
        .spatialPresentationHeight = this->info.extent.height,
        .gamescopeTargetWidth = this->info.gamescopePresentationTarget
            ? this->info.gamescopePresentationTarget->width : 0,
        .gamescopeTargetHeight = this->info.gamescopePresentationTarget
            ? this->info.gamescopePresentationTarget->height : 0,
        .spatialRequestedMethod = this->spatialScaler
            ? this->spatialScaler->requestedMethod()
            : ls::effectiveScalingMethod(this->profile),
        .spatialActiveMethod = this->spatialScaler
            ? this->spatialScaler->activeMethod()
            : ls::ScalingMethod::Native,
        .spatialEffectiveFactor = facts.effectiveSpatialFactor,
        .spatialPipeline = this->spatialScaler
            ? spatialFramePipelinePlacementName(
                this->spatialFramePipelinePlacement
            )
            : "inactive",
        .spatialSupersamplingActive = facts.supersamplingActive,
        .spatialFallbackReason = this->spatialScaler &&
                !this->spatialScaler->fallbackReason().empty()
            ? std::optional<std::string>{
                this->spatialScaler->fallbackReason()
            }
            : std::nullopt,
        .spatialAntiAliasingActive = this->spatialScaler &&
            this->spatialScaler->antiAliasingActive(),
        .spatialAntiAliasingInactiveReason = this->spatialScaler &&
                !this->spatialScaler->antiAliasingInactiveReason().empty()
            ? std::optional<std::string>{
                this->spatialScaler->antiAliasingInactiveReason()
            }
            : std::nullopt,
        .nonSupersamplingFactorCeiling =
            facts.nonSupersamplingFactorCeiling,
        .error = generationStopped && !error
            ? std::optional<std::string>{
                "Frame generation stopped after repeated failures; "
                "restart the game"
            }
            : error,
    };
    if (state.backendInitializationError)
        record.clearAppliedFrameGenerationBackend();
    this->runtimeStatusPublisher.publish(record);
}

namespace {
    OverlayAdaptiveActivity overlayActivity(const AdaptiveSchedulerSnapshot& snapshot) noexcept {
        if (snapshot.discontinuityRecoveryActive)
            return OverlayAdaptiveActivity::Recovering;
        if (snapshot.nativeCadenceProbeActive)
            return OverlayAdaptiveActivity::NativeCheck;
        if (snapshot.rampEvaluationActive)
            return OverlayAdaptiveActivity::Testing;
        switch (snapshot.phase) {
            case AdaptiveSchedulerPhase::Uninitialized: return OverlayAdaptiveActivity::Starting;
            case AdaptiveSchedulerPhase::HistoryWarmup: return OverlayAdaptiveActivity::WarmingUp;
            case AdaptiveSchedulerPhase::Stabilizing: return OverlayAdaptiveActivity::Settling;
            case AdaptiveSchedulerPhase::DiscontinuityRecovery: return OverlayAdaptiveActivity::Recovering;
            case AdaptiveSchedulerPhase::RescueMeasurement: return OverlayAdaptiveActivity::Measuring;
            case AdaptiveSchedulerPhase::RearmCooldown: return OverlayAdaptiveActivity::CoolingDown;
            case AdaptiveSchedulerPhase::RampEvaluation: return OverlayAdaptiveActivity::Testing;
            case AdaptiveSchedulerPhase::StableCadence: return OverlayAdaptiveActivity::EvenCadence;
            case AdaptiveSchedulerPhase::Active: return OverlayAdaptiveActivity::Active;
            case AdaptiveSchedulerPhase::NativeCadenceProbe: return OverlayAdaptiveActivity::NativeCheck;
            case AdaptiveSchedulerPhase::NearTargetNative: return OverlayAdaptiveActivity::Native;
        }
        return OverlayAdaptiveActivity::Active;
    }
}

PerformanceOverlayStatus Swapchain::performanceOverlayStatus() const {
    // Share Decky Live Status's facts so the two never disagree.
    const auto facts = this->liveStatusFacts();
    const bool effectiveGeneration = effectiveFrameGenerationEnabled(
        this->profile, this->gamescopeRefreshHz);
    std::optional<std::string_view> unavailable;
    if (this->info.frameGenerationSurfaceUnavailable)
        unavailable = "offscreen window";
    else if (facts.generationStopped)
        unavailable = "stopped after repeated failures";
    else if (!this->colorPipeline.generationSupported)
        unavailable = "unsupported colour format";
    else if (this->profile.frame_generation_provisioned && !this->instance)
        unavailable = "backend not loaded";
    const auto& requested = this->runtimeStatusState.requestedProfile;
    // The saved model differs from the running one either because it could
    // not start (fallback) or because the backend changes only at restart.
    // After a fallback the profile keeps the saved LSFG model, so another LSFG
    // model chosen since then is pending; the one that failed is not.
    std::optional<ls::FrameGenerationModel> modelPending;
    const bool savedModelFellBack = this->frameGenerationModelFallbackFrom &&
        requested.frame_generation_model == *this->frameGenerationModelFallbackFrom &&
        requested.lsfg_model == this->profile.lsfg_model;
    if (!ls::sameFrameGenerationModelChoice(requested, this->profile) && !savedModelFellBack)
        modelPending = requested.frame_generation_model;
    const auto& policyPending = facts.frameGenerationPolicyPending;
    const auto generationExtent = this->frameGenerationResourceExtent();
    const float appliedFlowScale = ls::appliedFlowScale(
        this->profile, generationExtent.width, generationExtent.height);
    PerformanceOverlayStatus status{
        // The overlay worker swaps in MAKO Decky's friendly name.
        .profileName = this->profile.name,
        .frameGenerationProvisioned = this->profile.frame_generation_provisioned,
        .frameGenerationEnabled = this->profile.frame_generation_enabled,
        .frameGenerationActive = facts.frameGenerationActive && !this->steamMenuSuspended,
        .frameGenerationPaused = this->profile.frame_generation_enabled &&
            (!effectiveGeneration || this->steamMenuSuspended),
        .frameGenerationUnavailable = unavailable,
        .model = this->profile.frame_generation_model,
        .lsfgModel = this->profile.lsfg_model,
        .makoFgMode = ls::effectiveMakoFgMode(this->profile),
        .lighterModel = ls::effectivePerformanceMode(this->profile),
        .ultraPerformance = this->profile.ultra_performance,
        .flowScale = ls::effectiveFlowScale(this->profile),
        .appliedFlowScale = appliedFlowScale != ls::effectiveFlowScale(this->profile)
            ? std::optional{appliedFlowScale} : std::nullopt,
        .adaptive = this->profile.adaptive,
        .adaptiveSteady = this->profile.adaptive_auto_base_fps_cap,
        .smoothCadence = this->profile.adaptive_stable_cadence,
        .realFramePriority = this->profile.adaptive_fractional_real_frame_priority,
        .targetFollowsRefresh = this->profile.adaptive_target_refresh_rate,
        .cadenceRecovery = this->profile.dynamic_cadence_recovery,
        .antiLag = antiLagOverlayLabel(this->info.antiLagLatencySleep,
            this->profile.anti_lag),
        .multiplier = this->profile.multiplier,
        .partitionedRealFps = !this->profile.adaptive && this->profile.partitioned_real_fps
            ? realFrameLimit(this->profile) : 0,
        .partitionedOutputLimitFps = this->partitionedOutputLimitFps,
        .targetFps = this->profile.target_fps,
        .adaptiveMaxMultiplier = this->profile.adaptive_max_multiplier,
        .liveCapFps = this->overlayLiveCapFps,
        .liveCapSource = this->overlayLiveCapSource,
        .gpuHeadroomPercent = effectiveGeneration ? this->profile.gpu_headroom_percent : 0,
        .gpuHeadroomLimiting = this->gpuHeadroomResult.capFps > 0,
        .modelFallbackFrom = this->frameGenerationModelFallbackFrom,
        .modelPending = modelPending,
        .pendingLsfgModel = requested.lsfg_model,
        .restartPending = this->runtimeStatusState.processRestartPending,
        .recreationPending = this->runtimeStatusState.swapchainRecreationPending,
        .pendingMultiplier = policyPending ? std::optional{policyPending->multiplier} : std::nullopt,
        .pendingAdaptive = policyPending && policyPending->adaptive,
        .pendingPartitionedRealFps = policyPending ? policyPending->partitionedRealFps : 0,
        .scalingEnabled = this->profile.scaling_enabled,
        .scalingActive = this->spatialScaler.has_value(),
        .scalingMethod = this->spatialScaler
            ? this->spatialScaler->activeMethod() : ls::effectiveScalingMethod(this->profile),
        .scalingFactor = facts.effectiveSpatialFactor,
        .sourceExtent = this->info.applicationExtent,
        .outputExtent = this->info.extent,
        .scalingInactiveReason = facts.spatialInactiveReason
            ? std::optional<std::string_view>{facts.spatialInactiveReason} : std::nullopt,
        .makoLaunch = makoLaunchEnvironment(),
        .refreshHz = this->displayTargetRefreshHz(),
        .gamescope = this->gamescopeDetected || this->info.gamescopeSession,
        .variableRefresh = this->gamescopePresentationFeedback.variableRefreshRequested(),
        .presentMode = this->info.presentMode,
        .encoding = this->colorPipeline.encoding,
    };
    if (this->adaptiveScheduler && this->profile.adaptive) {
        const auto snapshot = this->adaptiveScheduler->snapshot();
        status.adaptiveActivity = overlayActivity(snapshot);
        status.adaptiveCeiling = snapshot.generationLimit + 1;
    }
    if (this->spatialScaler && !this->spatialScaler->fallbackReason().empty() &&
            this->spatialScaler->requestedMethod() != this->spatialScaler->activeMethod()) {
        status.scalingFallbackFrom = this->spatialScaler->requestedMethod();
        status.scalingFallbackReason = std::string(this->spatialScaler->fallbackReason());
    }
    if (this->spatialScaler) {
        status.scalingAntiAliasing = this->spatialScaler->antiAliasingActive();
        status.scalingAntiAliasingInactiveReason =
            std::string(this->spatialScaler->antiAliasingInactiveReason());
    }
    if (facts.displayCeilingOwnsConstraint || facts.memoryConstraintApplies) {
        status.scalingRequestedFactor = requested.scaling_factor;
        status.scalingLimitedByMemory = facts.memoryConstraintApplies;
    }
    return status;
}

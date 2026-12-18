/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "swapchain/swapchain.hpp"
#include "anti_lag.hpp"
#include "swapchain/create_policy.hpp"
#include "swapchain/retirement.hpp"
#include "present_diagnostics.hpp"
#include "layer_role.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>

#include <vulkan/vulkan_core.h>

using namespace mako;
using namespace mako::layer;

namespace {
    using DiagnosticsClock = present_diagnostics::Clock;
}

bool Swapchain::resetGenerationScheduler(
        const DiagnosticsClock::time_point now,
        const std::string_view reason) {
    const auto policy = generationSchedulerPolicy(
        this->profile, this->gamescopeRefreshHz
    );
    if (!policy || this->destinationImages.empty()) {
        this->adaptiveScheduler.reset();
        return false;
    }

    const size_t schedulerGeneratedFrameCapacity =
        this->profile.adaptive &&
            this->adaptiveOrderedWsiGeneratedCapacityLimit
        ? std::min(
            this->destinationImages.size(),
            *this->adaptiveOrderedWsiGeneratedCapacityLimit
        )
        : this->destinationImages.size();

    this->adaptiveScheduler.emplace(
        AdaptiveSchedulerConfig{
            .targetFps = policy->targetFps,
            .maximumMultiplier = policy->maximumMultiplier,
            .generatedFrameCapacity = schedulerGeneratedFrameCapacity,
            .stableCadence = policy->stableCadence,
            .automaticBaseFpsCap =
                this->profile.adaptive_auto_base_fps_cap,
            .nearTargetNativePreference =
                policy->nearTargetNativePreference,
            .qualifyTargetNativeCadence = policy->qualifyTargetNativeCadence,
            .validateIntegerPacing = this->profile.adaptive &&
                policy->stableCadence && adaptiveTargetMatchesRefresh(
                    policy->targetFps, this->gamescopeRefreshHz) &&
                (this->profile.adaptive_auto_base_fps_cap ||
                 effectiveBaseFpsCap(this->profile, this->gamescopeRefreshHz)
                    <= 0.0),
            .fifoHeldSourceRecovery = policy->fifoHeldSourceRecovery,
            .fractionalSourceCapFps = policy->fractionalSourceCapFps,
            .dynamicCadenceRecovery = policy->dynamicCadenceRecovery,
            .dynamicCadenceProbeInterval =
                ls::dynamicCadenceProbeIntervalDuration(
                    policy->dynamicCadenceProbeIntervalSeconds
                ),
            .antiLagApplied = antiLagApplied(),
            .displayRefreshFps = this->gamescopeRefreshHz,
            .desktopRefreshFps = this->desktopRefreshHz,
            .recoveryPolicy = this->privateOrderedTransport
                ? AdaptiveRecoveryPolicy::OrderedSdr
                : AdaptiveRecoveryPolicy::ConservativeHdr,
        },
        &present_diagnostics::adaptiveScheduler()
    );
    this->adaptiveScheduler->beginStabilization(now, reason);
    this->recoveryState.historyWarmupRemaining = 0;
    return true;
}

void Swapchain::updatePartitionedOutputLimit(const DiagnosticsClock::time_point now) {
    // The bridge supplies the actual cycle. On ordinary Gamescope surfaces
    // prefer the game's live Steam setting, even under VRR or with Quick
    // Access open. Reset the estimator while an explicit setting owns it.
    auto observed = this->info.gamescopeScalingSurface ? this->bridgeLimiterFps
        : this->gamescopePresentationFeedback.steamFrameLimitFps;
    if (this->displayCompletionClock) {
        const bool measuring = !observed && !this->profile.adaptive && this->profile.partitioned_real_fps &&
            this->gamescopePresentationFeedback.limiterEnabled &&
            this->gamescopePresentationFeedback.vrrActive != true;
        const auto estimate = this->displayCompletionClock->limiterFps(
            measuring && !this->steamMenuSuspended ? this->gamescopeRefreshHz.value_or(0) : 0, now);
        if (measuring)
            observed = this->steamMenuSuspended ? this->partitionedOutputLimitFps : estimate;
    }
    const auto limit = partitionedOutputLimit(this->profile, this->gamescopeRefreshHz, observed);
    if (limit == this->partitionedOutputLimitFps)
        return;
    this->partitionedOutputLimitFps = limit;
    this->fixedRefreshBudget.reset();
    this->realFramePacer.resetOutputs();
    this->sourceIntervalSpacing.reset();
    this->publishRuntimeStatus("partitioned-output-limit");
}

void Swapchain::applyGamescopeFocus(const DiagnosticsClock::time_point now) {
    const auto focused = this->gamescopeFocus.fresh(now)
        ? this->gamescopeFocus.gameFocused : std::nullopt;
    const bool eligible = this->privateOrderedTransport &&
        effectiveFrameGenerationEnabled(this->profile, this->gamescopeRefreshHz) &&
        this->colorPipeline.generationSupported;
    const bool suspended = eligible && focused == false;
    const bool returned = this->gamescopeFocus.fresh(now) &&
        this->gamescopeFocus.gameFocused == true &&
        this->gamescopeFocus.returnSequence != this->lastFocusReturnSequence;
    if (returned)
        this->lastFocusReturnSequence = this->gamescopeFocus.returnSequence;
    if ((this->steamMenuSuspended && !suspended) || (eligible && returned)) {
        const bool applyDeferredPolicy =
            this->generationPolicyResetGate.consumeOnResume();
        if (applyDeferredPolicy) {
            static_cast<void>(this->resetGenerationScheduler(
                now, "configuration-update-after-gamescope-return"
            ));
        } else if (this->adaptiveScheduler) {
            this->adaptiveScheduler->resumeAfterExternalInterruption(now, returned);
        }
        this->ensureHistoryWarmup(true);
        this->fixedRefreshBudget.reset();
        this->realFramePacer.reset();
        this->smoothCadenceBaseCap.reset();
        this->smoothCadencePacerHandoff.pauseForExternalInterruption();
        this->cappedFifoBacklogDrain.reset();
        this->lastGeneratedAcquireWait.reset();
        this->lastRenderFenceWait.reset();
        if (returned)
            this->recoveryState.orderedAcquireRecovery
                .armTransitionRecreation();
    }
    if (suspended && !this->steamMenuSuspended) {
        this->smoothCadencePacerHandoff.pauseForExternalInterruption();
        this->cappedFifoBacklogDrain.reset();
        this->lastGeneratedAcquireWait.reset();
        this->lastRenderFenceWait.reset();
        // Likewise, an incomplete generated-image guard or native drain
        // belongs to the pre-menu transport. The return must qualify any
        // renewed acquire pressure from fresh gameplay presents.
        this->recoveryState.orderedAcquireRecovery.
            pauseForExternalInterruption();
    }
    this->steamMenuSuspended = suspended;
    if (present_diagnostics::enabled() &&
            (!this->focusReported || focused != this->lastReportedGameFocus || returned)) {
        try {
            std::ostringstream line;
            line << "MAKO Renderer: present diagnostics: operation=gamescope-focus"
                  << " context=" << this->diagnosticsState.contextId
                  << " state=" << (!focused ? "unknown" : *focused ? "game" : "steam-ui")
                  << " return_sequence=" << this->gamescopeFocus.returnSequence
                  << " resumed=" << returned
                  << " generation_suspended=" << suspended << '\n';
            std::cerr << line.str();
        } catch (...) {}
        this->focusReported = true;
        this->lastReportedGameFocus = focused;
    }
}

ProfileUpdateDecision Swapchain::updateProfile(
        const ls::GameConf& nextProfile,
        const uint64_t runtimeStateRevision,
        const ls::GameConf* requestedProfile,
        const bool processRestartPending) {
    this->runtimeStatusState.requestedProfile = requestedProfile
        ? *requestedProfile : nextProfile;
    this->runtimeStatusState.stateRevision = runtimeStateRevision;
    this->runtimeStatusState.processRestartPending = processRestartPending;
    this->runtimeStatusState.error.reset();
    const bool resourcesAvailable = this->sourceImages.size() == 2 &&
        !this->destinationImages.empty() && this->syncSemaphore.has_value();
    const size_t requestedGeneratedFrameCapacity =
        generatedFrameCapacityForActivePolicy(nextProfile);
    const size_t existingSwapchainGeneratedFrameCapacity =
        generatedFrameCapacitySupportedByExistingSwapchain(
            this->info.requestedMinImageCount, this->info.images.size()
        );
    const bool generatedFrameCapacityGrowthFitsExistingSwapchain =
        requestedGeneratedFrameCapacity <= this->destinationImages.size() ||
        requestedGeneratedFrameCapacity <=
            existingSwapchainGeneratedFrameCapacity;
    const bool privateFrameGenerationRebuildAvailable =
        this->instance && resourcesAvailable &&
        this->colorPipeline.generationSupported &&
        generatedFrameCapacityGrowthFitsExistingSwapchain;
    const bool spatialScalingEffectiveExtentUnchanged =
        variableSurfaceFactorChangePreservesEffectiveExtents(
            this->info.variableSurface,
            !sameExtent(
                this->info.applicationExtent,
                this->info.extent
            ),
            this->info.applicationExtent,
            this->info.extent,
            this->profile.scaling_factor,
            nextProfile.scaling_factor
        );
    const bool spatialSupersamplingEffectiveExtentUnchanged =
        variableSurfaceSupersamplingChangePreservesEffectiveExtents(
            this->info.variableSurface,
            !sameExtent(
                this->info.applicationExtent,
                this->info.extent
            ),
            this->info.applicationExtent,
            this->info.extent,
            nextProfile.scaling_factor,
            this->profile.scaling_supersampling,
            nextProfile.scaling_supersampling,
            this->info.gamescopePresentationTarget
        );
    const bool hdrFrameGenerationPrecisionChanged = resourcesAvailable &&
        (this->colorPipeline.encoding == backend::FrameEncoding::Hdr10Pq ||
         this->colorPipeline.encoding == backend::FrameEncoding::Hdr10PqPacked) &&
        this->frameGenerationHdrReducedPrecision != ls::hdrApproximateGeneration(nextProfile.hdr_quality);
    auto plan = planProfileUpdate(
        this->profile, nextProfile, this->destinationImages.size(),
        resourcesAvailable, this->spatialScaler.has_value(),
        privateFrameGenerationRebuildAvailable,
        this->info.spatialScalingActivationSupported,
        spatialScalingEffectiveExtentUnchanged,
        spatialSupersamplingEffectiveExtentUnchanged,
        // The target and the refresh guard read the display's rate, which
        // outside Gamescope is RandR's.
        this->displayTargetRefreshHz(),
        this->colorPipeline.encoding == backend::FrameEncoding::Hdr10Pq ||
            this->colorPipeline.encoding == backend::FrameEncoding::Hdr10PqPacked,
        hdrFrameGenerationPrecisionChanged, this->info.bridgeDisplayResize
    );
    auto decision = plan.decision;
    if (decision.frameGenerationPrivateRebuild) {
        const FrameGenerationResourceRequest request{
            .profile = nextProfile,
        };
        if (this->frameGenerationTransition.pendingRequest() &&
                !(this->frameGenerationTransition.value() == request)) {
            this->preparedFrameGenerationResources.reset();
        }
        this->frameGenerationTransition.request(
            request, runtimeStateRevision, std::chrono::milliseconds(500)
        );
        if (present_diagnostics::enabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=runtime-transition-pending"
                      << " context=" << this->diagnosticsState.contextId
                      << " state_revision=" << runtimeStateRevision
                      << " reason=frame-generation-resources"
                      << " flow_scale_pending="
                      << (ls::effectiveFlowScale(this->profile) !=
                            ls::effectiveFlowScale(nextProfile))
                      << " mako_fg_mode_pending="
                      << (ls::effectiveMakoFgMode(this->profile) !=
                            ls::effectiveMakoFgMode(nextProfile))
                      << " lighter_model_pending="
                      << (ls::effectivePerformanceMode(this->profile) !=
                            ls::effectivePerformanceMode(nextProfile))
                      << " generated_capacity_pending="
                      << decision.generatedFrameCapacityExceeded
                      << " active_generated_capacity="
                      << this->destinationImages.size()
                      << " requested_generated_capacity="
                      << generatedFrameCapacityForProfile(nextProfile)
                      << " action=prepare-private-context\n";
        }
    } else if (!hdrFrameGenerationPrecisionChanged &&
            ls::effectiveFlowScale(this->profile) ==
                ls::effectiveFlowScale(nextProfile) &&
            ls::effectiveMakoFgMode(this->profile) ==
                ls::effectiveMakoFgMode(nextProfile) &&
            ls::effectivePerformanceMode(this->profile) ==
                ls::effectivePerformanceMode(nextProfile) &&
            requestedGeneratedFrameCapacity <=
                this->destinationImages.size()) {
        this->frameGenerationTransition.cancel();
        this->preparedFrameGenerationResources.reset();
    } else if (!generatedFrameCapacityGrowthFitsExistingSwapchain) {
        // A newer request that exceeds the WSI queue invalidates any older
        // debounced private candidate. The requested profile remains pending
        // at Root and will construct at the next game-owned recreation.
        this->frameGenerationTransition.cancel();
        this->preparedFrameGenerationResources.reset();
    }
    if (decision.spatialScalingLiveRebuild) {
        const SpatialResourceRequest request{
            .method = this->info.bridgeDisplayResize ? ls::ScalingMethod::Native
                : ls::effectiveScalingMethod(nextProfile),
            .sharpness = this->info.bridgeDisplayResize ? 0.0F : nextProfile.scaling_sharpness,
            .antiAliasing = !this->info.bridgeDisplayResize &&
                nextProfile.scaling_anti_aliasing,
            .hdrQuality = nextProfile.hdr_quality,
        };
        if (this->spatialTransition.pendingRequest() &&
                !(this->spatialTransition.value() == request)) {
            this->preparedSpatialScaler.reset();
        }
        this->spatialTransition.request(
            request, runtimeStateRevision,
            spatialScalerRebuildQuietPeriod(this->profile, nextProfile)
        );
        if (present_diagnostics::enabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=runtime-transition-pending"
                      << " context=" << this->diagnosticsState.contextId
                      << " state_revision=" << runtimeStateRevision
                      << " reason=spatial-scaler"
                      << " requested_method="
                      << ls::scalingMethodName(
                          request.method)
                      << " requested_sharpness="
                      << request.sharpness
                      << " requested_anti_aliasing="
                      << request.antiAliasing
                      << " action=rebuild-private-scaler\n";
        }
    } else if ((this->info.bridgeDisplayResize ||
            (ls::effectiveScalingMethod(nextProfile) ==
                ls::effectiveScalingMethod(this->profile) &&
            nextProfile.scaling_sharpness ==
                this->profile.scaling_sharpness &&
            ls::effectiveScalingAntiAliasing(nextProfile) ==
                ls::effectiveScalingAntiAliasing(this->profile))) &&
            ls::hdrCompactBuffers(nextProfile.hdr_quality) == ls::hdrCompactBuffers(this->profile.hdr_quality)) {
        this->spatialTransition.cancel();
        this->preparedSpatialScaler.reset();
    }
    const bool liveRecreationAvailable =
        guardedLiveProfileResourceRecreationAvailable(
            decision,
            this->instance && resourcesAvailable &&
                this->colorPipeline.generationSupported,
            this->presentRetirementEnabled(), this->gamescopeDetected,
            spatialScalingOwnedByLayer(), frameGenerationLayer
        );
    this->liveProfileResourceRecreation.update(
        this->profile,
        liveRecreationAvailable ? nextProfile : this->profile,
        runtimeStateRevision
    );
    decision.swapchainRecreationRequested = liveRecreationAvailable &&
        this->liveProfileResourceRecreation.armed();
    if (decision.swapchainRecreationRequested &&
            decision.action != ProfileUpdateAction::ApplyLive &&
            !decision.processRestartDeferred) {
        decision.action = ProfileUpdateAction::RequestSwapchainRecreation;
    }

    const auto logPendingRecreation = [&]() {
        if ((!decision.swapchainRecreationDeferred &&
             !decision.processRestartDeferred) ||
                !present_diagnostics::enabled()) {
            return;
        }
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=runtime-transition-pending"
                  << " context=" << this->diagnosticsState.contextId
                  << " role=" << layerRoleName
                  << " state_revision=" << runtimeStateRevision
                  << " reason=profile-resources"
                  << " spatial_scaling_pending="
                  << decision.spatialScalingChanged
                  << " frame_generation_backend_pending="
                  << decision.frameGenerationBackendChanged
                  << " flow_scale_pending="
                  << (ls::effectiveFlowScale(this->profile) !=
                        ls::effectiveFlowScale(nextProfile))
                  << " mako_fg_mode_pending="
                  << (ls::effectiveMakoFgMode(this->profile) !=
                        ls::effectiveMakoFgMode(nextProfile))
                  << " lighter_model_pending="
                  << (ls::effectivePerformanceMode(this->profile) !=
                        ls::effectivePerformanceMode(nextProfile))
                  << " generated_capacity_pending="
                  << decision.generatedFrameCapacityExceeded
                  << " available_generated_capacity="
                  << this->destinationImages.size()
                  << " available_wsi_generated_capacity="
                  << existingSwapchainGeneratedFrameCapacity
                  << " requested_generated_capacity="
                  << requestedGeneratedFrameCapacity
                  << " process_restart_required="
                  << decision.processRestartDeferred
                  << " action="
                  << (decision.swapchainRecreationRequested
                        ? "signal-out-of-date-after-retirement-fenced-present"
                        : decision.processRestartDeferred
                        ? "wait-for-process-restart"
                        : "wait-for-natural-swapchain-recreation")
                  << '\n';
    };
    logPendingRecreation();
    if (decision.spatialScalingDormantUpdate &&
            present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=runtime-transition-applied"
                  << " context=" << this->diagnosticsState.contextId
                  << " role=" << layerRoleName
                  << " state_revision=" << runtimeStateRevision
                  << " reason=spatial-scaler"
                  << " transition=dormant-profile"
                  << " requested_method="
                  << ls::scalingMethodName(
                      ls::effectiveScalingMethod(nextProfile))
                  << " requested_sharpness="
                  << nextProfile.scaling_sharpness
                  << " scaler_active=0"
                  << " action=save-without-wsi-recreation\n";
    }
    if (decision.spatialScalingEffectiveExtentUnchanged &&
            present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=runtime-transition-applied"
                  << " context=" << this->diagnosticsState.contextId
                  << " role=" << layerRoleName
                  << " state_revision=" << runtimeStateRevision
                  << " reason=spatial-factor"
                  << " transition=effective-extent-no-op"
                  << " requested_factor=" << nextProfile.scaling_factor
                  << " source=" << this->info.applicationExtent.width
                  << 'x' << this->info.applicationExtent.height
                  << " presentation=" << this->info.extent.width
                  << 'x' << this->info.extent.height
                  << " action=retain-swapchain-and-private-resources\n";
    }
    this->runtimeStatusState.swapchainRecreationPending =
        decision.swapchainRecreationDeferred;

    if (!this->colorPipeline.generationSupported || !this->instance ||
            !resourcesAvailable) {
        this->profile = std::move(plan.appliedProfile);
        if (this->desktopRefreshHz)
            this->gamescopeRefreshHz = this->desktopGuardRefreshHz(this->profile);
        this->publishRuntimeStatus("configuration-update");
        return decision;
    }

    if (decision.action == ProfileUpdateAction::NoRuntimeChange ||
            decision.action ==
                ProfileUpdateAction::DeferUntilSwapchainRecreation ||
            decision.action == ProfileUpdateAction::DeferUntilProcessRestart ||
            decision.action == ProfileUpdateAction::RequestSwapchainRecreation) {
        // Keep harmless metadata and dormant-policy values current even when
        // the active policy itself must wait for a documented boundary.
        this->profile = std::move(plan.appliedProfile);
        if (this->desktopRefreshHz)
            this->gamescopeRefreshHz = this->desktopGuardRefreshHz(this->profile);
        this->publishRuntimeStatus("configuration-update");
        return decision;
    }

    const bool hadGenerationScheduler = this->adaptiveScheduler.has_value();
    const bool generationWasEnabled = effectiveFrameGenerationEnabled(
        this->profile, this->gamescopeRefreshHz
    );
    // Outside Gamescope the guard's refresh depends on the profile's own
    // threshold, so judge the new profile against the rate it will see: a
    // threshold raised to the desktop's rate pauses generation and must run
    // the disabling cleanup.
    const bool generationWillBeEnabled = effectiveFrameGenerationEnabled(
        plan.appliedProfile, this->desktopRefreshHz
            ? this->desktopGuardRefreshHz(plan.appliedProfile)
            : this->gamescopeRefreshHz
    );
    const bool enabling = !generationWasEnabled && generationWillBeEnabled;
    const bool disabling = generationWasEnabled && !generationWillBeEnabled;
    const bool currentFractionalPriorityActive =
        fractionalRealFramePriorityActive(this->profile);
    const bool nextFractionalPriorityActive =
        fractionalRealFramePriorityActive(plan.appliedProfile);
    const bool fractionalPriorityStyleChanged =
        currentFractionalPriorityActive != nextFractionalPriorityActive ||
        (currentFractionalPriorityActive && nextFractionalPriorityActive &&
         this->profile.adaptive_fractional_real_frame_priority !=
            plan.appliedProfile.adaptive_fractional_real_frame_priority);
    const bool cadenceStyleChanged = generationWasEnabled &&
        generationWillBeEnabled && this->profile.adaptive &&
        plan.appliedProfile.adaptive &&
        (this->profile.adaptive_auto_base_fps_cap !=
            plan.appliedProfile.adaptive_auto_base_fps_cap ||
         fractionalPriorityStyleChanged);
    if (decision.gpuHeadroomChanged && plan.appliedProfile.gpu_headroom_percent == 0 &&
            this->gpuHeadroomResult.capFps > 0 && plan.appliedProfile.adaptive && this->adaptiveScheduler)
        this->adaptiveScheduler->requestHeadroomRecovery(DiagnosticsClock::now(), this->gpuHeadroom.sourceCeilingFps());
    if (decision.gpuHeadroomChanged || decision.generationModeChanged ||
            decision.baseFpsCapChanged || decision.generationPolicyChanged || enabling || disabling) {
        this->gpuHeadroom.reset();
        this->gpuHeadroomResult = {};
        this->lastGpuHeadroomDiagnostic.reset();
    }
    if ((decision.gpuHeadroomChanged || enabling) && !this->gpuLoadMonitor)
        this->gpuLoadMonitorInitialized = false;
    const auto profileUpdateNow = DiagnosticsClock::now();
    const bool confirmedSteamMenuSuspension =
        this->privateOrderedTransport &&
        this->gamescopeFocus.fresh(profileUpdateNow) &&
        this->gamescopeFocus.gameFocused == false;
    this->profile = std::move(plan.appliedProfile);
    if (this->desktopRefreshHz)
        this->gamescopeRefreshHz = this->desktopGuardRefreshHz(this->profile);
    this->configuredFixedGeneratedFrames = fixedGeneratedFrameCount(
        this->profile.multiplier, this->destinationImages.size()
    );
    // A changed wait or source cap invalidates spacing's slowdown evidence.
    if (decision.gpuHeadroomChanged || decision.baseFpsCapChanged ||
            decision.generationPolicyChanged || decision.generationModeChanged ||
            decision.fixedMultiplierChanged || enabling || disabling)
        this->sourceIntervalSpacing.reset();
    if (decision.generationModeChanged || decision.fixedMultiplierChanged ||
            decision.baseFpsCapChanged || enabling || disabling) {
        this->fixedRefreshBudget.reset();
        this->diagnosticsState.fixedWindowStarted.reset();
        this->diagnosticsState.fixedRealFrames = 0;
        this->diagnosticsState.fixedGeneratedFrames = 0;
        this->diagnosticsState.fixedSkippedFrames = 0;
    }
    if (decision.gpuHeadroomChanged || decision.baseFpsCapChanged || decision.generationPolicyChanged ||
            decision.generationModeChanged || enabling || disabling) {
        this->realFramePacer.reset();
        this->smoothCadenceBaseCap.reset();
        this->smoothCadencePacerHandoff.reset();
        this->cappedFifoBacklogDrain.reset();
        this->lastGeneratedAcquireWait.reset();
        this->lastRenderFenceWait.reset();
    }

    if (profileUpdateInvalidatesTransientGenerationRecovery(decision)) {
        // A new Fixed/Adaptive policy must not inherit a retry or delivery-
        // pressure sample produced by the previous requested workload.
        this->recoveryState.generatedImageAdmission.reset();
        this->recoveryState.orderedAcquireRecovery.reset();
        this->recoveryState.pipelineBusyRecovery.reset();
    }

    if (disabling) {
        this->generationPolicyResetGate.cancel();
        this->recoveryState.historyWarmupRemaining = 0;
        this->recoveryState.orderedAcquireRecovery.reset();
        if (this->adaptiveScheduler)
            this->adaptiveScheduler->cancelHistoryWarmup();
    }

    if (enabling) {
        this->recoveryState.generatedImageAdmission.reset();
        this->recoveryState.orderedAcquireRecovery.reset();
        this->recoveryState.pipelineBusyRecovery.reset();
        this->recoveryState.historyWarmupRemaining =
            generationSchedulerPolicy(this->profile, this->gamescopeRefreshHz)
            ? 0
            : AdaptiveScheduler::historyWarmupFrameCount();
    }

    const bool transportLoadTransition = this->privateOrderedTransport &&
        effectiveFrameGenerationEnabled(
            this->profile, this->gamescopeRefreshHz
        ) && (decision.generationPolicyChanged ||
              decision.generationModeChanged ||
              decision.fixedMultiplierChanged || cadenceStyleChanged ||
              enabling);
    if (transportLoadTransition && !confirmedSteamMenuSuspension) {
        this->recoveryState.orderedAcquireRecovery
            .armTransitionRecreation();
        if (present_diagnostics::enabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=ordered-acquire-transition-recovery-armed"
                      << " context=" << this->diagnosticsState.contextId
                      << " evidence=explicit-profile-transition"
                      << " action=one-shot-on-acquire-failure\n";
        }
    }

    const bool schedulerPolicyAvailable = generationSchedulerPolicy(
        this->profile, this->gamescopeRefreshHz
    ).has_value();
    const bool fixedSchedulerPolicyChanged = !this->profile.adaptive &&
        decision.fixedMultiplierChanged;
    const bool resetSchedulerPolicy = schedulerPolicyAvailable &&
            (decision.generationPolicyChanged ||
             decision.generationModeChanged ||
             fixedSchedulerPolicyChanged ||
             decision.baseFpsCapChanged || enabling);
    if (resetSchedulerPolicy) {
        const bool alreadyDeferred =
            this->generationPolicyResetGate.pending();
        if (this->generationPolicyResetGate.request(
                confirmedSteamMenuSuspension)) {
            static_cast<void>(this->resetGenerationScheduler(
                profileUpdateNow, "configuration-update"
            ));
        } else if (!alreadyDeferred && present_diagnostics::enabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=generation-policy-reset-deferred"
                      << " context=" << this->diagnosticsState.contextId
                      << " evidence=gamescope-steam-ui"
                      << " action=coalesce-until-gameplay-return\n";
        }
    } else if (hadGenerationScheduler && !schedulerPolicyAvailable) {
        this->generationPolicyResetGate.cancel();
        this->adaptiveScheduler.reset();
        this->recoveryState.historyWarmupRemaining =
            AdaptiveScheduler::historyWarmupFrameCount();
    } else if (decision.dynamicCadenceProbeIntervalChanged &&
            this->adaptiveScheduler) {
        this->adaptiveScheduler->updateDynamicCadenceProbeInterval(
            profileUpdateNow,
            ls::dynamicCadenceProbeIntervalDuration(
                this->profile.dynamic_cadence_probe_interval_seconds
            )
        );
    }

    const auto updatedGenerationPolicy = generationSchedulerPolicy(
        this->profile, this->gamescopeRefreshHz
    );
    const bool updatedDynamicCadenceRecoveryActive =
        this->privateOrderedTransport && updatedGenerationPolicy &&
        updatedGenerationPolicy->dynamicCadenceRecovery;
    if (present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: operation=runtime-state-applied"
                  << " context=" << this->diagnosticsState.contextId
                  << " role=" << layerRoleName
                  << " state_revision=" << runtimeStateRevision
                  << " transition=live"
                  << " frame_generation_enabled="
                  << this->profile.frame_generation_enabled
                  << " frame_generation_refresh_threshold="
                  << this->profile.frame_generation_refresh_threshold
                  << " effective_frame_generation_enabled="
                  << effectiveFrameGenerationEnabled(
                        this->profile, this->gamescopeRefreshHz
                     )
                  << " adaptive=" << this->profile.adaptive
                  << " target_fps=" << this->profile.target_fps
                  << " multiplier=" << this->profile.multiplier
                  << " gpu_headroom_percent=" << this->profile.gpu_headroom_percent
                  << " base_fps_cap=" << this->profile.base_fps_cap
                  << " partitioned_real_fps=" << this->profile.partitioned_real_fps
                  << " adaptive_auto_base_fps_cap="
                  << this->profile.adaptive_auto_base_fps_cap
                  << " adaptive_fractional_real_frame_priority="
                  << ls::adaptiveFractionalRealFramePriorityName(
                      this->profile.adaptive_fractional_real_frame_priority
                  )
                  << " effective_base_fps_cap="
                  << effectiveBaseFpsCap(this->profile, this->gamescopeRefreshHz)
                  << " adaptive_max_multiplier="
                  << this->profile.adaptive_max_multiplier
                  << " stable_cadence="
                  << this->profile.adaptive_stable_cadence
                  << " dynamic_cadence_recovery="
                  << this->profile.dynamic_cadence_recovery
                  << " dynamic_cadence_probe_interval_seconds="
                  << this->profile.dynamic_cadence_probe_interval_seconds
                  << " effective_dynamic_cadence_recovery="
                  << updatedDynamicCadenceRecoveryActive
                  << " anti_lag_applied=" << antiLagApplied()
                  << " anti_lag_latency_sleep="
                  << (antiLagApplied() && this->info.antiLagLatencySleep)
                  << " dxvk_version=" << dxvkVersionName(
                      antiLagDxvkVersion().load(std::memory_order_relaxed))
                  << " effective_flow_scale="
                  << ls::effectiveFlowScale(this->profile)
                  << " lighter_model="
                  << ls::effectivePerformanceMode(this->profile)
                  << " frame_generation_resources_available="
                  << (this->sourceImages.size() == 2 &&
                        !this->destinationImages.empty() &&
                        this->syncSemaphore.has_value())
                  << " generated_frame_capacity="
                  << this->destinationImages.size()
                  << " hdr=" << this->colorPipeline.hdr
                  << '\n';
    }

    this->publishRuntimeStatus("configuration-update");
    return decision;
}

bool Swapchain::requestLiveProfileResourceRecreationAfterPresent(
        const VkResult lowerPresentResult) {
    if (this->liveRecreationSignalOutstanding) {
        // Status hid the waiting multiplier while the request was armed. The
        // game presented this swapchain again after the signal instead of
        // recreating it, so the multiplier still waits: name it now rather
        // than at some later unrelated status event.
        this->liveRecreationSignalOutstanding = false;
        this->publishRuntimeStatus("swapchain-recreation-ignored");
    }
    if (lowerPresentResult != VK_SUCCESS &&
            lowerPresentResult != VK_SUBOPTIMAL_KHR) {
        return false;
    }
    if (!this->lastLowerPresentRetirementProtected)
        return false;
    const auto runtimeStateRevision =
        this->liveProfileResourceRecreation.signalAfterSuccessfulPresent();
    if (!runtimeStateRevision)
        return false;

    std::cerr << "MAKO Renderer: live profile resource change requested a "
                 "game-owned swapchain recreation after one "
                 "maintenance1-fenced lower present\n";
    if (present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=runtime-transition-recreation-requested"
                  << " context=" << this->diagnosticsState.contextId
                  << " state_revision=" << *runtimeStateRevision
                  << " reason=profile-resources"
                  << " lower_present_result=" << lowerPresentResult
                  << " signal=VK_ERROR_OUT_OF_DATE_KHR"
                  << " delivery=one-shot-after-retirement-fence-attachment\n";
    }
    this->liveRecreationSignalOutstanding = true;
    return true;
}

bool Swapchain::requestSpatialScalingAdmissionRetryAfterPresent(
        const VkResult lowerPresentResult,
        const bool surfaceRequestAvailable) {
    const auto now = DiagnosticsClock::now();
    if (!surfaceRequestAvailable ||
            !this->info.spatialScalingAdmissionRetryEligible ||
            this->spatialScalingAdmissionRetrySignaled ||
            !this->spatialScalingAdmissionRetryAfter ||
            now < *this->spatialScalingAdmissionRetryAfter ||
            this->spatialScaler ||
            !(ls::spatialScalingRequested(this->profile) || this->info.bridgeDisplayResize) ||
            this->info.spatialScalingInactiveReason !=
                SpatialScalingInactiveReason::VariableSurfaceMemoryBudget ||
            (lowerPresentResult != VK_SUCCESS &&
             lowerPresentResult != VK_SUBOPTIMAL_KHR) ||
            !this->lastLowerPresentRetirementProtected) {
        return false;
    }

    this->spatialScalingAdmissionRetrySignaled = true;
    std::cerr << "MAKO Renderer: transient scaling memory admission "
                 "requested one game-owned swapchain recreation after the "
                 "retired context's budget estimate settled\n";
    if (present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=spatial-scaling-admission-retry-requested"
                  << " context=" << this->diagnosticsState.contextId
                  << " source=" << this->info.applicationExtent.width
                  << 'x' << this->info.applicationExtent.height
                  << " policy_revision="
                  << this->info.spatialScalingPolicyRevision
                  << " reason=transient-replacement-memory-budget"
                  << " lower_present_result=" << lowerPresentResult
                  << " signal=VK_ERROR_OUT_OF_DATE_KHR"
                  << " delivery=one-shot-per-source-policy-episode-after-retirement-fence-attachment\n";
    }
    return true;
}

bool Swapchain::requestOrderedAcquireRecreationAfterPresent(
        const VkResult lowerPresentResult,
        const bool surfaceRequestAvailable) {
    if (!surfaceRequestAvailable || this->steamMenuSuspended ||
            !this->privateOrderedTransport ||
            !effectiveFrameGenerationEnabled(
                this->profile, this->gamescopeRefreshHz
            ) ||
            !automaticRecoveryRecreationAllowed(
                this->spatialScaler.has_value(), true,
                this->info.spatialScalingMemoryConstrained
            ) ||
            (lowerPresentResult != VK_SUCCESS &&
             lowerPresentResult != VK_SUBOPTIMAL_KHR) ||
            !this->lastLowerPresentRetirementProtected ||
            !this->recoveryState.orderedAcquireRecovery.signalRecreation()) {
        return false;
    }

    std::cerr << "MAKO Renderer: a generated-image acquire failed after an "
                 "explicit transition; requesting one game-owned swapchain "
                 "recreation\n";
    if (present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=ordered-acquire-recreation-requested"
                  << " context=" << this->diagnosticsState.contextId
                  << " reason=transition-scoped-generated-image-timeout"
                  << " lower_present_result=" << lowerPresentResult
                  << " signal=VK_ERROR_OUT_OF_DATE_KHR"
                  << " delivery=one-shot-per-context-after-retirement-fence-attachment\n";
    }
    return true;
}

void Swapchain::updateGamescopeRefreshRate(
        const std::optional<uint32_t> refreshHz) {
    if (this->desktopRefreshHz || refreshHz == this->gamescopeRefreshHz)
        return;
    const bool generationWasEnabled = effectiveFrameGenerationEnabled(
        this->profile, this->gamescopeRefreshHz
    );
    this->gamescopeRefreshHz = refreshHz;
    const auto previousTarget = this->profile.target_fps;
    this->profile.target_fps = adaptiveTargetFpsForDisplay(
        this->runtimeStatusState.requestedProfile.target_fps,
        this->profile.adaptive, this->profile.adaptive_target_refresh_rate,
        refreshHz
    );
    const bool automaticTargetChanged = previousTarget != this->profile.target_fps;
    const auto refreshUpdateNow = DiagnosticsClock::now();
    const bool confirmedSteamMenuSuspension =
        this->privateOrderedTransport &&
        this->gamescopeFocus.fresh(refreshUpdateNow) &&
        this->gamescopeFocus.gameFocused == false;
    if (automaticTargetChanged) {
        this->recoveryState.generatedImageAdmission.reset();
        this->recoveryState.orderedAcquireRecovery.reset();
        this->recoveryState.pipelineBusyRecovery.reset();
    }
    this->realFramePacer.reset();
    this->smoothCadenceBaseCap.reset();
    this->smoothCadencePacerHandoff.reset();
    this->cappedFifoBacklogDrain.reset();
    this->lastGeneratedAcquireWait.reset();
    this->lastRenderFenceWait.reset();
    const bool generationIsEnabled = effectiveFrameGenerationEnabled(
        this->profile, this->gamescopeRefreshHz
    );
    const bool generationAvailabilityChanged =
        generationWasEnabled != generationIsEnabled;
    this->fixedRefreshBudget.reset();
    if (generationAvailabilityChanged) {
        this->diagnosticsState.fixedWindowStarted.reset();
        this->diagnosticsState.fixedRealFrames = 0;
        this->diagnosticsState.fixedGeneratedFrames = 0;
        this->diagnosticsState.fixedSkippedFrames = 0;
        if (!generationIsEnabled) {
            this->generationPolicyResetGate.cancel();
            this->recoveryState.historyWarmupRemaining = 0;
            this->recoveryState.orderedAcquireRecovery.reset();
            if (this->adaptiveScheduler)
                this->adaptiveScheduler->cancelHistoryWarmup();
        } else {
            this->recoveryState.generatedImageAdmission.reset();
            this->recoveryState.orderedAcquireRecovery.reset();
            this->recoveryState.pipelineBusyRecovery.reset();
            if (this->generationPolicyResetGate.request(
                    confirmedSteamMenuSuspension) &&
                    !this->resetGenerationScheduler(
                        refreshUpdateNow, "refresh-rate-threshold")) {
                this->recoveryState.historyWarmupRemaining =
                    AdaptiveScheduler::historyWarmupFrameCount();
            }
        }
    } else if (generationIsEnabled &&
            ((this->profile.adaptive &&
              (this->profile.adaptive_stable_cadence || automaticTargetChanged)) ||
             (!this->profile.adaptive &&
              this->profile.dynamic_cadence_recovery))) {
        if (this->generationPolicyResetGate.request(
                confirmedSteamMenuSuspension) &&
                !this->resetGenerationScheduler(
                    refreshUpdateNow, "gamescope-refresh-change")) {
            this->recoveryState.historyWarmupRemaining =
                AdaptiveScheduler::historyWarmupFrameCount();
        }
    } else if (generationIsEnabled && this->adaptiveScheduler) {
        // Fractional still needs the display period for recovery when
        // Smooth Cadence is off and the applied target stayed the same.
        this->adaptiveScheduler->updateGamescopeRefreshRate(
            refreshUpdateNow, refreshHz);
    }
    if (present_diagnostics::enabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=gamescope-refresh-rate-applied"
                  << " context=" << this->diagnosticsState.contextId
                  << " refresh_hz=" << refreshHz.value_or(0)
                  << " frame_generation_refresh_threshold="
                  << this->profile.frame_generation_refresh_threshold
                  << " effective_frame_generation_enabled="
                  << generationIsEnabled << '\n';
    }
    this->publishRuntimeStatus("gamescope-refresh-rate");
}

void Swapchain::updateGamescopePresentationFeedback(
        const GamescopePresentationFeedback& feedback) {
    if (feedback == this->gamescopePresentationFeedback)
        return;

    const auto previous = this->gamescopePresentationFeedback;
    this->gamescopePresentationFeedback = feedback;
    if (this->adaptiveScheduler && gamescopeHigherLoadRetryChanged(
            this->profile, this->privateOrderedTransport,
            this->recoveryState.orderedAcquireRecovery.active(),
            this->gamescopeRefreshHz, previous, feedback)) {
        static_cast<void>(this->adaptiveScheduler->refreshHigherLoadRetry(
            DiagnosticsClock::now()));
    }
    const auto schedulerSnapshot = this->adaptiveScheduler
        ? this->adaptiveScheduler->snapshot()
        : AdaptiveSchedulerSnapshot{};
    const bool pacingOwnerChanged = gamescopePresentationPacingOwnerChanged(
        this->profile,
        this->privateOrderedTransport,
        this->recoveryState.orderedAcquireRecovery.active(),
        this->gamescopeRefreshHz,
        schedulerSnapshot,
        this->smoothCadencePacerHandoff.activeGenerationLimit(),
        previous,
        this->gamescopePresentationFeedback
    );
    const bool fixedRefreshFifoEligible =
        fixedSmoothCadenceFifoEligible(
            this->profile,
            this->privateOrderedTransport,
            this->recoveryState.orderedAcquireRecovery.active(),
            this->gamescopeRefreshHz
        ) || smoothCadencePacerHandoffGenerationLimit(
            this->profile,
            this->privateOrderedTransport,
            this->recoveryState.orderedAcquireRecovery.active(),
            this->gamescopeRefreshHz,
            schedulerSnapshot,
            this->gamescopePresentationFeedback,
            this->smoothCadencePacerHandoff.activeGenerationLimit()
        ) || smoothCadenceBaseCapEligible(
            this->profile,
            this->privateOrderedTransport,
            this->recoveryState.orderedAcquireRecovery.active(),
            this->gamescopeRefreshHz,
            this->gamescopePresentationFeedback
        );
    if (pacingOwnerChanged) {
        // The configured mode, multiplier and validated Adaptive level remain
        // authoritative. Only affected pacing helpers reset; an eligible
        // Steady or Fractional FIFO handoff survives VRR feedback.
        this->fixedRefreshBudget.reset();
        this->realFramePacer.reset();
        this->smoothCadenceBaseCap.reset();
        this->smoothCadencePacerHandoff.reset();
        this->cappedFifoBacklogDrain.reset();
        this->lastGeneratedAcquireWait.reset();
        this->lastRenderFenceWait.reset();
    }

    if (present_diagnostics::enabled()) {
        const auto writeBoolean = [](const std::optional<bool> value) {
            return value ? (*value ? "1" : "0") : "unknown";
        };
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=gamescope-presentation-feedback"
                  << " context=" << this->diagnosticsState.contextId
                  << " vrr_enabled="
                  << writeBoolean(feedback.vrrEnabled)
                  << " vrr_capable="
                  << writeBoolean(feedback.vrrCapable)
                  << " vrr_active="
                  << writeBoolean(feedback.vrrActive)
                  << " allow_tearing="
                  << writeBoolean(feedback.allowTearing)
                  << " pacing_owner="
                  << (fixedRefreshFifoEligible
                        ? "fixed-refresh-fifo-eligible"
                        : "mako-target-clock")
                  << " action="
                  << (pacingOwnerChanged
                        ? "reset-pacer-only"
                        : "diagnostic-only")
                  << " scheduler_reset=0"
                  << " recreation=0\n";
    }
}

void Swapchain::disableFrameGeneration(const uint64_t runtimeStateRevision) {
    if (this->profile.frame_generation_enabled) {
        this->profile.frame_generation_enabled = false;
        this->realFramePacer.reset();
        this->smoothCadenceBaseCap.reset();
        this->smoothCadencePacerHandoff.reset();
        this->cappedFifoBacklogDrain.reset();
        this->lastGeneratedAcquireWait.reset();
        this->lastRenderFenceWait.reset();
        this->recoveryState.historyWarmupRemaining = 0;
        this->recoveryState.orderedAcquireRecovery.reset();
        if (this->adaptiveScheduler)
            this->adaptiveScheduler->cancelHistoryWarmup();
    } else if (!this->runtimeStatusState.requestedProfile.frame_generation_enabled) {
        return;
    }
    this->runtimeStatusState.requestedProfile.frame_generation_enabled = false;
    this->runtimeStatusState.stateRevision = runtimeStateRevision;
    this->publishRuntimeStatus("profile-unmatched");
}

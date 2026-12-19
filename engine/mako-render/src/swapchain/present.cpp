/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "fg_input_monitor.hpp"
#include "swapchain/swapchain.hpp"
#include "layer_role.hpp"
#include "swapchain/present/internal.hpp"
#include "swapchain/retirement.hpp"
#include "adaptive_scheduler.hpp"
#include "mako-common/helpers/errors.hpp"
#include "mako-common/vulkan/command_buffer.hpp"
#include "mako-common/vulkan/image.hpp"
#include "mako-common/vulkan/semaphore.hpp"
#include "mako-common/vulkan/vulkan.hpp"
#include "present_diagnostics.hpp"
#include "pnext_chain.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <locale>
#include <optional>
#include <sstream>
#include <span>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <vulkan/vulkan_core.h>

using namespace mako;
using namespace mako::layer;

using namespace mako::layer::present_detail;

namespace {
    /// Reports an engagement at its first held batch, and a release only of
    /// such an engagement: one that never held output changed no presentation.
    void logSourceIntervalSpacing(const uint64_t contextId, const size_t frame,
            const SourceIntervalOutputSpacing::Observation& observation) {
        using Transition = SourceIntervalOutputSpacing::Transition;
        if (observation.transition == Transition::None || !observation.heldOutput ||
                !presentDiagnosticsEnabled())
            return;
        const char* reason = "ineligible";
        switch (observation.transition) {
        case Transition::Engaged: reason = "stable-source-cadence"; break;
        case Transition::Slowed: reason = "source-slowed"; break;
        case Transition::Faster: reason = "source-faster"; break;
        case Transition::Changed: reason = "unspaced-cadence-changed"; break;
        case Transition::Stalled: reason = "source-stall"; break;
        case Transition::Ineligible:
        case Transition::None: break;
        }
        const auto milliseconds = [](const auto duration) {
            return std::chrono::duration<double, std::milli>(duration).count();
        };
        std::ostringstream line;
        line.imbue(std::locale::classic());
        line << "MAKO Renderer: present diagnostics: operation=source-interval-spacing"
             << " context=" << contextId
             << " state=" << (observation.transition == Transition::Engaged
                ? "engaged" : "released")
             << " reason=" << reason
             << " source_interval_ms=" << milliseconds(observation.sourceInterval)
             << " retry_ms=" << milliseconds(observation.retryAfter)
             << " frame=" << frame << '\n';
        std::cerr << line.str();
    }
}

void Swapchain::PresentInvocation::waitForOutput(
        const DiagnosticsClock::time_point deadline) const {
    const auto waitStarted = startPresentDiagnostic();
    // A plain clock: the diagnostics timer reads zero while they are off.
    const auto holdStarted = std::chrono::steady_clock::now();
    std::this_thread::sleep_until(deadline);
    if (this->spacingHoldReplacesIdle)
        this->spacingHold += std::chrono::steady_clock::now() - holdStarted;
    // The old source-cap sleep preceded present diagnostics. Moving that
    // wait between outputs must not report intentional limiting as slow GPU
    // work or emit a slow-present record on every capped frame.
    this->started += finishPresentDiagnostic(waitStarted);
}

namespace {
    /// Name the owner of the cap computed in presentFrame, in its precedence:
    /// GPU Headroom lowers any cap, Zink applies only without another cap,
    /// then Smooth Cadence's base cap, then the profile's own cap.
    OverlayCapSource overlayCapSource(const double cap, const double headroomCap,
            const double zinkCap, const bool smoothCadenceCap, const ls::GameConf& profile) {
        if (cap <= 0.0)
            return OverlayCapSource::None;
        if (headroomCap > 0.0 && cap == headroomCap)
            return OverlayCapSource::GpuHeadroom;
        if (zinkCap > 0.0 && cap == zinkCap)
            return OverlayCapSource::ZinkPacing;
        if (smoothCadenceCap)
            return OverlayCapSource::SmoothCadence;
        if (profile.adaptive && profile.adaptive_auto_base_fps_cap)
            return OverlayCapSource::Steady;
        if (fractionalRealFramePriorityActive(profile))
            return OverlayCapSource::RealFramePriority;
        if (!profile.adaptive && profile.partitioned_real_fps > 0 &&
                (profile.base_fps_cap == 0 || profile.partitioned_real_fps <= profile.base_fps_cap))
            return OverlayCapSource::Partitioned;
        return OverlayCapSource::BaseFpsCap;
    }
}

namespace {
    // Friendly profile names are optional: without a config file the
    // overlay keeps the TOML name.
    std::filesystem::path profileMetadataPath() noexcept {
        try {
            return ls::findConfigurationFile().parent_path() / ls::profileMetadataFileName;
        } catch (...) {
            return {};
        }
    }
}

void Swapchain::updatePerformanceOverlay(const vk::Vulkan& vk) noexcept {
    // Turning the overlay off also clears an earlier failure, so the next
    // enable tries again.
    if (!this->profile.overlay)
        this->performanceOverlayFailed = false;
    if (!this->profile.overlay || this->performanceOverlayFailed) {
        // Off costs one branch: no worker, no frame stamps, no copies.
        if (this->performanceOverlay) {
            try {
                this->performanceOverlay->setActive(false);
            } catch (...) {
                // The worker is already stopping; presentation continues.
            }
            if (this->performanceOverlay->holdsMemory())
                this->performanceOverlay->releaseIdleMemory(vk);
        }
        return;
    }
    // The overlay is diagnostics: any failure stops only the overlay and
    // the game's present continues unchanged.
    const auto fail = [&](const char* reason) noexcept {
        this->performanceOverlayFailed = true;
        try {
            std::cerr << "MAKO Renderer: MAKO Overlay stopped: " << reason
                      << "; the game continues without it until the overlay is turned off and on\n";
            if (this->performanceOverlay)
                this->performanceOverlay->setActive(false);
        } catch (...) {
        }
    };
    try {
        if (!this->performanceOverlay) {
            if (this->performanceOverlayUnavailable)
                return;
            // A context that cannot draw this time stays quiet until the game
            // recreates its swapchain with the overlay's transfer usage.
            this->performanceOverlayUnavailable = true;
            if (!(this->info.imageUsage & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
                std::cerr << "MAKO Renderer: MAKO Overlay waits for the game to recreate its "
                             "swapchain; current images do not accept transfers\n";
                return;
            }
            try {
                this->performanceOverlay = PerformanceOverlay::create(vk, PerformanceOverlay::Target{
                    .images = this->info.images,
                    .format = this->info.format,
                    .extent = this->info.extent,
                    .encoding = this->colorPipeline.encoding,
                    .telemetryPaths = this->overlayTelemetryPaths.value_or(
                        present_diagnostics::RuntimeHealthPaths{}),
                    .shaderLayerLoaded = present_diagnostics::sharedLibraryLoaded("libvkbasalt.so"),
                    .profileMetadataPath = profileMetadataPath(),
                    .imagesReadable = (this->info.imageUsage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0,
                });
            } catch (const std::exception& error) {
                std::cerr << "MAKO Renderer: MAKO Overlay unavailable: " << error.what() << '\n';
            }
            if (!this->performanceOverlay)
                return;
            this->performanceOverlayUnavailable = false;
            std::clog << "MAKO Renderer: MAKO Overlay enabled; extent="
                      << this->info.extent.width << 'x' << this->info.extent.height
                      << " format=" << static_cast<uint32_t>(this->info.format) << '\n';
        }
        auto& overlay = *this->performanceOverlay;
        // The worker draws immediately on start, including after an off/on toggle.
        const bool starting = !overlay.active();
        overlay.setLayout(this->profile.overlay_style, this->profile.overlay_position, this->profile.overlay_bar_position);
        overlay.setSize(this->profile.overlay_size);
        overlay.setOpacity(this->profile.overlay_opacity);
        const auto now = std::chrono::steady_clock::now();
        if (starting || now >= this->nextOverlayStatus) {
            overlay.publishStatus(this->performanceOverlayStatus());
            this->nextOverlayStatus = now + std::chrono::milliseconds(250);
        }
        if (starting) {
            try {
                overlay.setActive(true);
            } catch (const std::exception& error) {
                std::cerr << "MAKO Renderer: MAKO Overlay worker failed to start: "
                          << error.what() << '\n';
                this->performanceOverlay.reset();
                this->performanceOverlayUnavailable = true;
                return;
            }
        }
        overlay.observeApplicationFrame(now);
    } catch (const std::exception& error) {
        fail(error.what());
    } catch (...) {
        fail("unknown error");
    }
}

VkResult Swapchain::present(const vk::Vulkan& vk,
        const VkQueue queue, const VkSwapchainKHR swapchain,
        void* nextChain, const uint32_t imageIndex,
        const std::span<const VkSemaphore> waitSemaphores) {
    if constexpr (frameGenerationLayer)
        this->updatePerformanceOverlay(vk);
    // Test recordings exist only in a launch armed with MAKO_RECORD_FRAMES.
    if (!frameGenerationLayer || !FrameRecorder::launchSettings().armed)
        return this->presentFrame(vk, queue, swapchain, nextChain, imageIndex, waitSemaphores);
    if (!this->frameRecorder)
        this->frameRecorder = std::make_unique<FrameRecorder>(FrameRecorder::launchSettings());
    // The application renders the top-left application extent of the image.
    const VkExtent2D recorded = this->info.applicationExtent.width && this->info.applicationExtent.height
        ? VkExtent2D{std::min(this->info.applicationExtent.width, this->info.extent.width),
              std::min(this->info.applicationExtent.height, this->info.extent.height)}
        : this->info.extent;
    const auto waits = this->frameRecorder->observe(vk, queue, this->info.images.at(imageIndex),
        this->info.format, this->info.colorSpace, recorded,
        (this->info.imageUsage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0, waitSemaphores);
    return this->presentFrame(vk, queue, swapchain, nextChain, imageIndex, waits);
}

VkResult Swapchain::presentFrame(const vk::Vulkan& vk,
        const VkQueue queue, const VkSwapchainKHR swapchain,
        void* nextChain, const uint32_t imageIndex,
        const std::span<const VkSemaphore> waitSemaphores) {
    const DiagnosticsContextScope diagnosticsContext(
        this->diagnosticsState.contextId
    );
    this->bridgeOutputBatchSize = 1;
    this->outputSourceDeadline.reset();
    // Earlier frames' completions are never anchors; keep the queue short.
    if (this->displayCompletionClock) {
        this->displayCompletionClock->drain();
        if (!this->displayCompletionClock->usable()) {
            this->displayCompletionClock.reset();
            std::clog << "MAKO Renderer: display completion clock: source=x-present; "
                         "active=0; reason=foreign-clock-domain\n";
        }
    }
#if defined(VK_EXT_present_timing) && defined(VK_KHR_present_id2)
    if (this->info.ownedPresentTiming && !this->presentTimingInitialized &&
            this->info.presentMode == VK_PRESENT_MODE_FIFO_KHR) {
        this->presentTimingInitialized = true;
        const auto get = [&](const char* name) { return vk.fi().GetDeviceProcAddr(vk.dev(), name); };
        const bool enabled = this->presentTiming.initialize(vk.dev(), swapchain, {
            .setSize = reinterpret_cast<PFN_vkSetSwapchainPresentTimingQueueSizeEXT>(get("vkSetSwapchainPresentTimingQueueSizeEXT")),
            .properties = reinterpret_cast<PFN_vkGetSwapchainTimingPropertiesEXT>(get("vkGetSwapchainTimingPropertiesEXT")),
            .domains = reinterpret_cast<PFN_vkGetSwapchainTimeDomainPropertiesEXT>(get("vkGetSwapchainTimeDomainPropertiesEXT")),
            .past = reinterpret_cast<PFN_vkGetPastPresentationTimingEXT>(get("vkGetPastPresentationTimingEXT")),
            .calibrate = reinterpret_cast<PFN_vkGetCalibratedTimestampsKHR>(get("vkGetCalibratedTimestampsKHR")),
        });
        std::clog << "MAKO Renderer: presentation timing initialized; owner=renderer; "
                     "transport=VK_EXT_present_timing; active=" << enabled << '\n';
    }
    const bool hadPresentTiming = this->presentTiming.active();
    this->presentTiming.update(this->wsiPresentTimeline, this->frameState.realFrameIndex);
    if (hadPresentTiming && !this->presentTiming.active())
        std::clog << "MAKO Renderer: presentation timing fallback; owner=renderer; "
                     "transport=VK_EXT_present_timing; reason=feedback-or-clock-unavailable\n";
#endif
    this->applyPendingSpatialScaler(vk);
    if (hdrShaderPrecisionSupported(this->colorPipeline, this->hdrExposureDisabled) &&
            this->shaderHdrReducedPrecision != ls::hdrCompactBuffers(this->profile.hdr_quality)) {
        using SetHdrPrecision = VkBool32 (VKAPI_PTR *)(
            VkDevice, VkSwapchainKHR, VkBool32);
        const auto setHdrPrecision = reinterpret_cast<SetHdrPrecision>(
            vk.fi().GetDeviceProcAddr(vk.dev(), "makoSetSwapchainHdrPrecisionV1"));
        const bool accepted = setHdrPrecision &&
            setHdrPrecision(vk.dev(), swapchain, ls::hdrCompactBuffers(this->profile.hdr_quality));
        std::clog << "MAKO Renderer: HDR shader precision: reduced="
                  << ls::hdrCompactBuffers(this->profile.hdr_quality)
                  << "; request_accepted=" << accepted << '\n';
        this->shaderHdrReducedPrecision = ls::hdrCompactBuffers(this->profile.hdr_quality);
    }
    if (presentDiagnosticsEnabled()) {
        const auto requested = present_diagnostics::applicationPresentMode(
            this->info.incomingPresentMode, nextChain);
        if (this->diagnosticsState.applicationPresentMode != requested) {
            this->diagnosticsState.applicationPresentMode = requested;
            // Publish a complete record so the background health line cannot
            // split this startup/live-mode observation between flushed fields.
            try {
                std::ostringstream line;
                line << "MAKO Renderer: present diagnostics: operation=application-present-mode"
                      << " context=" << this->diagnosticsState.contextId
                      << " swapchain=" << swapchain
                      << " requested_present_mode=" << requested.mode
                      << " dynamic_override=" << requested.dynamic
                      << " effective_present_mode=" << static_cast<int64_t>(this->info.presentMode)
                      << " ordered_transport=" << this->privateOrderedTransport
                      << " bridge=" << static_cast<bool>(this->info.gamescopeScalingSurface)
                      << " action=diagnostic-only\n";
                std::cerr << line.str();
            } catch (...) {}
        }
    }
    // Match the immutable create-time choice. Ordered SDR filters Gamescope's
    // dynamic MAILBOX override so the private transport stays ordered. HDR
    // preserves it. A feedback transition cannot change the game-owned
    // VkSwapchainKHR's creation contract.
    // Application damage rectangles are expressed in the virtual source
    // coordinate space. The scaler rewrites the whole native WSI image, so a
    // lower incremental-present region would incorrectly leave most of that
    // image stale. Build a filtered copy of the present-chain prefix: Vulkan
    // input chains are const and may be shared or stored in read-only memory.
    const FilteredPresentPNextChain filteredPresentChain(
        nextChain, this->privateOrderedTransport,
        this->spatialScaler.has_value()
    );
    if (!filteredPresentChain.valid()) {
        throw ls::vulkan_error(
            VK_ERROR_UNKNOWN,
            "cannot safely filter an unknown VkPresentInfoKHR pNext prefix "
            "structure (sType=" + std::to_string(
                static_cast<int>(
                    filteredPresentChain.unsupportedStructureType()
                )
            ) + ")"
        );
    }
    const void* lowerNextChain = filteredPresentChain.head();
#if defined(VK_EXT_present_timing) && defined(VK_KHR_present_id2)
    this->presentTiming.observePresentMode(lowerNextChain);
#endif
    const bool gamescopeHdrTransport =
        this->gamescopeDetected && !this->privateOrderedTransport;

    const auto limiterArrival = DiagnosticsClock::now();
    this->applyGamescopeFocus(limiterArrival);
    if (this->info.gamescopeSession)
        this->updatePartitionedOutputLimit(limiterArrival);
    const bool ownedTimingControlsOutput = this->presentTiming.controlsOutput(
        this->gamescopeRefreshHz.value_or(0));
    const bool compositorOutputTiming = this->info.gamescopeScalingSurface ||
        displayTimingControlsOutput(this->wsiPresentTimingQuery != nullptr,
            this->privateOrderedTransport, this->gamescopeRefreshHz.value_or(0)) ||
        ownedTimingControlsOutput;
    if (this->profile.gpu_headroom_percent > 0 || this->gpuHeadroomResult.state != "off") {
        const bool headroomEnabled = this->profile.gpu_headroom_percent > 0 &&
            !this->steamMenuSuspended && !this->destinationImages.empty() &&
            !this->recoveryState.orderedAcquireRecovery.active() &&
            effectiveFrameGenerationEnabled(this->profile, this->gamescopeRefreshHz);
        const auto headroomLoad = headroomEnabled && this->gpuLoadMonitor
            ? this->gpuLoadMonitor->latest() : GpuHeadroomLoad{};
        // Sample first: a worker publication between the old arrival clock
        // and this load must not look like invalid future telemetry.
        const auto headroomNow = DiagnosticsClock::now();
        const double headroomFloor = std::max(20.0, this->profile.adaptive
            ? static_cast<double>(this->profile.target_fps) / static_cast<double>(
                std::max(size_t{1}, std::min(this->profile.adaptive_max_multiplier,
                    std::min(this->destinationImages.size(),
                        this->adaptiveOrderedWsiGeneratedCapacityLimit.value_or(this->destinationImages.size())) + 1)))
            : 20.0);
        const auto previousHeadroom = this->gpuHeadroomResult;
        const double previousHeadroomCeiling = this->gpuHeadroom.sourceCeilingFps();
        this->gpuHeadroomResult = this->gpuHeadroom.update(headroomNow,
            headroomEnabled ? this->profile.gpu_headroom_percent : 0, headroomLoad, headroomFloor);
        if (!headroomEnabled && this->profile.gpu_headroom_percent > 0)
            this->gpuHeadroomResult.state = "inactive";
        if (this->profile.adaptive && this->adaptiveScheduler && previousHeadroom.capFps > 0 &&
                this->gpuHeadroomResult.capFps == 0 &&
                (this->gpuHeadroomResult.state == "within-budget" ||
                 this->gpuHeadroomResult.state == "telemetry-unavailable"))
            this->adaptiveScheduler->requestHeadroomRecovery(headroomNow, previousHeadroomCeiling);
        if (previousHeadroom.state != this->gpuHeadroomResult.state)
            this->publishRuntimeStatus("gpu-headroom");
        if ((previousHeadroom.capFps > 0) != (this->gpuHeadroomResult.capFps > 0))
            this->realFramePacer.reset();
        if (presentDiagnosticsEnabled() && this->profile.gpu_headroom_percent > 0 &&
                (!this->lastGpuHeadroomDiagnostic ||
                 limiterArrival - *this->lastGpuHeadroomDiagnostic >= std::chrono::seconds(2))) {
            this->lastGpuHeadroomDiagnostic = limiterArrival;
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << "MAKO Renderer: present diagnostics: operation=gpu-headroom"
                 << " context=" << this->diagnosticsState.contextId
                 << " state=" << this->gpuHeadroomResult.state
                 << " reserve_percent=" << this->profile.gpu_headroom_percent
                 << " target_utilization_percent=" << 100 - this->profile.gpu_headroom_percent
                 << " gpu_scope=application-device gpu_metrics_scope=whole-device"
                 << " measured_utilization_percent=";
            if (headroomLoad.percent) line << *headroomLoad.percent;
            else line << "unknown";
            line << " source_cap_fps=" << this->gpuHeadroomResult.capFps
                 << " source_floor_fps=" << headroomFloor << '\n';
            std::cerr << line.str();
        }
    }
    AdaptiveSchedulerSnapshot schedulerSnapshot;
    std::optional<size_t> handoffGenerationLimit;
    bool cadenceBaseCapEligible = false;
    bool automaticBaseCapSuppressed = false;
    if (this->adaptiveScheduler && !this->steamMenuSuspended) {
        schedulerSnapshot = this->adaptiveScheduler->snapshot();
        automaticBaseCapSuppressed =
            effectiveBaseFpsCap(
                this->profile, schedulerSnapshot,
                this->gamescopePresentationFeedback, this->gamescopeRefreshHz
            ) <= 0.0 &&
            effectiveBaseFpsCap(this->profile, this->gamescopeRefreshHz) > 0.0;
        cadenceBaseCapEligible = smoothCadenceBaseCapEligible(
            this->profile,
            this->privateOrderedTransport,
            this->recoveryState.orderedAcquireRecovery.active(),
            this->gamescopeRefreshHz,
            this->gamescopePresentationFeedback
        ) && !automaticBaseCapSuppressed && this->gpuHeadroomResult.capFps <= 0;
        handoffGenerationLimit = smoothCadencePacerHandoffGenerationLimit(
            this->profile,
            this->privateOrderedTransport,
            this->recoveryState.orderedAcquireRecovery.active(),
            this->gamescopeRefreshHz,
            schedulerSnapshot,
            this->gamescopePresentationFeedback,
            this->smoothCadencePacerHandoff.activeGenerationLimit()
        );
    }
    const auto cadenceBaseCap = this->smoothCadenceBaseCap.update(
        limiterArrival,
        cadenceBaseCapEligible,
        this->profile.target_fps,
        {
            .validatedGenerationLimit =
                schedulerSnapshot.validatedGenerationLimit,
            .stableCadenceLimit = schedulerSnapshot.stableCadenceLimit,
            .smoothedBaseFps = schedulerSnapshot.smoothedBaseFps,
            .rampEvaluationActive = schedulerSnapshot.rampEvaluationActive,
            .efficiencyProbeGenerationLimit =
                schedulerSnapshot.efficiencyProbeGenerationLimit,
            .rearmRequired = schedulerSnapshot.rearmRequired,
            .discontinuityRecoveryActive =
                schedulerSnapshot.discontinuityRecoveryActive,
        }
    );
    if (cadenceBaseCap.changed) {
        this->realFramePacer.reset();
        present_diagnostics::adaptiveScheduler().stableCadence(
            cadenceBaseCap.framesPerSecond
                ? "adaptive-smooth-cadence-base-cap"
                : "adaptive-smooth-cadence-base-cap-restored",
            cadenceBaseCap.multiplier > 0
                ? cadenceBaseCap.multiplier - 1
                : 0,
            schedulerSnapshot.smoothedBaseFps,
            schedulerSnapshot.smoothedBaseFps,
            cadenceBaseCap.framesPerSecond
                ? "steady-integer-ladder-qualified"
                : "scheduler-or-transport-guard-restored"
        );
    }
    const double zinkCap = this->info.applicationAcquireWindow && !this->steamMenuSuspended
        ? zinkRefreshLimitedBaseFpsCap(this->profile, this->gamescopeRefreshHz,
            schedulerSnapshot,
            this->privateOrderedTransport && this->info.presentMode == VK_PRESENT_MODE_FIFO_KHR &&
                !compositorOutputTiming && !hasPresentTiming(lowerNextChain),
            this->recoveryState.orderedAcquireRecovery.active())
        : 0.0;
    const bool zinkPacesAdaptive = this->profile.adaptive && zinkCap > 0.0;
    const auto zinkPacedGenerationLimit = zinkPacesAdaptive
        ? std::optional{schedulerSnapshot.efficiencyProbeGenerationLimit.value_or(
            schedulerSnapshot.stableCadenceLimit.value_or(0))}
        : std::nullopt;
    if (zinkPacesAdaptive)
        handoffGenerationLimit.reset();
    const bool plannedVrrProbePause = this->gpuHeadroomResult.capFps <= 0 &&
        !handoffGenerationLimit &&
        smoothCadencePacerHandoffPlannedProbe(
            this->profile,
            this->privateOrderedTransport,
            this->recoveryState.orderedAcquireRecovery.active(),
            this->gamescopeRefreshHz,
            schedulerSnapshot,
            this->gamescopePresentationFeedback,
            this->smoothCadencePacerHandoff.activeGenerationLimit()
        );
    const bool heldNativeProbePause = this->gpuHeadroomResult.capFps <= 0 &&
        !handoffGenerationLimit &&
        fractionalNativeProbeHandoffPause(this->profile, schedulerSnapshot,
            this->smoothCadencePacerHandoff.activeGenerationLimit());
    if (this->gpuHeadroomResult.capFps > 0)
        handoffGenerationLimit.reset();
    // The previous present's waits on MAKO's own generated-image acquires.
    // Zink's worker-thread presents expose a full FIFO queue through them,
    // and only Zink swapchains use them for handoff and drain pacing.
    // Adaptive reads them on every swapchain as FIFO-held source evidence.
    const auto privateAcquireWait =
        std::exchange(this->lastGeneratedAcquireWait, std::nullopt);
    const auto previousRenderFenceWait =
        std::exchange(this->lastRenderFenceWait, std::nullopt);
    const auto presentationWait = this->info.applicationAcquireWindow
        ? privateAcquireWait : std::nullopt;
    const auto handoff = this->smoothCadencePacerHandoff.update(
        limiterArrival, handoffGenerationLimit,
        plannedVrrProbePause || heldNativeProbePause || zinkPacesAdaptive,
        this->gamescopeRefreshHz, presentationWait
    );
    if (handoff.changed) {
        this->realFramePacer.reset();
        present_diagnostics::adaptiveScheduler().stableCadence(
            handoff.active
                ? "adaptive-smooth-cadence-pacer-handoff"
                : "adaptive-smooth-cadence-pacer-restored",
            handoff.generationLimit.value_or(
                handoff.previousGenerationLimit.value_or(0)
            ),
            schedulerSnapshot.smoothedBaseFps,
            schedulerSnapshot.smoothedBaseFps,
            handoff.active
                ? (!this->profile.adaptive_auto_base_fps_cap
                    ? "ordered-vrr-accepted-integer"
                    : (handoff.generationLimit == 1
                        ? "ordered-fifo-target-match"
                        : "ordered-vrr-full-rung"))
                : (handoff.sourceOverrun
                    ? "fifo-source-overrun"
                    : (handoff.presentationBacklog
                        ? "fifo-presentation-backlog"
                        : (zinkPacesAdaptive
                            ? "zink-refresh-limited-cap"
                            : (plannedVrrProbePause
                                ? "planned-vrr-efficiency-probe"
                                : (heldNativeProbePause
                                    ? "fifo-held-native-probe"
                                    : "guard-restored-long-retry")))))
        );
    }
    double baseFpsCap = this->steamMenuSuspended || handoff.active
        ? 0.0
        : cadenceBaseCap.framesPerSecond.value_or(
            effectiveBaseFpsCap(
                this->profile, schedulerSnapshot,
                this->gamescopePresentationFeedback, this->gamescopeRefreshHz
            )
        );
    if (this->info.applicationAcquireWindow && !this->steamMenuSuspended) {
        const double appliedZinkCap = baseFpsCap > 0.0 ? 0.0 : zinkCap;
        if (appliedZinkCap > 0.0)
            baseFpsCap = appliedZinkCap;
        if (std::exchange(this->zinkRefreshLimitedCap, appliedZinkCap) != appliedZinkCap &&
                presentDiagnosticsEnabled()) {
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << "MAKO Renderer: present diagnostics: operation=zink-refresh-limited-cap"
                 << " context=" << this->diagnosticsState.contextId
                 << " cap_fps=" << appliedZinkCap
                 << " refresh_hz=" << this->gamescopeRefreshHz.value_or(0)
                 << " multiplier=" << (this->profile.adaptive
                    ? zinkPacedGenerationLimit.value_or(0) + 1
                    : this->profile.multiplier) << '\n';
            std::cerr << line.str();
        }
    }
    if (this->gpuHeadroomResult.capFps > 0)
        baseFpsCap = baseFpsCap > 0 ? std::min(baseFpsCap, this->gpuHeadroomResult.capFps)
            : this->gpuHeadroomResult.capFps;
    if (this->performanceOverlay) {
        this->overlayLiveCapFps = baseFpsCap;
        this->overlayLiveCapSource = overlayCapSource(baseFpsCap,
            this->gpuHeadroomResult.capFps, this->zinkRefreshLimitedCap,
            cadenceBaseCap.framesPerSecond.has_value(), this->profile);
    }
    auto limiterDeadline = this->realFramePacer.schedule(
        limiterArrival, baseFpsCap, this->gpuHeadroomResult.capFps > 0
    );
    // Sleep in Steady's automatic target/N cap is MAKO's own hold on a
    // source, like a full FIFO. Manual, priority, half-target and Headroom
    // caps are configured policy and never count as that evidence.
    const auto integerCapWait = cadenceBaseCap.framesPerSecond &&
            baseFpsCap == *cadenceBaseCap.framesPerSecond &&
            this->gpuHeadroomResult.capFps <= 0 &&
            limiterDeadline > limiterArrival
        ? limiterDeadline - limiterArrival
        : DiagnosticsClock::duration::zero();
    if (this->info.applicationAcquireWindow) {
        const auto drain = this->cappedFifoBacklogDrain.observe(
            limiterArrival, baseFpsCap, this->gamescopeRefreshHz,
            presentationWait
        );
        if (drain.hold > DiagnosticsClock::duration::zero())
            limiterDeadline = this->realFramePacer.hold(limiterDeadline, drain.hold);
        if ((drain.hold > DiagnosticsClock::duration::zero() || drain.suspended) &&
                presentDiagnosticsEnabled()) {
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << "MAKO Renderer: present diagnostics: operation=fifo-backlog-drain"
                 << " context=" << this->diagnosticsState.contextId
                 << " action=" << (drain.suspended ? "suspend" : "hold")
                 << " hold_ms=" << std::chrono::duration<double, std::milli>(drain.hold).count()
                 << " holds=" << drain.holds
                 << " waited_frames=" << drain.window.waited
                 << " frames=" << drain.window.frames
                 << " source_cap_fps=" << baseFpsCap
                 << " refresh_hz=" << this->gamescopeRefreshHz.value_or(0) << '\n';
            std::cerr << line.str();
        }
    }
    auto sourceRefreshHz = this->gamescopeRefreshHz;
#if defined(VK_EXT_present_timing) && defined(VK_KHR_present_id2)
    if (!sourceRefreshHz && ownedTimingControlsOutput) {
        const double refresh = this->presentTiming.refreshRate(0);
        if (OrderedPresentTimeline::validRate(refresh))
            sourceRefreshHz = static_cast<uint32_t>(std::round(refresh));
    }
#endif
    // These transports already own an output clock. Preparing inside a
    // target-matched automatic cap must not add another CPU output clock.
    const bool sourceDeadlinePreparation = limiterDeadline > limiterArrival &&
        baseCapPacesOutputs(
            this->profile, baseFpsCap,
            (this->privateOrderedTransport || ownedTimingControlsOutput) &&
                !hasPresentTiming(lowerNextChain) &&
                !this->recoveryState.orderedAcquireRecovery.active(),
            sourceRefreshHz, compositorOutputTiming) &&
        orderedGeneratedBatchCanPrepareBeforeCap(
            this->info.requestedMinImageCount, this->info.images.size(),
            generatedFrameCapacityForActivePolicy(this->profile),
            this->recoveryState.generatedImageAdmission.underPressure());
    // Bridge and owned Vulkan timing already space outputs in the compositor.
    // Prepare inside the cap interval without adding a second output clock.
    const bool sourceDeadlinePacing = sourceDeadlinePreparation &&
        !compositorOutputTiming;
    if (sourceDeadlinePreparation && compositorOutputTiming)
        this->outputSourceDeadline = limiterDeadline;
    if (!sourceDeadlinePacing)
        this->realFramePacer.resetOutputs();
    if (!sourceDeadlinePreparation && limiterDeadline > limiterArrival)
        std::this_thread::sleep_until(limiterDeadline);
    // Output deadlines may put the last image before the cap boundary. Keep
    // the existing application-return deadline on every exit, including
    // fallback and exception paths, without adding another frame of latency.
    struct SourceCapCompletion {
        std::optional<DiagnosticsClock::time_point> deadline;
        ~SourceCapCompletion() {
            if (deadline)
                std::this_thread::sleep_until(*deadline);
        }
    } sourceCapCompletion{sourceDeadlinePreparation
        ? std::optional{limiterDeadline} : std::nullopt};

    const auto presentNow = DiagnosticsClock::now();
    // Observe the reserved real-frame cadence, while resource/recovery clocks
    // continue using wall time. Capped work uses the existing limiter's
    // slack; control returns to the game no earlier than that same deadline.
    const auto cadenceNow = sourceDeadlinePreparation
        ? std::max(limiterDeadline, presentNow) : presentNow;
    PresentInvocation invocation{
        .vk = vk,
        .queue = queue,
        .swapchain = swapchain,
        .nextChain = lowerNextChain,
        .imageIndex = imageIndex,
        .waitSemaphores = waitSemaphores,
        .cadenceStarted = cadenceNow,
        .started = startPresentDiagnostic(),
        .originalPresentDeadline = sourceDeadlinePacing
            ? std::optional{limiterDeadline} : std::nullopt,
    };
    // Hands this present's spacing hold to the application layer share on
    // every exit. Only self-paced spacing records one (spacingHoldReplacesIdle).
    struct SpacingHoldRecord {
        std::chrono::steady_clock::duration& target;
        const PresentInvocation& invocation;
        ~SpacingHoldRecord() { this->target = this->invocation.spacingHold; }
    } spacingHoldRecord{this->lastSpacingHold, invocation};
    this->recordPresentCadence(cadenceNow);
    // Observe every real present, including native ones, so the spacing
    // baseline and its slowdown guard see the application's own cadence.
    // Capped frames count at their reserved cadence: a cap interval too
    // short for its own output pacing falls back to this spacing.
    logSourceIntervalSpacing(this->diagnosticsState.contextId,
        this->frameState.realFrameIndex,
        this->sourceIntervalSpacing.observe(cadenceNow,
            !this->steamMenuSuspended &&
            !this->recoveryState.orderedAcquireRecovery.active() &&
            sourceIntervalSpacingApplies(this->profile,
                this->privateOrderedTransport && !hasPresentTiming(lowerNextChain) &&
                    this->info.presentMode == VK_PRESENT_MODE_FIFO_KHR &&
                    !this->info.gamescopeScalingSurface,
                this->info.gamescopeSession, this->gamescopeRefreshHz,
                compositorOutputTiming, handoff.active,
                this->displayCompletionClock && this->displayCompletionClock->usable())));

    if (std::exchange(this->replacementWsiPrimePending, false)) {
        if (presentDiagnosticsEnabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=replacement-wsi-prime"
                      << " context=" << this->diagnosticsState.contextId
                      << " reason=null-old-swapchain"
                      << " spatial_scaling_active=1"
                      << " wait_semaphores=" << waitSemaphores.size()
                      << " frame=" << this->frameState.realFrameIndex
                      << " sequence=" << this->frameState.sequenceIndex
                      << " action=direct-application-present-before-spatial-work\n";
        }
        return this->presentDirectApplicationFrame(
            invocation, "replacement-wsi-prime"
        );
    }

    if (!this->applyPendingColorPipeline(vk))
        return this->presentNativeFrame(invocation);
    if (!this->applyPendingFrameGenerationResources(vk))
        return this->presentNativeFrame(invocation);

    // A post-FG scaler is referenced by generated-image command buffers.
    // Once its replacement reaches the drain phase, stop scheduling new
    // generated work until the previous render fence and the real-image
    // spatial passes have retired. The old scaler continues presenting the
    // current real frame, preserving image continuity without a device-wide
    // idle or a game-owned swapchain recreation.
    if (this->spatialTransition.draining() &&
            spatialScalerTransitionRequiresGeneratedRenderDrain(
                this->spatialFramePipelinePlacement)) {
        if (presentDiagnosticsEnabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=runtime-transition-draining"
                      << " context=" << this->diagnosticsState.contextId
                      << " reason=spatial-scaler"
                      << " generated_render_work_in_flight="
                      << this->frameState.renderFenceInFlight
                      << " frame=" << this->frameState.realFrameIndex
                      << " sequence=" << this->frameState.sequenceIndex
                      << " action=real-frame-only\n";
        }
        return this->presentNativeFrame(invocation);
    }

    // A test recording needs every real frame at the game's own rate.
    if (this->frameRecorder && this->frameRecorder->holdsFrameGeneration())
        return this->presentNativeFrame(invocation);
    // Frame generation is live-disabled; hand the game's own image directly
    // to the driver without copies, model scheduling or generated images. A
    // scaling-engine process may still attach its preallocated WSI-retirement
    // fence so natural resolution changes remain safe.
    if (!effectiveFrameGenerationEnabled(
            this->profile, this->gamescopeRefreshHz) ||
            !this->colorPipeline.generationSupported) {
        return this->presentNativeFrame(invocation);
    }
    // No scheduler observations, multiplier probes, generated acquisitions or
    // interpolation while Gamescope confirms Steam owns input. Keep spatial
    // reconstruction and the real frame, and retain all GPU ownership guards.
    if (this->steamMenuSuspended)
        return this->presentNativeFrame(invocation);
    const auto replacementStabilization =
        this->recoveryState.replacementBackendStabilization.beforeFrame(
            presentNow
        );
    if (replacementStabilization.bypassBackend) {
        if (replacementStabilization.diagnostic &&
                presentDiagnosticsEnabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=replacement-backend-stabilization"
                      << " context=" << this->diagnosticsState.contextId
                      << " duration_ms="
                      << std::chrono::duration<double, std::milli>(
                             ReplacementBackendStabilization::duration
                         ).count()
                      << " spatial_scaling_active="
                      << this->spatialScaler.has_value()
                      << " action=scaled-real-frame-only\n";
        }
        return this->presentNativeFrame(invocation);
    }
    if (replacementStabilization.resumed) {
        this->ensureHistoryWarmup();
        if (presentDiagnosticsEnabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=replacement-backend-stabilization-complete"
                      << " context=" << this->diagnosticsState.contextId
                      << " history_warmup_frames="
                      << AdaptiveScheduler::historyWarmupFrameCount()
                      << " action=resume-private-backend\n";
        }
    }
    if (!this->recoverBackendIfReady(vk))
        return this->presentNativeFrame(invocation);

    bool orderedAcquireRecoveryProbe = false;
    bool boundedOrderedAcquireProbe = false;
    if (this->privateOrderedTransport) {
        const auto recovery =
            this->recoveryState.orderedAcquireRecovery.beforePresent(
                presentNow
            );
        if (recovery.bypassGeneration) {
            // Keep Adaptive's cadence clock current while freezing every
            // multiplier evaluation. No backend work or synthetic swapchain
            // acquire is attempted until the direct-failure retry deadline.
            if (this->adaptiveScheduler) {
                static_cast<void>(
                    this->adaptiveScheduler->planFrame(presentNow, true)
                );
            } else {
                this->recordSkippedGeneratedFrames(this->configuredFixedGeneratedFrames);
            }
            return this->presentNativeFrame(invocation);
        }
        orderedAcquireRecoveryProbe = recovery.limitGeneratedFrames;
        boundedOrderedAcquireProbe = recovery.boundedAcquireProbe;
        if (recovery.beginHistoryWarmup) {
            this->ensureHistoryWarmup();
            this->fixedRefreshBudget.reset();
            if (presentDiagnosticsEnabled()) {
                std::cerr << "MAKO Renderer: present diagnostics: "
                             "operation=ordered-acquire-retry"
                          << " context=" << this->diagnosticsState.contextId
                          << " phase=history-warmup"
                          << " consecutive_failures="
                          << recovery.consecutiveFailures
                          << " bypassed_frames="
                          << recovery.bypassedFrames
                          << " drain_ms="
                          << std::chrono::duration<double, std::milli>(
                                 recovery.drainDuration
                             ).count()
                          << " history_warmup_frames="
                          << AdaptiveScheduler::historyWarmupFrameCount()
                          << " requested_generated=0"
                          << " admitted_generated=0"
                          << " presented_generated=0"
                          << " frame=" << this->frameState.realFrameIndex
                          << " sequence=" << this->frameState.sequenceIndex
                          << " action=warm-history-before-one-frame-probe\n";
            }
        }
    }

    const auto swapchainImage = this->info.images.at(imageIndex);
    // Presentation counters continue across live-off intervals, while the
    // backend's temporal history does not. Index sources by frames actually
    // submitted to the backend so native-only frames cannot invert history.
    const auto& sourceImage = this->sourceImages.at(
        this->frameState.backendFrameIndex % 2
    );
    std::optional<size_t> integerBaseCapGenerationLimit;
    if (this->profile.adaptive && !handoff.active)
        integerBaseCapGenerationLimit = zinkPacesAdaptive
            ? zinkPacedGenerationLimit : this->smoothCadenceBaseCap.activeGenerationLimit();
    auto plan = this->prepareFramePlan(
        cadenceNow, orderedAcquireRecoveryProbe, integerBaseCapGenerationLimit,
        privateAcquireWait, integerCapWait, previousRenderFenceWait
    );
    plan.boundedOrderedAcquireProbe = boundedOrderedAcquireProbe;

    // The Gamescope HDR bridge remains native-first. Normal fixed-refresh
    // Adaptive ordered SDR retains the 3.3 bounded sequential acquisition.
    // Requested VRR uses the same finite application-present ceiling because
    // its lower-image release is not fixed to an output-period ladder; a
    // timeout moves later frames to zero-wait pressure preflight. Fixed and
    // undersized-pool contracts remain unchanged.
    if (!this->generationPipelineReady(
            vk, gamescopeHdrTransport, plan, presentNow)) {
        return this->presentNativeFrame(invocation);
    }

    if (plan.historyWarmupActive && !this->adaptiveScheduler)
        this->recordSkippedGeneratedFrames(plan.requestedGeneratedFrames.size());

    // Resolve prior work before acquiring any generated images or reusing
    // their acquire semaphores. A fence-budget miss must leave no new image
    // held by this plan when it falls back to native presentation.
    // Held-source evidence reads this wait with or without diagnostics, so
    // it cannot use the opt-in timer: a disabled timer reads zero and would
    // make every GPU-bound scene look idle.
    const auto renderFenceStarted = DiagnosticsClock::now();
    const bool renderFenceReady = this->prepareRenderFence(vk);
    plan.renderFenceWaitDuration = DiagnosticsClock::now() - renderFenceStarted;
    this->lastRenderFenceWait = plan.renderFenceWaitDuration;
    if (!renderFenceReady) {
        this->handleRenderFenceBudgetMiss(plan);
        return this->presentNativeFrame(invocation);
    }

    if (this->privateOrderedTransport) {
        plan.configuredAcquireTimeout = orderedGeneratedBatchAcquireBudget(
            this->info.requestedMinImageCount, this->info.images.size(),
            plan.requestedGeneratedFrames.size(), plan.configuredAcquireTimeout
        );
    }
    const bool headroomTightOrderedBatch =
        this->privateOrderedTransport && !orderedAcquireRecoveryProbe &&
        orderedGeneratedBatchNeedsNonblockingAdmission(
            this->info.requestedMinImageCount,
            this->info.images.size(),
            plan.requestedGeneratedFrames.size()
        );
    plan.adaptiveOrderedDeliveryPolicy =
        selectAdaptiveOrderedDeliveryPolicy(
            this->profile.adaptive, this->privateOrderedTransport,
            orderedAcquireRecoveryProbe, gamescopeHdrTransport,
            headroomTightOrderedBatch,
            this->gamescopePresentationFeedback,
            plan.requestedGeneratedFrames.size()
        );
    if (plan.adaptiveOrderedDeliveryPolicy ==
            AdaptiveOrderedDeliveryPolicy::VariableRefreshBounded) {
        plan.configuredAcquireTimeout =
            adaptiveVariableRefreshDeliveryAcquireBudget(
                plan.adaptiveOrderedDeliveryPolicy,
                plan.configuredAcquireTimeout
            );
    }
    const bool adaptivePressureRetry =
        adaptiveOrderedDeliveryNeedsPressurePreflight(
            plan.adaptiveOrderedDeliveryPolicy,
            this->recoveryState.generatedImageAdmission.underPressure(),
            plan.requestedGeneratedFrames.size()
        );
    const bool nativeFirstOrderedBatch = headroomTightOrderedBatch;
    if (nativeFirstOrderedBatch &&
            !this->diagnosticsState.orderedGeneratedAdmissionPolicyLogged &&
            presentDiagnosticsEnabled()) {
        this->diagnosticsState.orderedGeneratedAdmissionPolicyLogged = true;
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=ordered-generated-admission-policy"
                  << " context=" << this->diagnosticsState.contextId
                  << " requested_min_images="
                  << this->info.requestedMinImageCount
                  << " images=" << this->info.images.size()
                  << " planned=" << plan.requestedGeneratedFrames.size()
                  << " acquire_timeout_ns=0"
                  << " action=native-first\n";
    }
    if (gamescopeHdrTransport || nativeFirstOrderedBatch ||
            adaptivePressureRetry) {
        this->preacquireGeneratedImages(
            invocation, plan, true, !adaptivePressureRetry, 0,
            !adaptivePressureRetry
        );
    }
    size_t scheduledGeneratedFrameCount = plan.generatedImagesPreacquired
        ? plan.admittedGeneratedFrameCount
        : plan.requestedGeneratedFrames.size();
    plan.scheduledGeneratedFrames = scheduleAdmittedGeneratedFrames(
        plan.requestedGeneratedFrames, scheduledGeneratedFrameCount
    );
    bool bypassGeneratedFrames = plan.historyWarmupActive ||
        plan.scheduledGeneratedFrames.empty();

    if (orderedAcquireProbeEligible(orderedAcquireRecoveryProbe,
            plan.historyWarmupActive, plan.requestedGeneratedFrames.size())) {
        // After a genuine native drain, one single-image probe uses the
        // configured acquire contract or one confirmed display period. Failure
        // is terminal for this attempt and returns to backoff instead of
        // leaving recovery permanently probe-pending.
        const uint64_t recoveryAcquireTimeout = boundedOrderedAcquireProbe
            ? orderedRecoveryAcquireTimeout(
                this->gamescopeRefreshHz, plan.configuredAcquireTimeout
            )
            : 0;
        this->preacquireGeneratedImages(
            invocation, plan, false, false, recoveryAcquireTimeout
        );
        if (plan.admittedGeneratedFrameCount == 0) {
            const auto probeFinishedAt = DiagnosticsClock::now();
            const auto miss = this->recoveryState.orderedAcquireRecovery
                .reportNonblockingProbeUnavailable(probeFinishedAt);
            if (miss.quarantined) {
                this->fixedRefreshBudget.reset();
                if (presentDiagnosticsEnabled()) {
                    std::cerr << "MAKO Renderer: present diagnostics: "
                                 "operation=ordered-acquire-quarantine"
                              << " context="
                              << this->diagnosticsState.contextId
                              << " phase=native-drain"
                              << " reason=bounded-recovery-probe-timeout"
                              << " acquire_timeout_ns="
                              << recoveryAcquireTimeout
                              << " acquire_ms="
                              << std::chrono::duration<double, std::milli>(
                                     plan.preacquireDuration
                                 ).count()
                              << " consecutive_failures="
                              << miss.consecutiveFailures
                              << " retry_ms="
                              << std::chrono::duration<double, std::milli>(
                                     miss.retryDelay
                                 ).count()
                              << " bypassed_frames="
                              << miss.bypassedFrames
                              << " recovery_ms="
                              << std::chrono::duration<double, std::milli>(
                                     miss.recoveryDuration
                                 ).count()
                              << " requested_generated="
                              << plan.requestedGeneratedFrames.size()
                              << " admitted_generated=0"
                              << " presented_generated=0"
                              << " frame="
                              << this->frameState.realFrameIndex
                              << " sequence="
                              << this->frameState.sequenceIndex
                              << " action=native-drain\n";
                }
            }
            return this->presentNativeFrame(invocation);
        }
        scheduledGeneratedFrameCount = plan.admittedGeneratedFrameCount;
        plan.scheduledGeneratedFrames = scheduleAdmittedGeneratedFrames(
            plan.requestedGeneratedFrames, scheduledGeneratedFrameCount
        );
        bypassGeneratedFrames = false;
    }

    if (!bypassGeneratedFrames) {
        const auto scheduleStarted = startPresentDiagnostic();
        try {
            attachMappedFrameInput(*this->instance, this->ctx.get(), this->profile);
            this->instance->scheduleFrames(
                this->ctx.get(), plan.scheduledGeneratedFrames.timestamps(),
                this->frameState.backendSourceInterval(
                    invocation.cadenceStarted
                )
            );
        } catch (const std::exception& error) {
            std::cerr << "MAKO Renderer: temporarily bypassing frame generation after "
                         "backend scheduling failure; native presentation retained: "
                      << error.what() << '\n';
            this->recoveryState.backendPending = true;
            this->recoveryState.historyWarmupRemaining = 0;
            if (this->adaptiveScheduler) {
                this->reportAdaptiveDelivery(plan, 0);
                this->adaptiveScheduler->cancelHistoryWarmup();
            } else {
                this->recordSkippedGeneratedFrames(plan.admittedGeneratedFrameCount);
            }
            return this->retireAcquiredImagesAndPresent(invocation, plan, "backend-schedule-failure");
        }
        this->frameState.backendFrameIndex++;
        this->frameState.backendSourceCadence = invocation.cadenceStarted;
        plan.scheduleFramesDuration = finishPresentDiagnostic(
            scheduleStarted
        );
        logSlowPresentOperation(
            "schedule-frames", this->frameState.realFrameIndex,
            this->frameState.sequenceIndex, scheduleStarted
        );
    }

    const auto sourceCopyStarted = startPresentDiagnostic();
    this->submitSourceCopy(invocation, swapchainImage, sourceImage);
    plan.submitSourceCopyDuration = finishPresentDiagnostic(
        sourceCopyStarted
    );
    // Fixed refresh shows each output at a vblank, so spaced outputs step by
    // whole refreshes from a displayed time. VRR shows them when submitted:
    // the source-clock deadlines are already exact there.
    const auto displayStepHz = this->gamescopePresentationFeedback.variableRefreshRequested()
        ? std::optional<uint32_t>{} : this->gamescopeOutputRate();
    const auto displayStepPeriod = displayStepHz.value_or(0) > 0
        ? std::optional{std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(1.0 / static_cast<double>(*displayStepHz)))}
        : std::nullopt;
    // A recent display time fixes the vblank phase for the first output.
    const auto displayedVblank = [&]() -> std::optional<DiagnosticsClock::time_point> {
        if (!displayStepPeriod || !this->displayCompletionClock ||
                !this->displayCompletionClock->usable())
            return std::nullopt;
        const auto shown = this->displayCompletionClock->latestShown();
        if (!shown || DiagnosticsClock::now() - *shown > std::chrono::seconds(2))
            return std::nullopt;
        return shown;
    }();
    // A compositor-limited split can alternate one and two outputs. Keep
    // one clock across both turns, including the real-only turns.
    const bool limitedSplit = this->partitionedOutputLimitFps &&
        *this->partitionedOutputLimitFps > baseFpsCap;
    const bool capOutputClock = sourceDeadlinePacing && !plan.historyWarmupActive &&
            (limitedSplit || this->profile.adaptive || plan.scheduledGeneratedFrames.size() ==
                this->configuredFixedGeneratedFrames) &&
            plan.scheduledGeneratedFrames.size() ==
                plan.requestedGeneratedFrames.size();
    double capOutputFps = this->profile.adaptive
        ? std::min<double>(this->profile.target_fps,
            this->gamescopeRefreshHz.value_or(this->profile.target_fps))
        : baseFpsCap * this->profile.multiplier;
    if (this->partitionedOutputLimitFps)
        capOutputFps = std::min<double>(capOutputFps, *this->partitionedOutputLimitFps);
    if (capOutputClock) {
        invocation.pacedOutputs = this->realFramePacer.scheduleOutputs(
            DiagnosticsClock::now(), limiterDeadline, capOutputFps,
            plan.scheduledGeneratedFrames.size() + 1,
            limitedSplit || (this->adaptiveScheduler &&
                this->adaptiveScheduler->snapshot().targetOutputClockActive));
        // A cap output clock on whole refreshes keeps one vblank phase, which
        // can sit on a latch whenever the cap deadline rebases. Every capped
        // batch, real-only ones included, therefore moves a first output near
        // the latch back to its mid-refresh slot: never later, so nothing is
        // held, and all of them alike because they share that phase. Holding
        // one no longer ready by its slot a refresh later instead held a
        // 40 FPS cap at 60 Hz, where outputs fill every refresh, into its
        // batch lengths (16.7/33.3 ms game intervals).
        if (invocation.pacedOutputs && displayedVblank && displayStepPeriod &&
                SourceIntervalOutputSpacing::onRefreshGrid(
                    invocation.pacedOutputs->interval, displayStepHz.value_or(0))) {
            const auto first = SourceIntervalOutputSpacing::latchSafeOutput(
                invocation.pacedOutputs->first, *displayedVblank, *displayStepPeriod);
            if (first >= DiagnosticsClock::now())
                invocation.pacedOutputs->first = first;
        }
        if (invocation.pacedOutputs)
            invocation.originalPresentDeadline = invocation.pacedOutputs->at(
                invocation.pacedOutputs->count - 1);
        // Its deadlines come from the cap clock alone, which can sit on a
        // Gamescope vblank latch and pair outputs again. Step the rest from
        // the first output's display time: the cap only spaces a batch when
        // the game idles at least an output interval, so moving the real
        // frame up to a refresh past its deadline keeps the cap cadence.
        if (invocation.pacedOutputs && this->displayCompletionClock &&
                this->displayCompletionClock->usable() &&
                SourceIntervalOutputSpacing::displayStep(invocation.pacedOutputs->interval,
                    invocation.pacedOutputs->count, displayStepHz.value_or(0))) {
            invocation.displayRefreshPeriod = displayStepPeriod;
        }
    } else {
        this->realFramePacer.resetOutputs();
    }
    // A pending cap probe resolves from this frame's own cap slack.
    if (const auto idle = this->sourceIntervalSpacing.observeCapSlack(sourceDeadlinePreparation
            ? std::optional{limiterDeadline - limiterArrival} : std::nullopt);
            idle && presentDiagnosticsEnabled()) {
        std::ostringstream line;
        line.imbue(std::locale::classic());
        line << "MAKO Renderer: present diagnostics: operation=source-interval-spacing"
             << " context=" << this->diagnosticsState.contextId
             << " state=cap-probe result=" << (*idle ? "idle" : "work-bound")
             << " frame=" << this->frameState.realFrameIndex << '\n';
        std::cerr << line.str();
    }
    // Self-paced FIFO, or a cap interval too short for the cap's own output
    // pacing (a game arriving close to its deadline): each frame's own count
    // matches the interpolation timestamps its plan already spaced across
    // this source interval. The cap still returns control no earlier than
    // its deadline.
    if (!invocation.pacedOutputs && !plan.historyWarmupActive &&
            plan.scheduledGeneratedFrames.size() == plan.requestedGeneratedFrames.size()) {
        invocation.pacedOutputs = this->sourceIntervalSpacing.schedule(
            DiagnosticsClock::now(), plan.scheduledGeneratedFrames.size() + 1,
            displayStepHz, sourceDeadlinePreparation
                ? this->sourceIntervalSpacing.capSpacingDeadline(
                    limiterArrival, limiterDeadline - limiterArrival)
                : std::nullopt,
            displayedVblank,
            // Fractional mixes batch sizes, and its real-only frames go out
            // when ready: holding its spaced batches for their mid-refresh
            // slot would shift them against those frames by up to a refresh.
            !(this->profile.adaptive && !this->profile.adaptive_auto_base_fps_cap),
            // Whichever cap applies (manual, Steady, priority, Zink or
            // Headroom) times this frame's arrival on its deadline.
            std::isfinite(baseFpsCap) && baseFpsCap > 0.0
                ? std::optional{std::chrono::duration_cast<DiagnosticsClock::duration>(
                    std::chrono::duration<double>(1.0 / baseFpsCap))}
                : std::nullopt);
        if (invocation.pacedOutputs)
            invocation.originalPresentDeadline = invocation.pacedOutputs->at(
                invocation.pacedOutputs->count - 1);
        logSourceIntervalSpacing(this->diagnosticsState.contextId,
            this->frameState.realFrameIndex, this->sourceIntervalSpacing.takeFirstHold());
        // Without a cap the game would have idled in its own limiter for
        // this hold. With one, it returns at the cap deadline either way.
        invocation.spacingHoldReplacesIdle = invocation.pacedOutputs &&
            !sourceDeadlinePreparation;
        if (sourceDeadlinePreparation && this->sourceIntervalSpacing.observeCapSpacing(
                    limiterDeadline - limiterArrival, invocation.pacedOutputs.has_value()) &&
                presentDiagnosticsEnabled()) {
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << "MAKO Renderer: present diagnostics: operation=source-interval-spacing"
                 << " context=" << this->diagnosticsState.contextId
                 << " state=cap-idle result=self-limited"
                 << " frame=" << this->frameState.realFrameIndex << '\n';
            std::cerr << line.str();
        }
        // Gamescope steps the rest from the first output's display time.
        if (invocation.pacedOutputs && displayStepPeriod)
            invocation.displayRefreshPeriod = displayStepPeriod;
        // A capped batch that still pairs on consecutive refreshes may come
        // from a game idling in its own limiter. Returning it a few ms early
        // once tells: a work-bound game arrives that much earlier. Nothing
        // is held, and the outputs move earlier by the same lead. Without
        // time for that, control returns a few ms late instead and the
        // outputs, already presented, stay where they are.
        const auto outputInterval = baseFpsCap > 0.0
            ? std::chrono::duration_cast<DiagnosticsClock::duration>(std::chrono::duration<double>(
                1.0 / (baseFpsCap * static_cast<double>(plan.scheduledGeneratedFrames.size() + 1))))
            : DiagnosticsClock::duration::zero();
        const auto now = DiagnosticsClock::now();
        if (!invocation.pacedOutputs && sourceDeadlinePacing &&
                !plan.scheduledGeneratedFrames.empty() && this->displayCompletionClock &&
                this->displayCompletionClock->usable() &&
                SourceIntervalOutputSpacing::displayStep(outputInterval,
                    plan.scheduledGeneratedFrames.size() + 1, displayStepHz.value_or(0)))
            if (const auto lead = this->sourceIntervalSpacing.capProbe(
                    limiterArrival, limiterDeadline - limiterArrival, limiterDeadline - now)) {
                if (*lead > DiagnosticsClock::duration::zero()) {
                    invocation.originalPresentDeadline = limiterDeadline - *lead;
                    sourceCapCompletion.deadline = limiterDeadline - *lead;
                } else {
                    // Preparing may already have passed the deadline.
                    sourceCapCompletion.deadline = std::max(limiterDeadline, now) - *lead;
                }
            }
    }
    // A batch ready after its first slot on the cap's output clock, with
    // no spacing above, would hold each output to the deadline control
    // returns at and show all together after a source interval without a
    // new image (Fractional 4.5x at 120 Hz). The running clock's later
    // slots, or else the time left up to that deadline, a cap probe's
    // included, space it; control's return stays on sourceCapCompletion.
    if (!invocation.pacedOutputs && capOutputClock && !bypassGeneratedFrames &&
            !plan.scheduledGeneratedFrames.empty() && invocation.originalPresentDeadline) {
        const auto lateReadyAt = DiagnosticsClock::now();
        invocation.pacedOutputs = this->realFramePacer.scheduleLateOutputs(
            lateReadyAt, *invocation.originalPresentDeadline, capOutputFps,
            plan.scheduledGeneratedFrames.size() + 1);
        if (invocation.pacedOutputs)
            invocation.originalPresentDeadline = invocation.pacedOutputs->at(
                invocation.pacedOutputs->count - 1);
        const auto batches = invocation.pacedOutputs ? ++this->lateOutputBatches : 0;
        if (presentDiagnosticsEnabled() && (batches == 1 || (batches > 0 && batches % 100 == 0))) {
            std::ostringstream line;
            line.imbue(std::locale::classic());
            line << "MAKO Renderer: present diagnostics: operation=late-output-batch"
                 << " context=" << this->diagnosticsState.contextId
                 << " batches=" << batches
                 << " outputs=" << invocation.pacedOutputs->count
                 << " clock=" << (invocation.pacedOutputs->first < lateReadyAt ? "kept" : "deadline")
                 << " interval_ms=" << std::chrono::duration<double, std::milli>(
                        invocation.pacedOutputs->interval).count()
                 << " frame=" << this->frameState.realFrameIndex << '\n';
            std::cerr << line.str();
        }
    }
    if (bypassGeneratedFrames) {
        // A real frame planned without generated output, as in an 80 + 40
        // Fractional mix, acquires no private image: its FIFO-held source
        // evidence is a zero wait, not a missing observation. A warm-up or
        // an admission that dropped requested frames stays missing.
        if (!plan.historyWarmupActive && plan.requestedGeneratedFrames.empty())
            this->lastGeneratedAcquireWait =
                std::chrono::steady_clock::duration::zero();
        return this->presentHistoryOnly(invocation, plan);
    }
    this->bridgeOutputBatchSize = plan.scheduledGeneratedFrames.size() + 1;
    return this->presentGeneratedFrames(
        invocation, plan, gamescopeHdrTransport
    );
}

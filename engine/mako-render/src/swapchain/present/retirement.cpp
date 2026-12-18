/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "swapchain/swapchain.hpp"
#include "swapchain/present/internal.hpp"
#include "swapchain/retirement.hpp"
#include "adaptive_scheduler.hpp"
#include "gamescope_scaling_surface.hpp"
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

VkResult Swapchain::queuePresentWithRetirementFence(
        const vk::Vulkan& vk, const VkQueue queue,
        const VkPresentInfoKHR& incomingPresentInfo) {
    VkPresentInfoKHR presentInfo = incomingPresentInfo;
    // Use qualified scheduler state, not this frame's batch size: occasional
    // real-only turns must not release Fractional output timing.
    const auto outputPolicy = gamescopeBridgeOutputPolicy(
        this->profile, this->gamescopeRefreshHz,
        this->adaptiveScheduler && !this->steamMenuSuspended &&
                fractionalNativePresentationEligible(this->profile)
            ? this->adaptiveScheduler->snapshot() : AdaptiveSchedulerSnapshot{},
        this->gpuHeadroomResult.capFps);
    this->generatedLeadReady.reset();
    VkPresentTimeGOOGLE presentTime{};
    VkPresentTimesInfoGOOGLE presentTimes{
        .sType = VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE,
        .pNext = presentInfo.pNext,
        .swapchainCount = 1,
        .pTimes = &presentTime,
    };
#if defined(VK_EXT_present_timing) && defined(VK_KHR_present_id2)
    VkPresentTimingInfoEXT timing{};
    uint64_t timingId{};
    VkPresentId2KHR presentId{
        .sType = VK_STRUCTURE_TYPE_PRESENT_ID_2_KHR,
        .pNext = presentInfo.pNext,
        .swapchainCount = 1,
        .pPresentIds = &timingId,
    };
    VkPresentTimingsInfoEXT timings{
        .sType = VK_STRUCTURE_TYPE_PRESENT_TIMINGS_INFO_EXT,
        .pNext = &presentId,
        .swapchainCount = 1,
        .pTimingInfos = &timing,
    };
    if (this->presentTiming.controlsOutput(this->gamescopeRefreshHz.value_or(0)) &&
            !this->info.gamescopeScalingSurface &&
            this->info.presentMode == VK_PRESENT_MODE_FIFO_KHR &&
            presentInfo.swapchainCount == 1 && !hasPresentTiming(presentInfo.pNext)) {
        const double refresh = this->presentTiming.refreshRate(this->gamescopeRefreshHz.value_or(0));
        const auto ceiling = this->gamescopeRefreshHz
            ? this->gamescopeRefreshHz : (OrderedPresentTimeline::validRate(refresh)
                ? std::optional{static_cast<uint32_t>(std::round(refresh))} : std::nullopt);
        const auto policy = gamescopeBridgeOutputPolicy(this->profile, ceiling,
            this->adaptiveScheduler && !this->steamMenuSuspended &&
                    fractionalNativePresentationEligible(this->profile)
                ? this->adaptiveScheduler->snapshot() : AdaptiveSchedulerSnapshot{},
            this->gpuHeadroomResult.capFps);
        this->wsiPresentTimeline.observeSourceBatch(DiagnosticsClock::now(), this->frameState.realFrameIndex);
        const auto slot = this->wsiPresentTimeline.schedule(DiagnosticsClock::now(),
            this->presentTiming.outputRate(policy.outputFps), refresh,
            this->bridgeOutputBatchSize, policy.generatedTimeline, this->outputSourceDeadline);
        if (slot) {
            std::this_thread::sleep_until(slot->submitAt);
            if (this->presentTiming.prepare(slot->presentAt, this->wsiPresentTimeline, timing, timingId)) {
                this->orderedPresentationDeadline = slot->presentAt;
                this->generatedLeadReady = slot->generatedLeadReady;
                presentInfo.pNext = &timings;
            }
        }
    }
#endif
    if (displayTimingControlsOutput(this->wsiPresentTimingQuery != nullptr,
            this->privateOrderedTransport, this->gamescopeRefreshHz.value_or(0)) &&
            !this->info.gamescopeScalingSurface &&
            presentInfo.swapchainCount == 1 &&
            !hasPresentTiming(presentInfo.pNext)) {
        const auto slot = this->wsiPresentTimeline.schedule(
            DiagnosticsClock::now(),
            outputPolicy.outputFps,
            *this->gamescopeRefreshHz, this->bridgeOutputBatchSize,
            outputPolicy.generatedTimeline, this->outputSourceDeadline);
        if (slot) {
            this->orderedPresentationDeadline = slot->presentAt;
            this->generatedLeadReady = slot->generatedLeadReady;
            // Google timing creates feedback even when diagnostics are off.
            // Drain our namespace in bounded batches so old WSI versions
            // cannot retain a history proportional to session length.
            if (++this->wsiTimingPresentsSinceDrain >= 32) {
                this->wsiTimingPresentsSinceDrain = 0;
                if (!discardOwnedDisplayTiming(this->wsiPresentTimingQuery,
                        vk.dev(), presentInfo.pSwapchains[0])) {
                    this->wsiPresentTimingQuery = nullptr;
                    return this->queuePresentWithRetirementFence(
                        vk, queue, incomingPresentInfo);
                }
            }
            std::this_thread::sleep_until(slot->submitAt);
            presentTime.desiredPresentTime = static_cast<uint64_t>(
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    slot->presentAt.time_since_epoch()).count());
            presentInfo.pNext = &presentTimes;
            if (!this->wsiPresentTimingLogged) {
                std::cerr << "MAKO Renderer: Gamescope WSI ordered output timing enabled; "
                             "owner=renderer; transport=VK_GOOGLE_display_timing\n";
                this->wsiPresentTimingLogged = true;
            }
        }
    }
    this->lastLowerPresentRetirementProtected = false;
    // The MAKO Overlay copies its panel after the frame's own work. Its copy
    // consumes the frame's wait semaphores, so every later step waits on the
    // overlay semaphore instead, including rejected-present cleanup.
    VkSemaphore overlayReady = VK_NULL_HANDLE;
    if (this->performanceOverlay && presentInfo.swapchainCount == 1 &&
            presentInfo.pImageIndices) {
        overlayReady = this->performanceOverlay->prepare(vk, queue,
            presentInfo.pImageIndices[0],
            std::span<const VkSemaphore>(presentInfo.pWaitSemaphores,
                presentInfo.waitSemaphoreCount),
            this->overlayGeneratedPresent);
        if (overlayReady != VK_NULL_HANDLE) {
            presentInfo.waitSemaphoreCount = 1;
            presentInfo.pWaitSemaphores = &overlayReady;
        }
    }
    // The protocol mode applies to one surface commit. Preparing only the
    // application's outer present would leave the remaining generated/real
    // outputs unannotated and allow the compositor to replace them.
    if (this->info.gamescopeScalingSurface) {
        for (uint32_t i = 0; i < presentInfo.swapchainCount; ++i) {
            const auto prepared = this->info.gamescopeScalingSurface->preparePresent(
                    this->info.surface, presentInfo.pSwapchains[i],
                    outputPolicy.outputFps,
                    this->gamescopeRefreshHz.value_or(0),
                    this->bridgeOutputBatchSize, outputPolicy.generatedTimeline,
                    this->frameState.realFrameIndex,
                    &this->orderedPresentationDeadline, this->outputSourceDeadline,
                    &this->generatedLeadReady,
                    !this->profile.adaptive && !this->profile.dynamic_cadence_recovery,
                    this->profile.partitioned_real_fps ? &this->bridgeLimiterFps : nullptr);
            if (prepared != VK_SUCCESS)
                return completeRejectedPresent(vk.df().QueueSubmit,
                    queue, presentInfo, prepared);
        }
    }
    if (this->presentRetirementFences.empty() ||
            presentInfo.swapchainCount != 1 ||
            !presentInfo.pImageIndices) {
        return vk.df().QueuePresentKHR(queue, &presentInfo);
    }

    if (const auto* upstreamFence =
            findSwapchainPresentFenceInfo(presentInfo.pNext)) {
        // Exactly one present fence can be associated with each swapchain in
        // a present operation. Preserve the upstream owner's fence unchanged.
        // For the final lower present it is already the spec-defined proof
        // that the caller may destroy this swapchain; MAKO retains only its
        // own earlier fences and the compositor grace period after destroy.
        if (!this->externalPresentFenceLogged) {
            std::cerr << "MAKO Renderer: upstream presentation fence observed; "
                         "preserving owner and enabling guarded live resource "
                         "recreation on protected final presents\n";
            this->externalPresentFenceLogged = true;
        }
        const auto result = vk.df().QueuePresentKHR(queue, &presentInfo);
        this->lastLowerPresentRetirementProtected =
            upstreamPresentFenceProtectsSwapchain(upstreamFence) &&
            presentFenceWillSignal(result);
        return result;
    }

    const uint32_t imageIndex = presentInfo.pImageIndices[0];
    if (imageIndex >= this->presentRetirementFences.size())
        return vk.df().QueuePresentKHR(queue, &presentInfo);

    auto& slot = this->presentRetirementFences.at(imageIndex);
    try {
        if (slot.associated) {
            if (!slot.fence.wait(vk, 0)) {
                if (!this->presentRetirementBusyLogged) {
                    std::cerr << "MAKO Renderer: presentation retirement fence "
                                 "remained busy after image reacquisition; "
                                 "this present will not trigger live recreation\n";
                    this->presentRetirementBusyLogged = true;
                }
                return vk.df().QueuePresentKHR(queue, &presentInfo);
            }
            slot.associated = false;
        }
        if (slot.used)
            slot.fence.reset(vk);
    } catch (const std::exception& error) {
        std::cerr << "MAKO Renderer: presentation retirement fence preparation "
                     "failed; this present will not trigger live recreation: "
                  << error.what() << '\n';
        return vk.df().QueuePresentKHR(queue, &presentInfo);
    }

    const VkFence fence = slot.fence.handle();
    const VkSwapchainPresentFenceInfoEXT fenceInfo{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT,
        .pNext = presentInfo.pNext,
        .swapchainCount = 1,
        .pFences = &fence,
    };
    auto protectedPresentInfo = presentInfo;
    protectedPresentInfo.pNext = &fenceInfo;
    const auto result = vk.df().QueuePresentKHR(queue, &protectedPresentInfo);
    slot.used = true;
    slot.associated = presentFenceWillSignal(result);
    this->lastLowerPresentRetirementProtected = slot.associated;
    if (slot.associated)
        this->presentRetirementBusyLogged = false;
    return result;
}

bool Swapchain::waitForPresentRetirement(
        const vk::Vulkan& vk, const uint64_t timeoutNs) {
    const auto started = std::chrono::steady_clock::now();
    for (auto& slot : this->presentRetirementFences) {
        if (!slot.associated)
            continue;

        const uint64_t remaining = remainingSwapchainRetirementTimeoutNs(
            timeoutNs,
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - started
            ).count()
        );
        try {
            if (!slot.fence.wait(vk, remaining))
                return false;
        } catch (const std::exception& error) {
            std::cerr << "MAKO Renderer: presentation retirement fence wait "
                         "failed: " << error.what() << '\n';
            return false;
        }
        slot.associated = false;
    }
    if (timeoutNs == 0) {
        // Presentation can finish while history-only backend work is still
        // running. Do not enter closeContext's bounded wait from a present.
        try {
            if (!this->sourceImages.empty() &&
                    (!this->instance ||
                     !this->instance->contextReady(this->ctx.get())))
                return false;
            if (this->frameState.renderFenceInFlight &&
                    !this->renderFence->wait(vk, 0))
                return false;
            for (const auto& pass : this->spatialScalingPasses) {
                if (pass.completionInFlight &&
                        !pass.completionFence.wait(vk, 0))
                    return false;
            }
        } catch (const std::exception& error) {
            std::cerr << "MAKO Renderer: private work retirement poll failed: "
                      << error.what() << '\n';
            return false;
        }
    }
    return true;
}

std::vector<vk::Fence> Swapchain::takePendingPresentRetirementFences() {
    std::vector<vk::Fence> pending;
    for (auto& slot : this->presentRetirementFences) {
        if (slot.associated)
            pending.push_back(std::move(slot.fence));
    }
    // Every slot that kept its fence is idle and closes with this context.
    std::erase_if(this->presentRetirementFences,
        [](const PresentRetirementFence& slot) { return slot.associated; });
    return pending;
}

VkResult Swapchain::retireAcquiredImagesAndPresent(const PresentInvocation& invocation,
        const PresentationFramePlan& plan, const std::string_view reason) {
    if (!preacquiredImagesRequireRetirement(
            plan.generatedImagesPreacquired, plan.admittedGeneratedFrameCount))
        return this->presentNativeFrame(invocation);
    if (invocation.originalPresentDeadline)
        invocation.waitForOutput(*invocation.originalPresentDeadline);

    const auto& vk = invocation.vk;
    const uint32_t originalImageIndex = invocation.imageIndex;
    const VkImage originalImage = this->info.images.at(originalImageIndex);
    const auto acquiredImageIndices = std::span{plan.preacquiredGeneratedImages}
        .first(plan.admittedGeneratedFrameCount);

    VkSemaphore spatialScalingReady = VK_NULL_HANDLE;
    if (this->spatialScaler) {
        auto& scalingPass = this->spatialScalingPasses.at(
            originalImageIndex
        );
        this->prepareSpatialScalingPass(vk, scalingPass);
        this->recordSpatialScalingPass(vk, scalingPass, originalImage);
        scalingPass.commandBuffer.submit(
            vk, invocation.waitSemaphores, VK_NULL_HANDLE, 0,
            std::array{scalingPass.readySemaphore.handle()},
            VK_NULL_HANDLE, 0, scalingPass.completionFence.handle(), invocation.queue
        );
        scalingPass.completionInFlight = true;
        spatialScalingReady = scalingPass.readySemaphore.handle();
    }

    this->renderFence->reset(vk);
    const VkSemaphore originalReady = this->presentReadyByImage.at(originalImageIndex).handle();

    for (size_t i = 0; i < acquiredImageIndices.size(); ++i) {
        const bool first = i == 0;
        const bool last = i + 1 == acquiredImageIndices.size();
        auto& pass = this->passes.at(i);
        const auto acquiredImage = this->info.images.at(
            acquiredImageIndices[i]
        );

        std::array<vk::Barrier, 2> preBarriers{};
        size_t preBarrierCount = 0;
        if (first) {
            preBarriers.at(preBarrierCount++) = barrierHelper(
                originalImage,
                VK_ACCESS_NONE,
                VK_ACCESS_TRANSFER_READ_BIT,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
            );
        }
        preBarriers.at(preBarrierCount++) = barrierHelper(
            acquiredImage,
            VK_ACCESS_NONE,
            VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
        );

        std::array<vk::Barrier, 2> postBarriers{};
        size_t postBarrierCount = 0;
        postBarriers.at(postBarrierCount++) = barrierHelper(
                acquiredImage,
                VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_MEMORY_READ_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
        );
        if (last) {
            postBarriers.at(postBarrierCount++) = barrierHelper(
                originalImage,
                VK_ACCESS_TRANSFER_READ_BIT,
                VK_ACCESS_MEMORY_READ_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
            );
        }

        auto& commandBuffer = pass.commandBuffer;
        commandBuffer.begin(vk);
        commandBuffer.blitImage(
            vk, std::span{preBarriers}.first(preBarrierCount),
            {originalImage, acquiredImage}, this->info.extent,
            std::span{postBarriers}.first(postBarrierCount)
        );
        commandBuffer.end(vk);

        std::vector<VkSemaphore> waits{
            pass.acquireSemaphore.handle()
        };
        if (first) {
            if (spatialScalingReady != VK_NULL_HANDLE) {
                waits.push_back(spatialScalingReady);
            } else {
                waits.insert(
                    waits.end(), invocation.waitSemaphores.begin(),
                    invocation.waitSemaphores.end()
                );
            }
        } else {
            waits.push_back(this->passes.at(i - 1).copyComplete.handle());
        }
        commandBuffer.submit(
            vk, waits, VK_NULL_HANDLE, 0,
            std::array{this->presentReadyByImage.at(acquiredImageIndices[i]).handle(),
                last ? originalReady : pass.copyComplete.handle()},
            VK_NULL_HANDLE, 0,
            last ? this->renderFence->handle() : VK_NULL_HANDLE,
            invocation.queue
        );
    }
    this->frameState.renderFenceInFlight = true;

    GeneratedPresentBatch batch{acquiredImageIndices.size(), true};
    for (const uint32_t acquiredImageIndex : acquiredImageIndices) {
        const VkSemaphore waitSemaphore = this->presentReadyByImage.at(acquiredImageIndex).handle();
        const VkPresentInfoKHR acquiredPresentInfo{
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .pNext = nullptr,
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &waitSemaphore,
            .swapchainCount = 1,
            .pSwapchains = &invocation.swapchain,
            .pImageIndices = &acquiredImageIndex,
        };
        const auto acquiredResult = this->queuePresentWithRetirementFence(
            vk, invocation.queue, acquiredPresentInfo
        );
        if (!batch.recordPresent(acquiredResult)) {
            throw ls::vulkan_error(
                acquiredResult, "vkQueuePresentKHR() failed"
            );
        }
    }

    const VkPresentInfoKHR originalPresentInfo{
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .pNext = invocation.nextChain,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &originalReady,
        .swapchainCount = 1,
        .pSwapchains = &invocation.swapchain,
        .pImageIndices = &originalImageIndex,
    };
    const auto result = this->queuePresentWithRetirementFence(
        vk, invocation.queue, originalPresentInfo
    );
    if (!presentFenceWillSignal(result))
        throw ls::vulkan_error(result, "vkQueuePresentKHR() failed");

    if (presentDiagnosticsEnabled()) {
        std::cerr << "MAKO Renderer: present diagnostics: "
                     "operation=retire-acquired-images"
                  << " context=" << this->diagnosticsState.contextId
                  << " images=" << acquiredImageIndices.size()
                  << " reason=" << reason << '\n';
    }
    this->frameState.realFrameIndex++;
    return resultAfterPresentRejection(batch.rejection, result);
}

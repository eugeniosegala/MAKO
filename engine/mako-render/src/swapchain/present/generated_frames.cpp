/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "swapchain/swapchain.hpp"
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
    constexpr uint32_t displayAnchorMissLimit = 30;
}

void Swapchain::anchorOutputsToDisplay(const PresentInvocation& invocation,
        const DiagnosticsClock::time_point submittedAt) {
    // An empty ordered queue shows the first output within a refresh and a
    // half. Later means a backlog: keep the source-clock deadlines, so the
    // batch never holds the game beyond the schedule's own bound.
    const auto period = *invocation.displayRefreshPeriod;
    const auto latestShown = submittedAt + period + period / 2;
    const auto waitStarted = std::chrono::steady_clock::now();
    const auto shown = this->displayCompletionClock->waitForCompletionAfter(submittedAt,
        std::min(invocation.pacedOutputs->at(1), latestShown + std::chrono::milliseconds(2)));
    if (invocation.spacingHoldReplacesIdle)
        invocation.spacingHold += std::chrono::steady_clock::now() - waitStarted;
    const bool anchored = shown && *shown <= latestShown;
    const auto events = anchored ? ++this->displayAnchors : ++this->displayAnchorMisses;
    if (presentDiagnosticsEnabled() && (events == 1 || events % 1000 == 0)) {
        std::ostringstream line;
        line.imbue(std::locale::classic());
        line << "MAKO Renderer: present diagnostics: operation=display-completion-anchor"
             << " context=" << this->diagnosticsState.contextId
             << " state=" << (anchored ? "anchored" : "missed")
             << " anchors=" << this->displayAnchors
             << " misses=" << this->displayAnchorMisses
             << " frame=" << this->frameState.realFrameIndex << '\n';
        std::cerr << line.str();
    }
    if (!anchored) {
        // A compositor that never reports completions would leave every
        // batch on source-clock deadlines, which pair again on some vblank
        // phases. Fall back to unspaced ordered FIFO for this swapchain.
        if (++this->displayAnchorConsecutiveMisses >= displayAnchorMissLimit) {
            this->displayCompletionClock.reset();
            std::clog << "MAKO Renderer: display completion clock: source=x-present; "
                         "active=0; reason=missing-completions\n";
        }
        return;
    }
    this->displayAnchorConsecutiveMisses = 0;
    const auto planned = *invocation.pacedOutputs;
    invocation.pacedOutputs = SourceIntervalOutputSpacing::anchorToDisplay(
        planned, *shown, period);
    invocation.originalPresentDeadline = invocation.pacedOutputs->at(
        invocation.pacedOutputs->count - 1);
    // A cap output clock keeps its period and takes the displayed phase.
    this->realFramePacer.retimeOutputClock(
        SourceIntervalOutputSpacing::capClockAfterDisplay(planned, *shown, period));
}

VkResult Swapchain::presentGeneratedFrames(
        const PresentInvocation& invocation,
        const PresentationFramePlan& plan,
        const bool gamescopeHdrTransport) {
    const bool adaptiveVariableRefreshBounded =
        plan.adaptiveOrderedDeliveryPolicy ==
            AdaptiveOrderedDeliveryPolicy::VariableRefreshBounded;
    auto maximumAcquireDuration = plan.preacquireDuration;
    auto totalAcquireDuration = plan.preacquireDuration;
    // Record this present's private acquire wait on every exit; the next
    // present reads it as FIFO backlog evidence.
    struct AcquireWaitRecord {
        std::optional<DiagnosticsClock::duration>& target;
        const DiagnosticsClock::duration& total;
        ~AcquireWaitRecord() { target = total; }
    } acquireWaitRecord{this->lastGeneratedAcquireWait, totalAcquireDuration};
    auto generatedSubmitDuration = DiagnosticsClock::duration::zero();
    auto generatedPresentDuration = DiagnosticsClock::duration::zero();
    auto originalPresentDuration = DiagnosticsClock::duration::zero();
    bool acquireDeadlineExceeded = false;
    uint64_t lastAcquireTimeout = 0;
    const auto reportOrderedAcquire = [&](const bool timedOut,
            const bool budgetExhausted,
            const size_t presentedGeneratedFrames) {
        if (!this->privateOrderedTransport)
            return;

        const auto observedAt = DiagnosticsClock::now();
        const bool transitionRecoveryActive = this->recoveryState
            .orderedAcquireRecovery.transitionRecoveryActive();
        const auto observation =
            this->recoveryState.orderedAcquireRecovery.observe(
                observedAt, timedOut, acquireDeadlineExceeded,
                plan.boundedOrderedAcquireProbe
            );
        if (transitionRecoveryActive && (timedOut || budgetExhausted) &&
                this->adaptiveScheduler) {
            static_cast<void>(this->adaptiveScheduler
                ->rejectActiveRampForTransportMiss(observedAt));
        }
        if (observation.recovered && transitionRecoveryActive &&
                this->adaptiveScheduler) {
            this->adaptiveScheduler->beginTransportRecovery(
                observedAt, true
            );
        }
        if (observation.quarantined) {
            this->fixedRefreshBudget.reset();
            if (presentDiagnosticsEnabled()) {
                std::cerr << "MAKO Renderer: present diagnostics: "
                             "operation=ordered-acquire-quarantine"
                          << " context=" << this->diagnosticsState.contextId
                          << " phase=native-drain"
                          << " reason="
                          << (budgetExhausted
                                ? "budget-exhausted"
                                : "generated-image-timeout")
                          << " acquire_total_ms="
                          << std::chrono::duration<double, std::milli>(
                                 totalAcquireDuration
                             ).count()
                          << " acquire_max_ms="
                          << std::chrono::duration<double, std::milli>(
                                 maximumAcquireDuration
                             ).count()
                          << " acquire_budget_ms="
                          << (plan.configuredAcquireTimeout
                                ? static_cast<double>(
                                      *plan.configuredAcquireTimeout
                                  ) / 1'000'000.0
                                : 0.0)
                          << " acquire_attempt_timeout_ms="
                          << static_cast<double>(lastAcquireTimeout) /
                                1'000'000.0
                          << " consecutive_failures="
                          << observation.consecutiveFailures
                          << " retry_ms="
                          << std::chrono::duration<double, std::milli>(
                                 observation.retryDelay
                             ).count()
                          << " bypassed_frames="
                          << observation.bypassedFrames
                          << " recovery_ms="
                          << std::chrono::duration<double, std::milli>(
                                 observation.recoveryDuration
                             ).count()
                          << " requested_generated="
                          << plan.requestedGeneratedFrames.size()
                          << " admitted_generated="
                          << plan.admittedGeneratedFrameCount
                          << " presented_generated="
                          << presentedGeneratedFrames
                          << " transition_authorized="
                          << transitionRecoveryActive
                          << " frame=" << this->frameState.realFrameIndex
                          << " sequence=" << this->frameState.sequenceIndex
                          << " action=native-drain\n";
            }
        } else if (observation.recovered && presentDiagnosticsEnabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=ordered-acquire-recovered"
                      << " context=" << this->diagnosticsState.contextId
                      << " consecutive_failures="
                      << observation.consecutiveFailures
                      << " requested_generated="
                      << plan.requestedGeneratedFrames.size()
                      << " admitted_generated="
                      << plan.admittedGeneratedFrameCount
                      << " presented_generated="
                      << presentedGeneratedFrames
                      << " action=generated-resume\n";
        }
    };

    GeneratedPresentBatch batch{
        plan.scheduledGeneratedFrames.size(), plan.generatedImagesPreacquired
    };
    const uint64_t nextSourceTimeline = batch.nextSourceTimeline(this->frameState.backendTimelineIndex);
    const uint64_t finalTimelineValue = nextSourceTimeline - 1;
    VkSemaphore previousCopy = VK_NULL_HANDLE;
    while (batch.needsCopy()) {
        const size_t i = batch.copied;
        auto& destinationImage = this->destinationImages.at(i);
        auto& pass = this->passes.at(i);

        uint32_t acquiredImageIndex{};
        VkResult result{};
        bool acquireBudgetExhausted = false;
        if (plan.generatedImagesPreacquired) {
            acquiredImageIndex = plan.preacquiredGeneratedImages.at(i);
            result = VK_SUCCESS;
        } else {
            // Recovery classification is active even when diagnostics are
            // disabled, so this one clock sample cannot use the opt-in timer.
            const auto acquireStarted = DiagnosticsClock::now();
            const auto consumedAcquireNanoseconds =
                std::chrono::duration_cast<std::chrono::nanoseconds>(
                    totalAcquireDuration
                ).count();
            const auto remainingAcquireBudget =
                remainingGeneratedImageAcquireBudget(
                    plan.configuredAcquireTimeout,
                    consumedAcquireNanoseconds > 0
                        ? static_cast<uint64_t>(consumedAcquireNanoseconds)
                        : 0
                );
            acquireBudgetExhausted = remainingAcquireBudget &&
                *remainingAcquireBudget == 0;
            const uint64_t acquireTimeout = orderedGeneratedImageAcquireTimeout(
                this->gamescopeRefreshHz, remainingAcquireBudget
            );
            lastAcquireTimeout = acquireTimeout;
            if (acquireBudgetExhausted) {
                result = VK_TIMEOUT;
                acquireDeadlineExceeded = true;
            } else {
                result = invocation.vk.df().AcquireNextImageKHR(
                    invocation.vk.dev(), invocation.swapchain,
                    acquireTimeout, pass.acquireSemaphore.handle(),
                    VK_NULL_HANDLE, &acquiredImageIndex
                );
            }
            const auto acquireDuration =
                DiagnosticsClock::now() - acquireStarted;
            maximumAcquireDuration = std::max(
                maximumAcquireDuration, acquireDuration
            );
            totalAcquireDuration += acquireDuration;
            if (plan.configuredAcquireTimeout) {
                const auto acquireBudget =
                    std::chrono::duration_cast<DiagnosticsClock::duration>(
                        std::chrono::nanoseconds(
                            *plan.configuredAcquireTimeout
                        )
                    );
                if (totalAcquireDuration >= acquireBudget)
                    acquireDeadlineExceeded = true;
            }
            if (acquireBudgetExhausted && presentDiagnosticsEnabled()) {
                std::cerr << "MAKO Renderer: present diagnostics: "
                             "operation=ordered-acquire-budget-exhausted"
                          << " context=" << this->diagnosticsState.contextId
                          << " phase=acquire"
                          << " acquire_total_ms="
                          << std::chrono::duration<double, std::milli>(
                                 totalAcquireDuration
                             ).count()
                          << " acquire_max_ms="
                          << std::chrono::duration<double, std::milli>(
                                 maximumAcquireDuration
                             ).count()
                          << " budget_ms="
                          << static_cast<double>(
                                 *plan.configuredAcquireTimeout
                             ) / 1'000'000.0
                          << " requested_generated="
                          << plan.requestedGeneratedFrames.size()
                          << " admitted_generated="
                          << plan.admittedGeneratedFrameCount
                          << " presented_generated=" << i
                          << " frame=" << this->frameState.realFrameIndex
                          << " sequence=" << this->frameState.sequenceIndex
                          << " action=stop-acquiring\n";
            }
            logSlowPresentOperation(
                "acquire-generated-image", this->frameState.realFrameIndex,
                this->frameState.sequenceIndex,
                acquireStarted, result, i, acquiredImageIndex
            );
        }

        if (plan.configuredAcquireTimeout &&
                (result == VK_TIMEOUT || result == VK_NOT_READY)) {
            // Record this normal batch's delivery loss before changing its
            // transport state. Otherwise intermittent timeouts separated by
            // healthy batches disappear from Adaptive's multiplier evaluation
            // even though generated outputs were lost.
            this->reportAdaptiveDelivery(plan, i);
            if (adaptiveVariableRefreshBounded) {
                const bool logPressure = this->recoveryState
                    .generatedImageAdmission.reportUnavailable();
                this->handleGeneratedImageAdmissionPressure(
                    plan, i, logPressure, false,
                    false,
                    lastAcquireTimeout,
                    "adaptive-fallback"
                );
            } else {
                reportOrderedAcquire(
                    !acquireBudgetExhausted, acquireBudgetExhausted, i
                );
            }
            // Backend work is already scheduled on this ordered path, so drain
            // its final timeline value. Fixed-refresh Adaptive retains the 3.3
            // ordered recovery contract. A bounded VRR timeout instead arms
            // zero-wait admission for later frames without changing the
            // scheduler's validated load. Fixed and explicit recovery probes
            // retain their direct transport contracts.
            const size_t skippedFrames =
                plan.scheduledGeneratedFrames.size() - i;
            if (!this->adaptiveScheduler)
                this->recordSkippedGeneratedFrames(skippedFrames);
            const auto fallbackSubmitStarted = startPresentDiagnostic();
            this->finishOriginalFrameCopy(invocation, pass.commandBuffer,
                finalTimelineValue, previousCopy);
            generatedSubmitDuration += finishPresentDiagnostic(
                fallbackSubmitStarted
            );

            logPresentFallback(
                this->frameState.realFrameIndex, this->frameState.sequenceIndex, i, skippedFrames,
                finalTimelineValue, "initial-timeout", "scheduled"
            );
            this->frameState.sequenceIndex += skippedFrames;
            this->frameState.backendTimelineIndex = nextSourceTimeline;

            result = this->presentOriginalImage(
                invocation,
                this->gamescopeDetected || i == 0
                    ? invocation.nextChain : nullptr,
                &originalPresentDuration
            );
            if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
                throw ls::vulkan_error(result, "vkQueuePresentKHR() failed");

            const auto presentWorkDuration = finishPresentDiagnostic(
                invocation.started
            );
            logSlowPresentOperation(
                "present-total", this->frameState.realFrameIndex, this->frameState.sequenceIndex,
                invocation.started, result
            );
            logSlowPresentBreakdown(
                this->diagnosticsState.contextId,
                this->frameState.realFrameIndex,
                this->frameState.sequenceIndex, presentWorkDuration,
                {
                    .renderFence = plan.renderFenceWaitDuration,
                    .schedule = plan.scheduleFramesDuration,
                    .sourceCopy = plan.submitSourceCopyDuration,
                    .acquire = totalAcquireDuration,
                    .generatedSubmit = generatedSubmitDuration,
                    .generatedPresent = generatedPresentDuration,
                    .originalPresent = originalPresentDuration,
                }
            );
            if (presentDiagnosticsEnabled()) {
                std::cerr << "MAKO Renderer: present diagnostics: "
                             "operation=generated-delivery-miss"
                          << " context=" << this->diagnosticsState.contextId
                          << " reason="
                          << (acquireBudgetExhausted
                                ? "acquire-budget-exhausted"
                                : "acquire-timeout")
                          << " planned="
                          << plan.requestedGeneratedFrames.size()
                          << " on_time=" << i
                          << " deadline_ms="
                          << static_cast<double>(
                                acquireBudgetExhausted
                                    ? *plan.configuredAcquireTimeout
                                    : lastAcquireTimeout
                             ) / 1'000'000.0
                          << " deadline_scope="
                          << (acquireBudgetExhausted
                                ? "application-present"
                                : "generated-image")
                          << " application_present_budget_ms="
                          << static_cast<double>(
                                plan.configuredAcquireTimeout.value_or(0)
                             ) / 1'000'000.0
                          << '\n';
            }
            this->frameState.realFrameIndex++;
            return result;
        }
        if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
            if (batch.recordRejection(result))
                break;
            throw ls::vulkan_error(
                result, "vkAcquireNextImageKHR() failed"
            );
        }

        const auto acquiredSwapchainImage = this->info.images.at(
            acquiredImageIndex
        );
        auto& commandBuffer = pass.commandBuffer;
        commandBuffer.begin(invocation.vk);
        vk::acquireExternalImage(invocation.vk, commandBuffer.handle(), destinationImage.handle(),
            VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        if (this->spatialScaler &&
                this->spatialFramePipelinePlacement ==
                    SpatialFramePipelinePlacement::PostFrameGeneration) {
            this->spatialScaler->recordSourceToPresentation(
                invocation.vk, commandBuffer,
                destinationImage.handle(), acquiredSwapchainImage
            );
        } else {
            const std::array preBarriers{
                barrierHelper(destinationImage.handle(),
                    VK_ACCESS_NONE,
                    VK_ACCESS_TRANSFER_READ_BIT,
                    VK_IMAGE_LAYOUT_GENERAL,
                    VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                ),
                barrierHelper(acquiredSwapchainImage,
                    VK_ACCESS_NONE,
                    VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_IMAGE_LAYOUT_UNDEFINED,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
                ),
            };
            const std::array postBarriers{
                barrierHelper(acquiredSwapchainImage,
                    VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_ACCESS_MEMORY_READ_BIT,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_IMAGE_LAYOUT_PRESENT_SRC_KHR
                ),
            };
            commandBuffer.blitImage(invocation.vk,
                preBarriers,
                {destinationImage.handle(), acquiredSwapchainImage},
                destinationImage.getExtent(),
                postBarriers
            );
        }

        const std::array waitSemaphores{
            pass.acquireSemaphore.handle(), previousCopy
        };
        const size_t waitSemaphoreCount = previousCopy != VK_NULL_HANDLE ? 2 : 1;
        const bool last = i + 1 == plan.scheduledGeneratedFrames.size();
        const VkSemaphore generatedReady = this->presentReadyByImage.at(acquiredImageIndex).handle();
        const std::array signalSemaphores{
            generatedReady,
            last ? this->presentReadyByImage.at(invocation.imageIndex).handle()
                 : pass.copyComplete.handle()
        };

        commandBuffer.end(invocation.vk);
        const auto generatedSubmitStarted = startPresentDiagnostic();
        commandBuffer.submit(invocation.vk,
            std::span{waitSemaphores}.first(waitSemaphoreCount),
            this->syncSemaphore->handle(),
            this->frameState.backendTimelineIndex,
            signalSemaphores, VK_NULL_HANDLE, 0,
            last ? this->renderFence->handle() : VK_NULL_HANDLE,
            invocation.queue
        );
        if (last)
            this->frameState.renderFenceInFlight = true;
        else
            previousCopy = pass.copyComplete.handle();
        generatedSubmitDuration += finishPresentDiagnostic(
            generatedSubmitStarted
        );
        logSlowPresentOperation(
            "submit-generated-copy", this->frameState.realFrameIndex,
            this->frameState.sequenceIndex,
            generatedSubmitStarted, std::nullopt, i
        );

        const VkPresentInfoKHR presentInfo{
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .pNext = !this->gamescopeDetected && i == 0
                ? invocation.nextChain : nullptr,
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &generatedReady,
            .swapchainCount = 1,
            .pSwapchains = &invocation.swapchain,
            .pImageIndices = &acquiredImageIndex,
        };
        if (invocation.pacedOutputs)
            invocation.waitForOutput(invocation.pacedOutputs->at(i));
        else if (invocation.originalPresentDeadline)
            invocation.waitForOutput(*invocation.originalPresentDeadline);
        // A plain clock: diagnostic timers read zero with diagnostics off.
        const auto generatedSubmittedAt = DiagnosticsClock::now();
        const auto generatedPresentStarted = startPresentDiagnostic();
        {
            // Lets the MAKO Overlay count generated outputs separately.
            struct GeneratedPresentMark {
                bool& flag;
                ~GeneratedPresentMark() { this->flag = false; }
            } mark{this->overlayGeneratedPresent = true};
            result = this->queuePresentWithRetirementFence(
                invocation.vk, invocation.queue, presentInfo
            );
        }
        const auto oneGeneratedPresentDuration = finishPresentDiagnostic(
            generatedPresentStarted
        );
        generatedPresentDuration += oneGeneratedPresentDuration;
        logSlowPresentOperation(
            "present-generated-image", this->frameState.realFrameIndex,
            this->frameState.sequenceIndex,
            generatedPresentStarted, result, i, acquiredImageIndex
        );
        if (!batch.recordPresent(result))
            throw ls::vulkan_error(result, "vkQueuePresentKHR() failed");
        if (!this->adaptiveScheduler && (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR))
            this->diagnosticsState.fixedGeneratedFrames++;
        if (i == 0 && invocation.displayRefreshPeriod && invocation.pacedOutputs &&
                invocation.pacedOutputs->count > 1 && this->displayCompletionClock &&
                (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR))
            this->anchorOutputsToDisplay(invocation, generatedSubmittedAt);

        this->frameState.sequenceIndex++;
        this->frameState.backendTimelineIndex++;
    }

    if (batch.copied < batch.scheduled) {
        // A sequential acquire or present was rejected. No later image is
        // held, but the backend has already scheduled the whole batch.
        this->finishOriginalFrameCopy(invocation,
            this->passes.at(batch.copied).commandBuffer, finalTimelineValue, previousCopy);
        this->frameState.sequenceIndex += batch.scheduled - batch.copied;
        this->frameState.backendTimelineIndex = nextSourceTimeline;
    }
    const auto originalResult = this->presentOriginalImage(
        invocation,
        this->gamescopeDetected || batch.copied == 0 ? invocation.nextChain : nullptr,
        &originalPresentDuration
    );
    const auto result = resultAfterPresentRejection(batch.rejection, originalResult);
    if (!presentFenceWillSignal(result))
        throw ls::vulkan_error(result, "vkQueuePresentKHR() failed");

    if (batch.rejectedPass) {
        if (batch.rejection == VK_ERROR_OUT_OF_DATE_KHR && presentDiagnosticsEnabled()) {
            std::cerr << "MAKO Renderer: present diagnostics: "
                         "operation=generated-present-recreation-drain"
                      << " context=" << this->diagnosticsState.contextId
                      << " frame=" << this->frameState.realFrameIndex
                      << " sequence=" << this->frameState.sequenceIndex
                      << " pass=" << *batch.rejectedPass
                      << " generated_result=" << batch.rejection
                      << " original_result=" << originalResult
                      << " action=return-application-image-before-recreation\n";
        }
        if (this->adaptiveScheduler)
            this->reportAdaptiveDelivery(plan, batch.accepted);
        else
            this->recordSkippedGeneratedFrames(batch.scheduled - batch.accepted);
        this->frameState.realFrameIndex++;
        return result;
    }

    const auto presentWorkDuration = finishPresentDiagnostic(
        invocation.started
    );
    logSlowPresentOperation(
        "present-total", this->frameState.realFrameIndex,
        this->frameState.sequenceIndex, invocation.started, result
    );
    if (adaptiveVariableRefreshBounded) {
        if (plan.scheduledGeneratedFrames.size() ==
                plan.requestedGeneratedFrames.size()) {
            const size_t requiredStableBatches =
                adaptiveVariableRefreshBounded
                    ? generatedImageAdmissionRecoveryBatches(
                        this->info.images.size(),
                        plan.requestedGeneratedFrames.size()
                    )
                    : 1;
            this->reportGeneratedImageAdmissionAvailable(
                requiredStableBatches
            );
        }
    } else {
        reportOrderedAcquire(
            false, false, plan.scheduledGeneratedFrames.size()
        );
    }
    if (this->adaptiveScheduler)
        this->reportAdaptiveDelivery(plan, plan.scheduledGeneratedFrames.size());
    else
        this->fixedRefreshBudget.reportDelivery(batch.accepted);
    logSlowPresentBreakdown(
        this->diagnosticsState.contextId, this->frameState.realFrameIndex,
        this->frameState.sequenceIndex, presentWorkDuration,
        {
            .renderFence = plan.renderFenceWaitDuration,
            .schedule = plan.scheduleFramesDuration,
            .sourceCopy = plan.submitSourceCopyDuration,
            .acquire = totalAcquireDuration,
            .generatedSubmit = generatedSubmitDuration,
            .generatedPresent = generatedPresentDuration,
            .originalPresent = originalPresentDuration,
        }
    );
    this->frameState.realFrameIndex++;
    return result;
}

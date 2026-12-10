/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "swapchain/retirement.hpp"

#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <future>
#include <iostream>
#include <string>
#include <string_view>

using namespace mako::layer;

namespace {
    VkResult extensionQueryResult = VK_SUCCESS;
    VkResult extensionListResult = VK_SUCCESS;
    VkResult VKAPI_CALL enumerateLoaderExtensions(const char* layerName, uint32_t* count,
            VkExtensionProperties* properties) {
        if (layerName)
            return VK_ERROR_LAYER_NOT_PRESENT;
        if (extensionQueryResult != VK_SUCCESS)
            return extensionQueryResult;
        *count = 1;
        if (properties) {
            std::strcpy(properties[0].extensionName, "VK_KHR_surface");
            return extensionListResult;
        }
        return VK_SUCCESS;
    }
    void expect(const bool condition, const std::string& message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            std::exit(1);
        }
    }

    void generatedPresentBatchTests() {
        constexpr size_t outputs = 3;
        constexpr uint64_t firstOutput = 11;
        for (const bool preacquired : {false, true}) {
            for (size_t rejected = 0; rejected < outputs; ++rejected) {
                GeneratedPresentBatch batch{outputs, preacquired};
                while (batch.needsCopy()) {
                    const auto result = batch.copied == rejected
                        ? VK_ERROR_OUT_OF_DATE_KHR : VK_SUBOPTIMAL_KHR;
                    expect(batch.recordPresent(result), "a queued present lost its copy");
                }
                const size_t expected = preacquired ? outputs : rejected + 1;
                expect(batch.copied == expected && batch.accepted == expected - 1 &&
                    batch.rejectedPass == rejected,
                    "recreation must return every held image and stop further acquisitions");
                expect(batch.nextSourceTimeline(firstOutput + batch.copied) == firstOutput + outputs,
                    "recreation reused a timeline value already scheduled by the backend");
                for (auto result : {VK_SUCCESS, VK_SUBOPTIMAL_KHR, VK_ERROR_OUT_OF_DATE_KHR})
                    expect(resultAfterPresentRejection(batch.rejection, result) == VK_ERROR_OUT_OF_DATE_KHR,
                        "the application lost the generated image's recreation request");
                expect(resultAfterPresentRejection(batch.rejection, VK_ERROR_DEVICE_LOST) == VK_ERROR_DEVICE_LOST,
                    "recreation masked an original present failure");
            }
        }
        for (size_t acquired = 0; acquired < outputs; ++acquired) {
            GeneratedPresentBatch batch{outputs, false};
            for (size_t i = 0; i < acquired; ++i)
                expect(batch.recordPresent(VK_SUCCESS), "successful generated present was dropped");
            expect(batch.recordRejection(VK_ERROR_OUT_OF_DATE_KHR), "acquire rejection was dropped");
            expect(!batch.needsCopy() && batch.copied == acquired && batch.accepted == acquired &&
                batch.rejectedPass == acquired &&
                batch.nextSourceTimeline(firstOutput + acquired) == firstOutput + outputs,
                "a rejected acquire must drain all scheduled work without consuming an image");
        }
        GeneratedPresentBatch held{outputs, true};
        while (held.needsCopy())
            expect(held.recordPresent(VK_ERROR_OUT_OF_DATE_KHR), "rejection lost a held image");
        expect(held.rejectedPass == 0 && held.accepted == 0 && held.copied == outputs,
            "repeated rejections must retain the first rejection and return every held image");

        const std::array queuedRejections{
            VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT,
#ifdef VK_EXT_present_timing
            VK_ERROR_PRESENT_TIMING_QUEUE_FULL_EXT,
#endif
            VK_ERROR_OUT_OF_DATE_KHR, VK_ERROR_SURFACE_LOST_KHR
        };
        for (size_t i = 0; i < queuedRejections.size(); ++i) {
            const auto error = queuedRejections[i];
            GeneratedPresentBatch partial{outputs, false};
            expect(presentFenceWillSignal(error) && partial.recordPresent(error) &&
                !partial.needsCopy() && partial.copied == 1 && partial.accepted == 0 &&
                resultAfterPresentRejection(partial.rejection, VK_SUCCESS) == error,
                "queued WSI rejections must drain the batch and preserve the driver's error");
            for (size_t j = 0; j < queuedRejections.size(); ++j) {
                expect(resultAfterPresentRejection(error, queuedRejections[j]) ==
                    queuedRejections[std::max(i, j)], "a later present masked a higher priority rejection");
            }
        }

        GeneratedPresentBatch normal{outputs, false};
        expect(!normal.recordPresent(VK_ERROR_DEVICE_LOST) && normal.copied == 0,
            "a failed queue operation consumed a copy");
        while (normal.needsCopy())
            expect(normal.recordPresent(VK_SUCCESS), "failed to accept a normal generated present");
        expect(!normal.rejectedPass && normal.accepted == outputs &&
            resultAfterPresentRejection(normal.rejection, VK_SUBOPTIMAL_KHR) == VK_SUBOPTIMAL_KHR,
            "successful delivery must preserve the original present result");
    }
    uint32_t pendingTimings = 0;
    uint32_t timingCalls = 0;
    bool timingQueryFails = false;
    uint32_t submitCalls{};
    uint32_t consumedWaits{};
    uint32_t failSubmit{};
    VkResult submitFailure{VK_ERROR_DEVICE_LOST};
    std::vector<VkFence> signaledFences;
    VkResult VKAPI_CALL rejectSubmit(VkQueue, uint32_t count,
            const VkSubmitInfo* info, VkFence fence) {
        ++submitCalls;
        expect(count == 1 && info->sType == VK_STRUCTURE_TYPE_SUBMIT_INFO &&
            info->commandBufferCount == 0 && info->signalSemaphoreCount == 0,
            "rejected present must only consume waits and signal retirement fences");
        if (submitCalls == failSubmit)
            return submitFailure;
        for (uint32_t i = 0; i < info->waitSemaphoreCount; ++i) {
            expect(info->pWaitSemaphores[i] != VK_NULL_HANDLE &&
                info->pWaitDstStageMask[i] == VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                "rejected present lost a binary wait or used the wrong stage");
        }
        consumedWaits += info->waitSemaphoreCount;
        if (fence != VK_NULL_HANDLE)
            signaledFences.push_back(fence);
        return VK_SUCCESS;
    }

    // Wine forwards an uninitialised pResults array; a stale negative entry
    // made VKD3D-Proton rebuild its swapchain after every present (#141).
    void presentResultTests() {
        constexpr auto stale = static_cast<VkResult>(-1945219888);
        std::array<VkResult, 3> results{};
        VkPresentInfoKHR present{
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .swapchainCount = 1, .pResults = results.data(),
        };
        for (auto sentinel : {stale, VK_ERROR_UNKNOWN, VK_SUBOPTIMAL_KHR}) {
            results.fill(sentinel);
            writePresentResult(present, 0, VK_SUCCESS);
            expect(results[0] == VK_SUCCESS && results[1] == sentinel,
                "a successful present must overwrite its stale result entry");
        }
        for (auto result : {VK_SUBOPTIMAL_KHR, VK_ERROR_OUT_OF_DATE_KHR}) {
            results.fill(stale);
            writePresentResult(present, 0, result);
            expect(results[0] == result, "a present result was not reported");
        }
        results.fill(stale);
        writePresentResult(present, 1, VK_SUCCESS);
        expect(results[1] == stale, "a result was written past swapchainCount");

        present.swapchainCount = 3;
        results.fill(stale);
        writePresentResult(present, 0, VK_SUCCESS);
        writeRemainingPresentResults(present, 1, VK_ERROR_INITIALIZATION_FAILED);
        expect(results[0] == VK_SUCCESS &&
            results[1] == VK_ERROR_INITIALIZATION_FAILED &&
            results[2] == VK_ERROR_INITIALIZATION_FAILED,
            "an interrupted batch must fill every remaining result");
        results.fill(stale);
        writeRemainingPresentResults(present, 3, VK_ERROR_UNKNOWN);
        expect(std::all_of(results.begin(), results.end(),
            [&](auto r) { return r == stale; }),
            "filling from the end of the batch must write nothing");

        present.pResults = nullptr;
        writePresentResult(present, 0, VK_SUCCESS);
        writeRemainingPresentResults(present, 0, VK_ERROR_UNKNOWN);
    }

    void rejectedPresentTests() {
        const std::array waits{std::bit_cast<VkSemaphore>(uint64_t{11}),
            std::bit_cast<VkSemaphore>(uint64_t{12})};
        const std::array fences{std::bit_cast<VkFence>(uint64_t{21}),
            VkFence{VK_NULL_HANDLE}, std::bit_cast<VkFence>(uint64_t{23})};
        VkSwapchainPresentFenceInfoEXT fenceInfo{
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT,
            .swapchainCount = 3, .pFences = fences.data(),
        };
        std::array<VkResult, 3> results{};
        VkPresentInfoKHR present{
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .pNext = &fenceInfo,
            .waitSemaphoreCount = 2, .pWaitSemaphores = waits.data(),
            .swapchainCount = 3, .pResults = results.data(),
        };
        const auto reset = [&] {
            submitCalls = consumedWaits = failSubmit = 0;
            submitFailure = VK_ERROR_DEVICE_LOST;
            signaledFences.clear();
            results.fill(VK_SUCCESS);
        };
        for (auto rejection : {VK_ERROR_OUT_OF_DATE_KHR, VK_ERROR_SURFACE_LOST_KHR}) {
            reset();
            expect(completeRejectedPresent(rejectSubmit, VK_NULL_HANDLE, present, rejection) == rejection &&
                submitCalls == 2 && consumedWaits == 2 &&
                signaledFences == std::vector<VkFence>{fences[0], fences[2]} &&
                std::all_of(results.begin(), results.end(), [&](auto r) { return r == rejection; }),
                "rejected batch must consume shared waits once, signal every non-null fence, and fill results");
        }
        for (uint32_t failAt : {1u, 2u}) {
            reset();
            failSubmit = failAt;
            expect(completeRejectedPresent(rejectSubmit, VK_NULL_HANDLE, present,
                VK_ERROR_OUT_OF_DATE_KHR) == VK_ERROR_DEVICE_LOST &&
                submitCalls == failAt && signaledFences.size() == failAt - 1 &&
                std::all_of(results.begin(), results.end(), [](auto r) { return r == VK_ERROR_DEVICE_LOST; }),
                "queue failure must override recreation and stop later fence submissions");
        }
        for (auto failure : {VK_ERROR_OUT_OF_HOST_MEMORY, VK_ERROR_OUT_OF_DEVICE_MEMORY}) {
            for (uint32_t failAt : {1u, 2u}) {
                reset();
                failSubmit = failAt;
                submitFailure = failure;
                const auto expected = failAt == 1 ? failure : VK_ERROR_DEVICE_LOST;
                expect(completeRejectedPresent(rejectSubmit, VK_NULL_HANDLE, present,
                    VK_ERROR_OUT_OF_DATE_KHR) == expected && submitCalls == failAt &&
                    signaledFences.size() == failAt - 1,
                    "partial queue progress cannot report a side-effect-free allocation failure");
            }
        }
        reset();
        present.pNext = nullptr;
        expect(completeRejectedPresent(rejectSubmit, VK_NULL_HANDLE, present,
            VK_ERROR_OUT_OF_DATE_KHR) == VK_ERROR_OUT_OF_DATE_KHR &&
            submitCalls == 1 && consumedWaits == 2 && signaledFences.empty(),
            "fenceless rejected present must still consume waits");
        reset();
        present.waitSemaphoreCount = 0;
        present.pWaitSemaphores = nullptr;
        present.pNext = &fenceInfo;
        expect(completeRejectedPresent(rejectSubmit, VK_NULL_HANDLE, present,
            VK_ERROR_OUT_OF_DATE_KHR) == VK_ERROR_OUT_OF_DATE_KHR &&
            submitCalls == 2 && consumedWaits == 0 && signaledFences.size() == 2,
            "waitless rejected present must still signal fences");
        reset();
        present.pNext = nullptr;
        present.pResults = nullptr;
        expect(completeRejectedPresent(rejectSubmit, VK_NULL_HANDLE, present,
            VK_ERROR_OUT_OF_DATE_KHR) == VK_ERROR_OUT_OF_DATE_KHR && submitCalls == 0,
            "empty rejected present must not enqueue unnecessary work");
    }
    VkResult VKAPI_CALL queryTiming(VkDevice, VkSwapchainKHR, uint32_t* count,
            VkPastPresentationTimingGOOGLE* output) {
        ++timingCalls;
        if (timingQueryFails)
            return VK_ERROR_SURFACE_LOST_KHR;
        if (!output) {
            expect(*count == 0, "timing enumeration supplied a stale count");
            *count = pendingTimings;
            return VK_SUCCESS;
        }
        expect(*count <= pendingTimings && *count <= 128,
            "feedback drain exceeded available records or bounded storage");
        pendingTimings -= *count;
        return pendingTimings ? VK_INCOMPLETE : VK_SUCCESS;
    }
}

int main() {
    generatedPresentBatchTests();
    {
        auto query = queryPresentationInstanceExtensions(enumerateLoaderExtensions);
        expect(query.result == VK_SUCCESS && query.properties.size() == 1,
            "The loader query reports the implementation's instance extensions");
        extensionQueryResult = VK_ERROR_INITIALIZATION_FAILED;
        query = queryPresentationInstanceExtensions(enumerateLoaderExtensions);
        expect(query.result == VK_ERROR_INITIALIZATION_FAILED && query.properties.empty(),
            "Enumeration errors cannot trigger speculative extension support");
        extensionQueryResult = VK_SUCCESS;
        extensionListResult = VK_INCOMPLETE;
        query = queryPresentationInstanceExtensions(enumerateLoaderExtensions);
        expect(query.result == VK_INCOMPLETE && query.properties.empty(),
            "Incomplete extension lists cannot authorize optional device features");
        expect(queryPresentationInstanceExtensions(nullptr).properties.empty(),
            "A missing loader entrypoint preserves the unsupported fallback");
    }
    {
        const auto extensions = [](std::initializer_list<const char*> names) {
            std::vector<VkExtensionProperties> result;
            for (const auto* name : names) {
                VkExtensionProperties extension{};
                std::strncpy(extension.extensionName, name, VK_MAX_EXTENSION_NAME_SIZE - 1);
                result.push_back(extension);
            }
            return result;
        };
        auto support = surfaceMaintenance1Support(extensions({"VK_KHR_surface",
            "VK_KHR_get_surface_capabilities2", "VK_KHR_surface_maintenance1",
            "VK_EXT_surface_maintenance1"}));
        expect(support.khr && support.ext, "Both surface maintenance spellings have complete dependencies");
        support = surfaceMaintenance1Support(extensions({"VK_KHR_surface",
            "VK_KHR_get_surface_capabilities2", "VK_EXT_surface_maintenance1"}));
        expect(!support.khr && support.ext, "Older EXT-only drivers retain retirement support");
        for (const auto* dependency : {"VK_KHR_surface", "VK_KHR_get_surface_capabilities2"}) {
            support = surfaceMaintenance1Support(extensions({dependency,
                "VK_KHR_surface_maintenance1", "VK_EXT_surface_maintenance1"}));
            expect(!support.khr && !support.ext, "A missing instance dependency disables optional fences");
        }
        support = surfaceMaintenance1Support({});
        expect(!support.khr && !support.ext, "Failed enumeration keeps natural retirement");
    }
    expect(presentationRetirementRequired(true, false, false),
        "FG-only contexts need presentation retirement independently of Scaling");
    expect(presentationRetirementRequired(false, true, false),
        "Scaling-only contexts need presentation retirement independently of FG");
    expect(presentationRetirementRequired(false, false, true),
        "Shader-only HDR bridge contexts need protocol lifetime protection");
    expect(!presentationRetirementRequired(false, false, false),
        "An inactive Renderer must not provision presentation fences");
    presentResultTests();
    rejectedPresentTests();
    expect(std::string_view(
            selectSwapchainMaintenance1Extension(true, true, true)
        ) == khrSwapchainMaintenance1ExtensionName,
        "the promoted maintenance1 extension was not preferred");
    expect(std::string_view(
            selectSwapchainMaintenance1Extension(false, true, true)
        ) == VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME,
        "the EXT maintenance1 fallback was not selected");
    expect(!selectSwapchainMaintenance1Extension(true, true, false) &&
            !selectSwapchainMaintenance1Extension(false, false, true),
        "maintenance1 was selected without both extension and feature support");

    const VkDeviceCreateInfo untimedDevice{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
    };
    expect(displayTimingControlsOutput(true, true, 120) &&
            !displayTimingControlsOutput(true, true, 0) &&
            !displayTimingControlsOutput(false, true, 120) &&
            !displayTimingControlsOutput(true, false, 120),
        "legacy timing capability cannot suppress direct pacing without an ordered refresh clock");
    expect(rendererOwnsDisplayTiming(untimedDevice, true, true) &&
            !rendererOwnsDisplayTiming(untimedDevice, false, true) &&
            !rendererOwnsDisplayTiming(untimedDevice, true, false),
        "WSI timing did not require both runtime eligibility and capability");
    for (const char* extension : {VK_GOOGLE_DISPLAY_TIMING_EXTENSION_NAME,
            "VK_EXT_present_timing"}) {
        auto appTimedDevice = untimedDevice;
        appTimedDevice.enabledExtensionCount = 1;
        appTimedDevice.ppEnabledExtensionNames = &extension;
        expect(!rendererOwnsDisplayTiming(appTimedDevice, true, true),
            "MAKO took an application's timing-feedback namespace");
    }
    // A client can serialize source production on its real-frame present ID.
    // Adding MAKO's future timestamp then feeds the generated-output lead back
    // into the next source frame, even though the client owns no timing API.
    // Extension availability alone does not enable that completion contract.
    const std::array<const char*, 4> waitExtensions{
        VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_PRESENT_ID_EXTENSION_NAME,
        VK_KHR_PRESENT_WAIT_EXTENSION_NAME, "VK_KHR_present_wait2",
    };
    auto completionPacedDevice = untimedDevice;
    completionPacedDevice.enabledExtensionCount =
        static_cast<uint32_t>(waitExtensions.size());
    completionPacedDevice.ppEnabledExtensionNames = waitExtensions.data();
    expect(rendererOwnsDisplayTiming(completionPacedDevice, true, true),
        "present-wait extension names alone disabled MAKO timing");
    VkPhysicalDevicePresentWaitFeaturesKHR presentWait{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR,
        .presentWait = VK_TRUE,
    };
    VkPhysicalDeviceTimelineSemaphoreFeatures timeline{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES,
        .pNext = &presentWait,
        .timelineSemaphore = VK_TRUE,
    };
    const VkPhysicalDeviceFeatures2 deviceFeatures{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &timeline,
    };
    completionPacedDevice.pNext = &deviceFeatures;
    expect(!rendererOwnsDisplayTiming(completionPacedDevice, true, true),
        "WSI timestamps delayed an application's enabled present-wait contract");
    expect(deviceFeatures.pNext == &timeline && timeline.pNext == &presentWait &&
            timeline.timelineSemaphore == VK_TRUE &&
            presentWait.presentWait == VK_TRUE && !presentWait.pNext,
        "WSI eligibility rewrote the application's feature chain");
    presentWait.presentWait = VK_FALSE;
    expect(rendererOwnsDisplayTiming(completionPacedDevice, true, true),
        "a disabled present-wait feature disabled MAKO timing");
#if defined(VK_KHR_present_wait2)
    VkPhysicalDevicePresentWait2FeaturesKHR presentWait2{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_2_FEATURES_KHR,
        .presentWait2 = VK_TRUE,
    };
    presentWait.pNext = &presentWait2;
    expect(!rendererOwnsDisplayTiming(completionPacedDevice, true, true),
        "WSI timestamps delayed an application's enabled present-wait2 contract");
    expect(presentWait.pNext == &presentWait2 &&
            presentWait2.presentWait2 == VK_TRUE && !presentWait2.pNext,
        "WSI eligibility rewrote the application's present-wait2 feature");
    presentWait2.presentWait2 = VK_FALSE;
    expect(rendererOwnsDisplayTiming(completionPacedDevice, true, true),
        "disabled completion features disabled asynchronous WSI timing");
#endif
    // EGL frame callbacks pace a native Wayland Zink source outside Vulkan.
    expect(rendererOwnsSurfaceTiming(true, false) &&
            !rendererOwnsSurfaceTiming(true, true) &&
            !rendererOwnsSurfaceTiming(false, false) &&
            !rendererOwnsSurfaceTiming(false, true),
        "WSI timestamps fed a frame-callback-paced source or ignored the device decision");
    for (const uint32_t pending : {0U, 1U, 127U, 128U, 10000U}) {
        pendingTimings = pending;
        timingCalls = 0;
        expect(discardOwnedDisplayTiming(queryTiming, VK_NULL_HANDLE,
                VK_NULL_HANDLE), "bounded timing drain rejected valid feedback");
        expect(timingCalls == (pending ? 2U : 1U) &&
                pendingTimings == (pending > 128 ? pending - 128 : 0),
            "timing drain looped, over-erased or left available bounded feedback");
    }
    timingCalls = 0;
    timingQueryFails = true;
    expect(!discardOwnedDisplayTiming(nullptr, VK_NULL_HANDLE, VK_NULL_HANDLE) &&
            !discardOwnedDisplayTiming(queryTiming, VK_NULL_HANDLE, VK_NULL_HANDLE) &&
            timingCalls == 1,
        "failed timing feedback did not stop bounded ownership");

    const std::array<const char*, 1> swapchainExtensions{
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
    };
    const VkDeviceCreateInfo presentationDevice{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .enabledExtensionCount =
            static_cast<uint32_t>(swapchainExtensions.size()),
        .ppEnabledExtensionNames = swapchainExtensions.data(),
    };
    expect(swapchainPresentationEnabled(presentationDevice),
        "a swapchain presentation device was not recognized");

    const VkDeviceCreateInfo computeOnlyDevice{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
    };
    expect(!swapchainPresentationEnabled(computeOnlyDevice),
        "a compute-only device was treated as a presentation device");

    const VkDeviceCreateInfo malformedPresentationDevice{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .enabledExtensionCount = 1,
    };
    expect(!swapchainPresentationEnabled(malformedPresentationDevice),
        "a malformed presentation extension list was accepted");

    VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT maintenance{
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT,
        .swapchainMaintenance1 = VK_TRUE,
    };
    const std::array<const char*, 1> extensions{
        VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME,
    };
    const VkDeviceCreateInfo enabled{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &maintenance,
        .enabledExtensionCount = static_cast<uint32_t>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
    };
    expect(swapchainMaintenance1Enabled(enabled),
        "enabled maintenance1 extension and feature were not recognized");

    maintenance.swapchainMaintenance1 = VK_FALSE;
    expect(!swapchainMaintenance1Enabled(enabled),
        "a disabled maintenance1 feature was accepted");
    maintenance.swapchainMaintenance1 = VK_TRUE;

    const VkDeviceCreateInfo missingExtension{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &maintenance,
    };
    expect(!swapchainMaintenance1Enabled(missingExtension),
        "a maintenance1 feature without its extension was accepted");

    const VkDeviceCreateInfo malformedExtensionList{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &maintenance,
        .enabledExtensionCount = 1,
    };
    expect(!swapchainMaintenance1Enabled(malformedExtensionList),
        "a malformed extension list was dereferenced or accepted");

    const std::array<const char*, 1> khrExtensions{
        khrSwapchainMaintenance1ExtensionName,
    };
    const VkDeviceCreateInfo khrEnabled{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &maintenance,
        .enabledExtensionCount = static_cast<uint32_t>(khrExtensions.size()),
        .ppEnabledExtensionNames = khrExtensions.data(),
    };
    expect(swapchainMaintenance1Enabled(khrEnabled),
        "the promoted KHR maintenance1 extension was not recognized");

    VkFence fence = VK_NULL_HANDLE;
    const VkSwapchainPresentFenceInfoEXT presentFence{
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT,
        .swapchainCount = 1,
        .pFences = &fence,
    };
    expect(findSwapchainPresentFenceInfo(&presentFence) == &presentFence,
        "present-fence pNext lookup failed");
    expect(!upstreamPresentFenceProtectsSwapchain(&presentFence),
        "a null upstream present fence was accepted as lifetime proof");
    fence = std::bit_cast<VkFence>(uint64_t{1});
    expect(upstreamPresentFenceProtectsSwapchain(&presentFence),
        "a valid upstream present fence was not accepted as lifetime proof");
    expect(!upstreamPresentFenceProtectsSwapchain(&presentFence, 1),
        "an out-of-range upstream present fence was accepted");

    const uint64_t presentId = 1;
    const VkPresentIdKHR precedingNode{
        .sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR,
        .pNext = &presentFence,
        .swapchainCount = 1,
        .pPresentIds = &presentId,
    };
    // Use two real Vulkan structures so the fixture exercises the same mixed
    // ABI chain that production receives from the loader.
    const auto* const chainedPresentFence =
        findSwapchainPresentFenceInfo(&precedingNode);
    expect(chainedPresentFence,
        "present-fence lookup failed behind a preceding pNext node");
    expect(chainedPresentFence->swapchainCount == 1,
        "chained present-fence count changed");
    expect(upstreamPresentFenceProtectsSwapchain(chainedPresentFence),
        "chained present fence was not accepted as lifetime proof");

    expect(swapchainRetirementGracePeriod == std::chrono::milliseconds(50),
        "the compositor retirement grace contract changed unexpectedly");
    expect(swapchainRetirementTimeoutNs == 250'000'000 &&
            swapchainRetirementTimeoutNs > static_cast<uint64_t>(
                std::chrono::nanoseconds(swapchainRetirementGracePeriod).count()),
        "blocking retirement must stay bounded and outlast the compositor grace");
    expect(remainingSwapchainRetirementTimeoutNs(UINT64_MAX, 1'000'000'000) ==
            UINT64_MAX,
        "an unbounded retirement wait acquired a deadline");
    expect(remainingSwapchainRetirementTimeoutNs(250, 0) == 250 &&
            remainingSwapchainRetirementTimeoutNs(250, -5) == 250,
        "a retirement budget was charged before any time elapsed");
    expect(remainingSwapchainRetirementTimeoutNs(250, 100) == 150,
        "sequential retirement waits did not share one budget");
    expect(remainingSwapchainRetirementTimeoutNs(250, 250) == 0 &&
            remainingSwapchainRetirementTimeoutNs(250, 400) == 0,
        "an exhausted retirement budget did not reach zero");

    std::mutex retirementMutex;
    {
        const auto owner = lockSwapchainRetirement(retirementMutex, UINT64_MAX);
        expect(owner.owns_lock(),
            "terminal retirement did not acquire mutex ownership");
        auto presentationPoll = std::async(std::launch::async, [&]() {
            return lockSwapchainRetirement(retirementMutex, 0).owns_lock();
        });
        expect(presentationPoll.wait_for(std::chrono::seconds(5)) ==
                std::future_status::ready,
            "presentation retirement waited behind a busy destruction boundary");
        expect(!presentationPoll.get(),
            "presentation retirement acquired an already-owned mutex");
    }
    expect(lockSwapchainRetirement(retirementMutex, 0).owns_lock(),
        "presentation retirement could not resume after terminal ownership ended");

    const auto surfaceA = std::bit_cast<VkSurfaceKHR>(uint64_t{1});
    const auto surfaceB = std::bit_cast<VkSurfaceKHR>(uint64_t{2});
    expect(retiredSwapchainBelongsToSurface(surfaceA, surfaceA),
        "the creating surface did not own terminal retirement");
    expect(!retiredSwapchainBelongsToSurface(surfaceA, surfaceB) &&
            !retiredSwapchainBelongsToSurface(VK_NULL_HANDLE, surfaceA),
        "surface-terminal retirement crossed its exact non-null owner");

    const auto deviceA = reinterpret_cast<VkDevice>(1);
    const auto deviceB = reinterpret_cast<VkDevice>(2);
    const auto swapchainA = std::bit_cast<VkSwapchainKHR>(uint64_t{1});
    expect(shouldRetireRetainedSwapchainBeforeNullOldReplacement(
            VK_NULL_HANDLE, deviceA, surfaceA, deviceA, surfaceA),
        "a retained lower swapchain was not selected for pre-create retirement");
    expect(!shouldRetireRetainedSwapchainBeforeNullOldReplacement(
            swapchainA, deviceA, surfaceA, deviceA, surfaceA) &&
            !shouldRetireRetainedSwapchainBeforeNullOldReplacement(
                VK_NULL_HANDLE, deviceA, surfaceA, deviceB, surfaceA) &&
            !shouldRetireRetainedSwapchainBeforeNullOldReplacement(
                VK_NULL_HANDLE, deviceA, surfaceA, deviceA, surfaceB),
        "pre-create retirement ignored old-swapchain, device, or surface ownership");

    expect(swapchainCreateIsReplacement(swapchainA, false) &&
            swapchainCreateIsReplacement(VK_NULL_HANDLE, true) &&
            !swapchainCreateIsReplacement(VK_NULL_HANDLE, false),
        "replacement classification depended on forwarding a retained old handle");

    expect(nullOldReplacementRequiresDirectPresentPrime(true, false, true),
        "a scaled null-old replacement did not require a direct WSI prime");
    expect(!nullOldReplacementRequiresDirectPresentPrime(false, false, true) &&
            !nullOldReplacementRequiresDirectPresentPrime(true, true, true) &&
            !nullOldReplacementRequiresDirectPresentPrime(true, false, false),
        "direct WSI priming escaped the scaled null-old replacement boundary");

    expect(presentFenceWillSignal(VK_SUCCESS) &&
            presentFenceWillSignal(VK_SUBOPTIMAL_KHR) &&
            presentFenceWillSignal(VK_ERROR_OUT_OF_DATE_KHR) &&
            presentFenceWillSignal(VK_ERROR_SURFACE_LOST_KHR) &&
            presentFenceWillSignal(
                VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT
            ),
        "a queued presentation result lost its retirement fence");
    expect(!presentFenceWillSignal(VK_ERROR_OUT_OF_HOST_MEMORY) &&
            !presentFenceWillSignal(VK_ERROR_OUT_OF_DEVICE_MEMORY) &&
            !presentFenceWillSignal(VK_ERROR_DEVICE_LOST),
        "an unqueueable failure retained an unsignalable fence");

    std::cout << "swapchain retirement tests passed\n";
    return 0;
}

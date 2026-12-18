/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "pnext_chain.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <new>
#include <optional>
#include <vector>

#include <vulkan/vulkan_core.h>

namespace mako::layer {

    // Vulkan's order for combining rejected presents. Each of these results
    // still enqueues the semaphore waits and releases the image acquisition.
    [[nodiscard]] constexpr unsigned queuedPresentRejectionPriority(VkResult result) noexcept {
        switch (result) {
        case VK_ERROR_SURFACE_LOST_KHR: return 4;
        case VK_ERROR_OUT_OF_DATE_KHR: return 3;
#ifdef VK_EXT_present_timing
        case VK_ERROR_PRESENT_TIMING_QUEUE_FULL_EXT: return 2;
#endif
        case VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT: return 1;
        default: return 0;
        }
    }

    [[nodiscard]] constexpr VkResult resultAfterPresentRejection(
            VkResult rejection, VkResult next) noexcept {
        if (rejection == VK_SUCCESS)
            return next;
        if (next == VK_SUCCESS || next == VK_SUBOPTIMAL_KHR)
            return rejection;
        const auto priority = queuedPresentRejectionPriority(next);
        return priority && priority < queuedPresentRejectionPriority(rejection) ? rejection : next;
    }

    // After rejection, return every image already acquired, without starting
    // another acquire. The backend still owns all scheduled timeline values.
    struct GeneratedPresentBatch {
        size_t scheduled;
        bool preacquired;
        size_t copied{};
        size_t accepted{};
        std::optional<size_t> rejectedPass{};
        VkResult rejection{VK_SUCCESS};

        [[nodiscard]] bool needsCopy() const {
            return copied < scheduled && (preacquired || !rejectedPass);
        }

        [[nodiscard]] uint64_t nextSourceTimeline(uint64_t nextCopyTimeline) const {
            return nextCopyTimeline + (scheduled - copied);
        }

        [[nodiscard]] bool recordRejection(VkResult result) {
            const auto priority = queuedPresentRejectionPriority(result);
            if (!priority)
                return false;
            if (priority > queuedPresentRejectionPriority(rejection)) {
                rejection = result;
                rejectedPass = copied;
            }
            return true;
        }

        [[nodiscard]] bool recordPresent(VkResult result) {
            if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
                ++accepted;
            else if (!recordRejection(result))
                return false;
            ++copied;
            return true;
        }
    };

    /// Lifetime protection follows the resources/transport provisioned by
    /// MAKO, independently of which user-facing feature enabled them.
    [[nodiscard]] constexpr bool presentationRetirementRequired(
            const bool frameGenerationProvisioned,
            const bool scalingProvisioned,
            const bool bridgeProvisioned) noexcept {
        return frameGenerationProvisioned || scalingProvisioned || bridgeProvisioned;
    }

    /// Capability alone is not a pacing owner: legacy targets need the known
    /// refresh clock. Source-cap preparation must use the same gate as present.
    [[nodiscard]] constexpr bool displayTimingControlsOutput(
            const bool timingAvailable, const bool orderedTransport,
            const uint32_t refreshHz) noexcept {
        return timingAvailable && orderedTransport && refreshHz > 0;
    }

    [[nodiscard]] inline bool rendererOwnsDisplayTiming(
            const VkDeviceCreateInfo& createInfo,
            const bool gamescopeWsiEligible, const bool extensionSupported) {
        if (!gamescopeWsiEligible || !extensionSupported)
            return false;
        // A client may wait for its real present before producing the next
        // source. Our generated-output lead would then throttle that source.
        // Keep its wait contract and leave presentation timing to the client.
        return !applicationOwnsPresentationTiming(createInfo);
    }

    /// EGL waits for a wl_surface.frame callback before each swap-interval-1
    /// swap, and Zink presents that native Wayland surface through Vulkan. The
    /// wait never appears in device features, so the surface decides: renderer
    /// timestamps would hold that source exactly like a present wait.
    [[nodiscard]] constexpr bool rendererOwnsSurfaceTiming(
            const bool deviceTiming, const bool frameCallbackPacedSource) noexcept {
        return deviceTiming && !frameCallbackPacedSource;
    }

    // Consume only MAKO-owned feedback. Query the available count first:
    // older WSI implementations erase the supplied capacity, rather than the
    // returned count. Storage and calls are bounded even on those versions.
    [[nodiscard]] inline bool discardOwnedDisplayTiming(
            const PFN_vkGetPastPresentationTimingGOOGLE query,
            const VkDevice device, const VkSwapchainKHR swapchain) {
        if (!query)
            return false;
        uint32_t count = 0;
        if (query(device, swapchain, &count, nullptr) != VK_SUCCESS)
            return false;
        if (count == 0)
            return true;
        std::array<VkPastPresentationTimingGOOGLE, 128> feedback{};
        count = std::min(count, static_cast<uint32_t>(feedback.size()));
        const auto result = query(device, swapchain, &count, feedback.data());
        return result == VK_SUCCESS || result == VK_INCOMPLETE;
    }

    // VK_KHR_swapchain_maintenance1 promoted the EXT extension without
    // changing its structure layouts or sType values. Freedesktop 23.08's
    // Vulkan headers predate the KHR spelling, so keep the ABI-facing types on
    // the EXT names while still negotiating the promoted runtime name.
    inline constexpr char khrSwapchainMaintenance1ExtensionName[] =
        "VK_KHR_swapchain_maintenance1";
    inline constexpr char khrSurfaceMaintenance1ExtensionName[] =
        "VK_KHR_surface_maintenance1";
    inline constexpr char extSurfaceMaintenance1ExtensionName[] =
        "VK_EXT_surface_maintenance1";

    struct SurfaceMaintenance1Support {
        bool khr{false};
        bool ext{false};
    };

    struct InstanceExtensionQuery {
        VkResult result{VK_ERROR_INITIALIZATION_FAILED};
        std::vector<VkExtensionProperties> properties;
    };

    /// Query instance extensions before an instance exists. Pass the loader's
    /// global enumeration: the layer interface does not require lower layers
    /// to answer a null-instance query. Gamescope WSI returns no entrypoint,
    /// vkBasalt reports only its own extensions, and Mesa's device-select
    /// layer dereferences a null instance.
    [[nodiscard]] inline InstanceExtensionQuery queryPresentationInstanceExtensions(
            const PFN_vkEnumerateInstanceExtensionProperties enumerate) {
        InstanceExtensionQuery query;
        if (!enumerate)
            return query;
        uint32_t count{};
        query.result = enumerate(nullptr, &count, nullptr);
        if (query.result == VK_SUCCESS) {
            query.properties.resize(count);
            query.result = enumerate(nullptr, &count, query.properties.data());
            if (query.result == VK_SUCCESS)
                query.properties.resize(count);
            else
                query.properties.clear();
        }
        return query;
    }

    [[nodiscard]] inline SurfaceMaintenance1Support surfaceMaintenance1Support(
            const std::vector<VkExtensionProperties>& extensions) {
        const auto has = [&](const char* name) {
            return std::ranges::any_of(extensions, [&](const auto& extension) {
                return std::strcmp(extension.extensionName, name) == 0;
            });
        };
        if (!has("VK_KHR_surface") || !has("VK_KHR_get_surface_capabilities2"))
            return {};
        return {has(khrSurfaceMaintenance1ExtensionName),
            has(extSurfaceMaintenance1ExtensionName)};
    }

#ifdef VK_KHR_swapchain_maintenance1
    static_assert(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT ==
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR
    );
    static_assert(
        VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT ==
        VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR
    );
    static_assert(
        sizeof(VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT) ==
        sizeof(VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR)
    );
    static_assert(
        sizeof(VkSwapchainPresentFenceInfoEXT) ==
        sizeof(VkSwapchainPresentFenceInfoKHR)
    );
#endif

    // The maintenance fence is the Vulkan lifetime proof. The grace interval
    // additionally lets an upper Gamescope WSI/protocol event loop observe a
    // replacement presentation before the retired lower WSI is destroyed.
    inline constexpr auto swapchainRetirementGracePeriod =
        std::chrono::milliseconds(50);

    /// Replacement creation, surface destruction, synchronous destruction and
    /// device destruction block the application, so their retirement waits
    /// are bounded. Some drivers hold the last present's fence until a later
    /// present to the same window, which cannot arrive while the
    /// application's presenting thread is blocked here.
    inline constexpr auto swapchainRetirementTimeout =
        std::chrono::milliseconds(250);
    inline constexpr uint64_t swapchainRetirementTimeoutNs =
        static_cast<uint64_t>(std::chrono::duration_cast<
            std::chrono::nanoseconds>(swapchainRetirementTimeout).count());

    /// Share one blocking budget across sequential retirement waits.
    /// UINT64_MAX remains an unbounded wait.
    [[nodiscard]] constexpr uint64_t remainingSwapchainRetirementTimeoutNs(
            const uint64_t timeoutNs, const int64_t elapsedNs) noexcept {
        if (timeoutNs == UINT64_MAX)
            return timeoutNs;
        if (elapsedNs <= 0)
            return timeoutNs;
        return static_cast<uint64_t>(elapsedNs) >= timeoutNs
            ? 0 : timeoutNs - static_cast<uint64_t>(elapsedNs);
    }

    /// Presentation polling must not wait behind a terminal retirement.
    /// Nonzero timeouts belong to destruction boundaries and retain the
    /// existing blocking mutex ownership before waiting for completion.
    [[nodiscard]] inline std::unique_lock<std::mutex>
    lockSwapchainRetirement(std::mutex& mutex, const uint64_t timeoutNs) {
        std::unique_lock lock(mutex, std::defer_lock);
        if (timeoutNs == 0)
            static_cast<void>(lock.try_lock());
        else
            lock.lock();
        return lock;
    }

    /// Surface destruction is a terminal boundary only for lower swapchains
    /// created from that exact application-visible surface. A missing mapping
    /// must remain deferred for device teardown rather than match null handles.
    [[nodiscard]] constexpr bool retiredSwapchainBelongsToSurface(
            const VkSurfaceKHR retiredSurface,
            const VkSurfaceKHR destroyedSurface) noexcept {
        return retiredSurface != VK_NULL_HANDLE &&
            retiredSurface == destroyedSurface;
    }

    /// An upper WSI may destroy its application-visible swapchain before
    /// creating the replacement and consequently pass a null oldSwapchain to
    /// the lower layer. If MAKO retained that exact lower swapchain for
    /// maintenance-fence completion, finish its proven retirement before the
    /// replacement create. Passing the retained handle back through Gamescope
    /// as oldSwapchain can deadlock its WSI replacement path.
    [[nodiscard]] constexpr bool
    shouldRetireRetainedSwapchainBeforeNullOldReplacement(
            const VkSwapchainKHR requestedOldSwapchain,
            const VkDevice createDevice,
            const VkSurfaceKHR createSurface,
            const VkDevice retiredDevice,
            const VkSurfaceKHR retiredSurface) noexcept {
        return requestedOldSwapchain == VK_NULL_HANDLE &&
            createDevice != VK_NULL_HANDLE &&
            createDevice == retiredDevice &&
            createSurface != VK_NULL_HANDLE &&
            createSurface == retiredSurface;
    }

    /// Replacement recovery is independent of the handle passed to the lower
    /// WSI. A completed destroy-before-create retirement remains a known
    /// replacement even though Gamescope must receive a null oldSwapchain.
    [[nodiscard]] constexpr bool swapchainCreateIsReplacement(
            const VkSwapchainKHR requestedOldSwapchain,
            const bool retiredNullOldReplacement) noexcept {
        return requestedOldSwapchain != VK_NULL_HANDLE ||
            retiredNullOldReplacement;
    }

    /// A destroy-before-create replacement intentionally cannot forward its
    /// retired lower handle through Gamescope WSI. When the replacement also
    /// owns spatial reconstruction, establish the new lower WSI with one
    /// direct application-image present before submitting private scaler
    /// work. Explicit oldSwapchain lineage and cold creates already give the
    /// driver an unambiguous replacement boundary and need no such prime.
    [[nodiscard]] constexpr bool
    nullOldReplacementRequiresDirectPresentPrime(
            const bool replacement,
            const bool applicationOldSwapchainProvided,
            const bool spatialScalingActive) noexcept {
        return replacement && !applicationOldSwapchainProvided &&
            spatialScalingActive;
    }

    /// Prefer the promoted extension name when the driver advertises it, then
    /// fall back to the EXT predecessor used by current Gamescope/RADV stacks.
    /// The feature bit is mandatory for either spelling.
    [[nodiscard]] constexpr const char*
    selectSwapchainMaintenance1Extension(
            const bool khrExtensionSupported,
            const bool extExtensionSupported,
            const bool featureSupported) noexcept {
        if (!featureSupported)
            return nullptr;
        if (khrExtensionSupported)
            return khrSwapchainMaintenance1ExtensionName;
        if (extExtensionSupported)
            return VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME;
        return nullptr;
    }

    struct VulkanPNextHeader {
        VkStructureType sType{};
        const void* pNext{nullptr};
    };

    static_assert(
        sizeof(VulkanPNextHeader) == sizeof(VkBaseInStructure) &&
        offsetof(VulkanPNextHeader, sType) ==
            offsetof(VkBaseInStructure, sType) &&
        offsetof(VulkanPNextHeader, pNext) ==
            offsetof(VkBaseInStructure, pNext)
    );

    // Vulkan guarantees that every extensible structure starts with sType and
    // pNext, but C++ strict-aliasing rules do not make an arbitrary Vulkan
    // structure a VkBaseInStructure object. Copy the common ABI header into a
    // neutral representation so optimized builds can traverse caller-owned
    // chains without teaching the compiler that every node has one C++ type.
    [[nodiscard]] inline VulkanPNextHeader pNextHeader(
            const void* node) noexcept {
        VulkanPNextHeader header{};
        if (node) {
            const auto* bytes = static_cast<const std::byte*>(node);
            std::memcpy(
                &header.sType,
                bytes + offsetof(VulkanPNextHeader, sType),
                sizeof(header.sType)
            );
            std::memcpy(
                &header.pNext,
                bytes + offsetof(VulkanPNextHeader, pNext),
                sizeof(header.pNext)
            );
        }
        return header;
    }

    /// MAKO owns presentation only on application devices that enabled the
    /// swapchain extension. Frame generation creates a private compute-only
    /// device in the same process; in a split chain that device still passes
    /// through the lower WSI and spatial roles, but neither role may attach
    /// swapchain hooks or spatial resources to it.
    [[nodiscard]] inline bool swapchainPresentationEnabled(
            const VkDeviceCreateInfo& createInfo) noexcept {
        if (createInfo.enabledExtensionCount > 0 &&
                !createInfo.ppEnabledExtensionNames) {
            return false;
        }
        for (uint32_t index = 0;
                index < createInfo.enabledExtensionCount; ++index) {
            const char* const extension =
                createInfo.ppEnabledExtensionNames[index];
            if (extension && std::strcmp(
                    extension, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
                return true;
            }
        }
        return false;
    }

    /// The Gamescope WSI layer enables swapchain-maintenance1 before calling
    /// MAKO. Preserve that negotiated device contract explicitly rather than
    /// inferring support later from the physical device or environment.
    [[nodiscard]] inline bool swapchainMaintenance1Enabled(
            const VkDeviceCreateInfo& createInfo) noexcept {
        if (createInfo.enabledExtensionCount > 0 &&
                !createInfo.ppEnabledExtensionNames) {
            return false;
        }
        bool extensionEnabled = false;
        for (uint32_t index = 0;
                index < createInfo.enabledExtensionCount; ++index) {
            const char* const extension =
                createInfo.ppEnabledExtensionNames[index];
            if (extension &&
                    (std::strcmp(
                        extension,
                        VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME
                    ) == 0 ||
                     std::strcmp(
                        extension,
                        khrSwapchainMaintenance1ExtensionName
                    ) == 0)) {
                extensionEnabled = true;
                break;
            }
        }
        if (!extensionEnabled)
            return false;

        for (const void* node = createInfo.pNext; node;) {
            const auto header = pNextHeader(node);
            if (header.sType ==
                    VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT) {
                const auto* features = reinterpret_cast<
                    const VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT*>(
                        node
                    );
                return features->swapchainMaintenance1 == VK_TRUE;
            }
            node = header.pNext;
        }
        return false;
    }

    [[nodiscard]] inline const VkSwapchainPresentFenceInfoEXT*
    findSwapchainPresentFenceInfo(const void* chain) noexcept {
        for (const void* node = chain; node;) {
            const auto header = pNextHeader(node);
            if (header.sType ==
                    VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT) {
                return reinterpret_cast<
                    const VkSwapchainPresentFenceInfoEXT*>(node);
            }
            node = header.pNext;
        }
        return nullptr;
    }

    /// VkPresentInfoKHR::pResults is an output array: when supplied, every
    /// entry must be written, VK_SUCCESS included, because MAKO hands the
    /// driver its own present info and the driver never sees this array. Wine
    /// forwards an uninitialised array, and VKD3D-Proton treats a stale
    /// negative entry as a failed present and rebuilds the swapchain.
    inline void writePresentResult(const VkPresentInfoKHR& info,
            const size_t index, const VkResult result) noexcept {
        if (info.pResults && index < info.swapchainCount)
            info.pResults[index] = result;
    }

    /// Writes `result` to every entry from `first` onwards, for a present
    /// that stops before reaching the remaining swapchains.
    inline void writeRemainingPresentResults(const VkPresentInfoKHR& info,
            const size_t first, const VkResult result) noexcept {
        if (info.pResults && first < info.swapchainCount)
            std::fill(info.pResults + first,
                info.pResults + info.swapchainCount, result);
    }

    /// WSI surface loss and out-of-date still enqueue the present's waits and
    /// maintenance1 fences. A bridge rejection occurs before lower WSI, so
    /// complete those queue operations exactly once without presenting to a
    /// retired association. Storage is allocated only on this failure path.
    [[nodiscard]] inline VkResult completeRejectedPresent(
            PFN_vkQueueSubmit submit, VkQueue queue,
            const VkPresentInfoKHR& info, VkResult rejection) {
        std::vector<VkPipelineStageFlags> stages;
        try {
            stages.assign(info.waitSemaphoreCount, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
        } catch (const std::bad_alloc&) {
            writeRemainingPresentResults(info, 0, VK_ERROR_OUT_OF_HOST_MEMORY);
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        VkSubmitInfo submission{
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .waitSemaphoreCount = info.waitSemaphoreCount,
            .pWaitSemaphores = info.pWaitSemaphores,
            .pWaitDstStageMask = stages.data(),
        };
        VkResult result = VK_SUCCESS;
        const auto* fences = findSwapchainPresentFenceInfo(info.pNext);
        bool submitted = false;
        if (fences && fences->pFences) {
            for (uint32_t i = 0; i < fences->swapchainCount; ++i) {
                if (fences->pFences[i] == VK_NULL_HANDLE)
                    continue;
                result = submit(queue, 1, &submission, fences->pFences[i]);
                if (result != VK_SUCCESS) {
                    // Earlier submissions already changed synchronization.
                    // An allocation failure may promise no side effects only
                    // when the first submission itself failed.
                    if (submitted && (result == VK_ERROR_OUT_OF_HOST_MEMORY ||
                            result == VK_ERROR_OUT_OF_DEVICE_MEMORY))
                        result = VK_ERROR_DEVICE_LOST;
                    submitted = true;
                    break;
                }
                submitted = true;
                submission.waitSemaphoreCount = 0;
                submission.pWaitSemaphores = nullptr;
                submission.pWaitDstStageMask = nullptr;
            }
        }
        if (!submitted && info.waitSemaphoreCount)
            result = submit(queue, 1, &submission, VK_NULL_HANDLE);
        if (result == VK_SUCCESS)
            result = rejection;
        writeRemainingPresentResults(info, 0, result);
        return result;
    }

    /// A non-null upstream fence for this swapchain is the caller's Vulkan
    /// lifetime proof for the final lower present. MAKO never borrows, resets,
    /// or replaces that fence; it only preserves the chain and records that
    /// the one-shot recreation result followed a retirement-protected present.
    [[nodiscard]] inline bool upstreamPresentFenceProtectsSwapchain(
            const VkSwapchainPresentFenceInfoEXT* const info,
            const uint32_t swapchainIndex = 0) noexcept {
        return info && info->pFences &&
            swapchainIndex < info->swapchainCount &&
            info->pFences[swapchainIndex] != VK_NULL_HANDLE;
    }

    /// These results retain the queued present operation, including its
    /// maintenance1 fence signal. Allocation or device-loss failures do not
    /// provide that guarantee and must not leave an unsignalable fence tracked.
    [[nodiscard]] constexpr bool presentFenceWillSignal(
            const VkResult result) noexcept {
        return result == VK_SUCCESS ||
            result == VK_SUBOPTIMAL_KHR ||
            queuedPresentRejectionPriority(result) != 0;
    }

}

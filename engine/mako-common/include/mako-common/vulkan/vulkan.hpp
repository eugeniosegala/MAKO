/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "../helpers/pointers.hpp"
#include "device_memory_accounting.hpp"

#include <array>
#include <bitset>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <vulkan/vulkan_core.h>
#include <vulkan/vk_layer.h>

namespace vk {

    /// vulkan instance function pointers
    struct VulkanInstanceFuncs {
        PFN_vkDestroyInstance DestroyInstance;
        PFN_vkEnumeratePhysicalDevices EnumeratePhysicalDevices;
        PFN_vkEnumerateDeviceExtensionProperties EnumerateDeviceExtensionProperties;
        PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties;
        PFN_vkGetPhysicalDeviceProperties2 GetPhysicalDeviceProperties2;
        PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties;
        PFN_vkGetPhysicalDeviceFeatures2 GetPhysicalDeviceFeatures2;
        PFN_vkGetPhysicalDeviceFormatProperties GetPhysicalDeviceFormatProperties;
        PFN_vkGetPhysicalDeviceFormatProperties2 GetPhysicalDeviceFormatProperties2;
        PFN_vkGetPhysicalDeviceImageFormatProperties2 GetPhysicalDeviceImageFormatProperties2;
        PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties;
        PFN_vkGetPhysicalDeviceMemoryProperties2 GetPhysicalDeviceMemoryProperties2;
        PFN_vkCreateDevice CreateDevice;
        PFN_vkGetDeviceProcAddr GetDeviceProcAddr;

        // extension functions
        PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetPhysicalDeviceSurfaceCapabilitiesKHR;
        PFN_vkGetPhysicalDeviceSurfaceFormatsKHR GetPhysicalDeviceSurfaceFormatsKHR;
        PFN_vkGetPhysicalDeviceSurfacePresentModesKHR GetPhysicalDeviceSurfacePresentModesKHR;
        PFN_vkGetPhysicalDeviceSurfaceSupportKHR GetPhysicalDeviceSurfaceSupportKHR;
    };

    /// initialize vulkan instance function pointers
    /// @param instance vulkan instance handle
    /// @param mpa function to get instance proc addresses
    /// @param graphical whether the device is graphical (rather than compute)
    /// @return initialized function pointers
    /// For a graphical (layer) instance, GetDeviceProcAddr may be null: the
    /// layer takes it from the device chain in vkCreateDevice instead.
    VulkanInstanceFuncs initVulkanInstanceFuncs(VkInstance instance, PFN_vkGetInstanceProcAddr mpa,
        bool graphical);

    /// Global loader query for layers whose pre-instance entrypoint only
    /// enumerates their own extensions. This does not create an instance.
    VkResult VKAPI_CALL enumerateLoaderInstanceExtensionProperties(
        const char* layerName, uint32_t* count, VkExtensionProperties* properties);

    /// A GPU as the Vulkan loader reports it. Drivers change the pipeline cache UUID whenever another
    /// build could compile shaders differently, so it identifies what a shader cache was compiled for.
    struct PhysicalDeviceIdentity {
        std::string name;
        uint32_t vendorId{};
        uint32_t deviceId{};
        uint32_t driverVersion{};
        VkPhysicalDeviceType type{};
        std::array<uint8_t, VK_UUID_SIZE> pipelineCacheUuid{};
    };

    /// List the GPUs without creating a logical device.
    /// @throws ls::vulkan_error if no Vulkan instance can be created
    std::vector<PhysicalDeviceIdentity> listPhysicalDevices();

    using PhysicalDeviceSelector = const std::function<
        VkPhysicalDevice(
            const VulkanInstanceFuncs&,
            const std::vector<VkPhysicalDevice>&
        )
    >&;

    /// vulkan device function pointers
    struct VulkanDeviceFuncs {
        PFN_vkGetDeviceQueue GetDeviceQueue;
        /// optional: required only for queues created with non-zero flags
        PFN_vkGetDeviceQueue2 GetDeviceQueue2;
        PFN_vkDeviceWaitIdle DeviceWaitIdle;
        PFN_vkCreateCommandPool CreateCommandPool;
        PFN_vkDestroyCommandPool DestroyCommandPool;
        PFN_vkCreateDescriptorPool CreateDescriptorPool;
        PFN_vkDestroyDescriptorPool DestroyDescriptorPool;
        PFN_vkCreateBuffer CreateBuffer;
        PFN_vkDestroyBuffer DestroyBuffer;
        PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
        PFN_vkAllocateMemory AllocateMemory;
        PFN_vkFreeMemory FreeMemory;
        PFN_vkBindBufferMemory BindBufferMemory;
        PFN_vkMapMemory MapMemory;
        PFN_vkUnmapMemory UnmapMemory;
        PFN_vkAllocateCommandBuffers AllocateCommandBuffers;
        PFN_vkFreeCommandBuffers FreeCommandBuffers;
        PFN_vkBeginCommandBuffer BeginCommandBuffer;
        PFN_vkEndCommandBuffer EndCommandBuffer;
        PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
        PFN_vkCmdBlitImage CmdBlitImage;
        PFN_vkCmdCopyImage CmdCopyImage;
        PFN_vkCmdClearColorImage CmdClearColorImage;
        PFN_vkCmdBindPipeline CmdBindPipeline;
        PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets;
        PFN_vkCmdPushConstants CmdPushConstants;
        PFN_vkCmdDispatch CmdDispatch;
        PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage;
        PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer;
        PFN_vkQueueSubmit QueueSubmit;
        PFN_vkAllocateDescriptorSets AllocateDescriptorSets;
        PFN_vkFreeDescriptorSets FreeDescriptorSets;
        PFN_vkUpdateDescriptorSets UpdateDescriptorSets;
        PFN_vkCreateFence CreateFence;
        PFN_vkDestroyFence DestroyFence;
        PFN_vkResetFences ResetFences;
        PFN_vkWaitForFences WaitForFences;
        PFN_vkCreateImage CreateImage;
        PFN_vkDestroyImage DestroyImage;
        PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements;
        PFN_vkBindImageMemory BindImageMemory;
        PFN_vkCreateImageView CreateImageView;
        PFN_vkDestroyImageView DestroyImageView;
        PFN_vkCreateSampler CreateSampler;
        PFN_vkDestroySampler DestroySampler;
        PFN_vkCreateSemaphore CreateSemaphore;
        PFN_vkDestroySemaphore DestroySemaphore;
        PFN_vkCreateShaderModule CreateShaderModule;
        PFN_vkDestroyShaderModule DestroyShaderModule;
        PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout;
        PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout;
        PFN_vkCreatePipelineLayout CreatePipelineLayout;
        PFN_vkDestroyPipelineLayout DestroyPipelineLayout;
        PFN_vkCreatePipelineCache CreatePipelineCache;
        PFN_vkDestroyPipelineCache DestroyPipelineCache;
        PFN_vkGetPipelineCacheData GetPipelineCacheData;
        PFN_vkCreateComputePipelines CreateComputePipelines;
        PFN_vkDestroyPipeline DestroyPipeline;

        // extension functions
        PFN_vkSignalSemaphoreKHR SignalSemaphoreKHR;
        PFN_vkWaitSemaphoresKHR WaitSemaphoresKHR;
        PFN_vkGetMemoryFdKHR GetMemoryFdKHR;
        PFN_vkImportSemaphoreFdKHR ImportSemaphoreFdKHR;
        PFN_vkGetSemaphoreFdKHR GetSemaphoreFdKHR;
        PFN_vkCreateSwapchainKHR CreateSwapchainKHR;
        PFN_vkGetSwapchainImagesKHR GetSwapchainImagesKHR;
        PFN_vkAcquireNextImageKHR AcquireNextImageKHR;
        PFN_vkAcquireNextImage2KHR AcquireNextImage2KHR;
        PFN_vkQueuePresentKHR QueuePresentKHR;
        PFN_vkDestroySwapchainKHR DestroySwapchainKHR;
    };

    /// initialize vulkan device function pointers
    /// @param fi instance function pointers
    /// @param device logical device handle
    /// @param graphical whether the device is graphical (rather than compute)
    /// @return initialized function pointers
    VulkanDeviceFuncs initVulkanDeviceFuncs(const VulkanInstanceFuncs& fi, VkDevice device,
        bool graphical, bool frameGenerationInteropEnabled = true);

    /// Queue creation flags that still describe an ordinary application
    /// queue MAKO may submit to: no flags, or only the
    /// VK_KHR_internally_synchronized_queues bit. Protected and unknown
    /// flags are rejected.
    [[nodiscard]] constexpr bool ordinaryQueueCreateFlags(
            const VkDeviceQueueCreateFlags flags) noexcept {
        VkDeviceQueueCreateFlags accepted = 0;
#ifdef VK_KHR_internally_synchronized_queues
        accepted |= VK_DEVICE_QUEUE_CREATE_INTERNALLY_SYNCHRONIZED_BIT_KHR;
#endif
        return (flags & ~accepted) == 0;
    }

    /// Retrieve an application queue with the flags it was created with.
    /// vkGetDeviceQueue only returns queues created with zero flags, so any
    /// other queue goes through vkGetDeviceQueue2.
    /// @return the queue, or VK_NULL_HANDLE when it cannot be retrieved
    [[nodiscard]] VkQueue getDeviceQueue(const VulkanDeviceFuncs& fd, VkDevice device,
        uint32_t queueFamilyIndex, uint32_t queueIndex,
        VkDeviceQueueCreateFlags flags);

    /// vulkan version wrapper
    class version {
    public:
        /// construct from version numbers
        version(uint8_t major, uint8_t minor, uint8_t patch)
            : major(major), minor(minor), patch(patch) {}

        /// convert to Vulkan version
        [[nodiscard]] uint32_t into() const {
            return VK_MAKE_VERSION(major, minor, patch);
        }
    private:
        uint8_t major{};
        uint8_t minor{};
        uint8_t patch{};
    };

    /// vulkan instance
    class Vulkan {
    public:
        /// create a vulkan instance
        /// @param appName name of the application
        /// @param appVersion version of the application
        /// @param engineName name of the engine
        /// @param engineVersion version of the engine
        /// @param selectPhysicalDevice function to select the physical device
        /// @param isGraphical whether the device is graphical (rather than compute)
        /// @param setLoaderData optional function to set loader data
        /// @param cachefile optional path to pipeline cache file
        /// @throws ls::vulkan_error on failure
        Vulkan(const std::string& appName, version appVersion,
            const std::string& engineName, version engineVersion,
            PhysicalDeviceSelector selectPhysicalDevice,
            bool isGraphical = false,
            std::optional<PFN_vkSetDeviceLoaderData> setLoaderData = std::nullopt,
            const std::optional<std::filesystem::path>& cachefile = std::nullopt);

        /// create based on an existing externally managed vulkan instance.
        /// @param instance vulkan instance handle
        /// @param device logical device handle
        /// @param physdev physical device handle
        /// @param instanceFuncs instance function pointers
        /// @param deviceFuncs device function pointers
        /// @param isGraphical whether the device is graphical (rather than compute)
        /// @param setLoaderData optional function to set loader data
        /// @param cachefile optional path to pipeline cache file
        /// @param queueCreateFlags flags the application created the queue family with
        /// @throws ls::vulkan_error on failure
        Vulkan(VkInstance instance, VkDevice device,
            VkPhysicalDevice physdev,
            VulkanInstanceFuncs instanceFuncs,
            VulkanDeviceFuncs deviceFuncs,
            uint32_t queueFamilyIndex,
            bool frameGenerationInteropEnabled,
            bool isGraphical = true,
            std::optional<PFN_vkSetDeviceLoaderData> setLoaderData = std::nullopt,
            const std::optional<std::filesystem::path>& cachefile = std::nullopt,
            bool shaderFloat16Enabled = false,
            bool storageImageWriteWithoutFormatEnabled = false,
            VkDeviceQueueCreateFlags queueCreateFlags = 0);

        /// find a memory type index
        /// @param validTypes bitset of valid memory types
        /// @param hostVisibility whether the memory should be host visible
        /// @return the memory type index
        [[nodiscard]] std::optional<uint32_t> findMemoryTypeIndex(
            std::bitset<32> validTypes, bool hostVisibility) const;

        /// Check whether an optimal-tiled image can be shared through an
        /// opaque file descriptor with the requested usage and direction.
        [[nodiscard]] bool supportsExternalImageFormat(
            VkFormat format,
            VkImageUsageFlags usage,
            VkExternalMemoryFeatureFlags requiredExternalFeatures
        ) const;

        /// Check the optimal-tiled feature bits used by transfer operations
        /// that are not represented by VkImageUsageFlags alone.
        [[nodiscard]] bool supportsOptimalTilingFormatFeatures(
            VkFormat format,
            VkFormatFeatureFlags requiredFeatures
        ) const;

        /// Check whether this physical device exposes the extended storage
        /// image formats required by packed RGB10A2 compute output.
        [[nodiscard]] bool supportsStorageImageExtendedFormats() const;

        /// Whether a shader may write this format through a storage image
        /// declared without a format: the device feature is enabled, the
        /// format supports optimal-tiled storage and format features 2
        /// explicitly advertise format-less writes. Missing proof is false.
        [[nodiscard]] bool supportsStorageImageWriteWithoutFormat(
            VkFormat format) const;

        /// persist the pipeline cache to file, silently failing on error
        void persistPipelineCache() const noexcept;

        /// get the vulkan instance
        /// @return the instance handle
        [[nodiscard]] const auto& inst() const { return this->instance.get(); }
        /// get the vulkan device
        /// @return the device handle
        [[nodiscard]] const auto& dev() const { return this->device.get(); }
        /// get the physical device
        /// @return the physical device handle
        [[nodiscard]] VkPhysicalDevice physdev() const { return this->phys_dev; }
        /// get the command pool
        /// @return the command pool handle
        [[nodiscard]] const auto& cmdpool() const { return this->cmdPool.get(); }
        /// get the pipeline cache
        /// @return the pipeline cache handle
        [[nodiscard]] const auto& cache() const { return this->pipelineCache.get(); }
        /// get the compute queue
        /// @return the compute queue handle
        [[nodiscard]] const auto& queue() const { return this->computeQueue; }
        /// get the queue family used by layer-owned command buffers
        [[nodiscard]] uint32_t queueFamilyIndex() const {
            return this->queueFamilyIdx;
        }
        [[nodiscard]] bool queueFamilySupports(
                const VkQueueFlags flags) const {
            return (this->queueFamilyFlags & flags) == flags;
        }
        /// whether the application device negotiated MAKO's external
        /// memory/semaphore interop required by frame generation
        [[nodiscard]] bool frameGenerationInteropEnabled() const {
            return this->frameGenerationInterop;
        }

        /// check if fp16 is supported
        /// @return true if fp16 is supported
        [[nodiscard]] bool supportsFP16() const { return this->fp16; }

        /// check if robust out-of-bounds image access is enabled
        /// @return true if VK_EXT_robustness2 robustImageAccess2 is enabled
        [[nodiscard]] bool supportsRobustImageAccess2() const {
            return this->robustImageAccess2;
        }

        /// get instance-level function pointers
        /// @return the instance function pointers
        [[nodiscard]] const auto& fi() const { return this->instance_funcs; }
        /// get device-level function pointers
        /// @return the device function pointers
        [[nodiscard]] const auto& df() const { return this->device_funcs; }
        /// get optional setLoaderData function
        /// @return the setLoaderData function
        [[nodiscard]] const auto& loaderdatafunc() const { return this->setLoaderData; }
        /// get process-local accounting for device-memory handles created by MAKO
        [[nodiscard]] const auto& deviceMemoryAccounting() const {
            return this->memoryAccounting;
        }
        /// snapshot MAKO-owned, imported, and exported Vulkan memory handles
        [[nodiscard]] DeviceMemorySnapshot deviceMemorySnapshot() const noexcept {
            return this->memoryAccounting->snapshot();
        }
    private:
        std::shared_ptr<DeviceMemoryAccounting> memoryAccounting{
            std::make_shared<DeviceMemoryAccounting>()
        };
        ls::owned_ptr<VkInstance> instance;
        VulkanInstanceFuncs instance_funcs;

        VkPhysicalDevice phys_dev;
        uint32_t queueFamilyIdx;
        VkQueueFlags queueFamilyFlags{0};
        bool frameGenerationInterop{true};
        bool fp16;
        bool storageWriteWithoutFormat{false};
        bool robustImageAccess2;

        ls::owned_ptr<VkDevice> device;
        std::optional<PFN_vkSetDeviceLoaderData> setLoaderData;
        VulkanDeviceFuncs device_funcs;

        VkQueue computeQueue;

        ls::owned_ptr<VkCommandPool> cmdPool;
        ls::owned_ptr<VkPipelineCache> pipelineCache;
        std::optional<std::filesystem::path> cachefile;
    };
}

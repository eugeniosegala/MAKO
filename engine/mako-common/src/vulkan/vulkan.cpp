/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/vulkan/vulkan.hpp"
#include "mako-common/vulkan/device_features.hpp"
#include "mako-common/vulkan/pipeline_cache_file.hpp"
#include "mako-common/helpers/errors.hpp"
#include "mako-common/helpers/pointers.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ios>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <dlfcn.h>
#include <unistd.h>
#include <vulkan/vk_layer.h>
#include <vulkan/vulkan_core.h>

using namespace vk;

namespace {
    /// load libvulkan.so.1 and return its handle
    void* get_vulkan_handle() {
        static void* handle{nullptr}; // NOLINT (const correctness)
        if (handle) return handle;

        handle = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!handle) handle = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
        if (!handle)
            throw ls::vulkan_error("failed to load libvulkan.so.1");

        return handle;
    }

    /// get the main proc addr function
    PFN_vkGetInstanceProcAddr get_mpa() {
        static PFN_vkGetInstanceProcAddr mpa{nullptr};
        if (mpa) return mpa;

        mpa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
            dlsym(get_vulkan_handle(), "vkGetInstanceProcAddr"));
        if (!mpa)
            throw ls::vulkan_error("failed to get vkGetInstanceProcAddr symbol");

        return mpa;
    }
}

namespace {
    template<typename T>
    T ipa(PFN_vkGetInstanceProcAddr mpa, VkInstance instance, const char* name) {
        T func = reinterpret_cast<T>(
            mpa(instance, name));
        if (!func)
            throw ls::vulkan_error("failed to get instance proc addr for " + std::string(name));
        return func;
    }

    template<typename T>
    T optionalIpa(PFN_vkGetInstanceProcAddr mpa, VkInstance instance,
            const char* name, const char* alias = nullptr) {
        auto func = reinterpret_cast<T>(mpa(instance, name));
        if (!func && alias)
            func = reinterpret_cast<T>(mpa(instance, alias));
        return func;
    }

    /// create a vulkan instance
    ls::owned_ptr<VkInstance> createInstance(
            const std::string& appName, version appVersion,
            const std::string& engineName, version engineVersion) {
        VkInstance handle{};

        auto vkCreateInstance =
            ipa<PFN_vkCreateInstance>(get_mpa(), VK_NULL_HANDLE, "vkCreateInstance");
        if (!vkCreateInstance)
            throw ls::vulkan_error("failed to get vkCreateInstance symbol");

        const VkApplicationInfo appInfo{
            .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
            .pApplicationName = appName.c_str(),
            .applicationVersion = appVersion.into(),
            .pEngineName = engineName.c_str(),
            .engineVersion = engineVersion.into(),
            .apiVersion = VK_API_VERSION_1_2 // seems 1.2 is supported on all Vulkan-capable GPUs
        };
        const VkInstanceCreateInfo instanceInfo{
            .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
            .pApplicationInfo = &appInfo
        };
        auto res = vkCreateInstance(&instanceInfo, VK_NULL_HANDLE, &handle);
        if (res != VK_SUCCESS)
            throw ls::vulkan_error(res, "vkCreateInstance() failed");

        auto defunc =
            ipa<PFN_vkDestroyInstance>(get_mpa(), handle, "vkDestroyInstance");
        if (!defunc)
            throw ls::vulkan_error("failed to get vkDestroyInstance symbol");
        return ls::owned_ptr<VkInstance>(
            new VkInstance(handle),
            [defunc](VkInstance& instance) {
                defunc(instance, VK_NULL_HANDLE);
            }
        );
    }

    /// filter for a physical device
    VkPhysicalDevice findPhysicalDevice(const VulkanInstanceFuncs& fi,
            VkInstance instance,
            PhysicalDeviceSelector filter) {
        uint32_t phydevCount{};
        auto res = fi.EnumeratePhysicalDevices(instance, &phydevCount, VK_NULL_HANDLE);
        if (res != VK_SUCCESS || phydevCount == 0)
            throw ls::vulkan_error(res, "vkEnumeratePhysicalDevices() failed");

        std::vector<VkPhysicalDevice> phydevs(phydevCount);
        res = fi.EnumeratePhysicalDevices(instance, &phydevCount, phydevs.data());
        if (res != VK_SUCCESS)
            throw ls::vulkan_error(res, "vkEnumeratePhysicalDevices() failed");

        VkPhysicalDevice selected = filter(fi, phydevs);
        if (!selected)
            throw ls::vulkan_error("no suitable physical device found");

        return selected;
    }

    /// find the queue family index with given flags
    uint32_t findQFI(const VulkanInstanceFuncs& fi,
            VkPhysicalDevice physdev, VkQueueFlags flags) {
        uint32_t queueCount{};
        fi.GetPhysicalDeviceQueueFamilyProperties(physdev, &queueCount, VK_NULL_HANDLE);

        std::vector<VkQueueFamilyProperties> queues(queueCount);
        fi.GetPhysicalDeviceQueueFamilyProperties(physdev, &queueCount, queues.data());

        for (uint32_t i = 0; i < queueCount; ++i) {
            if ((queues.at(i).queueFlags & flags) == flags)
                return i;
        }

        throw ls::vulkan_error("no queue family with requested flags found");
    }

    VkQueueFlags queryQueueFamilyFlags(const VulkanInstanceFuncs& fi,
            const VkPhysicalDevice physdev, const uint32_t familyIndex) {
        uint32_t queueCount{};
        fi.GetPhysicalDeviceQueueFamilyProperties(
            physdev, &queueCount, VK_NULL_HANDLE
        );
        if (familyIndex >= queueCount)
            throw ls::vulkan_error("queue family index is out of range");
        std::vector<VkQueueFamilyProperties> queues(queueCount);
        fi.GetPhysicalDeviceQueueFamilyProperties(
            physdev, &queueCount, queues.data()
        );
        return queues.at(familyIndex).queueFlags;
    }

    /// check for fp16 support
    VkPhysicalDeviceFeatures2 queryFeatures(
            const VulkanInstanceFuncs& fi, VkPhysicalDevice physdev,
            VkPhysicalDeviceVulkan12Features* vulkan12 = nullptr) {
        VkPhysicalDeviceVulkan12Features supportedFeaturesVulkan12{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES
        };
        VkPhysicalDeviceFeatures2 supportedFeatures{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .pNext = vulkan12 ? vulkan12 : &supportedFeaturesVulkan12
        };
        fi.GetPhysicalDeviceFeatures2(physdev, &supportedFeatures);
        return supportedFeatures;
    }

    bool checkStorageImageWriteWithoutFormat(const VulkanInstanceFuncs& fi,
            VkPhysicalDevice physdev) {
        return queryFeatures(fi, physdev).features
            .shaderStorageImageWriteWithoutFormat == VK_TRUE;
    }

    bool checkFP16(const VulkanInstanceFuncs& fi, VkPhysicalDevice physdev) {
        VkPhysicalDeviceVulkan12Features vulkan12{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES
        };
        static_cast<void>(queryFeatures(fi, physdev, &vulkan12));
        return vulkan12.shaderFloat16 == VK_TRUE;
    }

    bool supportsDeviceExtension(const VulkanInstanceFuncs& fi,
            const VkPhysicalDevice physdev, const std::string_view name) {
        uint32_t extensionCount{};
        auto res = fi.EnumerateDeviceExtensionProperties(
            physdev, nullptr, &extensionCount, nullptr
        );
        if (res != VK_SUCCESS)
            throw ls::vulkan_error(res, "vkEnumerateDeviceExtensionProperties() failed");

        std::vector<VkExtensionProperties> extensions(extensionCount);
        res = fi.EnumerateDeviceExtensionProperties(
            physdev, nullptr, &extensionCount, extensions.data()
        );
        if (res != VK_SUCCESS)
            throw ls::vulkan_error(res, "vkEnumerateDeviceExtensionProperties() failed");

        return std::any_of(extensions.begin(), extensions.end(),
                [name](const auto& extension) {
            return name == extension.extensionName;
        });
    }

    OptionalDeviceFeatures checkOptionalDeviceFeatures(
            const VulkanInstanceFuncs& fi, const VkPhysicalDevice physdev) {
        constexpr std::string_view robustness2Extension =
            VK_EXT_ROBUSTNESS_2_EXTENSION_NAME;
        const bool hasRobustness2 = supportsDeviceExtension(
            fi, physdev, robustness2Extension
        );
        if (!hasRobustness2)
            return {};

        VkPhysicalDeviceRobustness2FeaturesEXT robustness2{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,
        };
        VkPhysicalDeviceFeatures2 features{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .pNext = &robustness2,
        };
        fi.GetPhysicalDeviceFeatures2(physdev, &features);
        return selectOptionalDeviceFeatures(
            hasRobustness2, robustness2.robustImageAccess2 == VK_TRUE
        );
    }

    template<typename T>
    T dpa(const VulkanInstanceFuncs& funcs, VkDevice device, const char* name) {
        T func = reinterpret_cast<T>(
            funcs.GetDeviceProcAddr(device, name));
        if (!func)
            throw ls::vulkan_error("failed to get device proc addr for " + std::string(name));
        return func;
    }

    /// create a logical device
    ls::owned_ptr<VkDevice> createLogicalDevice(const VulkanInstanceFuncs& fi,
            VkPhysicalDevice physdev, uint32_t cfi, bool fp16,
            bool storageWriteWithoutFormat,
            const OptionalDeviceFeatures optionalFeatures) {
        VkDevice handle{};

        const float queuePriority{1.0F}; // highest priority
        VkPhysicalDeviceRobustness2FeaturesEXT requestedRobustness2{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT,
            .robustBufferAccess2 = VK_FALSE,
            .robustImageAccess2 = optionalFeatures.robustImageAccess2,
            .nullDescriptor = VK_FALSE,
        };
        const VkPhysicalDeviceVulkan12Features requestedFeaturesVulkan12{
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
            .pNext = optionalFeatures.robustImageAccess2 ? &requestedRobustness2 : nullptr,
            .shaderFloat16 = fp16,
            .timelineSemaphore = VK_TRUE
        };
        const auto supportedFeatures = queryFeatures(fi, physdev);
        const VkPhysicalDeviceFeatures requestedFeatures{
            .shaderStorageImageExtendedFormats =
                supportedFeatures.features.shaderStorageImageExtendedFormats,
            .shaderStorageImageWriteWithoutFormat =
                storageWriteWithoutFormat ? VK_TRUE : VK_FALSE,
        };
        const VkDeviceQueueCreateInfo requestedQueueInfo{
            .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
            .queueFamilyIndex = cfi,
            .queueCount = 1,
            .pQueuePriorities = &queuePriority
        };
        std::vector<const char*> requestedExtensions{
            VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
            VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
            VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME
        };
        if (optionalFeatures.robustImageAccess2)
            requestedExtensions.push_back(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME);
        const VkDeviceCreateInfo deviceInfo{
            .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
            .pNext = &requestedFeaturesVulkan12,
            .queueCreateInfoCount = 1,
            .pQueueCreateInfos = &requestedQueueInfo,
            .enabledExtensionCount = static_cast<uint32_t>(requestedExtensions.size()),
            .ppEnabledExtensionNames = requestedExtensions.data(),
            .pEnabledFeatures = &requestedFeatures,
        };
        auto res = fi.CreateDevice(physdev, &deviceInfo, VK_NULL_HANDLE, &handle);
        if (res != VK_SUCCESS)
            throw ls::vulkan_error(res, "vkCreateDevice() failed");

        auto defunc =
            dpa<PFN_vkDestroyDevice>(fi, handle, "vkDestroyDevice");
        if (!defunc)
            throw ls::vulkan_error("failed to get vkDestroyDevice symbol");
        return ls::owned_ptr<VkDevice>(
            new VkDevice(handle),
            [defunc](VkDevice& device) {
                defunc(device, VK_NULL_HANDLE);
            }
        );
    }

    /// get a queue from the logical device
    VkQueue getQueue(const VulkanDeviceFuncs& fd, VkDevice device,
            std::optional<PFN_vkSetDeviceLoaderData> setLoaderData,
            uint32_t cfi, VkDeviceQueueCreateFlags flags = 0) {
        const VkQueue queue = vk::getDeviceQueue(fd, device, cfi, 0, flags);
        if (queue == VK_NULL_HANDLE)
            throw ls::vulkan_error("failed to retrieve the device queue");

        if (setLoaderData) { // optionally set loader data
            auto res = (*setLoaderData)(device, queue);
            if (res != VK_SUCCESS)
                throw ls::vulkan_error(res, "vkSetDeviceLoaderData() failed");
        }
        return queue;
    }

    /// create a command pool
    ls::owned_ptr<VkCommandPool> createCommandPool(const VulkanDeviceFuncs& fd,
            VkDevice device, uint32_t cfi) {
        VkCommandPool handle{};

        const VkCommandPoolCreateInfo cmdpoolInfo{
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
            .queueFamilyIndex = cfi
        };
        auto res = fd.CreateCommandPool(device, &cmdpoolInfo, VK_NULL_HANDLE, &handle);
        if (res != VK_SUCCESS)
            throw ls::vulkan_error(res, "vkCreateCommandPool() failed");

        return ls::owned_ptr<VkCommandPool>(
            new VkCommandPool(handle),
            [dev = device, defunc = fd.DestroyCommandPool](VkCommandPool& pool) {
                defunc(dev, pool, VK_NULL_HANDLE);
            }
        );
    }

    /// try to read the pipeline cache from file
    /// The driver data of a saved pipeline cache; nothing when the file is missing, damaged or of another format.
    void readCacheFile(const std::filesystem::path& cachefile, std::vector<uint8_t>& data) {
        std::ifstream file(cachefile, std::ios::binary | std::ios::ate);
        if (!file.is_open())
            return;

        const std::streamsize size = static_cast<std::streamsize>(file.tellg());
        if (size <= 0)
            return;
        std::vector<uint8_t> saved(static_cast<size_t>(size));

        file.seekg(0, std::ios::beg);
        if (!file.read(reinterpret_cast<char*>(saved.data()), size))
            return;
        if (auto payload = pipeline_cache_file::decode(saved))
            data = std::move(*payload);
    }

    /// create a pipeline cache
    ls::owned_ptr<VkPipelineCache> createPipelineCache(
            const VulkanDeviceFuncs& fd, VkDevice device,
            const std::optional<std::filesystem::path>& cachefile) {
        VkPipelineCache handle{};

        std::vector<uint8_t> cache{};
        if (cachefile && std::filesystem::exists(*cachefile))
            readCacheFile(*cachefile, cache);

        const VkPipelineCacheCreateInfo pipelineCacheInfo{
            .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
            .initialDataSize = cache.size(),
            .pInitialData = cache.data()
        };
        auto res = fd.CreatePipelineCache(device, &pipelineCacheInfo, VK_NULL_HANDLE, &handle);
        if (res != VK_SUCCESS)
            throw ls::vulkan_error(res, "vkCreatePipelineCache() failed");

        return ls::owned_ptr<VkPipelineCache>(
            new VkPipelineCache(handle),
            [dev = device, defunc = fd.DestroyPipelineCache](VkPipelineCache& cache) {
                defunc(dev, cache, VK_NULL_HANDLE);
            }
        );
    }
}

VkResult VKAPI_CALL vk::enumerateLoaderInstanceExtensionProperties(
        const char* layerName, uint32_t* count, VkExtensionProperties* properties) {
    try {
        const auto enumerate = ipa<PFN_vkEnumerateInstanceExtensionProperties>(
            get_mpa(), VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
        return enumerate(layerName, count, properties);
    } catch (const std::exception&) {
        return VK_ERROR_INITIALIZATION_FAILED;
    }
}

std::vector<vk::PhysicalDeviceIdentity> vk::listPhysicalDevices() {
    const auto instance = createInstance("mako-gpu-list", version{1, 0, 0}, "mako", version{1, 0, 0});
    const auto enumerate = ipa<PFN_vkEnumeratePhysicalDevices>(get_mpa(), *instance,
        "vkEnumeratePhysicalDevices");
    const auto properties = ipa<PFN_vkGetPhysicalDeviceProperties>(get_mpa(), *instance,
        "vkGetPhysicalDeviceProperties");
    uint32_t count{};
    auto result = enumerate(*instance, &count, nullptr);
    if (result != VK_SUCCESS)
        throw ls::vulkan_error(result, "vkEnumeratePhysicalDevices() failed");
    std::vector<VkPhysicalDevice> devices(count);
    result = enumerate(*instance, &count, devices.data());
    if (result != VK_SUCCESS && result != VK_INCOMPLETE)
        throw ls::vulkan_error(result, "vkEnumeratePhysicalDevices() failed");
    devices.resize(count);
    std::vector<PhysicalDeviceIdentity> identities;
    identities.reserve(devices.size());
    for (const VkPhysicalDevice device : devices) {
        VkPhysicalDeviceProperties value{};
        properties(device, &value);
        PhysicalDeviceIdentity identity{
            .name = std::string(value.deviceName,
                strnlen(value.deviceName, VK_MAX_PHYSICAL_DEVICE_NAME_SIZE)),
            .vendorId = value.vendorID,
            .deviceId = value.deviceID,
            .driverVersion = value.driverVersion,
            .type = value.deviceType
        };
        std::copy_n(value.pipelineCacheUUID, VK_UUID_SIZE, identity.pipelineCacheUuid.begin());
        identities.push_back(std::move(identity));
    }
    return identities;
}

/// initialize vulkan instance function pointers
VulkanInstanceFuncs vk::initVulkanInstanceFuncs(VkInstance i, PFN_vkGetInstanceProcAddr mpa,
        bool graphical) {
    return {
        .DestroyInstance = ipa<PFN_vkDestroyInstance>(mpa, i, "vkDestroyInstance"),
        .EnumeratePhysicalDevices = ipa<PFN_vkEnumeratePhysicalDevices>(mpa, i,
            "vkEnumeratePhysicalDevices"),
        .EnumerateDeviceExtensionProperties = ipa<PFN_vkEnumerateDeviceExtensionProperties>(mpa, i,
            "vkEnumerateDeviceExtensionProperties"),
        .GetPhysicalDeviceProperties = ipa<PFN_vkGetPhysicalDeviceProperties>(
            mpa, i, "vkGetPhysicalDeviceProperties"),
        .GetPhysicalDeviceProperties2 = graphical ?
            optionalIpa<PFN_vkGetPhysicalDeviceProperties2>(
                mpa, i, "vkGetPhysicalDeviceProperties2",
                "vkGetPhysicalDeviceProperties2KHR"
            ) : ipa<PFN_vkGetPhysicalDeviceProperties2>(
                mpa, i, "vkGetPhysicalDeviceProperties2"
            ),
        .GetPhysicalDeviceQueueFamilyProperties =
            ipa<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(mpa, i,
                "vkGetPhysicalDeviceQueueFamilyProperties"),
        .GetPhysicalDeviceFeatures2 = graphical ?
            optionalIpa<PFN_vkGetPhysicalDeviceFeatures2>(
                mpa, i, "vkGetPhysicalDeviceFeatures2",
                "vkGetPhysicalDeviceFeatures2KHR"
            ) : ipa<PFN_vkGetPhysicalDeviceFeatures2>(
                mpa, i, "vkGetPhysicalDeviceFeatures2"
            ),
        .GetPhysicalDeviceFormatProperties =
            ipa<PFN_vkGetPhysicalDeviceFormatProperties>(mpa, i,
                "vkGetPhysicalDeviceFormatProperties"),
        .GetPhysicalDeviceFormatProperties2 = optionalIpa<
            PFN_vkGetPhysicalDeviceFormatProperties2>(
                mpa, i, "vkGetPhysicalDeviceFormatProperties2",
                "vkGetPhysicalDeviceFormatProperties2KHR"
            ),
        .GetPhysicalDeviceImageFormatProperties2 = graphical ?
            optionalIpa<PFN_vkGetPhysicalDeviceImageFormatProperties2>(
                mpa, i, "vkGetPhysicalDeviceImageFormatProperties2",
                "vkGetPhysicalDeviceImageFormatProperties2KHR"
            ) : ipa<PFN_vkGetPhysicalDeviceImageFormatProperties2>(
                mpa, i, "vkGetPhysicalDeviceImageFormatProperties2"
            ),
        .GetPhysicalDeviceMemoryProperties = ipa<PFN_vkGetPhysicalDeviceMemoryProperties>(mpa, i,
            "vkGetPhysicalDeviceMemoryProperties"),
        .GetPhysicalDeviceMemoryProperties2 = optionalIpa<
            PFN_vkGetPhysicalDeviceMemoryProperties2>(
                mpa, i, "vkGetPhysicalDeviceMemoryProperties2",
                "vkGetPhysicalDeviceMemoryProperties2KHR"
            ),
        .CreateDevice = ipa<PFN_vkCreateDevice>(mpa, i, "vkCreateDevice"),
        // A layer asks the next layer, and the request can end at the loader
        // terminator. Loaders built without unknown-function support, such as
        // the one Chromium bundles, return null there. The layer replaces this
        // pointer with the device chain's in vkCreateDevice, so it is optional.
        .GetDeviceProcAddr = graphical
            ? optionalIpa<PFN_vkGetDeviceProcAddr>(mpa, i, "vkGetDeviceProcAddr")
            : ipa<PFN_vkGetDeviceProcAddr>(mpa, i, "vkGetDeviceProcAddr"),

        .GetPhysicalDeviceSurfaceCapabilitiesKHR = graphical ?
            ipa<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(mpa, i,
                "vkGetPhysicalDeviceSurfaceCapabilitiesKHR") : nullptr,
        .GetPhysicalDeviceSurfaceFormatsKHR = graphical ?
            ipa<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(mpa, i,
                "vkGetPhysicalDeviceSurfaceFormatsKHR") : nullptr,
        .GetPhysicalDeviceSurfacePresentModesKHR = graphical ?
            ipa<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(mpa, i,
                "vkGetPhysicalDeviceSurfacePresentModesKHR") : nullptr,
        .GetPhysicalDeviceSurfaceSupportKHR = graphical ?
            ipa<PFN_vkGetPhysicalDeviceSurfaceSupportKHR>(mpa, i,
                "vkGetPhysicalDeviceSurfaceSupportKHR") : nullptr
    };
}

VkQueue vk::getDeviceQueue(const VulkanDeviceFuncs& fd, VkDevice device,
        const uint32_t queueFamilyIndex, const uint32_t queueIndex,
        const VkDeviceQueueCreateFlags flags) {
    VkQueue queue{VK_NULL_HANDLE};
    if (flags == 0) {
        fd.GetDeviceQueue(device, queueFamilyIndex, queueIndex, &queue);
        return queue;
    }
    if (!fd.GetDeviceQueue2)
        return VK_NULL_HANDLE;
    const VkDeviceQueueInfo2 info{
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2,
        .flags = flags,
        .queueFamilyIndex = queueFamilyIndex,
        .queueIndex = queueIndex,
    };
    fd.GetDeviceQueue2(device, &info, &queue);
    return queue;
}

/// initialize vulkan device function pointers
VulkanDeviceFuncs vk::initVulkanDeviceFuncs(const VulkanInstanceFuncs& f, VkDevice d,
        bool graphical, const bool frameGenerationInteropEnabled) {
    const auto optionalDeviceProc = [&f, d](const char* name) {
        return f.GetDeviceProcAddr(d, name);
    };
    return {
        .GetDeviceQueue = dpa<PFN_vkGetDeviceQueue>(f, d, "vkGetDeviceQueue"),
        .GetDeviceQueue2 = reinterpret_cast<PFN_vkGetDeviceQueue2>(
            optionalDeviceProc("vkGetDeviceQueue2")),
        .DeviceWaitIdle = dpa<PFN_vkDeviceWaitIdle>(f, d, "vkDeviceWaitIdle"),
        .CreateCommandPool = dpa<PFN_vkCreateCommandPool>(f, d, "vkCreateCommandPool"),
        .DestroyCommandPool = dpa<PFN_vkDestroyCommandPool>(f, d, "vkDestroyCommandPool"),
        .CreateDescriptorPool = dpa<PFN_vkCreateDescriptorPool>(f, d, "vkCreateDescriptorPool"),
        .DestroyDescriptorPool = dpa<PFN_vkDestroyDescriptorPool>(f, d, "vkDestroyDescriptorPool"),
        .CreateBuffer = dpa<PFN_vkCreateBuffer>(f, d, "vkCreateBuffer"),
        .DestroyBuffer = dpa<PFN_vkDestroyBuffer>(f, d, "vkDestroyBuffer"),
        .GetBufferMemoryRequirements = dpa<PFN_vkGetBufferMemoryRequirements>(f, d,
            "vkGetBufferMemoryRequirements"),
        .AllocateMemory = dpa<PFN_vkAllocateMemory>(f, d, "vkAllocateMemory"),
        .FreeMemory = dpa<PFN_vkFreeMemory>(f, d, "vkFreeMemory"),
        .BindBufferMemory = dpa<PFN_vkBindBufferMemory>(f, d, "vkBindBufferMemory"),
        .MapMemory = dpa<PFN_vkMapMemory>(f, d, "vkMapMemory"),
        .UnmapMemory = dpa<PFN_vkUnmapMemory>(f, d, "vkUnmapMemory"),
        .AllocateCommandBuffers = dpa<PFN_vkAllocateCommandBuffers>(f, d,
            "vkAllocateCommandBuffers"),
        .FreeCommandBuffers = dpa<PFN_vkFreeCommandBuffers>(f, d, "vkFreeCommandBuffers"),
        .BeginCommandBuffer = dpa<PFN_vkBeginCommandBuffer>(f, d, "vkBeginCommandBuffer"),
        .EndCommandBuffer = dpa<PFN_vkEndCommandBuffer>(f, d, "vkEndCommandBuffer"),
        .CmdPipelineBarrier = dpa<PFN_vkCmdPipelineBarrier>(f, d, "vkCmdPipelineBarrier"),
        .CmdBlitImage = dpa<PFN_vkCmdBlitImage>(f, d, "vkCmdBlitImage"),
        .CmdCopyImage = dpa<PFN_vkCmdCopyImage>(f, d, "vkCmdCopyImage"),
        .CmdClearColorImage = dpa<PFN_vkCmdClearColorImage>(f, d, "vkCmdClearColorImage"),
        .CmdBindPipeline = dpa<PFN_vkCmdBindPipeline>(f, d, "vkCmdBindPipeline"),
        .CmdBindDescriptorSets = dpa<PFN_vkCmdBindDescriptorSets>(f, d, "vkCmdBindDescriptorSets"),
        .CmdPushConstants = dpa<PFN_vkCmdPushConstants>(f, d, "vkCmdPushConstants"),
        .CmdDispatch = dpa<PFN_vkCmdDispatch>(f, d, "vkCmdDispatch"),
        .CmdCopyBufferToImage = dpa<PFN_vkCmdCopyBufferToImage>(f, d, "vkCmdCopyBufferToImage"),
        .CmdCopyImageToBuffer = dpa<PFN_vkCmdCopyImageToBuffer>(f, d, "vkCmdCopyImageToBuffer"),
        .QueueSubmit = dpa<PFN_vkQueueSubmit>(f, d, "vkQueueSubmit"),
        .AllocateDescriptorSets = dpa<PFN_vkAllocateDescriptorSets>(f, d,
            "vkAllocateDescriptorSets"),
        .FreeDescriptorSets = dpa<PFN_vkFreeDescriptorSets>(f, d, "vkFreeDescriptorSets"),
        .UpdateDescriptorSets = dpa<PFN_vkUpdateDescriptorSets>(f, d, "vkUpdateDescriptorSets"),
        .CreateFence = dpa<PFN_vkCreateFence>(f, d, "vkCreateFence"),
        .DestroyFence = dpa<PFN_vkDestroyFence>(f, d, "vkDestroyFence"),
        .ResetFences = dpa<PFN_vkResetFences>(f, d, "vkResetFences"),
        .WaitForFences = dpa<PFN_vkWaitForFences>(f, d, "vkWaitForFences"),
        .CreateImage = dpa<PFN_vkCreateImage>(f, d, "vkCreateImage"),
        .DestroyImage = dpa<PFN_vkDestroyImage>(f, d, "vkDestroyImage"),
        .GetImageMemoryRequirements = dpa<PFN_vkGetImageMemoryRequirements>(f, d,
            "vkGetImageMemoryRequirements"),
        .BindImageMemory = dpa<PFN_vkBindImageMemory>(f, d, "vkBindImageMemory"),
        .CreateImageView = dpa<PFN_vkCreateImageView>(f, d, "vkCreateImageView"),
        .DestroyImageView = dpa<PFN_vkDestroyImageView>(f, d, "vkDestroyImageView"),
        .CreateSampler = dpa<PFN_vkCreateSampler>(f, d, "vkCreateSampler"),
        .DestroySampler = dpa<PFN_vkDestroySampler>(f, d, "vkDestroySampler"),
        .CreateSemaphore = dpa<PFN_vkCreateSemaphore>(f, d, "vkCreateSemaphore"),
        .DestroySemaphore = dpa<PFN_vkDestroySemaphore>(f, d, "vkDestroySemaphore"),
        .CreateShaderModule = dpa<PFN_vkCreateShaderModule>(f, d, "vkCreateShaderModule"),
        .DestroyShaderModule = dpa<PFN_vkDestroyShaderModule>(f, d, "vkDestroyShaderModule"),
        .CreateDescriptorSetLayout = dpa<PFN_vkCreateDescriptorSetLayout>(f, d,
            "vkCreateDescriptorSetLayout"),
        .DestroyDescriptorSetLayout = dpa<PFN_vkDestroyDescriptorSetLayout>(f, d,
            "vkDestroyDescriptorSetLayout"),
        .CreatePipelineLayout = dpa<PFN_vkCreatePipelineLayout>(f, d, "vkCreatePipelineLayout"),
        .DestroyPipelineLayout = dpa<PFN_vkDestroyPipelineLayout>(f, d, "vkDestroyPipelineLayout"),
        .CreatePipelineCache = dpa<PFN_vkCreatePipelineCache>(f, d, "vkCreatePipelineCache"),
        .DestroyPipelineCache = dpa<PFN_vkDestroyPipelineCache>(f, d, "vkDestroyPipelineCache"),
        .GetPipelineCacheData = dpa<PFN_vkGetPipelineCacheData>(f, d, "vkGetPipelineCacheData"),
        .CreateComputePipelines = dpa<PFN_vkCreateComputePipelines>(f, d, "vkCreateComputePipelines"),
        .DestroyPipeline = dpa<PFN_vkDestroyPipeline>(f, d, "vkDestroyPipeline"),

        .SignalSemaphoreKHR = frameGenerationInteropEnabled
            ? dpa<PFN_vkSignalSemaphoreKHR>(f, d, "vkSignalSemaphoreKHR")
            : reinterpret_cast<PFN_vkSignalSemaphoreKHR>(
                optionalDeviceProc("vkSignalSemaphoreKHR")),
        .WaitSemaphoresKHR = frameGenerationInteropEnabled
            ? dpa<PFN_vkWaitSemaphoresKHR>(f, d, "vkWaitSemaphoresKHR")
            : reinterpret_cast<PFN_vkWaitSemaphoresKHR>(
                optionalDeviceProc("vkWaitSemaphoresKHR")),
        .GetMemoryFdKHR = frameGenerationInteropEnabled
            ? dpa<PFN_vkGetMemoryFdKHR>(f, d, "vkGetMemoryFdKHR")
            : reinterpret_cast<PFN_vkGetMemoryFdKHR>(
                optionalDeviceProc("vkGetMemoryFdKHR")),
        .ImportSemaphoreFdKHR = frameGenerationInteropEnabled
            ? dpa<PFN_vkImportSemaphoreFdKHR>(f, d, "vkImportSemaphoreFdKHR")
            : reinterpret_cast<PFN_vkImportSemaphoreFdKHR>(
                optionalDeviceProc("vkImportSemaphoreFdKHR")),
        .GetSemaphoreFdKHR = frameGenerationInteropEnabled
            ? dpa<PFN_vkGetSemaphoreFdKHR>(f, d, "vkGetSemaphoreFdKHR")
            : reinterpret_cast<PFN_vkGetSemaphoreFdKHR>(
                optionalDeviceProc("vkGetSemaphoreFdKHR")),

        .CreateSwapchainKHR = graphical ?
            dpa<PFN_vkCreateSwapchainKHR>(f, d, "vkCreateSwapchainKHR") : nullptr,
        .GetSwapchainImagesKHR = graphical ?
            dpa<PFN_vkGetSwapchainImagesKHR>(f, d, "vkGetSwapchainImagesKHR") : nullptr,
        .AcquireNextImageKHR = graphical ?
            dpa<PFN_vkAcquireNextImageKHR>(f, d, "vkAcquireNextImageKHR") : nullptr,
        .AcquireNextImage2KHR = graphical ?
            reinterpret_cast<PFN_vkAcquireNextImage2KHR>(
                optionalDeviceProc("vkAcquireNextImage2KHR")) : nullptr,
        .QueuePresentKHR = graphical ?
            dpa<PFN_vkQueuePresentKHR>(f, d, "vkQueuePresentKHR") : nullptr,
        .DestroySwapchainKHR = graphical ?
            dpa<PFN_vkDestroySwapchainKHR>(f, d, "vkDestroySwapchainKHR") : nullptr
    };
}

Vulkan::Vulkan(const std::string& appName, version appVersion,
        const std::string& engineName, version engineVersion,
        PhysicalDeviceSelector selectPhysicalDevice,
        bool isGraphical,
        std::optional<PFN_vkSetDeviceLoaderData> setLoaderData,
        const std::optional<std::filesystem::path>& cachefile) :
    instance(createInstance(
        appName, appVersion,
        engineName, engineVersion
    )),
    instance_funcs(initVulkanInstanceFuncs(*this->instance, get_mpa(), false)),
    phys_dev(findPhysicalDevice(this->instance_funcs,
        *this->instance,
        selectPhysicalDevice
    )),
    queueFamilyIdx(findQFI(this->instance_funcs, this->phys_dev,
        isGraphical ? VK_QUEUE_GRAPHICS_BIT : VK_QUEUE_COMPUTE_BIT)),
    queueFamilyFlags(queryQueueFamilyFlags(
        this->instance_funcs, this->phys_dev, this->queueFamilyIdx
    )),
    fp16(checkFP16(this->instance_funcs, this->phys_dev)),
    storageWriteWithoutFormat(checkStorageImageWriteWithoutFormat(
        this->instance_funcs, this->phys_dev)),
    robustImageAccess2(checkOptionalDeviceFeatures(
        this->instance_funcs, this->phys_dev
    ).robustImageAccess2),
    device(createLogicalDevice(this->instance_funcs,
        this->phys_dev,
        this->queueFamilyIdx,
        this->fp16,
        this->storageWriteWithoutFormat,
        OptionalDeviceFeatures{
            .robustImageAccess2 = this->robustImageAccess2,
        }
    )),
    setLoaderData(setLoaderData),
    device_funcs(initVulkanDeviceFuncs(
        this->instance_funcs,
        *this->device, false
    )),
    computeQueue(getQueue(this->device_funcs, *this->device,
        this->setLoaderData,
        this->queueFamilyIdx)),
    cmdPool(createCommandPool(this->device_funcs,
        *this->device,
        this->queueFamilyIdx
    )),
    pipelineCache(createPipelineCache(this->device_funcs,
        *this->device, cachefile
    )),
    cachefile(cachefile) {
}

Vulkan::Vulkan(VkInstance instance, VkDevice device,
        VkPhysicalDevice physdev,
        VulkanInstanceFuncs instanceFuncs,
        VulkanDeviceFuncs deviceFuncs,
        const uint32_t queueFamilyIndex,
        const bool frameGenerationInteropEnabled,
        bool isGraphical,
        std::optional<PFN_vkSetDeviceLoaderData> setLoaderData,
        const std::optional<std::filesystem::path>& cachefile,
        const bool shaderFloat16Enabled,
        const bool storageImageWriteWithoutFormatEnabled,
        const VkDeviceQueueCreateFlags queueCreateFlags) :
    instance(new VkInstance(instance)),
    instance_funcs(instanceFuncs),
    phys_dev(physdev),
    queueFamilyIdx(queueFamilyIndex),
    queueFamilyFlags(queryQueueFamilyFlags(
        this->instance_funcs, this->phys_dev, this->queueFamilyIdx
    )),
    frameGenerationInterop(frameGenerationInteropEnabled),
    fp16(shaderFloat16Enabled),
    storageWriteWithoutFormat(storageImageWriteWithoutFormatEnabled),
    robustImageAccess2(false),
    device(new VkDevice(device)),
    setLoaderData(setLoaderData),
    device_funcs(deviceFuncs),
    computeQueue(getQueue(this->device_funcs, *this->device,
        this->setLoaderData,
        this->queueFamilyIdx, queueCreateFlags)),
    cmdPool(createCommandPool(this->device_funcs,
        *this->device,
        this->queueFamilyIdx
    )),
    pipelineCache(createPipelineCache(this->device_funcs,
        *this->device, cachefile
    )),
    cachefile(cachefile) {
}

std::optional<uint32_t> Vulkan::findMemoryTypeIndex(
        std::bitset<32> validTypes, bool hostVisibility) const {
    const VkMemoryPropertyFlags desiredProps = hostVisibility ?
        (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) :
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;

    VkPhysicalDeviceMemoryProperties props;
    this->instance_funcs.GetPhysicalDeviceMemoryProperties(this->phys_dev, &props);

    std::array<VkMemoryType, 32> memTypes = std::to_array(props.memoryTypes);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
        if (validTypes.test(i) && (memTypes.at(i).propertyFlags & desiredProps) == desiredProps)
            return i;

    return std::nullopt;
}

bool Vulkan::supportsExternalImageFormat(
        const VkFormat format,
        const VkImageUsageFlags usage,
        const VkExternalMemoryFeatureFlags requiredExternalFeatures) const {
    if (!this->instance_funcs.GetPhysicalDeviceImageFormatProperties2)
        return false;

    const VkPhysicalDeviceExternalImageFormatInfo externalInfo{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO,
        .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT_KHR,
    };
    const VkPhysicalDeviceImageFormatInfo2 formatInfo{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,
        .pNext = &externalInfo,
        .format = format,
        .type = VK_IMAGE_TYPE_2D,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = usage,
    };
    VkExternalImageFormatProperties externalProperties{
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES,
    };
    VkImageFormatProperties2 properties{
        .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,
        .pNext = &externalProperties,
    };
    const auto result = this->instance_funcs.GetPhysicalDeviceImageFormatProperties2(
        this->phys_dev, &formatInfo, &properties
    );
    if (result != VK_SUCCESS)
        return false;

    const auto& memoryProperties =
        externalProperties.externalMemoryProperties;
    return (memoryProperties.compatibleHandleTypes &
                VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT_KHR) != 0 &&
        (memoryProperties.externalMemoryFeatures & requiredExternalFeatures) ==
            requiredExternalFeatures;
}

bool Vulkan::supportsOptimalTilingFormatFeatures(
        const VkFormat format,
        const VkFormatFeatureFlags requiredFeatures) const {
    VkFormatProperties properties{};
    this->instance_funcs.GetPhysicalDeviceFormatProperties(
        this->phys_dev, format, &properties
    );
    return (properties.optimalTilingFeatures & requiredFeatures) ==
        requiredFeatures;
}

bool Vulkan::supportsStorageImageExtendedFormats() const {
    if (!this->instance_funcs.GetPhysicalDeviceFeatures2)
        return false;
    const auto features = queryFeatures(
        this->instance_funcs, this->phys_dev
    );
    return features.features.shaderStorageImageExtendedFormats == VK_TRUE;
}

bool Vulkan::supportsStorageImageWriteWithoutFormat(
        const VkFormat format) const {
    if (!this->storageWriteWithoutFormat ||
            !this->supportsOptimalTilingFormatFeatures(
                format, VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT))
        return false;
    // The core feature covers only Vulkan's storage-without-format list,
    // which excludes BGRA8 and A2R10G10B10. Require per-format proof for this
    // optional path instead of guessing from a legacy storage-image bit.
    if (!this->instance_funcs.GetPhysicalDeviceFormatProperties2)
        return false;
    VkPhysicalDeviceProperties properties{};
    this->instance_funcs.GetPhysicalDeviceProperties(this->phys_dev, &properties);
    if (properties.apiVersion < VK_API_VERSION_1_3) {
        try {
            if (!supportsDeviceExtension(this->instance_funcs, this->phys_dev,
                    VK_KHR_FORMAT_FEATURE_FLAGS_2_EXTENSION_NAME))
                return false;
        } catch (const ls::vulkan_error&) {
            // Failed discovery of an optimization must not prevent the
            // existing copy-based scaler from creating its swapchain.
            return false;
        }
    }
    VkFormatProperties3 features{
        .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3,
    };
    VkFormatProperties2 formatProperties{
        .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2,
        .pNext = &features,
    };
    this->instance_funcs.GetPhysicalDeviceFormatProperties2(
        this->phys_dev, format, &formatProperties);
    return (features.optimalTilingFeatures &
        VK_FORMAT_FEATURE_2_STORAGE_WRITE_WITHOUT_FORMAT_BIT) != 0;
}

void Vulkan::persistPipelineCache() const noexcept {
    if (!this->cachefile)
        return;

    size_t cacheSize{};
    auto res = this->device_funcs.GetPipelineCacheData(*this->device,
        *this->pipelineCache,
        &cacheSize, nullptr);
    if (res != VK_SUCCESS)
        return;

    std::vector<uint8_t> cacheData(cacheSize);
    res = this->device_funcs.GetPipelineCacheData(*this->device,
        *this->pipelineCache,
        &cacheSize, cacheData.data());
    if (res != VK_SUCCESS)
        return;

    // Write beside the file and rename over it, so another game reading or saving the cache meanwhile, or a save cut
    // short, never leaves a partial file behind.
    try {
        const auto encoded = pipeline_cache_file::encode(cacheData);
        auto temporary = *this->cachefile;
        temporary += ".tmp-" + std::to_string(::getpid());
        {
            std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
            if (!file.is_open())
                return;
            file.write(reinterpret_cast<const char*>(encoded.data()),
                static_cast<std::streamsize>(encoded.size()));
            if (!file.good()) {
                file.close();
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
                return;
            }
        }
        std::error_code problem;
        std::filesystem::rename(temporary, *this->cachefile, problem);
        if (problem)
            std::filesystem::remove(temporary, problem);
    } catch (const std::exception&) {
        // Saving the cache is best effort; the next start compiles again.
    }
}

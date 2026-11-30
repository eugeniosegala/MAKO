/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "frame_recorder.hpp"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <new>
#include <type_traits>

using namespace mako::layer;
using namespace std::chrono_literals;

namespace {
constexpr VkExtent2D extent{64, 48};
constexpr size_t frameBytes = extent.width * extent.height * 4;
std::array<uint8_t, frameBytes> mapped;
std::atomic<unsigned> allocations{}, failAllocation{}, waits{};
std::atomic<bool> allowCopies{false};
std::atomic<bool> holdLastFence{false};
std::atomic<unsigned> fencePolls{};
unsigned submitted{}, mappedSlots{};
VkDeviceSize allocationBytes = frameBytes;

void require(bool value, const char* message) {
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

template<typename Predicate>
void waitFor(Predicate ready, const char* message) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!ready()) {
        require(std::chrono::steady_clock::now() < deadline, message);
        std::this_thread::sleep_for(1ms);
    }
}

template<typename T>
T handle(uintptr_t value = 1) {
    if constexpr (std::is_pointer_v<T>) return reinterpret_cast<T>(value);
    else return static_cast<T>(value);
}

// Exercise the real recorder, job queue, fences and file writer without a GPU.
vk::Vulkan recorderDevice() {
    vk::VulkanInstanceFuncs fi{};
    fi.GetPhysicalDeviceQueueFamilyProperties = [](VkPhysicalDevice, uint32_t* count, VkQueueFamilyProperties* families) {
        *count = 1;
        if (families) families[0].queueFlags = VK_QUEUE_COMPUTE_BIT;
    };
    fi.GetPhysicalDeviceMemoryProperties = [](VkPhysicalDevice, VkPhysicalDeviceMemoryProperties* properties) {
        properties->memoryTypeCount = 1;
        properties->memoryTypes[0].propertyFlags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    };
    vk::VulkanDeviceFuncs df{};
    df.GetDeviceQueue = [](VkDevice, uint32_t, uint32_t, VkQueue* out) { *out = handle<VkQueue>(); };
    df.CreateCommandPool = [](VkDevice, const VkCommandPoolCreateInfo*, const VkAllocationCallbacks*, VkCommandPool* out) {
        *out = handle<VkCommandPool>(); return VK_SUCCESS;
    };
    df.DestroyCommandPool = [](VkDevice, VkCommandPool, const VkAllocationCallbacks*) {};
    df.CreatePipelineCache = [](VkDevice, const VkPipelineCacheCreateInfo*, const VkAllocationCallbacks*, VkPipelineCache* out) {
        *out = handle<VkPipelineCache>(); return VK_SUCCESS;
    };
    df.DestroyPipelineCache = [](VkDevice, VkPipelineCache, const VkAllocationCallbacks*) {};
    df.CreateBuffer = [](VkDevice, const VkBufferCreateInfo*, const VkAllocationCallbacks*, VkBuffer* out) {
        *out = handle<VkBuffer>(); return VK_SUCCESS;
    };
    df.DestroyBuffer = [](VkDevice, VkBuffer, const VkAllocationCallbacks*) {};
    df.GetBufferMemoryRequirements = [](VkDevice, VkBuffer, VkMemoryRequirements* out) {
        *out = {allocationBytes, 1, 1};
    };
    df.AllocateMemory = [](VkDevice, const VkMemoryAllocateInfo*, const VkAllocationCallbacks*, VkDeviceMemory* out) {
        *out = handle<VkDeviceMemory>(); return VK_SUCCESS;
    };
    df.FreeMemory = [](VkDevice, VkDeviceMemory, const VkAllocationCallbacks*) {};
    df.BindBufferMemory = [](VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize) { return VK_SUCCESS; };
    df.MapMemory = [](VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkMemoryMapFlags, void** out) {
        ++mappedSlots;
        *out = mapped.data();
        return VK_SUCCESS;
    };
    df.UnmapMemory = [](VkDevice, VkDeviceMemory) { --mappedSlots; };
    df.AllocateCommandBuffers = [](VkDevice, const VkCommandBufferAllocateInfo*, VkCommandBuffer* out) {
        *out = handle<VkCommandBuffer>(); return VK_SUCCESS;
    };
    df.FreeCommandBuffers = [](VkDevice, VkCommandPool, uint32_t, const VkCommandBuffer*) {};
    df.BeginCommandBuffer = [](VkCommandBuffer, const VkCommandBufferBeginInfo*) { return VK_SUCCESS; };
    df.EndCommandBuffer = [](VkCommandBuffer) { return VK_SUCCESS; };
    df.CmdPipelineBarrier = [](VkCommandBuffer, VkPipelineStageFlags, VkPipelineStageFlags, VkDependencyFlags,
        uint32_t, const VkMemoryBarrier*, uint32_t, const VkBufferMemoryBarrier*, uint32_t, const VkImageMemoryBarrier*) {};
    df.CmdCopyImageToBuffer = [](VkCommandBuffer, VkImage, VkImageLayout, VkBuffer, uint32_t, const VkBufferImageCopy*) {};
    df.CreateFence = [](VkDevice, const VkFenceCreateInfo*, const VkAllocationCallbacks*, VkFence* out) {
        *out = handle<VkFence>(); return VK_SUCCESS;
    };
    df.DestroyFence = [](VkDevice, VkFence, const VkAllocationCallbacks*) {};
    df.ResetFences = [](VkDevice, uint32_t, const VkFence*) { return VK_SUCCESS; };
    df.WaitForFences = [](VkDevice, uint32_t, const VkFence*, VkBool32, uint64_t timeout) {
        if (timeout == 0) {
            ++fencePolls;
            return holdLastFence ? VK_TIMEOUT : VK_SUCCESS;
        }
        allowCopies.wait(false);
        return ++waits == 4 && holdLastFence ? VK_TIMEOUT : VK_SUCCESS;
    };
    df.CreateSemaphore = [](VkDevice, const VkSemaphoreCreateInfo*, const VkAllocationCallbacks*, VkSemaphore* out) {
        *out = handle<VkSemaphore>(); return VK_SUCCESS;
    };
    df.DestroySemaphore = [](VkDevice, VkSemaphore, const VkAllocationCallbacks*) {};
    df.QueueSubmit = [](VkQueue, uint32_t, const VkSubmitInfo*, VkFence) {
        ++submitted;
        return VK_SUCCESS;
    };
    return {handle<VkInstance>(), handle<VkDevice>(), handle<VkPhysicalDevice>(), fi, df, 0, false};
}

bool submittedCopy(FrameRecorder& recorder, const vk::Vulkan& vk) {
    const std::array applicationWaits{handle<VkSemaphore>(2)};
    const auto waitsForPresent = recorder.observe(vk, vk.queue(), handle<VkImage>(),
        VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, extent, true, applicationWaits);
    require(waitsForPresent.size() == 1, "present lost its wait semaphore");
    return waitsForPresent.front() != applicationWaits.front();
}

void releaseCopies() {
    allowCopies = true;
    allowCopies.notify_all();
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void fullRingReusesFramesAndSavesGaps(const vk::Vulkan& vk, const std::filesystem::path& root) {
    FrameRecordingSettings settings{.armed = true, .ring = true};
    // Exactly three retained frames, plus four copy slots out of the 32-bit budget.
    settings.ringBytes = (sizeof(void*) == 4 ? 7 : 3) * frameBytes;
    FrameRecorder recorder(settings);
    failAllocation = 4;
    const unsigned slots = sizeof(void*) == 4 ? 4 : 16;
    for (unsigned i = 0; i < slots; ++i)
        require(submittedCopy(recorder, vk), "ring did not submit its available copy slots");
    for (unsigned i = 0; i < 8; ++i)
        require(!submittedCopy(recorder, vk), "a busy copy slot was reused");
    releaseCopies();
    waitFor([&] { return waits == slots; }, "first copies did not drain");
    require(submittedCopy(recorder, vk), "ring did not resume after the gap");
    waitFor([&] { return waits == slots + 1; }, "last captured frame did not reach the writer");

    // Requests are polled at 250 ms. Keep the same three frames until the save.
    std::ofstream(root / "request") << "requested=" << std::time(nullptr) << '\n';
    std::this_thread::sleep_for(260ms);
    submittedCopy(recorder, vk);
    const bool room = frameRecordingRoom(frameBytes, 0, settings.budgetBytes, std::filesystem::space(root).available).frames >= 3;
    waitFor([&] {
        return readFile(root / "last-status").starts_with(room ? "complete " : "refused ");
    }, "rolling save did not report its outcome");
    require(allocations == 3, "the full ring allocated a fourth frame");
    if (room) {
        const auto status = readFile(root / "last-status");
        const auto directory = root / status.substr(9, status.find(' ', 9) - 9);
        require(status.find("frames=3 dropped=8") != std::string::npos, "saved frame or gap count changed");
        const auto index = readFile(directory / "recording.json");
        std::string gaps;
        for (unsigned i = slots; i < slots + 8; ++i)
            gaps += (gaps.empty() ? "" : ", ") + std::to_string(i);
        require(index.find("\"dropped\": [" + gaps + "]") != std::string::npos, "wrong saved gap sequences");
        for (const unsigned sequence : {slots - 2, slots - 1, slots + 8}) {
            char file[32];
            std::snprintf(file, sizeof(file), "frame-%06u.raw", sequence);
            require(readFile(directory / file) == std::string(frameBytes, 'x'), "newest frames or pixels changed");
        }
    }
}

void allocationFailureDrainsAndDisarms(const vk::Vulkan& vk, const std::filesystem::path& root) {
    allocations = 0;
    submitted = 0;
    waits = 0;
    allowCopies = false;
    holdLastFence = true;
    failAllocation = 2;
    FrameRecorder recorder({.armed = true, .ring = true});
    for (unsigned i = 0; i < 4; ++i)
        require(submittedCopy(recorder, vk), "expected outstanding ring copies");
    releaseCopies();
    waitFor([] { return waits == 4; }, "failed writer abandoned submitted copies");
    waitFor([&] {
        require(!submittedCopy(recorder, vk), "failed recorder intercepted a later present");
        return fencePolls > 0;
    }, "retiring recorder did not check its timed-out copy");
    require(mappedSlots > 0, "staging memory was freed before its copy fence signaled");
    holdLastFence = false;
    waitFor([&] {
        require(!submittedCopy(recorder, vk), "failed recorder intercepted a later present");
        return mappedSlots == 0;
    }, "failed recorder kept its staging buffers");
    require(submitted == 4 && allocations == 2, "failed recorder retried the allocation or copy");
    require(readFile(root / "last-status").starts_with("refused insufficient process memory"),
        "recorder did not explain the allocation failure");
}

void paddedBuffersFitThe32BitBudget(const vk::Vulkan& vk, const std::filesystem::path& root) {
    FrameRecordingSettings settings{.armed = true, .ring = true, .ringBytes = 7 * frameBytes};
    // Four copy slots fit only if their Vulkan allocations have no padding.
    allocationBytes = frameBytes + 4096;
    FrameRecorder recorder(settings);
    require(!submittedCopy(recorder, vk) && mappedSlots == 0, "over-budget staging buffers were mapped");
    require(readFile(root / "last-status").starts_with("refused the copy buffers exceed"),
        "over-budget staging did not report a refusal");
}
}

// Fail only the chosen frame-sized array in this test executable. Other
// allocations, including the recorder's cleanup and the game's next present, proceed.
void* operator new[](std::size_t size) {
    if (size == frameBytes && failAllocation && ++allocations == failAllocation)
        throw std::bad_alloc{};
    return ::operator new(size);
}
void operator delete[](void* data) noexcept { ::operator delete(data); }
void operator delete[](void* data, std::size_t) noexcept { ::operator delete(data); }

void testRollingFrameRecorder() {
    char pattern[] = "/tmp/mako-rolling-recorder.XXXXXX";
    const char* directory = ::mkdtemp(pattern);
    require(directory && ::setenv("XDG_DATA_HOME", directory, 1) == 0, "temporary capture directory");
    const auto root = std::filesystem::path(directory) / "mako-render/captures";
    mapped.fill('x');
    const auto vk = recorderDevice();
    fullRingReusesFramesAndSavesGaps(vk, root);
    require(mappedSlots == 0, "completed recording kept its staging buffers");
    allocationFailureDrainsAndDisarms(vk, root);
    if constexpr (sizeof(void*) == 4)
        paddedBuffersFitThe32BitBudget(vk, root);
    std::filesystem::remove_all(directory);
}

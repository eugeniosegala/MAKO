/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "mako-common/vulkan/device_memory_accounting.hpp"
#include "gpu_headroom.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace mako::layer::present_diagnostics {

struct DrmRenderNode {
    uint32_t major{};
    uint32_t minor{};
};

struct RuntimeHealthPaths {
    std::filesystem::path proc{"/proc"};
    std::filesystem::path sys{"/sys"};
    // The actual Vulkan physical device's render node, never a guessed card0.
    std::optional<DrmRenderNode> gpu;
    // NVML address of an NVIDIA device; only the MAKO Overlay reads it.
    std::optional<std::string> nvidiaPciBusId;
};

struct RuntimeHealthSample {
    enum class ClockSource { Unknown, Hwmon, Dpm };
    uint64_t sessionMs{};
    uint64_t monotonicMs{};
    double sampleMs{};
    std::optional<double> sampleCpuUs;
    std::optional<double> previousEmitMs;
    uint64_t nextSampleDelayMs{5000};
    std::optional<uint64_t> rssBytes, virtualBytes, swapBytes, threads;
    std::optional<uint64_t> fds;
    bool fdsCapped{};
    std::optional<uint64_t> cpuTicks, minorFaults, majorFaults;
    std::optional<uint64_t> readBytes, writeBytes, cpu0FrequencyKhz, cpu0MaxFrequencyKhz;
    std::optional<double> cpuPercent;
    std::optional<uint64_t> availableBytes, swapFreeBytes, swapTotalBytes;
    std::optional<double> memoryPressureSome, memoryPressureFull, ioPressureFull;
    std::optional<double> cpuPressureSome;
    std::optional<uint64_t> gpuBusyPercent, vramUsedBytes, vramTotalBytes;
    std::optional<uint64_t> gttUsedBytes, gttTotalBytes, gpuFrequencyHz;
    std::optional<uint64_t> gpuMemoryFrequencyHz;
    ClockSource gpuClockSource{ClockSource::Unknown};
    std::optional<int64_t> temperatureMc, criticalTemperatureMc;
    std::optional<uint64_t> powerUw, powerCapUw;
    std::optional<vk::DeviceMemorySnapshot> applicationMemory, backendMemory;
};

struct GpuTelemetry {
    std::optional<uint64_t> busyPercent, vramUsedBytes, vramTotalBytes;
    std::optional<uint64_t> gttUsedBytes, gttTotalBytes, frequencyHz, memoryFrequencyHz;
    RuntimeHealthSample::ClockSource clockSource{RuntimeHealthSample::ClockSource::Unknown};
    std::optional<int64_t> temperatureMc, criticalTemperatureMc;
    std::optional<uint64_t> powerUw, powerCapUw;
};

/// Cumulative CPU ticks from /proc/stat; busy excludes idle and iowait.
struct SystemCpuTicks {
    uint64_t busy{};
    uint64_t total{};
};

/// The aggregate and each online core, so one saturated game thread is
/// visible even when the all-core average is low.
struct CpuTicks {
    SystemCpuTicks total;
    std::vector<SystemCpuTicks> cores;
};

// Files are allowlisted and size bounded; missing, denied, malformed, and
// unsupported readings remain unknown. No Vulkan calls or GPU query pools.
RuntimeHealthSample readRuntimeHealth(const RuntimeHealthPaths& paths);
std::optional<uint64_t> readGpuBusyPercent(const RuntimeHealthPaths& paths);
// The exact-device subset shared by diagnostics and the MAKO Overlay.
GpuTelemetry readGpuTelemetry(const RuntimeHealthPaths& paths);
std::optional<CpuTicks> readCpuTicks(const RuntimeHealthPaths& paths);

// Explicitly opted-in control telemetry, independent of diagnostic logging.
// Root shares one monitor per actual Vulkan device. The default-off path has
// no worker or polling; disabling suspends a previously created worker.
class GpuLoadMonitor {
public:
    explicit GpuLoadMonitor(RuntimeHealthPaths paths);
    ~GpuLoadMonitor();
    void setEnabled(bool enabled);
    [[nodiscard]] GpuHeadroomLoad latest() const;
private:
    void run(std::stop_token stop);
    RuntimeHealthPaths paths;
    std::atomic<uint64_t> packed{1023};
    std::mutex mutex;
    std::condition_variable_any wake;
    bool enabled{};
    uint64_t epoch{};
    std::jthread worker;
};
// Reduce polling when collection/output is slow, without changing the game's
// pacing, settings, or recovery. Healthy collection keeps the five-second rate.
std::chrono::milliseconds runtimeHealthDelay(std::chrono::milliseconds normal,
    double sampleMs, std::optional<double> sampleCpuUs, std::optional<double> previousEmitMs);
std::string formatRuntimeHealth(const RuntimeHealthSample& sample,
    uint64_t monitor, std::string_view role, const RuntimeHealthPaths& paths,
    long clockTicksPerSecond, uintptr_t applicationDevice = 0);

// Construct only under the existing presentation-diagnostics flag. One
// outstanding sample, no frame requests or backlog. The worker retains only
// shared atomic accounting, never a Vulkan device or backend owner. Teardown
// joins it before Root's other members are destroyed; an outstanding driver
// file read may delay teardown, but cannot block presentation.
class RuntimeHealthMonitor {
public:
    using Sink = std::function<void(const RuntimeHealthSample&)>;
    RuntimeHealthMonitor(RuntimeHealthPaths paths,
        std::shared_ptr<const vk::DeviceMemoryAccounting> application,
        std::shared_ptr<const vk::DeviceMemoryAccounting> backend,
        Sink sink, std::chrono::milliseconds interval = std::chrono::seconds(5));
    ~RuntimeHealthMonitor();
    RuntimeHealthMonitor(const RuntimeHealthMonitor&) = delete;
    RuntimeHealthMonitor& operator=(const RuntimeHealthMonitor&) = delete;
private:
    std::mutex mutex;
    std::condition_variable_any wake;
    std::jthread worker;
};

}

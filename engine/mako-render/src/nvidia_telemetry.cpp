/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "nvidia_telemetry.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <utility>

namespace mako::layer::present_diagnostics {

namespace {
    // NVML's public C ABI: functions return an int-sized status (0 on
    // success) and take an opaque device handle.
    using NvmlReturn = int;
    using NvmlDevice = struct NvmlDeviceOpaque*;
    constexpr NvmlReturn nvmlSuccess = 0;
    constexpr unsigned int nvmlTemperatureGpu = 0;
    constexpr unsigned int nvmlClockGraphics = 0;

    struct NvmlUtilization {
        unsigned int gpu;
        unsigned int memory;
    };

    struct NvmlMemory {
        unsigned long long total;
        unsigned long long free;
        unsigned long long used;
    };
}

struct NvmlTelemetry::Api {
    void* handle{nullptr};
    NvmlDevice device{nullptr};
    NvmlReturn (*shutdown)(){nullptr};
    NvmlReturn (*utilization)(NvmlDevice, NvmlUtilization*){nullptr};
    NvmlReturn (*memory)(NvmlDevice, NvmlMemory*){nullptr};
    NvmlReturn (*temperature)(NvmlDevice, unsigned int, unsigned int*){nullptr};
    NvmlReturn (*power)(NvmlDevice, unsigned int*){nullptr};
    NvmlReturn (*clock)(NvmlDevice, unsigned int, unsigned int*){nullptr};

    ~Api() {
        if (this->shutdown)
            this->shutdown();
        // RTLD_NODELETE keeps the driver library mapped; this only drops
        // MAKO's reference.
        if (this->handle)
            dlclose(this->handle);
    }
};

std::string nvmlPciBusId(const uint32_t domain, const uint32_t bus, const uint32_t device,
        const uint32_t function) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%04x:%02x:%02x.%x", domain, bus & 0xFFU,
        device & 0xFFU, function & 0xFU);
    return text.data();
}

NvmlTelemetry::NvmlTelemetry(std::string pciBusId, std::string library)
    : pciBusId(std::move(pciBusId)), library(std::move(library)) {}

NvmlTelemetry::~NvmlTelemetry() = default;

bool NvmlTelemetry::open() {
    this->attempted = true;
    auto api = std::make_unique<Api>();
    api->handle = dlopen(this->library.c_str(), RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
    if (!api->handle) {
        this->failureReason = this->library + " not found";
        return false;
    }
    const auto symbol = [&](const char* name) { return dlsym(api->handle, name); };
    const auto init = reinterpret_cast<NvmlReturn (*)()>(symbol("nvmlInit_v2"));
    const auto shutdown = reinterpret_cast<NvmlReturn (*)()>(symbol("nvmlShutdown"));
    const auto byBusId = reinterpret_cast<NvmlReturn (*)(const char*, NvmlDevice*)>(
        symbol("nvmlDeviceGetHandleByPciBusId_v2"));
    api->utilization = reinterpret_cast<decltype(api->utilization)>(
        symbol("nvmlDeviceGetUtilizationRates"));
    api->memory = reinterpret_cast<decltype(api->memory)>(symbol("nvmlDeviceGetMemoryInfo"));
    api->temperature = reinterpret_cast<decltype(api->temperature)>(
        symbol("nvmlDeviceGetTemperature"));
    api->power = reinterpret_cast<decltype(api->power)>(symbol("nvmlDeviceGetPowerUsage"));
    api->clock = reinterpret_cast<decltype(api->clock)>(symbol("nvmlDeviceGetClockInfo"));
    if (!init || !shutdown || !byBusId) {
        this->failureReason = this->library + " lacks the NVML entry points";
        return false;
    }
    if (init() != nvmlSuccess) {
        this->failureReason = "the NVIDIA driver did not initialize NVML";
        return false;
    }
    api->shutdown = shutdown;
    if (byBusId(this->pciBusId.c_str(), &api->device) != nvmlSuccess || !api->device) {
        this->failureReason = "NVML does not list the GPU at " + this->pciBusId;
        return false;
    }
    this->api = std::move(api);
    return true;
}

GpuTelemetry NvmlTelemetry::read() {
    GpuTelemetry telemetry;
    if (!this->api && (this->attempted || !this->open()))
        return telemetry;
    const auto device = this->api->device;
    if (NvmlUtilization utilization{}; this->api->utilization &&
            this->api->utilization(device, &utilization) == nvmlSuccess)
        telemetry.busyPercent = std::min(utilization.gpu, 100U);
    if (NvmlMemory memory{}; this->api->memory &&
            this->api->memory(device, &memory) == nvmlSuccess && memory.total > 0) {
        telemetry.vramUsedBytes = memory.used;
        telemetry.vramTotalBytes = memory.total;
    }
    if (unsigned int celsius = 0; this->api->temperature &&
            this->api->temperature(device, nvmlTemperatureGpu, &celsius) == nvmlSuccess)
        telemetry.temperatureMc = static_cast<int64_t>(celsius) * 1000;
    if (unsigned int milliwatts = 0; this->api->power &&
            this->api->power(device, &milliwatts) == nvmlSuccess)
        telemetry.powerUw = static_cast<uint64_t>(milliwatts) * 1000;
    if (unsigned int megahertz = 0; this->api->clock &&
            this->api->clock(device, nvmlClockGraphics, &megahertz) == nvmlSuccess && megahertz > 0)
        telemetry.frequencyHz = static_cast<uint64_t>(megahertz) * 1'000'000;
    return telemetry;
}

void mergeGpuTelemetry(GpuTelemetry& target, const GpuTelemetry& source) {
    const auto fill = [](auto& value, const auto& other) {
        if (!value)
            value = other;
    };
    fill(target.busyPercent, source.busyPercent);
    fill(target.vramUsedBytes, source.vramUsedBytes);
    fill(target.vramTotalBytes, source.vramTotalBytes);
    fill(target.gttUsedBytes, source.gttUsedBytes);
    fill(target.gttTotalBytes, source.gttTotalBytes);
    fill(target.frequencyHz, source.frequencyHz);
    fill(target.memoryFrequencyHz, source.memoryFrequencyHz);
    fill(target.temperatureMc, source.temperatureMc);
    fill(target.criticalTemperatureMc, source.criticalTemperatureMc);
    fill(target.powerUw, source.powerUw);
    fill(target.powerCapUw, source.powerCapUw);
}

}

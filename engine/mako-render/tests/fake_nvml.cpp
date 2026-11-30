/* SPDX-License-Identifier: GPL-3.0-or-later */

// Minimal stand-in for libnvidia-ml.so.1 that answers for one PCI address.

#include <cstring>

namespace {
    struct FakeDevice {
        int unused;
    } device;
    int initialized = 0;
    constexpr int success = 0;
    constexpr int notFound = 6;
    constexpr int uninitialized = 1;
}

extern "C" {

struct FakeUtilization {
    unsigned int gpu;
    unsigned int memory;
};

struct FakeMemory {
    unsigned long long total;
    unsigned long long free;
    unsigned long long used;
};

__attribute__((visibility("default"))) int nvmlInit_v2() {
    ++initialized;
    return success;
}

__attribute__((visibility("default"))) int nvmlShutdown() {
    if (initialized == 0)
        return uninitialized;
    --initialized;
    return success;
}

__attribute__((visibility("default"))) int fakeNvmlInitializations() {
    return initialized;
}

__attribute__((visibility("default"))) int nvmlDeviceGetHandleByPciBusId_v2(
        const char* busId, void** handle) {
    if (initialized == 0)
        return uninitialized;
    if (std::strcmp(busId, "0000:01:00.0") != 0)
        return notFound;
    *handle = &device;
    return success;
}

__attribute__((visibility("default"))) int nvmlDeviceGetUtilizationRates(
        void*, FakeUtilization* utilization) {
    *utilization = {87, 40};
    return success;
}

__attribute__((visibility("default"))) int nvmlDeviceGetMemoryInfo(void*, FakeMemory* memory) {
    *memory = {8ULL << 30, 5ULL << 30, 3ULL << 30};
    return success;
}

__attribute__((visibility("default"))) int nvmlDeviceGetTemperature(
        void*, unsigned int sensor, unsigned int* celsius) {
    if (sensor != 0)
        return notFound;
    *celsius = 64;
    return success;
}

__attribute__((visibility("default"))) int nvmlDeviceGetPowerUsage(void*, unsigned int* milliwatts) {
    *milliwatts = 180500;
    return success;
}

__attribute__((visibility("default"))) int nvmlDeviceGetClockInfo(
        void*, unsigned int clock, unsigned int* megahertz) {
    if (clock != 0)
        return notFound;
    *megahertz = 2505;
    return success;
}

}

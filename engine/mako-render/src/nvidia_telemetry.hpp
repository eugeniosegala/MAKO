/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include "runtime_health.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace mako::layer::present_diagnostics {

/// The proprietary NVIDIA driver's management library. MAKO declares the
/// few stable C entry points it reads instead of linking or bundling it.
inline constexpr const char* nvmlLibraryName = "libnvidia-ml.so.1";
inline constexpr uint32_t nvidiaVendorId = 0x10DE;

/// PCI address in the "domain:bus:device.function" form NVML accepts.
[[nodiscard]] std::string nvmlPciBusId(uint32_t domain, uint32_t bus, uint32_t device,
    uint32_t function);

/// GPU load, clock, temperature, power and VRAM for one NVIDIA device through
/// NVML. The library opens on the first read, on the caller's thread, and is
/// never retried after a missing library, driver or device; those readings
/// stay unknown. Only the MAKO Overlay worker reads it, never a present.
class NvmlTelemetry {
public:
    explicit NvmlTelemetry(std::string pciBusId, std::string library = nvmlLibraryName);
    ~NvmlTelemetry();
    NvmlTelemetry(const NvmlTelemetry&) = delete;
    NvmlTelemetry& operator=(const NvmlTelemetry&) = delete;

    [[nodiscard]] GpuTelemetry read();
    /// Why NVML is unavailable, once a read has failed to open it.
    [[nodiscard]] const std::string& failure() const noexcept { return this->failureReason; }

private:
    struct Api;
    bool open();

    std::string pciBusId;
    std::string library;
    std::unique_ptr<Api> api;
    std::string failureReason;
    bool attempted{false};
};

/// Fill each unknown reading in `target` from `source`.
void mergeGpuTelemetry(GpuTelemetry& target, const GpuTelemetry& source);

}

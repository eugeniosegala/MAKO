/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace mako::layer {

    /// MAKO Decky's wrapper and mako-launch export this marker with their
    /// Anti-Lag settings for DXVK and VKD3D-Proton when the profile they
    /// predict for the launch has Anti-Lag on. Those settings change only the
    /// game's own frame queue, before its frames reach MAKO.
    inline constexpr std::string_view antiLagEnv = "MAKO_ANTI_LAG";

    [[nodiscard]] inline bool antiLagEngine(const std::string_view engineName) {
        return engineName == "DXVK" || engineName == "vkd3d";
    }

    /// Whether any Vulkan instance in this process came from DXVK or
    /// VKD3D-Proton, the translation layers Anti-Lag configures.
    [[nodiscard]] inline std::atomic<bool>& antiLagEngineSeen() {
        static std::atomic<bool> seen{false};
        return seen;
    }

    /// DXVK 2.6 added the built-in latency sleep that Anti-Lag's
    /// `dxvk.latencySleep = True` turns on, and DXVK 3.2 removed it, so 3.2
    /// ignores that option and `dxvk.disableNvLowLatency2`. DXVK reports its
    /// version in VkApplicationInfo as VK_MAKE_API_VERSION(0, major, minor,
    /// patch). Development builds from late October 2026 report 3.2 but still
    /// sleep; they read as queue cap only.
    [[nodiscard]] constexpr bool dxvkHasLatencySleep(
            const std::uint32_t engineVersion) {
        const std::uint32_t major = (engineVersion >> 22U) & 0x7FU;
        const std::uint32_t minor = (engineVersion >> 12U) & 0x3FFU;
        return (major == 2U && minor >= 6U) || (major == 3U && minor < 2U);
    }

    /// DXVK's reported version as MAJOR.MINOR.PATCH, or "none" without DXVK.
    [[nodiscard]] inline std::string dxvkVersionName(
            const std::uint32_t engineVersion) {
        if (engineVersion == 0)
            return "none";
        return std::to_string((engineVersion >> 22U) & 0x7FU) + "." +
            std::to_string((engineVersion >> 12U) & 0x3FFU) + "." +
            std::to_string(engineVersion & 0xFFFU);
    }

    /// The version of the last DXVK instance in this process, 0 for none.
    [[nodiscard]] inline std::atomic<std::uint32_t>& antiLagDxvkVersion() {
        static std::atomic<std::uint32_t> version{0};
        return version;
    }

    /// Whether this process has a DXVK instance with the latency sleep.
    [[nodiscard]] inline std::atomic<bool>& antiLagSleepingDxvkSeen() {
        static std::atomic<bool> seen{false};
        return seen;
    }

    /// Whether this process has a VKD3D-Proton instance.
    [[nodiscard]] inline std::atomic<bool>& antiLagVkd3dSeen() {
        static std::atomic<bool> seen{false};
        return seen;
    }

    inline void noteAntiLagInstanceEngine(const std::string_view engineName,
            const std::uint32_t engineVersion) {
        if (!antiLagEngine(engineName))
            return;
        antiLagEngineSeen().store(true, std::memory_order_relaxed);
        if (engineName == "vkd3d") {
            antiLagVkd3dSeen().store(true, std::memory_order_relaxed);
            return;
        }
        antiLagDxvkVersion().store(engineVersion, std::memory_order_relaxed);
        if (dxvkHasLatencySleep(engineVersion))
            antiLagSleepingDxvkSeen().store(true, std::memory_order_relaxed);
    }

    /// Whether Anti-Lag's latency sleep can act on the game's frames. Only
    /// DXVK's D3D9-D3D11 swapchains have one. VKD3D-Proton (D3D12) never
    /// had one, and its games also create a DXVK instance for DXGI, so a
    /// VKD3D-Proton instance means the queue cap alone.
    [[nodiscard]] constexpr bool antiLagLatencySleep(const bool sleepingDxvkSeen,
            const bool vkd3dSeen) {
        return sleepingDxvkSeen && !vkd3dSeen;
    }

    [[nodiscard]] inline bool antiLagLatencySleep() {
        return antiLagLatencySleep(
            antiLagSleepingDxvkSeen().load(std::memory_order_relaxed),
            antiLagVkd3dSeen().load(std::memory_order_relaxed));
    }

    [[nodiscard]] inline const char* antiLagMarker() {
        static const char* const marker = std::getenv(antiLagEnv.data());
        return marker;
    }

    [[nodiscard]] inline bool antiLagApplied(const char* marker,
            const bool engineSeen) {
        return engineSeen && marker && std::string_view(marker) == "1";
    }

    /// Whether the launch applied Anti-Lag to a game whose DXVK or
    /// VKD3D-Proton reads it. Instances exist before any swapchain.
    [[nodiscard]] inline bool antiLagApplied() {
        return antiLagApplied(antiLagMarker(),
            antiLagEngineSeen().load(std::memory_order_relaxed));
    }

    /// Whether the launch applied Anti-Lag and its latency sleep acts.
    [[nodiscard]] inline bool antiLagLatencySleepApplied() {
        return antiLagApplied() && antiLagLatencySleep();
    }

    /// The MAKO Overlay label for Anti-Lag, or none when the launch did not
    /// apply it and the profile does not ask for it. A profile that asks for
    /// it without the launch marker was edited after launch, or started
    /// through an executable the launcher could not match to the profile.
    /// Without the latency sleep, Anti-Lag only caps the game's frame queue.
    [[nodiscard]] inline std::optional<std::string_view> antiLagOverlayLabel(
            const char* marker, const bool engineSeen, const bool latencySleep,
            const bool profileRequested) {
        const bool applied = marker && std::string_view(marker) == "1";
        if (!applied && !profileRequested)
            return std::nullopt;
        if (!engineSeen)
            return std::string_view("Anti-Lag (no effect)");
        if (!applied)
            return std::string_view("Anti-Lag (not applied)");
        return latencySleep ? std::string_view("Anti-Lag")
            : std::string_view("Anti-Lag (queue cap only)");
    }

    [[nodiscard]] inline std::optional<std::string_view> antiLagOverlayLabel(
            const bool profileRequested) {
        return antiLagOverlayLabel(antiLagMarker(),
            antiLagEngineSeen().load(std::memory_order_relaxed),
            antiLagLatencySleep(), profileRequested);
    }

}

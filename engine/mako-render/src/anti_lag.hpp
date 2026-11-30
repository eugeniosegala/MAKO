/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <atomic>
#include <cstdlib>
#include <optional>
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

    inline void noteAntiLagInstanceEngine(const std::string_view engineName) {
        if (antiLagEngine(engineName))
            antiLagEngineSeen().store(true, std::memory_order_relaxed);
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

    /// The MAKO Overlay label for Anti-Lag, or none when the launch did not
    /// apply it and the profile does not ask for it. A profile that asks for
    /// it without the launch marker was edited after launch, or started
    /// through an executable the launcher could not match to the profile.
    [[nodiscard]] inline std::optional<std::string_view> antiLagOverlayLabel(
            const char* marker, const bool engineSeen,
            const bool profileRequested) {
        const bool applied = marker && std::string_view(marker) == "1";
        if (!applied && !profileRequested)
            return std::nullopt;
        if (!engineSeen)
            return std::string_view("Anti-Lag (no effect)");
        return applied ? std::string_view("Anti-Lag")
            : std::string_view("Anti-Lag (not applied)");
    }

    [[nodiscard]] inline std::optional<std::string_view> antiLagOverlayLabel(
            const bool profileRequested) {
        return antiLagOverlayLabel(antiLagMarker(),
            antiLagEngineSeen().load(std::memory_order_relaxed),
            profileRequested);
    }

}

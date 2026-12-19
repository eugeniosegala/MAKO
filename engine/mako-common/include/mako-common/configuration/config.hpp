/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ls {

    namespace detail { class PowerSourceMonitor; }

    /// global configuration
    struct GlobalConf {
        /// optional dll override
        std::optional<std::string> dll;
        /// request supported FP16 model/scaling arithmetic; false selects FP32
        bool allow_fp16{true};
    };

    /// Frame-generation backend selected at process startup.
    enum class FrameGenerationModel : uint8_t { LosslessScaling, MakoFg };

    [[nodiscard]] constexpr const char* frameGenerationModelName(
            FrameGenerationModel model) noexcept {
        return model == FrameGenerationModel::MakoFg ? "mako-fg" : "lossless-scaling";
    }

    [[nodiscard]] constexpr std::optional<FrameGenerationModel>
    frameGenerationModelFromName(std::string_view name) noexcept {
        if (name == "lossless-scaling") return FrameGenerationModel::LosslessScaling;
        if (name == "mako-fg") return FrameGenerationModel::MakoFg;
        return std::nullopt;
    }

    /// Lossless Scaling frame-generation model inside Lossless.dll, selected at
    /// process startup with the `lossless-scaling` backend. Lossless Scaling
    /// keeps earlier models beside newer ones, so each one is available only
    /// when its own shaders are present. LSFG 4.0 arrived in Lossless Scaling 3.3
    /// beside LSFG 3.1.
    enum class LsfgModel : uint8_t { Lsfg31, Lsfg40 };

    [[nodiscard]] constexpr const char* lsfgModelName(LsfgModel model) noexcept {
        return model == LsfgModel::Lsfg40 ? "lsfg-4.0" : "lsfg-3.1";
    }

    /// User-facing name in logs and the overlay.
    [[nodiscard]] constexpr const char* lsfgModelLabel(LsfgModel model) noexcept {
        return model == LsfgModel::Lsfg40 ? "LSFG 4.0" : "LSFG 3.1";
    }

    [[nodiscard]] constexpr std::optional<LsfgModel>
    lsfgModelFromName(std::string_view name) noexcept {
        if (name == "lsfg-3.1") return LsfgModel::Lsfg31;
        if (name == "lsfg-4.0") return LsfgModel::Lsfg40;
        // Tester builds before the 5.9.0 release saved LSFG 4.0 as "lsfg-4".
        // Read it rather than reject the whole file; saving writes "lsfg-4.0".
        if (name == "lsfg-4") return LsfgModel::Lsfg40;
        return std::nullopt;
    }

    /// The Lossless Scaling model `MAKO_LSFG_MODEL` selects for a test tool,
    /// LSFG 3.1 when unset. An unknown value throws rather than measuring the
    /// wrong model.
    [[nodiscard]] LsfgModel lsfgModelFromEnvironment();

    /// How often MAKO FG solves motion. Pairs between solved ones carry the last
    /// motion forward, so higher modes trade motion accuracy for GPU time.
    enum class MakoFgMode : uint8_t { Quality, Balanced, Performance, ExtraPerformance };

    [[nodiscard]] constexpr const char* makoFgModeName(MakoFgMode mode) noexcept {
        switch (mode) {
            case MakoFgMode::Quality: return "quality";
            case MakoFgMode::Performance: return "performance";
            case MakoFgMode::ExtraPerformance: return "extra-performance";
            case MakoFgMode::Balanced: break;
        }
        return "balanced";
    }

    [[nodiscard]] constexpr std::optional<MakoFgMode>
    makoFgModeFromName(std::string_view name) noexcept {
        if (name == "quality") return MakoFgMode::Quality;
        if (name == "balanced") return MakoFgMode::Balanced;
        if (name == "performance") return MakoFgMode::Performance;
        if (name == "extra-performance") return MakoFgMode::ExtraPerformance;
        return std::nullopt;
    }

    /// One real-frame pair in this many solves motion: 1, 2, 3 or 4.
    [[nodiscard]] constexpr int makoFgMotionPeriod(MakoFgMode mode) noexcept {
        return static_cast<int>(mode) + 1;
    }

    /// pacing methods
    enum class Pacing : uint8_t {
        /// do not perform any pacing (vsync+novrr)
        None
    };

    /// Live Gamescope VRR preference for a matched MAKO launch.
    enum class GamescopeVrrMode : uint8_t { FollowSteam, On, Off };

    [[nodiscard]] constexpr const char* gamescopeVrrModeName(
            GamescopeVrrMode mode) noexcept {
        switch (mode) {
            case GamescopeVrrMode::FollowSteam: return "follow-steam";
            case GamescopeVrrMode::On: return "on";
            case GamescopeVrrMode::Off: return "off";
        }
        return "follow-steam";
    }

    [[nodiscard]] constexpr std::optional<GamescopeVrrMode>
    gamescopeVrrModeFromName(std::string_view value) noexcept {
        if (value == "follow-steam") return GamescopeVrrMode::FollowSteam;
        if (value == "on") return GamescopeVrrMode::On;
        if (value == "off") return GamescopeVrrMode::Off;
        return std::nullopt;
    }

    /// Layout of the MAKO Overlay.
    enum class OverlayStyle : uint8_t { Rectangle, Bar, FpsOnly };

    [[nodiscard]] constexpr const char* overlayStyleName(OverlayStyle value) noexcept {
        switch (value) {
            case OverlayStyle::Rectangle: return "rectangle";
            case OverlayStyle::Bar: return "bar";
            case OverlayStyle::FpsOnly: return "fps-only";
        }
        return "rectangle";
    }

    [[nodiscard]] constexpr std::optional<OverlayStyle> overlayStyleFromName(std::string_view value) noexcept {
        if (value == "rectangle") return OverlayStyle::Rectangle;
        if (value == "bar") return OverlayStyle::Bar;
        if (value == "fps-only") return OverlayStyle::FpsOnly;
        return std::nullopt;
    }

    /// Optional control that turns the game camera, read by MAKO FG beside the frames.
    enum class FgCameraInput : uint8_t { Off, RightStick, LeftStick, Mouse };

    [[nodiscard]] constexpr const char* fgCameraInputName(FgCameraInput value) noexcept {
        switch (value) {
            case FgCameraInput::Off: return "off";
            case FgCameraInput::RightStick: return "right-stick";
            case FgCameraInput::LeftStick: return "left-stick";
            case FgCameraInput::Mouse: return "mouse";
        }
        return "off";
    }

    [[nodiscard]] constexpr std::optional<FgCameraInput> fgCameraInputFromName(std::string_view value) noexcept {
        if (value == "off") return FgCameraInput::Off;
        if (value == "right-stick") return FgCameraInput::RightStick;
        if (value == "left-stick") return FgCameraInput::LeftStick;
        if (value == "mouse") return FgCameraInput::Mouse;
        return std::nullopt;
    }

    /// Optional control that moves the player character, read by MAKO FG beside the frames.
    enum class FgMovementInput : uint8_t { Off, LeftStick, RightStick, Wasd, Arrows };

    [[nodiscard]] constexpr const char* fgMovementInputName(FgMovementInput value) noexcept {
        switch (value) {
            case FgMovementInput::Off: return "off";
            case FgMovementInput::LeftStick: return "left-stick";
            case FgMovementInput::RightStick: return "right-stick";
            case FgMovementInput::Wasd: return "wasd";
            case FgMovementInput::Arrows: return "arrows";
        }
        return "off";
    }

    [[nodiscard]] constexpr std::optional<FgMovementInput> fgMovementInputFromName(std::string_view value) noexcept {
        if (value == "off") return FgMovementInput::Off;
        if (value == "left-stick") return FgMovementInput::LeftStick;
        if (value == "right-stick") return FgMovementInput::RightStick;
        if (value == "wasd") return FgMovementInput::Wasd;
        if (value == "arrows") return FgMovementInput::Arrows;
        return std::nullopt;
    }

    /// Live MAKO FG setting. Values are shared with the host's Schedule request.
    enum class FgMotionBoost : uint8_t { Off = 0, Medium = 1, Strong = 2, Extreme = 3 };

    [[nodiscard]] constexpr const char* fgMotionBoostName(FgMotionBoost value) noexcept {
        switch (value) {
            case FgMotionBoost::Off: return "off";
            case FgMotionBoost::Medium: return "medium";
            case FgMotionBoost::Strong: return "strong";
            case FgMotionBoost::Extreme: return "extreme";
        }
        return "off";
    }

    [[nodiscard]] constexpr std::optional<FgMotionBoost> fgMotionBoostFromName(std::string_view value) noexcept {
        if (value == "off") return FgMotionBoost::Off;
        if (value == "medium" || value == "mild") return FgMotionBoost::Medium;
        if (value == "strong") return FgMotionBoost::Strong;
        if (value == "extreme") return FgMotionBoost::Extreme;
        return std::nullopt;
    }

    /// Screen edge for the horizontal MAKO Overlay bar.
    enum class OverlayBarPosition : uint8_t { Top, Bottom };

    [[nodiscard]] constexpr const char* overlayBarPositionName(OverlayBarPosition value) noexcept {
        return value == OverlayBarPosition::Bottom ? "bottom" : "top";
    }

    [[nodiscard]] constexpr std::optional<OverlayBarPosition> overlayBarPositionFromName(std::string_view value) noexcept {
        if (value == "top") return OverlayBarPosition::Top;
        if (value == "bottom") return OverlayBarPosition::Bottom;
        return std::nullopt;
    }

    /// Where the MAKO Overlay panel sits: a screen corner, the centre of the
    /// top or bottom edge, or the centre of the screen.
    enum class OverlayPosition : uint8_t {
        TopLeft, TopCenter, TopRight, Center, BottomLeft, BottomCenter, BottomRight,
    };

    [[nodiscard]] constexpr const char* overlayPositionName(
            OverlayPosition position) noexcept {
        switch (position) {
            case OverlayPosition::TopLeft: return "top-left";
            case OverlayPosition::TopCenter: return "top-center";
            case OverlayPosition::TopRight: return "top-right";
            case OverlayPosition::Center: return "center";
            case OverlayPosition::BottomLeft: return "bottom-left";
            case OverlayPosition::BottomCenter: return "bottom-center";
            case OverlayPosition::BottomRight: return "bottom-right";
        }
        return "top-left";
    }

    [[nodiscard]] constexpr std::optional<OverlayPosition>
    overlayPositionFromName(std::string_view value) noexcept {
        if (value == "top-left") return OverlayPosition::TopLeft;
        if (value == "top-center") return OverlayPosition::TopCenter;
        if (value == "top-right") return OverlayPosition::TopRight;
        if (value == "center") return OverlayPosition::Center;
        if (value == "bottom-left") return OverlayPosition::BottomLeft;
        if (value == "bottom-center") return OverlayPosition::BottomCenter;
        if (value == "bottom-right") return OverlayPosition::BottomRight;
        return std::nullopt;
    }

    /// MAKO Overlay text size. Medium, the default, and Small are about 25%
    /// and 50% smaller than Large.
    enum class OverlaySize : uint8_t { Small, Medium, Large };

    [[nodiscard]] constexpr const char* overlaySizeName(OverlaySize size) noexcept {
        switch (size) {
            case OverlaySize::Small: return "small";
            case OverlaySize::Medium: return "medium";
            case OverlaySize::Large: return "large";
        }
        return "large";
    }

    [[nodiscard]] constexpr std::optional<OverlaySize>
    overlaySizeFromName(std::string_view value) noexcept {
        if (value == "small") return OverlaySize::Small;
        if (value == "medium") return OverlaySize::Medium;
        if (value == "large") return OverlaySize::Large;
        return std::nullopt;
    }

    /// HDR storage and frame-generation quality, independent of HDR activation.
    enum class HdrQuality : uint8_t { Quality, Balanced, Performance };

    [[nodiscard]] constexpr const char* hdrQualityName(HdrQuality quality) noexcept {
        switch (quality) {
            case HdrQuality::Quality: return "quality";
            case HdrQuality::Balanced: return "balanced";
            case HdrQuality::Performance: return "performance";
        }
        return "performance";
    }

    [[nodiscard]] constexpr std::optional<HdrQuality>
    hdrQualityFromName(std::string_view value) noexcept {
        if (value == "quality") return HdrQuality::Quality;
        if (value == "balanced") return HdrQuality::Balanced;
        if (value == "performance") return HdrQuality::Performance;
        return std::nullopt;
    }

    [[nodiscard]] constexpr bool hdrCompactBuffers(HdrQuality quality) noexcept {
        return quality != HdrQuality::Quality;
    }

    [[nodiscard]] constexpr bool hdrApproximateGeneration(HdrQuality quality) noexcept {
        return quality == HdrQuality::Performance;
    }

    /// Spatial reconstruction implementation selected for a profile.
    enum class ScalingMethod : uint8_t {
        /// Preserve the game's native image while the Scaling Engine remains provisioned.
        Native,
        /// MAKO's open, single-pass edge-adaptive scaler.
        Mako,
        /// Lossless Scaling's multi-pass LS1 neural model.
        Ls1,
        /// Lossless Scaling's lower-cost LS1 neural model.
        Ls1Performance,
    };

    /// Optional Fractional Adaptive source cap selected from cadence-friendly
    /// real/generated ratios. Auto preserves the ordinary Fractional policy.
    enum class AdaptiveFractionalRealFramePriority : uint8_t {
        Auto,
        Low,
        Medium,
        High,
        VeryHigh,
    };

    [[nodiscard]] constexpr const char*
    adaptiveFractionalRealFramePriorityName(
            const AdaptiveFractionalRealFramePriority priority) noexcept {
        switch (priority) {
            case AdaptiveFractionalRealFramePriority::Auto:
                return "auto";
            case AdaptiveFractionalRealFramePriority::Low:
                return "low";
            case AdaptiveFractionalRealFramePriority::Medium:
                return "medium";
            case AdaptiveFractionalRealFramePriority::High:
                return "high";
            case AdaptiveFractionalRealFramePriority::VeryHigh:
                return "very-high";
        }
        return "auto";
    }

    [[nodiscard]] constexpr std::optional<
        AdaptiveFractionalRealFramePriority>
    adaptiveFractionalRealFramePriorityFromName(
            const std::string_view value) noexcept {
        if (value == "auto")
            return AdaptiveFractionalRealFramePriority::Auto;
        if (value == "low")
            return AdaptiveFractionalRealFramePriority::Low;
        if (value == "medium")
            return AdaptiveFractionalRealFramePriority::Medium;
        if (value == "high")
            return AdaptiveFractionalRealFramePriority::High;
        if (value == "very-high")
            return AdaptiveFractionalRealFramePriority::VeryHigh;
        return std::nullopt;
    }

    [[nodiscard]] constexpr double adaptiveFractionalRealFramePriorityCap(
            const AdaptiveFractionalRealFramePriority priority,
            const uint32_t targetFps) noexcept {
        const double target = static_cast<double>(targetFps);
        switch (priority) {
            case AdaptiveFractionalRealFramePriority::Auto:
                return 0.0;
            case AdaptiveFractionalRealFramePriority::Low:
                return target * 3.0 / 5.0;
            case AdaptiveFractionalRealFramePriority::Medium:
                return target * 2.0 / 3.0;
            case AdaptiveFractionalRealFramePriority::High:
                return target * 3.0 / 4.0;
            case AdaptiveFractionalRealFramePriority::VeryHigh:
                return target * 4.0 / 5.0;
        }
        return 0.0;
    }

    [[nodiscard]] constexpr const char* scalingMethodName(
            const ScalingMethod method) noexcept {
        switch (method) {
            case ScalingMethod::Native:
                return "native";
            case ScalingMethod::Mako:
                return "mako";
            case ScalingMethod::Ls1:
                return "ls1";
            case ScalingMethod::Ls1Performance:
                return "ls1-performance";
        }
        return "mako";
    }

    [[nodiscard]] constexpr std::optional<ScalingMethod>
    scalingMethodFromName(const std::string_view value) noexcept {
        if (value == "native")
            return ScalingMethod::Native;
        if (value == "mako")
            return ScalingMethod::Mako;
        if (value == "ls1")
            return ScalingMethod::Ls1;
        if (value == "ls1-performance")
            return ScalingMethod::Ls1Performance;
        return std::nullopt;
    }

    /// Renderer defaults used when a game profile omits fields
    struct GameConfDefaults {
        static constexpr FrameGenerationModel frameGenerationModel = FrameGenerationModel::MakoFg;
        static constexpr LsfgModel lsfgModel = LsfgModel::Lsfg31;
        static constexpr MakoFgMode makoFgMode = MakoFgMode::Balanced;
        static constexpr size_t multiplier = 2;
        static constexpr bool frameGenerationProvisioned = true;
        static constexpr bool frameGenerationEnabled = true;
        static constexpr bool scalingEnabled = false;
        static constexpr bool swapchainImageCountCompatibility = false;
        static constexpr bool extraSwapchainImage = false;
        static constexpr bool mailboxPresentationCompatibility = false;
        static constexpr bool antiLag = false;
        static constexpr ScalingMethod scalingMethod = ScalingMethod::Mako;
        static constexpr float scalingFactor = 1.5F;
        static constexpr bool scalingSupersampling = false;
        static constexpr float scalingSharpness = 0.8F;
        static constexpr bool scalingAntiAliasing = false;
        static constexpr HdrQuality hdrQuality = HdrQuality::Performance;
        static constexpr uint32_t frameGenerationRefreshThreshold = 0;
        static constexpr uint32_t baseFpsCap = 0;
        static constexpr uint32_t gpuHeadroomPercent = 0;
        static constexpr uint32_t partitionedRealFps = 0;
        static constexpr bool adaptive = false;
        static constexpr bool adaptiveAutoBaseFpsCap = true;
        static constexpr AdaptiveFractionalRealFramePriority
            adaptiveFractionalRealFramePriority =
                AdaptiveFractionalRealFramePriority::Auto;
        static constexpr uint32_t targetFps = 90;
        static constexpr bool adaptiveTargetRefreshRate = false;
        static constexpr size_t adaptiveMaxMultiplier = 3;
        static constexpr bool adaptiveStableCadence = true;
        static constexpr GamescopeVrrMode gamescopeVrrMode =
            GamescopeVrrMode::FollowSteam;
        static constexpr bool dynamicCadenceRecovery = false;
        static constexpr float dynamicCadenceProbeIntervalSeconds = 2.0F;
        static constexpr bool ultraPerformance = false;
        static constexpr float ultraPerformanceFlowScale = 0.7F;
        static constexpr float ultraPerformanceMakoFgFlowScale = 0.6F;
        static constexpr float flowScale = 0.8F;
        static constexpr bool performanceMode = false;
        static constexpr Pacing pacing = Pacing::None;
        static constexpr bool overlay = false;
        static constexpr OverlayStyle overlayStyle = OverlayStyle::Rectangle;
        static constexpr OverlayBarPosition overlayBarPosition = OverlayBarPosition::Top;
        static constexpr OverlayPosition overlayPosition = OverlayPosition::TopLeft;
        static constexpr OverlaySize overlaySize = OverlaySize::Medium;
        static constexpr uint32_t overlayOpacity = 100;
        static constexpr FgCameraInput fgCameraInput = FgCameraInput::Off;
        static constexpr FgMovementInput fgMovementInput = FgMovementInput::Off;
        static constexpr FgMotionBoost fgMotionBoost = FgMotionBoost::Off;
    };

    /// ranges accepted by the Renderer configuration parser
    struct GameConfLimits {
        static constexpr size_t minimumMultiplier = 2;
        static constexpr size_t maximumMultiplier = 5;
        static constexpr float minimumScalingFactor = 1.0F;
        static constexpr float maximumScalingFactor = 2.0F;
        static constexpr float minimumScalingSharpness = 0.0F;
        static constexpr float maximumScalingSharpness = 1.0F;
        static constexpr std::array<uint32_t, 5> gpuHeadroomPercentPresets{0, 5, 10, 15, 20};
        static constexpr uint32_t minimumBaseFpsCap = 0;
        static constexpr uint32_t maximumBaseFpsCap = 1000;
        static constexpr uint32_t minimumFrameGenerationRefreshThreshold = 0;
        static constexpr uint32_t maximumFrameGenerationRefreshThreshold = 1000;
        static constexpr uint32_t minimumTargetFps = 10;
        static constexpr uint32_t maximumTargetFps = 1000;
        static constexpr size_t minimumAdaptiveMaxMultiplier = 2;
        static constexpr size_t maximumAdaptiveMaxMultiplier = 5;
        static constexpr float minimumDynamicCadenceProbeIntervalSeconds = 0.1F;
        static constexpr float maximumDynamicCadenceProbeIntervalSeconds = 3.0F;
        static constexpr std::array<float, 9>
            dynamicCadenceProbeIntervalPresetsSeconds{
                0.1F, 0.2F, 0.25F, 0.5F, 0.75F,
                1.0F, 1.5F, 2.0F, 3.0F,
            };
        static constexpr float minimumFlowScale = 0.25F;
        static constexpr float maximumFlowScale = 1.0F;
        static constexpr uint32_t minimumOverlayOpacityPercent = 10;
        static constexpr uint32_t maximumOverlayOpacityPercent = 100;
    };

    enum class PowerSource : uint8_t { Unknown, Handheld, Docked };

    /// Read system power supplies; a dock/display connection alone is irrelevant.
    [[nodiscard]] PowerSource detectPowerSource(
        const std::filesystem::path& root = "/sys/class/power_supply");

    /// game profile configuration
    struct GameConf {
        /// name of the profile
        std::string name{"Profile"};
        /// optional activation string/array
        std::vector<std::string> active_in;
        /// gpu to use (in case of multiple)
        std::optional<std::string> gpu;
        /// multiplier for frame generation
        size_t multiplier{GameConfDefaults::multiplier};
        /// provision LSFG device interop and backend resources at process start
        bool frame_generation_provisioned{
            GameConfDefaults::frameGenerationProvisioned
        };
        /// allow frame synthesis to be toggled live without changing its mode
        bool frame_generation_enabled{GameConfDefaults::frameGenerationEnabled};
        FrameGenerationModel frame_generation_model{GameConfDefaults::frameGenerationModel};
        /// Lossless Scaling model used by the lossless-scaling backend
        LsfgModel lsfg_model{GameConfDefaults::lsfgModel};
        /// how often MAKO FG solves motion; Lossless Scaling ignores it
        MakoFgMode mako_fg_mode{GameConfDefaults::makoFgMode};
        /// provision the scaling engine independently from frame synthesis
        bool scaling_enabled{GameConfDefaults::scalingEnabled};
        /// use the application's requested swapchain image minimum as the baseline
        bool swapchain_image_count_compatibility{
            GameConfDefaults::swapchainImageCountCompatibility
        };
        /// optionally reserve one image above that minimum for eligible Fixed FIFO modes
        bool extra_swapchain_image{GameConfDefaults::extraSwapchainImage};
        /// present ordered Frame Generation through MAILBOX instead of FIFO
        bool mailbox_presentation_compatibility{
            GameConfDefaults::mailboxPresentationCompatibility
        };
        /// ask the launcher to cut the game's own frame queue (Anti-Lag);
        /// it applies before the game starts, so the Renderer only reports it
        bool anti_lag{GameConfDefaults::antiLag};
        /// spatial reconstruction implementation
        ScalingMethod scaling_method{GameConfDefaults::scalingMethod};
        /// ratio between the source and output dimensions when scaling
        float scaling_factor{GameConfDefaults::scalingFactor};
        /// allow the scaled presentation to exceed a proven display target
        bool scaling_supersampling{GameConfDefaults::scalingSupersampling};
        /// normalized scaler sharpening strength
        float scaling_sharpness{GameConfDefaults::scalingSharpness};
        /// anti-alias the source with SMAA before MAKO Scaler reconstructs it
        bool scaling_anti_aliasing{GameConfDefaults::scalingAntiAliasing};
        /// Select full precision, compact buffers, or approximate HDR10 generation.
        HdrQuality hdr_quality{GameConfDefaults::hdrQuality};
        /// pause synthesis at or below a confirmed refresh rate; zero disables it
        uint32_t frame_generation_refresh_threshold{
            GameConfDefaults::frameGenerationRefreshThreshold
        };
        /// maximum application-present rate before frame generation; zero disables it
        uint32_t base_fps_cap{GameConfDefaults::baseFpsCap};
        /// soft GPU utilization reserve: 0 (off), 5, 10, 15 or 20 percent
        uint32_t gpu_headroom_percent{GameConfDefaults::gpuHeadroomPercent};
        /// Partitioned's real FPS outside Adaptive: another real-frame limit, the lower of it and base_fps_cap
        /// applies, and generation fills the display refresh up to the multiplier; zero is Fixed
        uint32_t partitioned_real_fps{GameConfDefaults::partitionedRealFps};
        /// dynamically vary the generated-frame count toward a target framerate
        bool adaptive{GameConfDefaults::adaptive};
        /// cap Adaptive's real-frame input to half its target for even 2x cadence
        bool adaptive_auto_base_fps_cap{GameConfDefaults::adaptiveAutoBaseFpsCap};
        /// optional cadence-friendly real-frame share for Fractional Adaptive
        AdaptiveFractionalRealFramePriority
            adaptive_fractional_real_frame_priority{
                GameConfDefaults::adaptiveFractionalRealFramePriority
            };
        /// desired displayed framerate when adaptive mode is enabled
        uint32_t target_fps{GameConfDefaults::targetFps};
        /// Follow confirmed display refresh in Adaptive; target_fps stays the fallback.
        bool adaptive_target_refresh_rate{GameConfDefaults::adaptiveTargetRefreshRate};
        /// maximum total multiplier Adaptive may use
        size_t adaptive_max_multiplier{GameConfDefaults::adaptiveMaxMultiplier};
        /// prefer a validated even display-divisor cadence when safe
        bool adaptive_stable_cadence{GameConfDefaults::adaptiveStableCadence};
        /// opt-in physical VRR override while this profile's game runs
        GamescopeVrrMode gamescope_vrr_mode{GameConfDefaults::gamescopeVrrMode};
        /// periodically expose native cadence to detect upward rate changes
        bool dynamic_cadence_recovery{GameConfDefaults::dynamicCadenceRecovery};
        /// seconds between optional native-cadence probes
        float dynamic_cadence_probe_interval_seconds{
            GameConfDefaults::dynamicCadenceProbeIntervalSeconds
        };
        /// trade live profile reloads for the lowest supported resource cost
        bool ultra_performance{GameConfDefaults::ultraPerformance};
        /// non-inverted flow scale
        float flow_scale{GameConfDefaults::flowScale};
        /// use performance mode
        bool performance_mode{GameConfDefaults::performanceMode};
        /// pacing method
        Pacing pacing{GameConfDefaults::pacing};
        /// draw the live MAKO Overlay performance panel on presented frames
        bool overlay{GameConfDefaults::overlay};
        /// Layout of the MAKO Overlay
        OverlayStyle overlay_style{GameConfDefaults::overlayStyle};
        /// Screen edge for the horizontal MAKO Overlay bar
        OverlayBarPosition overlay_bar_position{GameConfDefaults::overlayBarPosition};
        /// Position of the rectangular MAKO Overlay
        OverlayPosition overlay_position{GameConfDefaults::overlayPosition};
        /// MAKO Overlay text size
        OverlaySize overlay_size{GameConfDefaults::overlaySize};
        /// Opacity of the complete MAKO Overlay in percent
        uint32_t overlay_opacity{GameConfDefaults::overlayOpacity};
        /// Optional camera control MAKO FG reads to time motion analysis; off reads no input
        FgCameraInput fg_camera_input{GameConfDefaults::fgCameraInput};
        /// Optional character movement control MAKO FG reads beside the camera control
        FgMovementInput fg_movement_input{GameConfDefaults::fgMovementInput};
        /// Optional directional smoothing on generated frames. Independent of mapped controls.
        FgMotionBoost fg_motion_boost{GameConfDefaults::fgMotionBoost};
        /// Optional handheld/docked settings, in that order. Identity stays shared.
        std::vector<GameConf> power_profiles;
    };

    [[nodiscard]] GameConf profileForPowerSource(
        const GameConf& profile, PowerSource source);

    /// Whether this profile should retain the spatial reconstruction lane.
    /// Native Resolution is the model-free baseline inside that lane so a
    /// running process can switch models without replacing its WSI objects.
    [[nodiscard]] constexpr bool spatialScalingRequested(
            const GameConf& profile) noexcept {
        return profile.scaling_enabled;
    }

    /// Whether this profile can change the source or presentation extent.
    /// A 1.0 factor retains the live reconstruction lane but remains spatially
    /// inactive, so it must not alter unrelated swapchain provisioning.
    [[nodiscard]] constexpr bool spatialScalingMayActivate(
            const GameConf& profile) noexcept {
        return spatialScalingRequested(profile) &&
            profile.scaling_factor > GameConfLimits::minimumScalingFactor;
    }

    /// Spatial model selected after applying cross-feature presets. Ultra
    /// Performance keeps a disabled scaling engine dormant, but uses MAKO
    /// Scaler whenever that engine is provisioned, with either FG model.
    [[nodiscard]] constexpr ScalingMethod effectiveScalingMethod(
            const GameConf& profile) noexcept {
        return profile.scaling_enabled && profile.ultra_performance
            ? ScalingMethod::Mako
            : profile.scaling_method;
    }

    /// Anti-aliasing is a MAKO Scaler stage. A saved choice stays dormant
    /// under Native Resolution and LS1, including MAKO Scaler running as
    /// their fallback, so changing it there rebuilds nothing.
    [[nodiscard]] constexpr bool effectiveScalingAntiAliasing(
            const GameConf& profile) noexcept {
        return profile.scaling_anti_aliasing &&
            effectiveScalingMethod(profile) == ScalingMethod::Mako;
    }

    /// Whether this method requires user-supplied licensed model resources.
    [[nodiscard]] constexpr bool licensedScalingModelRequested(
            const ScalingMethod method) noexcept {
        return method == ScalingMethod::Ls1 ||
            method == ScalingMethod::Ls1Performance;
    }

    /// Flow scale selected for backend construction after applying presets.
    /// Ultra Performance locks each FG model at its own Flow Scale.
    [[nodiscard]] constexpr float effectiveFlowScale(
            const GameConf& profile) noexcept {
        if (!profile.ultra_performance) return profile.flow_scale;
        return profile.frame_generation_model == FrameGenerationModel::MakoFg
            ? GameConfDefaults::ultraPerformanceMakoFgFlowScale
            : GameConfDefaults::ultraPerformanceFlowScale;
    }

    /// MAKO FG analyses motion on a grid sized as a fraction of the frame, and
    /// its search reaches a fixed number of grid cells. Above 2560×1440 pixels
    /// the same Flow Scale builds a larger grid that follows less of the same
    /// on-screen motion and costs more, so it is scaled to the grid that the
    /// setting gives at 1440p. Smaller frames keep it unchanged, and the result
    /// never drops below the supported Flow Scale floor.
    [[nodiscard]] inline float makoFgResolutionFlowScale(
            const float flowScale, const uint32_t width,
            const uint32_t height) noexcept {
        constexpr double referencePixels = 2560.0 * 1440.0;
        const double pixels = static_cast<double>(width) * static_cast<double>(height);
        if (!(pixels > referencePixels)) return flowScale;
        const auto scaled = static_cast<float>(
            static_cast<double>(flowScale) * std::sqrt(referencePixels / pixels));
        return std::min(flowScale, std::max(scaled, GameConfLimits::minimumFlowScale));
    }

    /// Flow Scale a private FG context opens with for its frame size. MAKO FG
    /// follows its resolution rule; Lossless Scaling uses the profile value.
    [[nodiscard]] inline float appliedFlowScale(
            const GameConf& profile, const uint32_t width,
            const uint32_t height) noexcept {
        const float flowScale = effectiveFlowScale(profile);
        return profile.frame_generation_model == FrameGenerationModel::MakoFg
            ? makoFgResolutionFlowScale(flowScale, width, height)
            : flowScale;
    }

    /// MAKO FG mode for backend construction after applying presets. Ultra
    /// Performance raises it to at least Performance; other models use neither.
    [[nodiscard]] constexpr MakoFgMode effectiveMakoFgMode(
            const GameConf& profile) noexcept {
        if (profile.frame_generation_model != FrameGenerationModel::MakoFg)
            return MakoFgMode::Quality;
        return profile.ultra_performance && profile.mako_fg_mode < MakoFgMode::Performance
            ? MakoFgMode::Performance : profile.mako_fg_mode;
    }

    /// Model selected for backend construction after applying presets. MAKO FG
    /// has no lighter variant, so only LSFG uses it.
    [[nodiscard]] constexpr bool effectivePerformanceMode(
            const GameConf& profile) noexcept {
        // The lighter model is LSFG 3.1 Performance; LSFG 4.0 has no
        // known variants yet.
        if (profile.frame_generation_model == FrameGenerationModel::MakoFg ||
                profile.lsfg_model != LsfgModel::Lsfg31)
            return false;
        return profile.ultra_performance || profile.performance_mode;
    }

    /// The restart-bound model choice. The Lossless Scaling model matters only
    /// when the Lossless Scaling backend is selected.
    [[nodiscard]] constexpr bool sameFrameGenerationModelChoice(
            const GameConf& left, const GameConf& right) noexcept {
        return left.frame_generation_model == right.frame_generation_model &&
            (left.frame_generation_model != FrameGenerationModel::LosslessScaling ||
                left.lsfg_model == right.lsfg_model);
    }

    /// Scheduler duration represented by the public fractional-seconds value.
    [[nodiscard]] constexpr std::chrono::milliseconds
    dynamicCadenceProbeIntervalDuration(const float seconds) noexcept {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::duration<float>(seconds)
        );
    }

    /// parsed configuration file
    class ConfigFile {
    public:
        static constexpr int64_t formatVersion = 2;

        /// create a default configuration file at the given path
        /// @param path path to configuration file
        /// @throws ls::error on failure
        static void createDefaultConfigFile(const std::filesystem::path& path);

        /// load the default configuration
        /// @throws ls::error on failure
        ConfigFile();
        /// load configuration from file
        /// @param path path to configuration file
        /// @throws ls::error on failure
        ConfigFile(const std::filesystem::path& path);

        /// get the global configuration
        /// @return global configuration
        [[nodiscard]] auto& global() { return this->globalConf; }
        /// get the game profiles
        /// @return list of game profiles
        [[nodiscard]] auto& profiles() { return this->profileConfs; }

        /// get the global configuration
        /// @return global configuration
        [[nodiscard]] const auto& global() const { return this->globalConf; }
        /// get the game profiles
        /// @return list of game profiles
        [[nodiscard]] const auto& profiles() const { return this->profileConfs; }

        /// Editor selection used by the native Remote Play launcher only.
        std::optional<std::string> current_profile;

        PowerSource power_source{PowerSource::Unknown};

        /// write the configuration back to file
        /// @param path path to configuration file
        /// @throws ls::error on failure
        void write(const std::filesystem::path& path) const;
    private:
        GlobalConf globalConf{};
        std::vector<GameConf> profileConfs;
    };

    /// configuration watcher with additional environment support
    class WatchedConfig {
    public:
        /// create a new configuration watcher
        /// @throws ls::error on failure
        explicit WatchedConfig(std::filesystem::path powerSupplyRoot = "/sys/class/power_supply");
        ~WatchedConfig();

        WatchedConfig(const WatchedConfig&) = delete;
        WatchedConfig& operator=(const WatchedConfig&) = delete;
        WatchedConfig(WatchedConfig&&) noexcept;
        WatchedConfig& operator=(WatchedConfig&&) noexcept;

        /// reload the configuration from disk if it has changed
        /// @throws ls::error on failure
        /// @return true if the configuration was reloaded
        bool update();

        /// access the underlying configuration file
        /// @return configuration file
        [[nodiscard]] const auto& get() const { return this->configFile; }
    private:
        void configurePowerMonitoring(bool startup);
        bool updatePowerSource();

        ConfigFile configFile;
        std::filesystem::path powerSupplyRoot;
        std::chrono::steady_clock::time_point nextPowerPoll;
        bool powerProfilesEnabled{false};
        std::unique_ptr<detail::PowerSourceMonitor> powerMonitor;

        std::filesystem::path path;
        std::chrono::time_point<std::chrono::file_clock> last_timestamp;
        std::optional<std::chrono::time_point<std::chrono::file_clock>>
            failed_timestamp;
        std::chrono::steady_clock::time_point next_parse_retry;
    };

    /// find the configuration file in the most common locations
    /// @return path to configuration file
    std::filesystem::path findConfigurationFile();

}

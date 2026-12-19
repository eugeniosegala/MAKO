/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/configuration/config.hpp"
#include "atomic_write.hpp"
#include "power_source.hpp"
#include "mako-common/helpers/errors.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <toml.hpp>

using namespace ls;

void ConfigFile::createDefaultConfigFile(const std::filesystem::path& path) {
    try {
        std::ostringstream ofs;

        ofs << "version = " << ConfigFile::formatVersion << R"(

[global]
# dll = '/media/games/Lossless Scaling/Lossless.dll' # if you don't have LS in the default location
allow_fp16 = true # request FP16 model/scaling arithmetic; false selects FP32

[[profile]]
name = "4x FG / 85% [Performance]"
active_in = [ # see the wiki for more info
    'vkcube',
    'vkcubepp'
]
# gpu = 'NVIDIA GeForce RTX 5080' # see the wiki for more info
multiplier = 4
frame_generation_provisioned = true
frame_generation_enabled = true
scaling_enabled = false
swapchain_image_count_compatibility = false
extra_swapchain_image = false
mailbox_presentation_compatibility = false
anti_lag = false
scaling_method = 'mako'
scaling_factor = 1.5
scaling_supersampling = false
scaling_sharpness = 0.8
scaling_anti_aliasing = false
frame_generation_refresh_threshold = 0
base_fps_cap = 0
gpu_headroom_percent = 0
partitioned_real_fps = 0
adaptive = false
adaptive_auto_base_fps_cap = true
adaptive_fractional_real_frame_priority = 'auto'
target_fps = 90
adaptive_target_refresh_rate = false
adaptive_max_multiplier = 3
adaptive_stable_cadence = true
gamescope_vrr_mode = 'follow-steam'
dynamic_cadence_recovery = false
dynamic_cadence_probe_interval_seconds = 2
ultra_performance = false
flow_scale = 0.85
performance_mode = true
pacing = 'none' # see the wiki for more info
overlay = false # live MAKO Overlay performance panel
overlay_style = 'rectangle'
overlay_bar_position = 'top'
overlay_position = 'top-left'
overlay_size = 'medium'
overlay_opacity = 100 # whole-panel opacity in percent (10-100)
fg_camera_input = 'off' # MAKO FG camera control: off, right-stick, left-stick or mouse
fg_movement_input = 'off' # MAKO FG movement control: off, left-stick, right-stick, wasd or arrows
fg_motion_boost = 'off' # MAKO FG motion smoothing: off, medium, strong or extreme

[[profile]]
name = "2x FG / 100%"
active_in = 'GenshinImpact.exe'
gpu = 'NVIDIA GeForce RTX 5080'
multiplier = 2
)";
        detail::writeConfigurationAtomically(path, ofs.str());
    } catch (const std::exception& e) {
        throw ls::error("unable to create default configuration file", e);
    }
}

ConfigFile::ConfigFile() {
    this->globalConf = {
        .allow_fp16 = true
    };
    this->profileConfs.emplace_back(GameConf {
        .name = "4x FG / 85% [Performance]",
        .active_in = {
            "vkcube",
            "vkcubepp"
        },
        .multiplier = 4,
        .frame_generation_provisioned =
            GameConfDefaults::frameGenerationProvisioned,
        .frame_generation_enabled = GameConfDefaults::frameGenerationEnabled,
        .scaling_enabled = GameConfDefaults::scalingEnabled,
        .swapchain_image_count_compatibility =
            GameConfDefaults::swapchainImageCountCompatibility,
        .extra_swapchain_image = GameConfDefaults::extraSwapchainImage,
        .mailbox_presentation_compatibility =
            GameConfDefaults::mailboxPresentationCompatibility,
        .anti_lag = GameConfDefaults::antiLag,
        .scaling_method = GameConfDefaults::scalingMethod,
        .scaling_factor = GameConfDefaults::scalingFactor,
        .scaling_supersampling = GameConfDefaults::scalingSupersampling,
        .scaling_sharpness = GameConfDefaults::scalingSharpness,
        .scaling_anti_aliasing = GameConfDefaults::scalingAntiAliasing,
        .frame_generation_refresh_threshold =
            GameConfDefaults::frameGenerationRefreshThreshold,
        .base_fps_cap = GameConfDefaults::baseFpsCap,
        .gpu_headroom_percent = GameConfDefaults::gpuHeadroomPercent,
        .partitioned_real_fps = GameConfDefaults::partitionedRealFps,
        .adaptive = GameConfDefaults::adaptive,
        .adaptive_auto_base_fps_cap =
            GameConfDefaults::adaptiveAutoBaseFpsCap,
        .adaptive_fractional_real_frame_priority =
            GameConfDefaults::adaptiveFractionalRealFramePriority,
        .target_fps = GameConfDefaults::targetFps,
        .adaptive_max_multiplier = GameConfDefaults::adaptiveMaxMultiplier,
        .adaptive_stable_cadence = GameConfDefaults::adaptiveStableCadence,
        .gamescope_vrr_mode = GameConfDefaults::gamescopeVrrMode,
        .dynamic_cadence_recovery = GameConfDefaults::dynamicCadenceRecovery,
        .dynamic_cadence_probe_interval_seconds =
            GameConfDefaults::dynamicCadenceProbeIntervalSeconds,
        .ultra_performance = GameConfDefaults::ultraPerformance,
        .flow_scale = 0.85F,
        .performance_mode = true,
        .pacing = GameConfDefaults::pacing
    });
    this->profileConfs.emplace_back(GameConf {
        .name = "2x FG / 100%",
        .active_in = {
            "GenshinImpact.exe"
        },
        .gpu = "NVIDIA GeForce RTX 5080",
        .multiplier = GameConfDefaults::multiplier
    });
}

namespace {
    constexpr auto configurationParseRetryDelay = std::chrono::milliseconds(50);

    std::string formatFloatingLimit(const float value) {
        auto result = std::to_string(value);
        while (result.ends_with('0'))
            result.pop_back();
        if (result.ends_with('.'))
            result.push_back('0');
        return result;
    }

    /// parse an activity array from toml value
    std::vector<std::string> activityFromString(const toml::node_view<const toml::node>& val) {
        std::vector<std::string> active_in{};

        if (const auto& as_str = val.value<std::string>()) {
            active_in.push_back(*as_str);
        }

        if (const auto& as_arr = val.as_array()) {
            for (const auto& item : *as_arr) {
                if (const auto& item_str = item.value<std::string>())
                    active_in.push_back(*item_str);
            }
        }

        return active_in;
    }
    /// parse a pacing method from string
    Pacing parcingFromString(const std::string& str) {
        if (str == "none")
            return Pacing::None;
        throw ls::error("unknown pacing method: " + str);
    }
    FrameGenerationModel frameGenerationModelFromString(const std::string& value) {
        const auto model = frameGenerationModelFromName(value);
        if (!model) throw ls::error("frame_generation_model must be 'lossless-scaling' or 'mako-fg'");
        return *model;
    }
    LsfgModel lsfgModelFromString(const std::string& value) {
        const auto model = lsfgModelFromName(value);
        if (!model) throw ls::error("lsfg_model must be 'lsfg-3.1' or 'lsfg-4.0'");
        return *model;
    }
    MakoFgMode makoFgModeFromString(const std::string& value) {
        const auto mode = makoFgModeFromName(value);
        if (!mode) throw ls::error("mako_fg_mode must be 'quality', 'balanced', 'performance' or 'extra-performance'");
        return *mode;
    }
    ScalingMethod scalingMethodFromString(const std::string& value) {
        if (const auto method = scalingMethodFromName(value))
            return *method;
        throw ls::error("unknown scaling method: " + value);
    }
    OverlayStyle overlayStyleFromString(const std::string& value) {
        if (const auto parsed = overlayStyleFromName(value))
            return *parsed;
        throw ls::error("overlay_style must be 'rectangle', 'bar' or 'fps-only'");
    }
    FgCameraInput fgCameraInputFromString(const std::string& value) {
        if (const auto parsed = fgCameraInputFromName(value))
            return *parsed;
        throw ls::error("fg_camera_input must be 'off', 'right-stick', 'left-stick' or 'mouse'");
    }
    FgMotionBoost fgMotionBoostFromString(const std::string& value) {
        if (const auto parsed = fgMotionBoostFromName(value))
            return *parsed;
        throw ls::error("fg_motion_boost must be 'off', 'medium', 'strong' or 'extreme'");
    }

    FgMovementInput fgMovementInputFromString(const std::string& value) {
        if (const auto parsed = fgMovementInputFromName(value))
            return *parsed;
        throw ls::error("fg_movement_input must be 'off', 'left-stick', 'right-stick', 'wasd' or 'arrows'");
    }
    OverlayBarPosition overlayBarPositionFromString(const std::string& value) {
        if (const auto parsed = overlayBarPositionFromName(value))
            return *parsed;
        throw ls::error("overlay_bar_position must be 'top' or 'bottom'");
    }
    OverlayPosition overlayPositionFromString(const std::string& value) {
        if (const auto position = overlayPositionFromName(value))
            return *position;
        throw ls::error("overlay_position must be 'top-left', 'top-center', 'top-right', 'center', "
            "'bottom-left', 'bottom-center' or 'bottom-right'");
    }
    OverlaySize overlaySizeFromString(const std::string& value) {
        if (const auto size = overlaySizeFromName(value))
            return *size;
        throw ls::error("overlay_size must be 'small', 'medium' or 'large'");
    }
    uint32_t overlayOpacityFromInteger(const int64_t value) {
        if (value < GameConfLimits::minimumOverlayOpacityPercent ||
                value > GameConfLimits::maximumOverlayOpacityPercent)
            throw ls::error("overlay_opacity must be an integer from 10 to 100");
        return static_cast<uint32_t>(value);
    }
    uint32_t overlayOpacityFromString(const std::string& value) {
        int64_t parsed = 0;
        const auto* end = value.data() + value.size();
        const auto [last, error] = std::from_chars(value.data(), end, parsed);
        if (value.empty() || error != std::errc{} || last != end)
            throw ls::error("overlay_opacity must be an integer from 10 to 100");
        return overlayOpacityFromInteger(parsed);
    }
    HdrQuality hdrQualityFromString(const std::string& value) {
        if (const auto quality = hdrQualityFromName(value))
            return *quality;
        throw ls::error("unknown HDR quality: " + value);
    }
    GamescopeVrrMode gamescopeVrrModeFromString(const std::string& value) {
        if (const auto mode = gamescopeVrrModeFromName(value))
            return *mode;
        throw ls::error("unknown Gamescope VRR mode: " + value);
    }
    AdaptiveFractionalRealFramePriority
    adaptiveFractionalRealFramePriorityFromString(const std::string& value) {
        if (const auto priority =
                adaptiveFractionalRealFramePriorityFromName(value)) {
            return *priority;
        }
        throw ls::error(
            "unknown Adaptive Fractional real-frame priority: " + value
        );
    }
    /// validate the shared file/environment game-profile contract
    void validateGameConf(const GameConf& conf) {
        if (conf.multiplier < GameConfLimits::minimumMultiplier ||
                conf.multiplier > GameConfLimits::maximumMultiplier)
            throw ls::error(
                "multiplier must be between " + std::to_string(
                    GameConfLimits::minimumMultiplier
                ) + " and " + std::to_string(
                    GameConfLimits::maximumMultiplier
                )
            );
        if (!(conf.scaling_factor >= GameConfLimits::minimumScalingFactor &&
                conf.scaling_factor <= GameConfLimits::maximumScalingFactor)) {
            throw ls::error(
                "scaling_factor must be between " + formatFloatingLimit(
                    GameConfLimits::minimumScalingFactor
                ) + " and " + formatFloatingLimit(
                    GameConfLimits::maximumScalingFactor
                )
            );
        }
        if (!(conf.scaling_sharpness >=
                    GameConfLimits::minimumScalingSharpness &&
                conf.scaling_sharpness <=
                    GameConfLimits::maximumScalingSharpness)) {
            throw ls::error(
                "scaling_sharpness must be between " + formatFloatingLimit(
                    GameConfLimits::minimumScalingSharpness
                ) + " and " + formatFloatingLimit(
                    GameConfLimits::maximumScalingSharpness
                )
            );
        }
        if (conf.gpu_headroom_percent > 20 || conf.gpu_headroom_percent % 5 != 0)
            throw ls::error("gpu_headroom_percent must be 0, 5, 10, 15 or 20");
        if (conf.partitioned_real_fps > GameConfLimits::maximumBaseFpsCap)
            throw ls::error(
                "partitioned_real_fps must be 0 or between 1 and " +
                std::to_string(GameConfLimits::maximumBaseFpsCap));
        if (conf.base_fps_cap > GameConfLimits::maximumBaseFpsCap)
            throw ls::error(
                "base_fps_cap must be " + std::to_string(
                    GameConfLimits::minimumBaseFpsCap
                ) + " or between " + std::to_string(
                    GameConfLimits::minimumBaseFpsCap + 1
                ) + " and " + std::to_string(
                    GameConfLimits::maximumBaseFpsCap
                )
            );
        if (conf.frame_generation_refresh_threshold >
                GameConfLimits::maximumFrameGenerationRefreshThreshold) {
            throw ls::error(
                "frame_generation_refresh_threshold must be " + std::to_string(
                    GameConfLimits::minimumFrameGenerationRefreshThreshold
                ) + " or between " + std::to_string(
                    GameConfLimits::minimumFrameGenerationRefreshThreshold + 1
                ) + " and " + std::to_string(
                    GameConfLimits::maximumFrameGenerationRefreshThreshold
                )
            );
        }
        if (conf.target_fps < GameConfLimits::minimumTargetFps ||
                conf.target_fps > GameConfLimits::maximumTargetFps) {
            throw ls::error(
                "target_fps must be between " + std::to_string(
                    GameConfLimits::minimumTargetFps
                ) + " and " + std::to_string(
                    GameConfLimits::maximumTargetFps
                )
            );
        }
        if (conf.adaptive_max_multiplier <
                GameConfLimits::minimumAdaptiveMaxMultiplier ||
                conf.adaptive_max_multiplier >
                    GameConfLimits::maximumAdaptiveMaxMultiplier) {
            throw ls::error(
                "adaptive_max_multiplier must be between " + std::to_string(
                    GameConfLimits::minimumAdaptiveMaxMultiplier
                ) + " and " + std::to_string(
                    GameConfLimits::maximumAdaptiveMaxMultiplier
                )
            );
        }
        if (!(conf.dynamic_cadence_probe_interval_seconds >=
                    GameConfLimits::minimumDynamicCadenceProbeIntervalSeconds &&
                conf.dynamic_cadence_probe_interval_seconds <=
                    GameConfLimits::maximumDynamicCadenceProbeIntervalSeconds)) {
            throw ls::error(
                "dynamic_cadence_probe_interval_seconds must be between " +
                formatFloatingLimit(
                    GameConfLimits::minimumDynamicCadenceProbeIntervalSeconds
                ) + " and " + formatFloatingLimit(
                    GameConfLimits::maximumDynamicCadenceProbeIntervalSeconds
                )
            );
        }
        if (conf.flow_scale < GameConfLimits::minimumFlowScale ||
                conf.flow_scale > GameConfLimits::maximumFlowScale) {
            throw ls::error(
                "flow_scale must be between " + formatFloatingLimit(
                    GameConfLimits::minimumFlowScale
                ) + " and " + formatFloatingLimit(
                    GameConfLimits::maximumFlowScale
                )
            );
        }
    }
    /// parse the global configuration
    GlobalConf parseGlobalConf(const toml::table& tbl) {
        const GlobalConf conf{
            .dll = tbl["dll"].value<std::string>(),
            .allow_fp16 = tbl["allow_fp16"].value_or(true)
        };

        // Availability belongs to LSFG/LS1 loading, not profile validity.
        // Preserve missing paths so open scaling and shaders remain usable.
        return conf;
    }
    /// parse a game profile configuration
    GameConf parseGameConf(const toml::table& tbl) {
        if (tbl.contains("frame_generation_model") && !tbl["frame_generation_model"].is_string())
            throw ls::error("frame_generation_model must be a string");
        if (tbl.contains("lsfg_model") && !tbl["lsfg_model"].is_string())
            throw ls::error("lsfg_model must be a string");
        if (tbl.contains("mako_fg_mode") && !tbl["mako_fg_mode"].is_string())
            throw ls::error("mako_fg_mode must be a string");
        if (tbl.contains("overlay") && !tbl["overlay"].is_boolean())
            throw ls::error("overlay must be true or false");
        if (tbl.contains("anti_lag") && !tbl["anti_lag"].is_boolean())
            throw ls::error("anti_lag must be true or false");
        if (tbl.contains("overlay_style") && !tbl["overlay_style"].is_string())
            throw ls::error("overlay_style must be a string");
        if (tbl.contains("fg_camera_input") && !tbl["fg_camera_input"].is_string())
            throw ls::error("fg_camera_input must be a string");
        if (tbl.contains("fg_movement_input") && !tbl["fg_movement_input"].is_string())
            throw ls::error("fg_movement_input must be a string");
        if (tbl.contains("fg_motion_boost") && !tbl["fg_motion_boost"].is_string())
            throw ls::error("fg_motion_boost must be a string");
        if (tbl.contains("overlay_bar_position") && !tbl["overlay_bar_position"].is_string())
            throw ls::error("overlay_bar_position must be a string");
        if (tbl.contains("overlay_position") && !tbl["overlay_position"].is_string())
            throw ls::error("overlay_position must be a string");
        if (tbl.contains("overlay_size") && !tbl["overlay_size"].is_string())
            throw ls::error("overlay_size must be a string");
        uint32_t overlayOpacity = GameConfDefaults::overlayOpacity;
        if (tbl.contains("overlay_opacity")) {
            const auto value = tbl["overlay_opacity"].value<int64_t>();
            if (!tbl["overlay_opacity"].is_integer() || !value)
                throw ls::error("overlay_opacity must be an integer from 10 to 100");
            overlayOpacity = overlayOpacityFromInteger(*value);
        }
        uint32_t headroom = GameConfDefaults::gpuHeadroomPercent;
        if (tbl.contains("gpu_headroom_percent")) {
            const auto value = tbl["gpu_headroom_percent"].value<int64_t>();
            if (!tbl["gpu_headroom_percent"].is_integer() || !value || *value < 0 || *value > 20 || *value % 5 != 0)
                throw ls::error("gpu_headroom_percent must be 0, 5, 10, 15 or 20");
            headroom = static_cast<uint32_t>(*value);
        }
        GameConf conf{
            .name = tbl["name"].value_or<std::string>("unnamed"),
            .active_in = activityFromString(tbl["active_in"]),
            .gpu = tbl["gpu"].value<std::string>(),
            .multiplier = tbl["multiplier"].value_or(GameConfDefaults::multiplier),
            .frame_generation_provisioned =
                tbl["frame_generation_provisioned"].value_or(
                    GameConfDefaults::frameGenerationProvisioned
                ),
            .frame_generation_enabled = tbl["frame_generation_enabled"].value_or(
                GameConfDefaults::frameGenerationEnabled
            ),
            .frame_generation_model = frameGenerationModelFromString(
                tbl["frame_generation_model"].value_or<std::string>(
                    frameGenerationModelName(GameConfDefaults::frameGenerationModel))
            ),
            .lsfg_model = lsfgModelFromString(
                tbl["lsfg_model"].value_or<std::string>(
                    lsfgModelName(GameConfDefaults::lsfgModel))
            ),
            .mako_fg_mode = makoFgModeFromString(
                tbl["mako_fg_mode"].value_or<std::string>(
                    makoFgModeName(GameConfDefaults::makoFgMode))
            ),
            .scaling_enabled = tbl["scaling_enabled"].value_or(
                GameConfDefaults::scalingEnabled
            ),
            .swapchain_image_count_compatibility =
                tbl["swapchain_image_count_compatibility"].value_or(
                    GameConfDefaults::swapchainImageCountCompatibility
                ),
            .extra_swapchain_image = tbl["extra_swapchain_image"].value_or(
                GameConfDefaults::extraSwapchainImage
            ),
            .mailbox_presentation_compatibility =
                tbl["mailbox_presentation_compatibility"].value_or(
                    GameConfDefaults::mailboxPresentationCompatibility
                ),
            .anti_lag = tbl["anti_lag"].value_or(GameConfDefaults::antiLag),
            .scaling_method = scalingMethodFromString(
                tbl["scaling_method"].value_or<std::string>(
                    scalingMethodName(GameConfDefaults::scalingMethod)
                )
            ),
            .scaling_factor = tbl["scaling_factor"].value_or(
                GameConfDefaults::scalingFactor
            ),
            .scaling_supersampling = tbl["scaling_supersampling"].value_or(
                GameConfDefaults::scalingSupersampling
            ),
            .scaling_sharpness = tbl["scaling_sharpness"].value_or(
                GameConfDefaults::scalingSharpness
            ),
            .scaling_anti_aliasing = tbl["scaling_anti_aliasing"].value_or(
                GameConfDefaults::scalingAntiAliasing
            ),
            .hdr_quality = hdrQualityFromString(tbl["hdr_quality"].value_or<std::string>(
                hdrQualityName(GameConfDefaults::hdrQuality)
            )),
            .frame_generation_refresh_threshold =
                tbl["frame_generation_refresh_threshold"].value_or(
                    GameConfDefaults::frameGenerationRefreshThreshold
                ),
            .base_fps_cap = tbl["base_fps_cap"].value_or(GameConfDefaults::baseFpsCap),
            .gpu_headroom_percent = headroom,
            .partitioned_real_fps = tbl["partitioned_real_fps"].value_or(GameConfDefaults::partitionedRealFps),
            .adaptive = tbl["adaptive"].value_or(GameConfDefaults::adaptive),
            .adaptive_auto_base_fps_cap =
                tbl["adaptive_auto_base_fps_cap"].value_or(
                    GameConfDefaults::adaptiveAutoBaseFpsCap
                ),
            .adaptive_fractional_real_frame_priority =
                adaptiveFractionalRealFramePriorityFromString(
                    tbl["adaptive_fractional_real_frame_priority"]
                        .value_or<std::string>(
                            adaptiveFractionalRealFramePriorityName(
                                GameConfDefaults::
                                    adaptiveFractionalRealFramePriority
                            )
                        )
                ),
            .target_fps = tbl["target_fps"].value_or(GameConfDefaults::targetFps),
            .adaptive_target_refresh_rate = tbl["adaptive_target_refresh_rate"].value_or(
                GameConfDefaults::adaptiveTargetRefreshRate
            ),
            .adaptive_max_multiplier = tbl["adaptive_max_multiplier"].value_or(
                GameConfDefaults::adaptiveMaxMultiplier
            ),
            .adaptive_stable_cadence = tbl["adaptive_stable_cadence"].value_or(
                GameConfDefaults::adaptiveStableCadence
            ),
            .gamescope_vrr_mode = gamescopeVrrModeFromString(
                tbl["gamescope_vrr_mode"].value_or<std::string>(
                    gamescopeVrrModeName(GameConfDefaults::gamescopeVrrMode)
                )
            ),
            .dynamic_cadence_recovery = tbl["dynamic_cadence_recovery"].value_or(
                GameConfDefaults::dynamicCadenceRecovery
            ),
            .dynamic_cadence_probe_interval_seconds =
                tbl["dynamic_cadence_probe_interval_seconds"].value_or(
                    GameConfDefaults::dynamicCadenceProbeIntervalSeconds
                ),
            .ultra_performance = tbl["ultra_performance"].value_or(
                GameConfDefaults::ultraPerformance
            ),
            .flow_scale = tbl["flow_scale"].value_or(GameConfDefaults::flowScale),
            .performance_mode = tbl["performance_mode"].value_or(
                GameConfDefaults::performanceMode
            ),
            .pacing = parcingFromString(tbl["pacing"].value_or<std::string>("none")),
            .overlay = tbl["overlay"].value_or(GameConfDefaults::overlay),
            .overlay_style = overlayStyleFromString(tbl["overlay_style"].value_or<std::string>(
                overlayStyleName(GameConfDefaults::overlayStyle))),
            .overlay_bar_position = overlayBarPositionFromString(tbl["overlay_bar_position"].value_or<std::string>(
                overlayBarPositionName(GameConfDefaults::overlayBarPosition))),
            .overlay_position = overlayPositionFromString(
                tbl["overlay_position"].value_or<std::string>(
                    overlayPositionName(GameConfDefaults::overlayPosition)
                )
            ),
            .overlay_size = overlaySizeFromString(
                tbl["overlay_size"].value_or<std::string>(
                    overlaySizeName(GameConfDefaults::overlaySize)
                )
            ),
            .overlay_opacity = overlayOpacity,
            .fg_camera_input = fgCameraInputFromString(tbl["fg_camera_input"].value_or<std::string>(
                fgCameraInputName(GameConfDefaults::fgCameraInput))),
            .fg_movement_input = fgMovementInputFromString(tbl["fg_movement_input"].value_or<std::string>(
                fgMovementInputName(GameConfDefaults::fgMovementInput))),
            .fg_motion_boost = fgMotionBoostFromString(tbl["fg_motion_boost"].value_or<std::string>(
                fgMotionBoostName(GameConfDefaults::fgMotionBoost)))
        };

        if (conf.gpu && conf.gpu->empty()) conf.gpu.reset();
        validateGameConf(conf);
        if (conf.dynamic_cadence_recovery) {
            conf.adaptive_auto_base_fps_cap = false;
            conf.adaptive_fractional_real_frame_priority =
                AdaptiveFractionalRealFramePriority::Auto;
            conf.base_fps_cap = 0;
            conf.partitioned_real_fps = 0;
            conf.gpu_headroom_percent = 0;
        }
        return conf;
    }
    toml::table gameConfTable(const GameConf& conf) {
        toml::table profile;
        profile.insert("name", conf.name);

        if (!conf.active_in.empty()) {
            if (conf.active_in.size() == 1) {
                profile.insert("active_in", conf.active_in.front());
            } else {
                toml::array active_in;
                for (const auto& entry : conf.active_in)
                    active_in.push_back(entry);
                profile.insert("active_in", active_in);
            }
        }
        if (conf.gpu)
            profile.insert("gpu", conf.gpu.value_or(""));
        profile.insert("multiplier", static_cast<int64_t>(conf.multiplier));
        profile.insert(
            "frame_generation_provisioned",
            conf.frame_generation_provisioned
        );
        profile.insert("frame_generation_enabled", conf.frame_generation_enabled);
        profile.insert("scaling_enabled", conf.scaling_enabled);
        profile.insert(
            "swapchain_image_count_compatibility",
            conf.swapchain_image_count_compatibility
        );
        profile.insert("extra_swapchain_image", conf.extra_swapchain_image);
        profile.insert(
            "mailbox_presentation_compatibility",
            conf.mailbox_presentation_compatibility
        );
        profile.insert("anti_lag", conf.anti_lag);
        profile.insert("frame_generation_model", frameGenerationModelName(conf.frame_generation_model));
        profile.insert("lsfg_model", lsfgModelName(conf.lsfg_model));
        profile.insert("mako_fg_mode", makoFgModeName(conf.mako_fg_mode));
        profile.insert("scaling_method", scalingMethodName(conf.scaling_method));
        profile.insert("scaling_factor", conf.scaling_factor);
        profile.insert("scaling_supersampling", conf.scaling_supersampling);
        profile.insert("scaling_sharpness", conf.scaling_sharpness);
        profile.insert("scaling_anti_aliasing", conf.scaling_anti_aliasing);
        profile.insert("hdr_quality", hdrQualityName(conf.hdr_quality));
        profile.insert(
            "frame_generation_refresh_threshold",
            static_cast<int64_t>(conf.frame_generation_refresh_threshold)
        );
        profile.insert("base_fps_cap", static_cast<int64_t>(conf.base_fps_cap));
        profile.insert("gpu_headroom_percent", static_cast<int64_t>(conf.gpu_headroom_percent));
        profile.insert("partitioned_real_fps", static_cast<int64_t>(conf.partitioned_real_fps));
        profile.insert("adaptive", conf.adaptive);
        profile.insert(
            "adaptive_auto_base_fps_cap", conf.adaptive_auto_base_fps_cap
        );
        profile.insert(
            "adaptive_fractional_real_frame_priority",
            adaptiveFractionalRealFramePriorityName(
                conf.adaptive_fractional_real_frame_priority
            )
        );
        profile.insert("target_fps", static_cast<int64_t>(conf.target_fps));
        profile.insert("adaptive_target_refresh_rate", conf.adaptive_target_refresh_rate);
        profile.insert("adaptive_max_multiplier", static_cast<int64_t>(conf.adaptive_max_multiplier));
        profile.insert("adaptive_stable_cadence", conf.adaptive_stable_cadence);
        profile.insert("gamescope_vrr_mode", gamescopeVrrModeName(conf.gamescope_vrr_mode));
        profile.insert("dynamic_cadence_recovery", conf.dynamic_cadence_recovery);
        profile.insert(
            "dynamic_cadence_probe_interval_seconds",
            conf.dynamic_cadence_probe_interval_seconds
        );
        profile.insert("ultra_performance", conf.ultra_performance);
        profile.insert("flow_scale", conf.flow_scale);
        profile.insert("performance_mode", conf.performance_mode);
        switch (conf.pacing) {
            case Pacing::None:
                profile.insert("pacing", "none");
                break;
        }
        profile.insert("overlay", conf.overlay);
        profile.insert("overlay_style", overlayStyleName(conf.overlay_style));
        profile.insert("overlay_bar_position", overlayBarPositionName(conf.overlay_bar_position));
        profile.insert("overlay_position", overlayPositionName(conf.overlay_position));
        profile.insert("overlay_size", overlaySizeName(conf.overlay_size));
        profile.insert("overlay_opacity", static_cast<int64_t>(conf.overlay_opacity));
        profile.insert("fg_camera_input", fgCameraInputName(conf.fg_camera_input));
        profile.insert("fg_movement_input", fgMovementInputName(conf.fg_movement_input));
        profile.insert("fg_motion_boost", fgMotionBoostName(conf.fg_motion_boost));

        return profile;
    }
    /// parse the global configuration from the environment
    GlobalConf parseGlobalConfFromEnv() {
        GlobalConf conf{
            .dll = std::nullopt,
            .allow_fp16 = true
        };

        const char* dll = std::getenv("MAKO_DLL_PATH");
        if (dll && *dll != '\0')
            conf.dll = std::string(dll);
        const char* no_fp16 = std::getenv("MAKO_NO_FP16");
        if (no_fp16 && *no_fp16 != '\0')
            conf.allow_fp16 = std::string(no_fp16) != "1";

        return conf;
    }
    /// parse a game profile configuration from the environment
    GameConf parseGameConfFromEnv() {
        GameConf conf{
            .name = "(environment)",
            .active_in = {},
            .gpu = std::nullopt,

            .multiplier = GameConfDefaults::multiplier,
            .frame_generation_provisioned =
                GameConfDefaults::frameGenerationProvisioned,
            .frame_generation_enabled = GameConfDefaults::frameGenerationEnabled,
            .scaling_enabled = GameConfDefaults::scalingEnabled,
            .swapchain_image_count_compatibility =
                GameConfDefaults::swapchainImageCountCompatibility,
            .extra_swapchain_image = GameConfDefaults::extraSwapchainImage,
            .mailbox_presentation_compatibility =
                GameConfDefaults::mailboxPresentationCompatibility,
            .anti_lag = GameConfDefaults::antiLag,
            .scaling_method = GameConfDefaults::scalingMethod,
            .scaling_factor = GameConfDefaults::scalingFactor,
            .scaling_supersampling = GameConfDefaults::scalingSupersampling,
            .scaling_sharpness = GameConfDefaults::scalingSharpness,
            .scaling_anti_aliasing = GameConfDefaults::scalingAntiAliasing,
            .frame_generation_refresh_threshold =
                GameConfDefaults::frameGenerationRefreshThreshold,
            .base_fps_cap = GameConfDefaults::baseFpsCap,
            .gpu_headroom_percent = GameConfDefaults::gpuHeadroomPercent,
            .partitioned_real_fps = GameConfDefaults::partitionedRealFps,
            .adaptive = GameConfDefaults::adaptive,
            .adaptive_auto_base_fps_cap =
                GameConfDefaults::adaptiveAutoBaseFpsCap,
            .adaptive_fractional_real_frame_priority =
                GameConfDefaults::adaptiveFractionalRealFramePriority,
            .target_fps = GameConfDefaults::targetFps,
            .adaptive_max_multiplier = GameConfDefaults::adaptiveMaxMultiplier,
            .adaptive_stable_cadence = GameConfDefaults::adaptiveStableCadence,
            .gamescope_vrr_mode = GameConfDefaults::gamescopeVrrMode,
            .dynamic_cadence_recovery = GameConfDefaults::dynamicCadenceRecovery,
            .dynamic_cadence_probe_interval_seconds =
                GameConfDefaults::dynamicCadenceProbeIntervalSeconds,
            .ultra_performance = GameConfDefaults::ultraPerformance,
            .flow_scale = GameConfDefaults::flowScale,
            .performance_mode = GameConfDefaults::performanceMode,
            .pacing = GameConfDefaults::pacing
        };

        const char* gpu = std::getenv("MAKO_GPU");
        if (gpu) conf.gpu = std::string(gpu);
        const char* multiplier = std::getenv("MAKO_MULTIPLIER");
        if (multiplier) conf.multiplier = static_cast<size_t>(std::stoul(multiplier));
        const char* frame_generation_provisioned =
            std::getenv("MAKO_FRAME_GENERATION_PROVISIONED");
        if (frame_generation_provisioned) {
            conf.frame_generation_provisioned =
                std::string(frame_generation_provisioned) != "0";
        }
        const char* frame_generation_enabled = std::getenv("MAKO_FRAME_GENERATION_ENABLED");
        if (frame_generation_enabled)
            conf.frame_generation_enabled = std::string(frame_generation_enabled) != "0";
        const char* scaling_enabled = std::getenv("MAKO_SCALING_ENABLED");
        if (scaling_enabled)
            conf.scaling_enabled = std::string(scaling_enabled) != "0";
        const char* swapchain_image_count_compatibility =
            std::getenv("MAKO_SWAPCHAIN_IMAGE_COUNT_COMPATIBILITY");
        if (swapchain_image_count_compatibility) {
            conf.swapchain_image_count_compatibility =
                std::string(swapchain_image_count_compatibility) != "0";
        }
        if (const char* extraImage = std::getenv("MAKO_EXTRA_SWAPCHAIN_IMAGE"))
            conf.extra_swapchain_image = std::string(extraImage) != "0";
        const char* mailbox_presentation_compatibility =
            std::getenv("MAKO_MAILBOX_PRESENTATION_COMPATIBILITY");
        if (mailbox_presentation_compatibility) {
            conf.mailbox_presentation_compatibility =
                std::string(mailbox_presentation_compatibility) != "0";
        }
        if (const char* model = std::getenv("MAKO_FRAME_GENERATION_MODEL"))
            conf.frame_generation_model = frameGenerationModelFromString(model);
        if (std::getenv("MAKO_LSFG_MODEL"))
            conf.lsfg_model = lsfgModelFromEnvironment();
        if (const char* mode = std::getenv("MAKO_FG_MODE"))
            conf.mako_fg_mode = makoFgModeFromString(mode);
        const char* scaling_method = std::getenv("MAKO_SCALING_METHOD");
        if (scaling_method)
            conf.scaling_method = scalingMethodFromString(scaling_method);
        const char* scaling_factor = std::getenv("MAKO_SCALING_FACTOR");
        if (scaling_factor) conf.scaling_factor = std::stof(scaling_factor);
        const char* scaling_supersampling =
            std::getenv("MAKO_SCALING_SUPERSAMPLING");
        if (scaling_supersampling)
            conf.scaling_supersampling =
                std::string(scaling_supersampling) != "0";
        const char* scaling_sharpness = std::getenv("MAKO_SCALING_SHARPNESS");
        if (scaling_sharpness)
            conf.scaling_sharpness = std::stof(scaling_sharpness);
        const char* scaling_anti_aliasing =
            std::getenv("MAKO_SCALING_ANTI_ALIASING");
        if (scaling_anti_aliasing)
            conf.scaling_anti_aliasing =
                std::string(scaling_anti_aliasing) != "0";
        const char* hdr_quality = std::getenv("MAKO_HDR_QUALITY");
        if (hdr_quality)
            conf.hdr_quality = hdrQualityFromString(hdr_quality);
        const char* frame_generation_refresh_threshold =
            std::getenv("MAKO_FRAME_GENERATION_REFRESH_THRESHOLD");
        if (frame_generation_refresh_threshold) {
            conf.frame_generation_refresh_threshold = static_cast<uint32_t>(
                std::stoul(frame_generation_refresh_threshold)
            );
        }
        if (const char* headroom = std::getenv("MAKO_GPU_HEADROOM_PERCENT")) {
            const std::string_view input(headroom);
            const auto parsed = std::from_chars(input.data(), input.data() + input.size(), conf.gpu_headroom_percent);
            if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size())
                throw ls::error("MAKO_GPU_HEADROOM_PERCENT must be 0, 5, 10, 15 or 20");
        }
        const char* base_fps_cap = std::getenv("MAKO_BASE_FPS_CAP");
        if (base_fps_cap)
            conf.base_fps_cap = static_cast<uint32_t>(std::stoul(base_fps_cap));
        if (const char* partitioned = std::getenv("MAKO_PARTITIONED_REAL_FPS"))
            conf.partitioned_real_fps = static_cast<uint32_t>(std::stoul(partitioned));
        const char* adaptive = std::getenv("MAKO_ADAPTIVE");
        if (adaptive) conf.adaptive = std::string(adaptive) == "1";
        const char* adaptive_auto_base_fps_cap =
            std::getenv("MAKO_ADAPTIVE_AUTO_BASE_FPS_CAP");
        if (adaptive_auto_base_fps_cap) {
            conf.adaptive_auto_base_fps_cap =
                std::string(adaptive_auto_base_fps_cap) != "0";
        }
        const char* adaptive_fractional_real_frame_priority =
            std::getenv("MAKO_ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY");
        if (adaptive_fractional_real_frame_priority) {
            conf.adaptive_fractional_real_frame_priority =
                adaptiveFractionalRealFramePriorityFromString(
                    adaptive_fractional_real_frame_priority
                );
        }
        const char* target_fps = std::getenv("MAKO_TARGET_FPS");
        if (target_fps) conf.target_fps = static_cast<uint32_t>(std::stoul(target_fps));
        const char* adaptive_target_refresh_rate =
            std::getenv("MAKO_ADAPTIVE_TARGET_REFRESH_RATE");
        if (adaptive_target_refresh_rate)
            conf.adaptive_target_refresh_rate =
                std::string(adaptive_target_refresh_rate) != "0";
        const char* adaptive_max_multiplier = std::getenv("MAKO_ADAPTIVE_MAX_MULTIPLIER");
        if (adaptive_max_multiplier)
            conf.adaptive_max_multiplier = static_cast<size_t>(std::stoul(adaptive_max_multiplier));
        const char* adaptive_stable_cadence = std::getenv("MAKO_ADAPTIVE_STABLE_CADENCE");
        if (adaptive_stable_cadence)
            conf.adaptive_stable_cadence = std::string(adaptive_stable_cadence) != "0";
        const char* gamescope_vrr_mode = std::getenv("MAKO_GAMESCOPE_VRR_MODE");
        if (gamescope_vrr_mode) {
            const auto mode = gamescopeVrrModeFromName(gamescope_vrr_mode);
            if (!mode) throw ls::error("unknown Gamescope VRR mode: " +
                std::string(gamescope_vrr_mode));
            conf.gamescope_vrr_mode = *mode;
        }
        const char* dynamic_cadence_recovery =
            std::getenv("MAKO_DYNAMIC_CADENCE_RECOVERY");
        if (dynamic_cadence_recovery) {
            conf.dynamic_cadence_recovery =
                std::string(dynamic_cadence_recovery) != "0";
        }
        const char* dynamic_cadence_probe_interval_seconds =
            std::getenv("MAKO_DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS");
        if (dynamic_cadence_probe_interval_seconds) {
            conf.dynamic_cadence_probe_interval_seconds =
                std::stof(dynamic_cadence_probe_interval_seconds);
        }
        const char* flow_scale = std::getenv("MAKO_FLOW_SCALE");
        if (flow_scale) conf.flow_scale = std::stof(flow_scale);
        const char* ultra_performance = std::getenv("MAKO_ULTRA_PERFORMANCE");
        if (ultra_performance)
            conf.ultra_performance = std::string(ultra_performance) == "1";
        const char* performance = std::getenv("MAKO_PERFORMANCE_MODE");
        if (performance) conf.performance_mode = std::string(performance) == "1";
        const char* pacing = std::getenv("MAKO_PACING");
        if (pacing) conf.pacing = parcingFromString(std::string(pacing));
        if (const char* overlay = std::getenv("MAKO_OVERLAY"))
            conf.overlay = std::string(overlay) == "1";
        if (const char* value = std::getenv("MAKO_OVERLAY_STYLE"))
            conf.overlay_style = overlayStyleFromString(value);
        if (const char* value = std::getenv("MAKO_OVERLAY_BAR_POSITION"))
            conf.overlay_bar_position = overlayBarPositionFromString(value);
        if (const char* position = std::getenv("MAKO_OVERLAY_POSITION"))
            conf.overlay_position = overlayPositionFromString(position);
        if (const char* size = std::getenv("MAKO_OVERLAY_SIZE"))
            conf.overlay_size = overlaySizeFromString(size);
        if (const char* opacity = std::getenv("MAKO_OVERLAY_OPACITY"))
            conf.overlay_opacity = overlayOpacityFromString(opacity);
        if (const char* value = std::getenv("MAKO_FG_CAMERA_INPUT"))
            conf.fg_camera_input = fgCameraInputFromString(value);
        if (const char* value = std::getenv("MAKO_FG_MOVEMENT_INPUT"))
            conf.fg_movement_input = fgMovementInputFromString(value);
        if (const char* value = std::getenv("MAKO_FG_MOTION_BOOST"))
            conf.fg_motion_boost = fgMotionBoostFromString(value);

        validateGameConf(conf);
        if (conf.dynamic_cadence_recovery) {
            conf.adaptive_auto_base_fps_cap = false;
            conf.adaptive_fractional_real_frame_priority =
                AdaptiveFractionalRealFramePriority::Auto;
            conf.base_fps_cap = 0;
            conf.partitioned_real_fps = 0;
            conf.gpu_headroom_percent = 0;
        }
        return conf;
    }
}

ConfigFile::ConfigFile(const std::filesystem::path& path) {
    toml::table table;
    try {
        table = toml::parse_file(path.string());
    } catch (const toml::parse_error& e) {
        throw ls::error("unable to parse configuration", e);
    }

    auto version = table["version"];
    if (!version || !version.is_integer() ||
            *version.as_integer() != ConfigFile::formatVersion) {
        throw ls::error("unsupported configuration version");
    }

    auto global = table["global"];
    this->current_profile = table["current_profile"].value<std::string>();
    if (global && global.is_table()) {
        this->globalConf = parseGlobalConf(*global.as_table());
    }

    auto profiles = table["profile"];
    if (profiles && profiles.is_array_of_tables()) {
        for (const auto& profile : *profiles.as_array()) {
            const auto& base = *profile.as_table();
            auto conf = parseGameConf(base);
            if (base.contains("handheld") || base.contains("docked")) {
                for (const auto* mode : {"handheld", "docked"}) {
                    const auto* settings = base[mode].as_table();
                    if (!settings)
                        throw ls::error("power profiles require handheld and docked tables");
                    auto merged = base;
                    merged.erase("handheld");
                    merged.erase("docked");
                    for (const auto& [key, value] : *settings) {
                        if (key == "name" || key == "active_in" ||
                                key == "handheld" || key == "docked")
                            throw ls::error("power profile identity must remain shared");
                        merged.insert_or_assign(key, value);
                    }
                    conf.power_profiles.push_back(parseGameConf(merged));
                }
            }
            this->profileConfs.push_back(std::move(conf));
        }
    }
}

void ConfigFile::write(const std::filesystem::path& path) const {
    toml::table table;
    table.insert("version", ConfigFile::formatVersion);
    if (this->current_profile)
        table.insert("current_profile", *this->current_profile);

    toml::table global;
    if (this->globalConf.dll)
        global.insert("dll", *this->globalConf.dll);
    global.insert("allow_fp16", this->globalConf.allow_fp16);
    table.insert("global", global);

    toml::array profiles;
    for (const auto& conf : this->profileConfs) {
        auto profile = gameConfTable(conf);
        if (conf.power_profiles.size() == 2) {
            for (size_t index = 0; index < 2; ++index) {
                auto settings = gameConfTable(conf.power_profiles[index]);
                settings.erase("name");
                settings.erase("active_in");
                settings.insert_or_assign("gpu", conf.power_profiles[index].gpu.value_or(""));
                profile.insert(index == 0 ? "handheld" : "docked", settings);
            }
        }

        profiles.push_back(profile);
    }
    table.insert("profile", profiles);

    try {
        std::ostringstream ofs;

        ofs << toml::toml_formatter {
            table,
            toml::v3::format_flags::relaxed_float_precision
        } << '\n';
        detail::writeConfigurationAtomically(path, ofs.str());
    } catch (const std::exception& e) {
        throw ls::error("unable to write configuration file", e);
    }
}

WatchedConfig::WatchedConfig(std::filesystem::path powerRoot)
    : powerSupplyRoot(std::move(powerRoot)), path(findConfigurationFile()) {
    if (std::getenv("MAKO_ENV")) {
        auto& config = this->configFile;
        config.global() = parseGlobalConfFromEnv();
        config.profiles() = { parseGameConfFromEnv() };

        return;
    }

    if (!std::filesystem::exists(this->path))
        ConfigFile::createDefaultConfigFile(this->path);

    this->configFile = ConfigFile(this->path);
    this->last_timestamp = std::filesystem::last_write_time(this->path);
    this->configurePowerMonitoring(true);
}

WatchedConfig::~WatchedConfig() = default;
WatchedConfig::WatchedConfig(WatchedConfig&&) noexcept = default;
WatchedConfig& WatchedConfig::operator=(WatchedConfig&&) noexcept = default;

void WatchedConfig::configurePowerMonitoring(const bool startup) {
    const bool wasEnabled = this->powerProfilesEnabled;
    this->powerProfilesEnabled = std::any_of(
        this->configFile.profiles().begin(), this->configFile.profiles().end(),
        [](const auto& profile) { return !profile.power_profiles.empty(); });
    if (!this->powerProfilesEnabled) return;

    if (!this->powerMonitor) {
        try {
            this->powerMonitor = std::make_unique<detail::PowerSourceMonitor>(
                this->powerSupplyRoot);
        } catch (const std::exception& error) {
            std::cerr << "MAKO Renderer: power source monitor unavailable; "
                         "retaining the last confirmed settings: "
                      << error.what() << '\n';
            return;
        }
        if (startup) this->powerMonitor->waitForInitialSample();
    } else if (!wasEnabled) {
        this->powerMonitor->requestSample();
    }
    if (!wasEnabled)
        this->nextPowerPoll = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    const auto source = this->powerMonitor->sample();
    if (source != PowerSource::Unknown) this->configFile.power_source = source;
}

bool WatchedConfig::updatePowerSource() {
    if (!this->powerProfilesEnabled || !this->powerMonitor) return false;
    const auto now = std::chrono::steady_clock::now();
    if (now >= this->nextPowerPoll) {
        this->nextPowerPoll = now + std::chrono::seconds(2);
        this->powerMonitor->requestSample();
    }
    const auto source = this->powerMonitor->sample();
    if (source == PowerSource::Unknown || source == this->configFile.power_source)
        return false;
    this->configFile.power_source = source;
    return true;
}

bool WatchedConfig::update() {
    if (std::getenv("MAKO_ENV"))
        return false;

    const bool powerChanged = this->updatePowerSource();
    const auto now = std::filesystem::last_write_time(this->path);
    if (now == this->last_timestamp)
        return powerChanged;

    const auto retryNow = std::chrono::steady_clock::now();
    if (this->failed_timestamp && *this->failed_timestamp == now &&
            retryNow < this->next_parse_retry)
        return powerChanged;

    // Advance the observed timestamp only after parsing succeeds. Decky may
    // briefly expose a partially-written TOML file; retaining the old stamp
    // makes the same version retryable instead of silently losing the update.
    ConfigFile new_config;
    try {
        new_config = ConfigFile(this->path);
    } catch (...) {
        this->failed_timestamp = now;
        this->next_parse_retry = retryNow + configurationParseRetryDelay;
        if (powerChanged) return true;
        throw;
    }
    new_config.power_source = this->configFile.power_source;
    this->configFile = std::move(new_config);
    this->last_timestamp = now;
    this->failed_timestamp.reset();
    this->configurePowerMonitoring(false);
    return true;
}

std::filesystem::path ls::findConfigurationFile() {
    // always honor MAKO_CONFIG if set
    const char* envPath = std::getenv("MAKO_CONFIG");
    if (envPath && *envPath != '\0')
        return{envPath};

    // then check the XDG overriden location
    const char* xdgPath = std::getenv("XDG_CONFIG_HOME");
    if (xdgPath && *xdgPath != '\0')
        return std::filesystem::path(xdgPath)
            / "mako-render" / "conf.toml";

    // fallback to typical user home
    const char* homePath = std::getenv("HOME");
    if (homePath && *homePath != '\0')
        return std::filesystem::path(homePath)
            / ".config" / "mako-render" / "conf.toml";

    // finally, use system-wide config
    return "/etc/mako-render/conf.toml";
}

PowerSource ls::detectPowerSource(const std::filesystem::path& root) {
    const auto read = [](const std::filesystem::path& path) {
        std::ifstream stream(path);
        std::string value;
        std::getline(stream, value);
        return value;
    };
    std::error_code error;
    std::filesystem::directory_iterator entries(root, error);
    if (error) return PowerSource::Unknown;
    bool battery = false;
    bool powered = false;
    bool supply = false;
    bool incomplete = false;
    size_t count = 0;
    for (auto end = std::filesystem::directory_iterator{}; entries != end;
            entries.increment(error)) {
        if (error || ++count > 64) return PowerSource::Unknown;
        const auto path = entries->path();
        if (read(path / "scope") == "Device") continue;
        const auto type = read(path / "type");
        if (type == "Battery") {
            if (read(path / "present") != "0") battery = true;
        } else if (type == "Mains" || type == "USB" || type == "USB_C" ||
                type == "USB_PD" || type == "USB_DCP" || type == "USB_CDP" ||
                type == "USB_ACA" || type == "Wireless") {
            supply = true;
            const auto online = read(path / "online");
            if (online == "1") powered = true;
            if (online != "0") incomplete = true;
        } else if (type.empty()) {
            incomplete = true;
        }
    }
    if (error) return PowerSource::Unknown;
    if (powered) return PowerSource::Docked;
    return battery && supply && !incomplete
        ? PowerSource::Handheld : PowerSource::Unknown;
}

GameConf ls::profileForPowerSource(const GameConf& profile, const PowerSource source) {
    auto result = profile.power_profiles.size() == 2 && source != PowerSource::Unknown
        ? profile.power_profiles[source == PowerSource::Handheld ? 0 : 1]
        : profile;
    result.name = profile.name;
    result.active_in = profile.active_in;
    result.power_profiles.clear();
    return result;
}

ls::LsfgModel ls::lsfgModelFromEnvironment() {
    const char* value = std::getenv("MAKO_LSFG_MODEL");
    return value ? lsfgModelFromString(value) : LsfgModel::Lsfg31;
}

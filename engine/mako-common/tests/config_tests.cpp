/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "mako-common/configuration/config.hpp"
#include "mako-common/configuration/detection.hpp"
#include "mako-common/configuration/launch.hpp"
#include "configuration/launcher_exclusions_generated.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <unistd.h>
#include <sys/resource.h>

namespace {
    void expect(const bool condition, const std::string_view message) {
        if (condition)
            return;
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }

    void writeText(const std::filesystem::path& path, const std::string_view text) {
        std::ofstream output(path, std::ios::trunc);
        output << text;
        output.close();
    }

    std::string readText(const std::filesystem::path& path) {
        std::ifstream input(path);
        return {
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>()
        };
    }

    bool sameGameConf(const ls::GameConf& left, const ls::GameConf& right) {
        return left.name == right.name &&
            left.active_in == right.active_in &&
            left.gpu == right.gpu &&
            left.multiplier == right.multiplier &&
            left.frame_generation_provisioned ==
                right.frame_generation_provisioned &&
            left.frame_generation_enabled == right.frame_generation_enabled &&
            left.frame_generation_model == right.frame_generation_model &&
            left.lsfg_model == right.lsfg_model &&
            left.mako_fg_mode == right.mako_fg_mode &&
            left.scaling_enabled == right.scaling_enabled &&
            left.swapchain_image_count_compatibility ==
                right.swapchain_image_count_compatibility &&
            left.extra_swapchain_image == right.extra_swapchain_image &&
            left.mailbox_presentation_compatibility ==
                right.mailbox_presentation_compatibility &&
            left.anti_lag == right.anti_lag &&
            left.scaling_method == right.scaling_method &&
            left.scaling_factor == right.scaling_factor &&
            left.scaling_supersampling == right.scaling_supersampling &&
            left.scaling_sharpness == right.scaling_sharpness &&
            left.scaling_anti_aliasing == right.scaling_anti_aliasing &&
            left.hdr_quality == right.hdr_quality &&
            left.frame_generation_refresh_threshold ==
                right.frame_generation_refresh_threshold &&
            left.base_fps_cap == right.base_fps_cap &&
            left.gpu_headroom_percent == right.gpu_headroom_percent &&
            left.partitioned_real_fps == right.partitioned_real_fps &&
            left.adaptive == right.adaptive &&
            left.adaptive_auto_base_fps_cap ==
                right.adaptive_auto_base_fps_cap &&
            left.adaptive_fractional_real_frame_priority ==
                right.adaptive_fractional_real_frame_priority &&
            left.target_fps == right.target_fps &&
            left.adaptive_target_refresh_rate ==
                right.adaptive_target_refresh_rate &&
            left.adaptive_max_multiplier == right.adaptive_max_multiplier &&
            left.adaptive_stable_cadence == right.adaptive_stable_cadence &&
            left.gamescope_vrr_mode == right.gamescope_vrr_mode &&
            left.dynamic_cadence_recovery == right.dynamic_cadence_recovery &&
            left.dynamic_cadence_probe_interval_seconds ==
                right.dynamic_cadence_probe_interval_seconds &&
            left.ultra_performance == right.ultra_performance &&
            left.flow_scale == right.flow_scale &&
            left.performance_mode == right.performance_mode &&
            left.pacing == right.pacing &&
            left.overlay == right.overlay &&
            left.overlay_style == right.overlay_style &&
            left.overlay_bar_position == right.overlay_bar_position &&
            left.overlay_position == right.overlay_position &&
            left.overlay_size == right.overlay_size &&
            left.overlay_opacity == right.overlay_opacity &&
            left.fg_camera_input == right.fg_camera_input &&
            left.fg_movement_input == right.fg_movement_input &&
            left.power_profiles.size() == right.power_profiles.size() &&
            std::equal(left.power_profiles.begin(), left.power_profiles.end(),
                right.power_profiles.begin(), sameGameConf);
    }

    void testFrameGenerationModel(const std::filesystem::path& directory) {
        const auto modePath = directory / "fg-mode.toml";
        writeText(modePath, "version = 2\n[[profile]]\nname = 'unset'\n");
        expect(ls::ConfigFile(modePath).profiles().front().mako_fg_mode == ls::MakoFgMode::Balanced,
            "Profiles without a saved MAKO FG mode use Balanced");
        writeText(modePath, "version = 2\n[[profile]]\nname = 'saved'\nmako_fg_mode = 'extra-performance'\n");
        ls::ConfigFile modes(modePath);
        expect(modes.profiles().front().mako_fg_mode == ls::MakoFgMode::ExtraPerformance,
            "A saved MAKO FG mode is read");
        modes.write(modePath);
        expect(ls::ConfigFile(modePath).profiles().front().mako_fg_mode == ls::MakoFgMode::ExtraPerformance,
            "A saved MAKO FG mode survives a write");
        writeText(modePath, "version = 2\n[[profile]]\nname = 'invalid'\nmako_fg_mode = 'fast'\n");
        bool rejected = false;
        try { ls::ConfigFile invalid(modePath); } catch (const std::exception&) { rejected = true; }
        expect(rejected, "An unknown MAKO FG mode is rejected");
        for (const auto mode : {ls::MakoFgMode::Quality, ls::MakoFgMode::Balanced,
                ls::MakoFgMode::Performance, ls::MakoFgMode::ExtraPerformance})
            expect(ls::makoFgModeFromName(ls::makoFgModeName(mode)) == mode, "MAKO FG mode names round-trip");
        expect(ls::makoFgMotionPeriod(ls::MakoFgMode::Quality) == 1 &&
                ls::makoFgMotionPeriod(ls::MakoFgMode::Balanced) == 2 &&
                ls::makoFgMotionPeriod(ls::MakoFgMode::Performance) == 3 &&
                ls::makoFgMotionPeriod(ls::MakoFgMode::ExtraPerformance) == 4,
            "MAKO FG modes solve every pair, then one in two, three and four");
        ls::GameConf modeProfile;
        modeProfile.ultra_performance = true;
        expect(ls::effectiveFlowScale(modeProfile) == ls::GameConfDefaults::ultraPerformanceMakoFgFlowScale,
            "Ultra Performance locks MAKO FG at its own Flow Scale");
        modeProfile.mako_fg_mode = ls::MakoFgMode::Quality;
        expect(ls::effectiveMakoFgMode(modeProfile) == ls::MakoFgMode::Performance,
            "Ultra Performance raises lighter modes to Performance");
        modeProfile.mako_fg_mode = ls::MakoFgMode::ExtraPerformance;
        expect(ls::effectiveMakoFgMode(modeProfile) == ls::MakoFgMode::ExtraPerformance,
            "Ultra Performance keeps Extra Performance");
        modeProfile.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
        expect(ls::effectiveFlowScale(modeProfile) == ls::GameConfDefaults::ultraPerformanceFlowScale,
            "Ultra Performance keeps Lossless Scaling at 70%");
        expect(ls::effectiveMakoFgMode(modeProfile) == ls::MakoFgMode::Quality,
            "Lossless Scaling has no MAKO FG mode");

        const auto path = directory / "fg-model.toml";
        ls::ConfigFile config;
        ls::GameConf profile;
        expect(profile.frame_generation_model == ls::FrameGenerationModel::MakoFg,
            "New profiles default to MAKO FG");
        writeText(path, "version = 2\n[[profile]]\nname = 'unset'\n");
        expect(ls::ConfigFile(path).profiles().front().frame_generation_model == ls::FrameGenerationModel::MakoFg,
            "Profiles without a saved model default to MAKO FG");
        writeText(path, "version = 2\n[[profile]]\nname = 'older'\nultra_performance = true\n"
            "[profile.handheld]\nperformance_mode = true\n[profile.docked]\nflow_scale = 0.5\n");
        config = ls::ConfigFile(path);
        const auto& older = config.profiles().front();
        expect(older.frame_generation_model == ls::FrameGenerationModel::MakoFg &&
                older.power_profiles[0].frame_generation_model == ls::FrameGenerationModel::MakoFg &&
                older.power_profiles[1].frame_generation_model == ls::FrameGenerationModel::MakoFg,
            "Older profiles and power settings inherit MAKO FG regardless of saved LSFG tuning");
        config.write(path);
        expect(sameGameConf(older, ls::ConfigFile(path).profiles().front()),
            "Saving an older profile retains the current model default without migration");
        auto handheld = profile;
        handheld.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
        profile.power_profiles = {handheld, profile};
        config.profiles() = {profile};
        config.write(path);
        const ls::ConfigFile loaded(path);
        expect(sameGameConf(profile, loaded.profiles().front()), "Model survives independent profile and power-table roundtrip");
        for (const auto value : {"'unknown'", "true", "3", "''"}) {
            writeText(path, "version = 2\n[[profile]]\nname = 'invalid'\nframe_generation_model = " + std::string(value) + "\n");
            bool rejected = false;
            try { const ls::ConfigFile invalid(path); } catch (const std::exception&) { rejected = true; }
            expect(rejected, "Invalid model choices are rejected");
        }
        expect(profile.lsfg_model == ls::LsfgModel::Lsfg31,
            "Profiles default to LSFG 3.1");
        writeText(path, "version = 2\n[[profile]]\nname = 'early'\nlsfg_model = 'lsfg-4'\n");
        {
            ls::ConfigFile early(path);
            const bool readAsLsfg40 = early.profiles().front().lsfg_model == ls::LsfgModel::Lsfg40;
            early.write(path);
            std::ifstream saved(path);
            const std::string text((std::istreambuf_iterator<char>(saved)), std::istreambuf_iterator<char>());
            expect(readAsLsfg40 && text.find("lsfg-4.0") != std::string::npos &&
                    text.find("'lsfg-4'") == std::string::npos && text.find("\"lsfg-4\"") == std::string::npos,
                "Profiles from tester builds before 5.9.0 read lsfg-4 as LSFG 4.0 and save lsfg-4.0");
        }
        writeText(path, "version = 2\n[[profile]]\nname = 'unset'\nframe_generation_model = 'lossless-scaling'\n");
        expect(ls::ConfigFile(path).profiles().front().lsfg_model == ls::LsfgModel::Lsfg31,
            "Profiles saved before LSFG models existed keep LSFG 3.1");
        {
            auto next = profile;
            next.power_profiles.clear();
            next.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
            next.lsfg_model = ls::LsfgModel::Lsfg40;
            auto docked = next;
            docked.lsfg_model = ls::LsfgModel::Lsfg31;
            next.power_profiles = {next, docked};
            config.profiles() = {next};
            config.write(path);
            const ls::ConfigFile reloaded(path);
            const auto& saved = reloaded.profiles().front();
            expect(sameGameConf(next, saved) &&
                    saved.power_profiles[0].lsfg_model == ls::LsfgModel::Lsfg40 &&
                    saved.power_profiles[1].lsfg_model == ls::LsfgModel::Lsfg31,
                "LSFG model survives independent profile and power-table roundtrip");
        }
        {
            // Test tools select the measured model from the environment.
            ::unsetenv("MAKO_LSFG_MODEL");
            const bool unsetIsLsfg31 = ls::lsfgModelFromEnvironment() == ls::LsfgModel::Lsfg31;
            ::setenv("MAKO_LSFG_MODEL", "lsfg-4.0", 1);
            const bool lsfg40Selected = ls::lsfgModelFromEnvironment() == ls::LsfgModel::Lsfg40;
            ::setenv("MAKO_LSFG_MODEL", "lsfg-5", 1);
            bool unknownRejected = false;
            try { static_cast<void>(ls::lsfgModelFromEnvironment()); } catch (const std::exception&) {
                unknownRejected = true;
            }
            ::unsetenv("MAKO_LSFG_MODEL");
            expect(unsetIsLsfg31 && lsfg40Selected && unknownRejected,
                "MAKO_LSFG_MODEL selects the measured LSFG model and rejects unknown ones");
        }
        for (const auto value : {"'lsfg-5'", "'LSFG 3.1'", "true", "3", "''"}) {
            writeText(path, "version = 2\n[[profile]]\nname = 'invalid'\nlsfg_model = " + std::string(value) + "\n");
            bool rejected = false;
            try { const ls::ConfigFile invalid(path); } catch (const std::exception&) { rejected = true; }
            expect(rejected, "Invalid LSFG model choices are rejected");
        }
        profile.flow_scale = 0.5F;
        profile.performance_mode = true;
        expect(ls::effectiveFlowScale(profile) == 0.5F && !ls::effectivePerformanceMode(profile),
            "MAKO FG uses Flow Scale while ignoring the LSFG-only lighter model");
        profile.ultra_performance = true;
        profile.scaling_enabled = true;
        profile.scaling_method = ls::ScalingMethod::Native;
        expect(ls::effectiveFlowScale(profile) == 0.6F && !ls::effectivePerformanceMode(profile) &&
                ls::effectiveScalingMethod(profile) == ls::ScalingMethod::Mako,
            "Ultra Performance applies its Flow Scale and MAKO Scaler to MAKO FG");
        profile.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
        expect(ls::effectiveFlowScale(profile) == 0.7F && ls::effectivePerformanceMode(profile) &&
                ls::effectiveScalingMethod(profile) == ls::ScalingMethod::Mako,
            "Ultra Performance also selects LSFG Performance for Lossless Scaling");
    }

    void testMakoFgResolutionFlowScale() {
        const auto near = [](const float actual, const double expected) {
            return std::abs(static_cast<double>(actual) - expected) < 1e-5;
        };
        // 1440p and smaller frames keep the selected value exactly.
        constexpr std::array<std::pair<uint32_t, uint32_t>, 4> small{{
            {1280, 800}, {1920, 1080}, {2560, 1440}, {1600, 2304}}};
        for (const auto& [width, height] : small) {
            for (const float flow : {0.25F, 0.6F, 0.8F, 1.0F})
                expect(ls::makoFgResolutionFlowScale(flow, width, height) == flow,
                    "Frames up to 2560×1440 pixels keep their Flow Scale");
        }
        // Larger frames get the motion grid the setting gives at 1440p.
        expect(near(ls::makoFgResolutionFlowScale(0.8F, 3840, 2160), 0.8 * 2.0 / 3.0) &&
                near(ls::makoFgResolutionFlowScale(1.0F, 3840, 2160), 2.0 / 3.0) &&
                near(ls::makoFgResolutionFlowScale(1.0F, 7680, 4320), 1.0 / 3.0) &&
                near(ls::makoFgResolutionFlowScale(1.0F, 3440, 1440), std::sqrt(2560.0 / 3440.0)),
            "4K, 8K and ultrawide frames scale Flow Scale by the square root of the pixel ratio");
        expect(ls::makoFgResolutionFlowScale(0.3F, 3840, 2160) == ls::GameConfLimits::minimumFlowScale &&
                ls::makoFgResolutionFlowScale(0.25F, 7680, 4320) == ls::GameConfLimits::minimumFlowScale,
            "The resolution rule never goes below the supported Flow Scale floor");

        ls::GameConf profile;
        profile.frame_generation_model = ls::FrameGenerationModel::MakoFg;
        profile.flow_scale = 0.8F;
        expect(near(ls::appliedFlowScale(profile, 3840, 2160), 0.8 * 2.0 / 3.0) &&
                ls::appliedFlowScale(profile, 2560, 1440) == 0.8F,
            "MAKO FG opens 4K contexts at the 1440p-equivalent Flow Scale");
        profile.ultra_performance = true;
        expect(near(ls::appliedFlowScale(profile, 3840, 2160), 0.6 * 2.0 / 3.0),
            "The rule applies after Ultra Performance's MAKO FG Flow Scale");
        profile.ultra_performance = false;
        profile.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
        expect(ls::appliedFlowScale(profile, 3840, 2160) == 0.8F,
            "Lossless Scaling keeps the profile Flow Scale at every resolution");
    }

    void testFgInputMapping(const std::filesystem::path& directory) {
        const auto path = directory / "fg-input.toml";
        const ls::GameConf defaults;
        expect(defaults.fg_camera_input == ls::FgCameraInput::Off &&
                defaults.fg_movement_input == ls::FgMovementInput::Off &&
                defaults.fg_motion_boost == ls::FgMotionBoost::Off,
            "MAKO FG input mapping defaults off");
        writeText(path, "version = 2\n[[profile]]\nname = 'unset'\n");
        const auto unset = ls::ConfigFile(path).profiles().front();
        expect(unset.fg_camera_input == ls::FgCameraInput::Off &&
                unset.fg_movement_input == ls::FgMovementInput::Off &&
                unset.fg_motion_boost == ls::FgMotionBoost::Off,
            "Profiles without input mapping read no input");
        writeText(path, "version = 2\n[[profile]]\nname = 'mapped'\n"
            "fg_camera_input = 'mouse'\nfg_movement_input = 'wasd'\n");
        ls::ConfigFile saved(path);
        expect(saved.profiles().front().fg_camera_input == ls::FgCameraInput::Mouse &&
                saved.profiles().front().fg_movement_input == ls::FgMovementInput::Wasd,
            "A saved camera and movement mapping is read");
        saved.profiles().front().fg_camera_input = ls::FgCameraInput::RightStick;
        saved.profiles().front().fg_movement_input = ls::FgMovementInput::LeftStick;
        saved.profiles().front().fg_motion_boost = ls::FgMotionBoost::Extreme;
        saved.write(path);
        const auto rewritten = ls::ConfigFile(path).profiles().front();
        expect(rewritten.fg_camera_input == ls::FgCameraInput::RightStick &&
                rewritten.fg_movement_input == ls::FgMovementInput::LeftStick &&
                rewritten.fg_motion_boost == ls::FgMotionBoost::Extreme,
            "Input mapping survives a write");
        for (const auto camera : {ls::FgCameraInput::Off, ls::FgCameraInput::RightStick,
                ls::FgCameraInput::LeftStick, ls::FgCameraInput::Mouse})
            expect(ls::fgCameraInputFromName(ls::fgCameraInputName(camera)) == camera,
                "Camera input names round-trip");
        for (const auto movement : {ls::FgMovementInput::Off, ls::FgMovementInput::LeftStick,
                ls::FgMovementInput::RightStick, ls::FgMovementInput::Wasd, ls::FgMovementInput::Arrows})
            expect(ls::fgMovementInputFromName(ls::fgMovementInputName(movement)) == movement,
                "Movement input names round-trip");
        expect(ls::fgMotionBoostFromName("mild") == ls::FgMotionBoost::Medium &&
                std::string_view(ls::fgMotionBoostName(ls::FgMotionBoost::Medium)) == "medium",
            "Legacy Motion Boost level one loads as Medium");
        for (const auto boost : {ls::FgMotionBoost::Off, ls::FgMotionBoost::Medium,
                ls::FgMotionBoost::Strong, ls::FgMotionBoost::Extreme})
            expect(ls::fgMotionBoostFromName(ls::fgMotionBoostName(boost)) == boost, "Motion Boost names round-trip");
        for (const auto* invalid : {"fg_camera_input = 'gyro'\n", "fg_camera_input = 1\n",
                "fg_movement_input = 'joystick'\n", "fg_movement_input = true\n",
                "fg_motion_boost = 1\n", "fg_motion_boost = 'ultra'\n"}) {
            writeText(path, "version = 2\n[[profile]]\nname = 'invalid'\n" + std::string(invalid));
            bool rejected = false;
            try { const ls::ConfigFile rejectedConfig(path); } catch (const std::exception&) { rejected = true; }
            expect(rejected, "Malformed input mapping keys are rejected");
        }
        setenv("MAKO_ENV", "1", 1);
        setenv("MAKO_FG_CAMERA_INPUT", "left-stick", 1);
        setenv("MAKO_FG_MOVEMENT_INPUT", "arrows", 1);
        setenv("MAKO_FG_MOTION_BOOST", "strong", 1);
        const auto environment = ls::WatchedConfig{}.get().profiles().front();
        expect(environment.fg_camera_input == ls::FgCameraInput::LeftStick &&
                environment.fg_movement_input == ls::FgMovementInput::Arrows &&
                environment.fg_motion_boost == ls::FgMotionBoost::Strong,
            "Environment-only mode supports input mapping");
        setenv("MAKO_FG_CAMERA_INPUT", "trackball", 1);
        bool rejected = false;
        try { const ls::WatchedConfig invalid; } catch (const std::exception&) { rejected = true; }
        expect(rejected, "An unknown environment camera input is rejected");
        unsetenv("MAKO_FG_CAMERA_INPUT");
        unsetenv("MAKO_FG_MOVEMENT_INPUT");
        unsetenv("MAKO_FG_MOTION_BOOST");
        unsetenv("MAKO_ENV");
    }

    void testRetiredMakoFgCameraViewKey(const std::filesystem::path& directory) {
        // Camera View was removed. Profiles saved with it, including power profiles and values the old parser would
        // reject, keep loading with their mapped controls, and the next canonical write drops the key.
        const auto path = directory / "retired-fg-camera-view.toml";
        writeText(path, "version = 2\n[[profile]]\nname = 'mapped'\nmultiplier = 3\n"
            "fg_camera_input = 'mouse'\nfg_movement_input = 'wasd'\nfg_camera_view = 'first-person'\n"
            "[[profile]]\nname = 'power'\nfg_camera_view = 3\n"
            "[profile.handheld]\nmultiplier = 2\nfg_camera_view = true\n"
            "[profile.docked]\nmultiplier = 4\nfg_camera_view = 'top-down'\n");
        ls::ConfigFile saved(path);
        const auto& profiles = saved.profiles();
        expect(profiles.size() == 2 && profiles[0].name == "mapped" && profiles[0].multiplier == 3 &&
                profiles[0].fg_camera_input == ls::FgCameraInput::Mouse &&
                profiles[0].fg_movement_input == ls::FgMovementInput::Wasd &&
                profiles[1].name == "power" && profiles[1].power_profiles.size() == 2 &&
                profiles[1].power_profiles[0].multiplier == 2 && profiles[1].power_profiles[1].multiplier == 4,
            "Profiles with the retired MAKO FG camera view key still load");
        saved.write(path);
        const auto rewritten = readText(path);
        expect(rewritten.find("fg_camera_view") == std::string::npos,
            "The next write drops the retired MAKO FG camera view key");
        const auto reloaded = ls::ConfigFile(path).profiles();
        expect(reloaded.size() == 2 && reloaded[0].fg_camera_input == ls::FgCameraInput::Mouse &&
                reloaded[0].fg_movement_input == ls::FgMovementInput::Wasd,
            "The rewritten profiles load with their mapped controls");
        setenv("MAKO_ENV", "1", 1);
        setenv("MAKO_FG_CAMERA_VIEW", "top-down", 1);
        bool loaded = true;
        try { const ls::WatchedConfig watched; } catch (const std::exception&) { loaded = false; }
        expect(loaded, "The retired camera view environment variable is ignored");
        unsetenv("MAKO_FG_CAMERA_VIEW");
        unsetenv("MAKO_ENV");
    }

    void testOverlay(const std::filesystem::path& directory) {
        const auto path = directory / "overlay.toml";
        const ls::GameConf defaults;
        expect(!defaults.overlay && defaults.overlay_position == ls::OverlayPosition::TopLeft &&
                defaults.overlay_size == ls::OverlaySize::Medium && defaults.overlay_opacity == 100,
            "The MAKO Overlay defaults off, medium and opaque, in the top-left corner");
        writeText(path, "version = 2\n[[profile]]\nname = 'unset'\n");
        const auto unset = ls::ConfigFile(path).profiles().front();
        expect(unset.overlay_style == ls::OverlayStyle::Rectangle &&
                unset.overlay_bar_position == ls::OverlayBarPosition::Top,
            "Older profiles keep their rectangle and default to the top edge for a bar");
        expect(!unset.overlay && unset.overlay_position == ls::OverlayPosition::TopLeft &&
                unset.overlay_size == ls::OverlaySize::Medium && unset.overlay_opacity == 100,
            "Profiles without overlay keys keep the overlay off, medium and opaque");
        writeText(path, "version = 2\n[[profile]]\nname = 'saved'\noverlay = true\n"
            "overlay_style = 'bar'\noverlay_bar_position = 'bottom'\n"
            "overlay_position = 'top-center'\noverlay_size = 'small'\noverlay_opacity = 40\n");
        ls::ConfigFile saved(path);
        expect(saved.profiles().front().overlay &&
                saved.profiles().front().overlay_position == ls::OverlayPosition::TopCenter &&
                saved.profiles().front().overlay_size == ls::OverlaySize::Small &&
                saved.profiles().front().overlay_opacity == 40,
            "A saved overlay, position, size and opacity are read");
        saved.write(path);
        const auto rewritten = ls::ConfigFile(path).profiles().front();
        expect(rewritten.overlay_style == ls::OverlayStyle::Bar &&
                rewritten.overlay_bar_position == ls::OverlayBarPosition::Bottom,
            "Style and bar edge survive a write independently of the rectangle position");
        expect(rewritten.overlay && rewritten.overlay_position == ls::OverlayPosition::TopCenter &&
                rewritten.overlay_size == ls::OverlaySize::Small && rewritten.overlay_opacity == 40,
            "The overlay, its position, size and opacity survive a write");
        saved.profiles().front().overlay_style = ls::OverlayStyle::FpsOnly;
        saved.write(path);
        const auto counter = ls::ConfigFile(path).profiles().front();
        expect(counter.overlay_style == ls::OverlayStyle::FpsOnly && counter.overlay_position == rewritten.overlay_position &&
                counter.overlay_size == rewritten.overlay_size && counter.overlay_opacity == rewritten.overlay_opacity,
            "FPS only round-trips with the rectangle position, size and opacity");
        for (const auto* invalid : {"overlay_position = 'centre'\n", "overlay_position = 2\n",
                "overlay_position = 'middle'\n", "overlay_style = 'wide'\n", "overlay_style = 2\n",
                "overlay_bar_position = 'center'\n", "overlay_bar_position = false\n",
                "overlay = 'yes'\n", "overlay_size = 'huge'\n", "overlay_size = 1\n",
                "overlay_opacity = 9\n", "overlay_opacity = 101\n", "overlay_opacity = 50.5\n",
                "overlay_opacity = '50'\n"}) {
            writeText(path, "version = 2\n[[profile]]\nname = 'invalid'\n" + std::string(invalid));
            bool rejected = false;
            try { const ls::ConfigFile rejectedConfig(path); } catch (const std::exception&) { rejected = true; }
            expect(rejected, "Malformed overlay keys are rejected");
        }
        for (const auto opacity : {10, 100}) {
            writeText(path, "version = 2\n[[profile]]\nname = 'edge'\noverlay_opacity = " +
                std::to_string(opacity) + "\n");
            expect(ls::ConfigFile(path).profiles().front().overlay_opacity == static_cast<uint32_t>(opacity),
                "Overlay opacity accepts its 10% and 100% limits");
        }
        for (const auto position : {ls::OverlayPosition::TopLeft, ls::OverlayPosition::TopCenter,
                ls::OverlayPosition::TopRight, ls::OverlayPosition::Center,
                ls::OverlayPosition::BottomLeft, ls::OverlayPosition::BottomCenter,
                ls::OverlayPosition::BottomRight})
            expect(ls::overlayPositionFromName(ls::overlayPositionName(position)) == position,
                "Overlay position names round-trip");
        for (const auto size : {ls::OverlaySize::Small, ls::OverlaySize::Medium, ls::OverlaySize::Large})
            expect(ls::overlaySizeFromName(ls::overlaySizeName(size)) == size,
                "Overlay size names round-trip");
        setenv("MAKO_ENV", "1", 1);
        setenv("MAKO_OVERLAY", "1", 1);
        setenv("MAKO_OVERLAY_STYLE", "bar", 1);
        setenv("MAKO_OVERLAY_BAR_POSITION", "bottom", 1);
        setenv("MAKO_OVERLAY_POSITION", "top-right", 1);
        setenv("MAKO_OVERLAY_SIZE", "medium", 1);
        setenv("MAKO_OVERLAY_OPACITY", "35", 1);
        const auto environment = ls::WatchedConfig{}.get().profiles().front();
        expect(environment.overlay_style == ls::OverlayStyle::Bar &&
                environment.overlay_bar_position == ls::OverlayBarPosition::Bottom,
            "Environment-only mode selects the horizontal bar and its edge");
        expect(environment.overlay && environment.overlay_position == ls::OverlayPosition::TopRight &&
                environment.overlay_size == ls::OverlaySize::Medium && environment.overlay_opacity == 35,
            "Environment-only mode supports the overlay, its position, size and opacity");
        for (const auto* invalid : {"5", "35%", "", "opaque"}) {
            setenv("MAKO_OVERLAY_OPACITY", invalid, 1);
            bool rejectedOpacity = false;
            try { const ls::WatchedConfig invalidConfig; } catch (const std::exception&) { rejectedOpacity = true; }
            expect(rejectedOpacity, "An invalid environment overlay opacity is rejected");
        }
        unsetenv("MAKO_OVERLAY_OPACITY");
        setenv("MAKO_OVERLAY_SIZE", "giant", 1);
        bool rejectedSize = false;
        try { const ls::WatchedConfig invalid; } catch (const std::exception&) { rejectedSize = true; }
        expect(rejectedSize, "An unknown environment overlay size is rejected");
        unsetenv("MAKO_OVERLAY_SIZE");
        setenv("MAKO_OVERLAY_POSITION", "middle", 1);
        bool rejected = false;
        try { const ls::WatchedConfig invalid; } catch (const std::exception&) { rejected = true; }
        expect(rejected, "An unknown environment overlay position is rejected");
        unsetenv("MAKO_OVERLAY_POSITION");
        unsetenv("MAKO_OVERLAY_STYLE");
        unsetenv("MAKO_OVERLAY_BAR_POSITION");
        unsetenv("MAKO_OVERLAY");
        unsetenv("MAKO_ENV");
    }

    void testGpuHeadroom(const std::filesystem::path& directory) {
        const auto path = directory / "headroom.toml";
        for (const auto reserve : ls::GameConfLimits::gpuHeadroomPercentPresets) {
            ls::ConfigFile config;
            ls::GameConf profile;
            profile.name = "headroom";
            profile.gpu_headroom_percent = reserve;
            auto handheld = profile;
            handheld.name = "handheld";
            handheld.gpu_headroom_percent = 20;
            auto docked = profile;
            docked.name = "docked";
            docked.gpu_headroom_percent = 5;
            profile.power_profiles = {handheld, docked};
            config.profiles() = {profile};
            config.write(path);
            const ls::ConfigFile loaded(path);
            expect(loaded.profiles().size() == 1 &&
                    loaded.profiles().front().gpu_headroom_percent == reserve &&
                    loaded.profiles().front().power_profiles.size() == 2 &&
                    loaded.profiles().front().power_profiles.front().gpu_headroom_percent == 20 &&
                    loaded.profiles().front().power_profiles.back().gpu_headroom_percent == 5,
                "Headroom survives profile and power-profile persistence");
        }
        for (const auto value : {"-5", "21", "7", "5.5", "true", "'10'", "4294967306"}) {
            writeText(path, "version = 2\n[[profile]]\nname = 'invalid'\ngpu_headroom_percent = " + std::string(value) + "\n");
            bool rejected = false;
            try { const ls::ConfigFile invalid(path); } catch (const std::exception&) { rejected = true; }
            expect(rejected, "Invalid TOML headroom must not silently enable a different reserve");
        }
        setenv("MAKO_ENV", "1", 1);
        setenv("MAKO_GPU_HEADROOM_PERCENT", "15", 1);
        expect(ls::WatchedConfig{}.get().profiles().front().gpu_headroom_percent == 15,
            "Environment supports GPU Headroom");
        setenv("MAKO_DYNAMIC_CADENCE_RECOVERY", "1", 1);
        expect(ls::WatchedConfig{}.get().profiles().front().gpu_headroom_percent == 0,
            "Dynamic Cadence Recovery remains exclusive with headroom");
        unsetenv("MAKO_DYNAMIC_CADENCE_RECOVERY");
        for (const auto value : {"-5", "7", "5.5", "10junk", "4294967306"}) {
            setenv("MAKO_GPU_HEADROOM_PERCENT", value, 1);
            bool rejected = false;
            try { const ls::WatchedConfig invalid; } catch (const std::exception&) { rejected = true; }
            expect(rejected, "Malformed or overflowing environment reserve is rejected");
        }
        unsetenv("MAKO_GPU_HEADROOM_PERCENT");
        unsetenv("MAKO_ENV");
    }

    void testOptionalLosslessScaling(const std::filesystem::path& directory) {
        const auto dll = directory / "removed-Lossless.dll";
        const auto path = directory / "optional-lossless.toml";
        ls::ConfigFile fixture;
        fixture.global().dll = dll.string();
        ls::GameConf game;
        game.name = "open-scaling";
        game.active_in = {"Game.exe"};
        game.frame_generation_provisioned = false;
        game.scaling_enabled = true;
        game.scaling_method = ls::ScalingMethod::Mako;
        fixture.profiles() = {game};
        fixture.current_profile = game.name;
        fixture.write(path);
        for (const bool installed : {false, true, false}) {
            if (installed) writeText(dll, "synthetic input");
            else std::filesystem::remove(dll);
            ls::ConfigFile parsed(path);
            expect(parsed.current_profile == game.name,
                "The editor selection must survive native configuration round trips");
            expect(parsed.global().dll == dll.string() && sameGameConf(parsed.profiles().front(), game),
                "DLL removal must not invalidate or reset open-scaling profiles");
            parsed.write(path);
        }
        ls::Identification identity;
        identity.override = game.name;
        expect(ls::findProfile(ls::ConfigFile(path), identity).has_value(),
            "A missing DLL must not prevent native profile matching");
        setenv("MAKO_ENV", "1", 1);
        setenv("MAKO_DLL_PATH", dll.c_str(), 1);
        setenv("MAKO_FRAME_GENERATION_PROVISIONED", "0", 1);
        setenv("MAKO_SCALING_ENABLED", "1", 1);
        setenv("MAKO_SCALING_METHOD", "mako", 1);
        const ls::WatchedConfig environment;
        expect(environment.get().global().dll == dll.string() &&
                environment.get().profiles().front().scaling_method == ls::ScalingMethod::Mako,
            "A missing environment DLL must not block open scaling");
        unsetenv("MAKO_ENV");
        unsetenv("MAKO_DLL_PATH");
        unsetenv("MAKO_FRAME_GENERATION_PROVISIONED");
        unsetenv("MAKO_SCALING_ENABLED");
        unsetenv("MAKO_SCALING_METHOD");
    }

    void testPowerProfiles(const std::filesystem::path& directory) {
        const auto root = directory / "power_supply";
        std::filesystem::create_directories(root / "AC");
        writeText(root / "AC/type", "USB_C\n");
        writeText(root / "AC/online", "0\n");
        expect(ls::detectPowerSource(root) == ls::PowerSource::Unknown,
            "An offline supply without a system battery must be unknown");
        std::filesystem::create_directories(root / "BAT");
        writeText(root / "BAT/type", "Battery\n");
        writeText(root / "BAT/status", "Full\n");
        expect(ls::detectPowerSource(root) == ls::PowerSource::Handheld,
            "A full battery must not imply AC power");
        writeText(root / "BAT/scope", "Device\n");
        expect(ls::detectPowerSource(root) == ls::PowerSource::Unknown,
            "Peripheral batteries must not select Handheld");
        writeText(root / "BAT/scope", "System\n");
        const auto path = directory / "power.toml";
        writeText(path, R"(version = 2
[global]
allow_fp16 = false
[[profile]]
name = "game"
active_in = "Game.exe"
gpu = "Other GPU"
adaptive = true
target_fps = 90
[profile.handheld]
target_fps = 60
adaptive_target_refresh_rate = true
gpu = ""
[profile.docked]
target_fps = 144
)");
        ls::ConfigFile parsed(path);
        expect(parsed.profiles().front().power_profiles.size() == 2,
            "Both native power tables must be parsed");
        parsed.write(path);
        const ls::ConfigFile roundTrip(path);
        expect(roundTrip.profiles().front().power_profiles[0].adaptive &&
                roundTrip.profiles().front().power_profiles[0]
                    .adaptive_target_refresh_rate &&
                !roundTrip.profiles().front().adaptive_target_refresh_rate &&
                !roundTrip.profiles().front().power_profiles[1]
                    .adaptive_target_refresh_rate &&
                !roundTrip.profiles().front().power_profiles[0].gpu &&
                roundTrip.profiles().front().power_profiles[1].target_fps == 144,
            "Sparse power settings must inherit and round-trip, including cleared GPUs");
        ls::Identification identity;
        identity.override = "game";
        for (const auto source : {ls::PowerSource::Unknown, ls::PowerSource::Handheld, ls::PowerSource::Docked}) {
            parsed.power_source = source;
            const auto selected = ls::findProfile(parsed, identity);
            expect(selected && selected->second.target_fps ==
                    (source == ls::PowerSource::Unknown ? 90U : source == ls::PowerSource::Handheld ? 60U : 144U) &&
                    selected->second.name == "game" && selected->second.active_in.front() == "Game.exe" &&
                    selected->second.power_profiles.empty(),
                "Explicit profile selection must resolve power without changing identity");
        }
        setenv("MAKO_CONFIG", path.c_str(), 1);
        ls::WatchedConfig watched(root);
        expect(watched.get().power_source == ls::PowerSource::Handheld,
            "The startup watcher must select battery settings");
        const auto timestamp = std::filesystem::last_write_time(path);
        writeText(root / "AC/online", "1\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(2050));
        bool changed = watched.update();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (watched.get().power_source != ls::PowerSource::Docked &&
                std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            changed = watched.update() || changed;
        }
        expect(changed && watched.get().power_source == ls::PowerSource::Docked &&
                std::filesystem::last_write_time(path) == timestamp,
            "A power transition must reload selection without rewriting TOML");
        writeText(root / "AC/online", "unknown\n");
        std::this_thread::sleep_for(std::chrono::milliseconds(2050));
        expect(!watched.update() && watched.get().power_source == ls::PowerSource::Docked,
            "Transient power read failures must retain the confirmed runtime source");
        for (const auto invalid : {"[profile.handheld]\ntarget_fps = 60\n",
                "[profile.handheld]\nname = 'other'\n[profile.docked]\n",
                "[profile.handheld]\ntarget_fps = 0\n[profile.docked]\n"}) {
            writeText(path, std::string("version = 2\n[[profile]]\nname = 'game'\n") + invalid);
            bool rejected = false;
            try { static_cast<void>(ls::ConfigFile(path)); }
            catch (const std::exception&) { rejected = true; }
            expect(rejected, "Invalid power profiles must be rejected");
        }
    }

    constexpr std::string_view validConfiguration = R"(version = 2
[global]
allow_fp16 = true
removed_global_option = "inert"

[[profile]]
name = "test"
active_in = "game"
removed_profile_option = true
adaptive = false
frame_generation_model = "lossless-scaling"
frame_generation_provisioned = false
scaling_enabled = true
swapchain_image_count_compatibility = true
extra_swapchain_image = true
mailbox_presentation_compatibility = true
anti_lag = true
scaling_method = "ls1"
scaling_factor = 1.75
scaling_supersampling = true
scaling_sharpness = 0.6
scaling_anti_aliasing = true
frame_generation_refresh_threshold = 60
base_fps_cap = 60
partitioned_real_fps = 50
adaptive_auto_base_fps_cap = true
adaptive_fractional_real_frame_priority = "high"
target_fps = 144
adaptive_target_refresh_rate = true
adaptive_max_multiplier = 4
dynamic_cadence_recovery = true
dynamic_cadence_probe_interval_seconds = 0.1
ultra_performance = true
flow_scale = 0.95
performance_mode = false
)";
}

int main() {
    const ls::GameConf defaults;
    expect(defaults.hdr_quality == ls::HdrQuality::Performance,
        "Reduced HDR precision must default on for profiles without an explicit choice");
    expect(defaults.multiplier == ls::GameConfDefaults::multiplier &&
            defaults.frame_generation_provisioned ==
                ls::GameConfDefaults::frameGenerationProvisioned &&
            defaults.frame_generation_enabled ==
                ls::GameConfDefaults::frameGenerationEnabled &&
            defaults.scaling_enabled ==
                ls::GameConfDefaults::scalingEnabled &&
            defaults.swapchain_image_count_compatibility ==
                ls::GameConfDefaults::swapchainImageCountCompatibility &&
            !defaults.extra_swapchain_image &&
            defaults.mailbox_presentation_compatibility ==
                ls::GameConfDefaults::mailboxPresentationCompatibility &&
            defaults.anti_lag == ls::GameConfDefaults::antiLag &&
            !defaults.anti_lag &&
            defaults.scaling_method ==
                ls::GameConfDefaults::scalingMethod &&
            defaults.scaling_factor == ls::GameConfDefaults::scalingFactor &&
            defaults.scaling_supersampling ==
                ls::GameConfDefaults::scalingSupersampling &&
            defaults.scaling_sharpness ==
                ls::GameConfDefaults::scalingSharpness &&
            defaults.scaling_anti_aliasing ==
                ls::GameConfDefaults::scalingAntiAliasing &&
            !defaults.scaling_anti_aliasing &&
            defaults.frame_generation_refresh_threshold ==
                ls::GameConfDefaults::frameGenerationRefreshThreshold &&
            defaults.base_fps_cap == ls::GameConfDefaults::baseFpsCap &&
            defaults.partitioned_real_fps == ls::GameConfDefaults::partitionedRealFps &&
            defaults.adaptive == ls::GameConfDefaults::adaptive &&
            defaults.adaptive_auto_base_fps_cap ==
                ls::GameConfDefaults::adaptiveAutoBaseFpsCap &&
            defaults.adaptive_fractional_real_frame_priority ==
                ls::GameConfDefaults::adaptiveFractionalRealFramePriority &&
            defaults.target_fps == ls::GameConfDefaults::targetFps &&
            !defaults.adaptive_target_refresh_rate &&
            defaults.adaptive_max_multiplier ==
                ls::GameConfDefaults::adaptiveMaxMultiplier &&
            defaults.adaptive_stable_cadence ==
                ls::GameConfDefaults::adaptiveStableCadence &&
            defaults.gamescope_vrr_mode ==
                ls::GameConfDefaults::gamescopeVrrMode &&
            defaults.dynamic_cadence_recovery ==
                ls::GameConfDefaults::dynamicCadenceRecovery &&
            defaults.dynamic_cadence_probe_interval_seconds ==
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds &&
            defaults.ultra_performance ==
                ls::GameConfDefaults::ultraPerformance &&
            defaults.flow_scale == ls::GameConfDefaults::flowScale &&
            defaults.performance_mode ==
                ls::GameConfDefaults::performanceMode &&
            defaults.pacing == ls::GameConfDefaults::pacing,
        "GameConf must use the Renderer profile defaults");
    expect(defaults.scaling_method == ls::ScalingMethod::Mako,
        "MAKO Scaler must be the default spatial scaling method");
    expect(ls::GameConfDefaults::flowScale == 0.8F,
        "standalone Renderer and MAKO Decky must share the 80% Flow Scale default");
    expect(ls::GameConfDefaults::adaptiveStableCadence,
        "Smooth Cadence must default to on for new standalone Renderer profiles");
    expect(ls::scalingMethodFromName("native") ==
                ls::ScalingMethod::Native &&
            std::string_view(ls::scalingMethodName(
                ls::ScalingMethod::Native)) == "native" &&
            !ls::licensedScalingModelRequested(ls::ScalingMethod::Native) &&
            ls::licensedScalingModelRequested(ls::ScalingMethod::Ls1) &&
            ls::licensedScalingModelRequested(
                ls::ScalingMethod::Ls1Performance),
        "Native and licensed scaling method identities must remain explicit");
    auto nativeEngine = defaults;
    nativeEngine.scaling_enabled = true;
    nativeEngine.scaling_method = ls::ScalingMethod::Native;
    expect(ls::spatialScalingRequested(nativeEngine),
        "Native must retain the model-free reconstruction lane for live switching");
    nativeEngine.scaling_factor = 1.0F;
    expect(!ls::spatialScalingMayActivate(nativeEngine),
        "An enabled 1.0 scaler must remain spatially inactive");
    nativeEngine.scaling_factor = 1.5F;
    expect(ls::spatialScalingMayActivate(nativeEngine),
        "An enabled scaler above 1.0 must retain activation provisioning");
    nativeEngine.scaling_method = ls::ScalingMethod::Mako;
    expect(ls::spatialScalingRequested(nativeEngine),
        "A selected scaler must activate when the engine is enabled");
    expect(ls::effectiveScalingMethod(nativeEngine) ==
            ls::ScalingMethod::Mako,
        "An ordinary scaling profile must retain its selected method");
    nativeEngine.frame_generation_model = ls::FrameGenerationModel::LosslessScaling;
    nativeEngine.scaling_method = ls::ScalingMethod::Ls1;
    nativeEngine.ultra_performance = true;
    expect(ls::effectiveScalingMethod(nativeEngine) ==
            ls::ScalingMethod::Mako,
        "Ultra Performance must select MAKO Scaler for an enabled engine");
    nativeEngine.scaling_enabled = false;
    expect(ls::effectiveScalingMethod(nativeEngine) ==
            ls::ScalingMethod::Ls1,
        "Ultra Performance must not activate or overwrite a disabled scaler");

    const auto directory = std::filesystem::temp_directory_path() /
        ("mako-config-test-" + std::to_string(static_cast<long long>(::getpid())));
    std::filesystem::create_directories(directory);

    unsetenv("MAKO_ENV");
    testFrameGenerationModel(directory);
    testMakoFgResolutionFlowScale();
    testGpuHeadroom(directory);
    testOverlay(directory);
    testFgInputMapping(directory);
    testRetiredMakoFgCameraViewKey(directory);
    testOptionalLosslessScaling(directory);
    testPowerProfiles(directory);

    const auto defaultPath = directory / "default.toml";
    ls::ConfigFile::createDefaultConfigFile(defaultPath);
    const ls::ConfigFile generatedDefaults(defaultPath);
    const ls::ConfigFile inMemoryDefaults;
    expect(ls::GlobalConf{}.allow_fp16 &&
            generatedDefaults.global().allow_fp16 &&
            inMemoryDefaults.global().allow_fp16,
        "Renderer defaults must allow FP16 on supported hardware");
    expect(generatedDefaults.global().dll == inMemoryDefaults.global().dll &&
            generatedDefaults.global().allow_fp16 ==
                inMemoryDefaults.global().allow_fp16 &&
            std::ranges::equal(
                generatedDefaults.profiles(), inMemoryDefaults.profiles(),
                sameGameConf
            ),
        "The documented default TOML and in-memory examples must stay equivalent");

    const auto precisionPath = directory / "precision.toml";
    writeText(precisionPath, "version = 2\n[[profile]]\nname = 'hdr'\n");
    expect(ls::ConfigFile(precisionPath).profiles().front().hdr_quality == ls::HdrQuality::Performance,
        "Profiles without an HDR quality choice must default to Performance");
    expect(!ls::hdrCompactBuffers(ls::HdrQuality::Quality) &&
            !ls::hdrApproximateGeneration(ls::HdrQuality::Quality) &&
            ls::hdrCompactBuffers(ls::HdrQuality::Balanced) &&
            !ls::hdrApproximateGeneration(ls::HdrQuality::Balanced) &&
            ls::hdrCompactBuffers(ls::HdrQuality::Performance) &&
            ls::hdrApproximateGeneration(ls::HdrQuality::Performance),
        "Balanced must compact buffers without reducing HDR10 generation quality");
    for (const auto quality : {ls::HdrQuality::Quality, ls::HdrQuality::Balanced, ls::HdrQuality::Performance}) {
        writeText(precisionPath, "version = 2\n[[profile]]\nname = 'hdr'\nhdr_quality = '" +
            std::string(ls::hdrQualityName(quality)) + "'\n");
        ls::ConfigFile(precisionPath).write(precisionPath);
        expect(ls::ConfigFile(precisionPath).profiles().front().hdr_quality == quality,
            "Every HDR quality choice must survive saving and reloading");
    }
    writeText(precisionPath, "version = 2\n[[profile]]\nname = 'hdr'\nhdr_quality = 'unknown'\n");
    bool invalidHdrQualityRejected = false;
    try { static_cast<void>(ls::ConfigFile(precisionPath)); }
    catch (const std::exception&) { invalidHdrQualityRejected = true; }
    expect(invalidHdrQualityRejected, "Unknown HDR quality must not silently select an approximation");
    writeText(precisionPath, "version = 2\n[[profile]]\nname = 'hdr'\nhdr_quality = 'performance'\n[profile.handheld]\nhdr_quality = 'balanced'\n[profile.docked]\nhdr_quality = 'quality'\n");
    auto hdrPrecisionConfig = ls::ConfigFile(precisionPath);
    hdrPrecisionConfig.write(precisionPath);
    hdrPrecisionConfig = ls::ConfigFile(precisionPath);
    const auto& hdrPrecisionProfile = hdrPrecisionConfig.profiles().front();
    expect(hdrPrecisionProfile.hdr_quality == ls::HdrQuality::Performance &&
            ls::profileForPowerSource(hdrPrecisionProfile, ls::PowerSource::Handheld).hdr_quality == ls::HdrQuality::Balanced &&
            ls::profileForPowerSource(hdrPrecisionProfile, ls::PowerSource::Docked).hdr_quality == ls::HdrQuality::Quality,
        "HDR quality must round-trip independently through base and power profiles");
    for (const std::string_view global : {"", "[global]\n", "[global]\nallow_fp16 = true\n"}) {
        writeText(precisionPath, "version = 2\n" + std::string(global) + "[[profile]]\n");
        expect(ls::ConfigFile(precisionPath).global().allow_fp16,
            "Omitting the global section or FP16 setting must still allow FP16");
    }
    writeText(precisionPath, "version = 2\n[global]\nallow_fp16 = false\n[[profile]]\n");
    const ls::ConfigFile fp32Config(precisionPath);
    expect(!fp32Config.global().allow_fp16,
        "An explicit FP32 setting must override the FP16 default");
    fp32Config.write(precisionPath);
    expect(!ls::ConfigFile(precisionPath).global().allow_fp16,
        "Saving an existing FP32 configuration must preserve its precision");

    const auto path = directory / "conf.toml";
    writeText(path, validConfiguration);

    unsetenv("MAKO_ENV");
    setenv("MAKO_CONFIG", path.c_str(), 1);

    ls::WatchedConfig config;
    expect(!config.update(),
        "The configuration parsed by the constructor must not reload immediately");

    const auto initialTimestamp = std::filesystem::last_write_time(path);
    writeText(path, "version = [partial");
    std::filesystem::last_write_time(path, initialTimestamp + std::chrono::seconds(2));

    bool firstParseFailed = false;
    try {
        static_cast<void>(config.update());
    } catch (const std::exception&) {
        firstParseFailed = true;
    }
    expect(firstParseFailed, "A partial configuration must be rejected");

    expect(!config.update(),
        "A failed parse must be briefly backed off instead of retried every frame");

    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    bool sameVersionRetried = false;
    try {
        static_cast<void>(config.update());
    } catch (const std::exception&) {
        sameVersionRetried = true;
    }
    expect(sameVersionRetried,
        "A failed parse must retain its timestamp so the same version is retried");

    writeText(path, validConfiguration);
    std::filesystem::last_write_time(path, initialTimestamp + std::chrono::seconds(4));
    expect(config.update(), "A subsequent complete configuration must be accepted");
    expect(config.get().profiles().size() == 1,
        "The accepted configuration must replace the previous profile set");
    expect(config.get().profiles().front().target_fps == 144,
        "The accepted configuration must expose its new policy");
    expect(config.get().profiles().front().adaptive_target_refresh_rate,
        "The accepted configuration must expose automatic refresh targeting");
    expect(config.get().profiles().front().dynamic_cadence_recovery,
        "The accepted configuration must expose dynamic cadence recovery");
    expect(config.get().profiles().front().dynamic_cadence_probe_interval_seconds == 0.1F,
        "The accepted configuration must expose the cadence probe interval");
    expect(config.get().profiles().front().frame_generation_refresh_threshold == 60,
        "The accepted configuration must expose the refresh-rate threshold");
    expect(!config.get().profiles().front().frame_generation_provisioned &&
            config.get().profiles().front().scaling_enabled &&
            config.get().profiles().front()
                .swapchain_image_count_compatibility &&
            config.get().profiles().front().extra_swapchain_image &&
            config.get().profiles().front()
                .mailbox_presentation_compatibility &&
            config.get().profiles().front().anti_lag &&
            config.get().profiles().front().scaling_method ==
                ls::ScalingMethod::Ls1 &&
            config.get().profiles().front().scaling_factor == 1.75F &&
            config.get().profiles().front().scaling_sharpness == 0.6F &&
            config.get().profiles().front().scaling_anti_aliasing,
        "The accepted configuration must expose the scaling policy");
    // Anti-aliasing is a MAKO Scaler stage: the saved LS1 choice above keeps
    // it dormant, and Ultra Performance's MAKO Scaler or an explicit one
    // applies it.
    {
        auto profile = config.get().profiles().front();
        profile.ultra_performance = false;
        expect(!ls::effectiveScalingAntiAliasing(profile),
            "Anti-aliasing must stay dormant under LS1");
        profile.scaling_method = ls::ScalingMethod::Native;
        expect(!ls::effectiveScalingAntiAliasing(profile),
            "Anti-aliasing must stay dormant under Native Resolution");
        profile.scaling_method = ls::ScalingMethod::Mako;
        expect(ls::effectiveScalingAntiAliasing(profile),
            "MAKO Scaler must apply saved anti-aliasing");
        profile.scaling_method = ls::ScalingMethod::Ls1;
        profile.ultra_performance = true;
        expect(ls::effectiveScalingAntiAliasing(profile),
            "Ultra Performance's MAKO Scaler must apply saved anti-aliasing");
        profile.scaling_anti_aliasing = false;
        expect(!ls::effectiveScalingAntiAliasing(profile),
            "MAKO Scaler must not anti-alias unless the profile asks");
    }
    expect(config.get().profiles().front().ultra_performance &&
            config.get().profiles().front().flow_scale == 0.95F &&
            !config.get().profiles().front().performance_mode &&
            ls::effectiveFlowScale(config.get().profiles().front()) ==
                ls::GameConfDefaults::ultraPerformanceFlowScale &&
            ls::effectivePerformanceMode(config.get().profiles().front()),
        "Ultra Performance must preserve saved settings while overriding backend construction");
    expect(config.get().profiles().front().base_fps_cap == 0 &&
            config.get().profiles().front().partitioned_real_fps == 0 &&
            !config.get().profiles().front().adaptive_auto_base_fps_cap &&
            config.get().profiles().front()
                    .adaptive_fractional_real_frame_priority ==
                ls::AdaptiveFractionalRealFramePriority::Auto,
        "Dynamic cadence recovery must disable every base FPS cap");
    expect(config.get().profiles().front().multiplier == 2,
        "Unknown legacy options must be inert without disturbing known defaults");

    const auto canonicalPath = directory / "canonical.toml";
    config.get().write(canonicalPath);
    const auto canonicalConfiguration = readText(canonicalPath);
    expect(canonicalConfiguration.find("removed_global_option") == std::string::npos &&
            canonicalConfiguration.find("removed_profile_option") == std::string::npos,
        "A canonical Renderer write must remove unknown legacy options");
    const ls::ConfigFile canonicalConfig(canonicalPath);
    expect(std::ranges::equal(
            config.get().profiles(), canonicalConfig.profiles(), sameGameConf
        ),
        "A canonical Renderer write must preserve scaling configuration");

    // Real short writes must preserve the previous file, including when the
    // process has permission to open it. Exercise every configuration writer.
    for (const int writer : {0, 1, 2}) {
        const auto failurePath = directory / "write-failure.conf";
        writeText(failurePath, "previous configuration\n");
        struct rlimit previousLimit {};
        expect(::getrlimit(RLIMIT_FSIZE, &previousLimit) == 0,
            "Could not read file-size limit for write failure test");
        auto limited = previousLimit;
        limited.rlim_cur = 16;
        const auto previousSignal = std::signal(SIGXFSZ, SIG_IGN);
        expect(::setrlimit(RLIMIT_FSIZE, &limited) == 0,
            "Could not constrain file writes for failure test");
        bool failed = false;
        try {
            if (writer == 0) canonicalConfig.write(failurePath);
            else if (writer == 1) ls::ConfigFile::createDefaultConfigFile(failurePath);
            else ls::LaunchConfigFile{}.write(failurePath);
        } catch (const std::exception&) {
            failed = true;
        }
        const auto restored = ::setrlimit(RLIMIT_FSIZE, &previousLimit);
        std::signal(SIGXFSZ, previousSignal);
        expect(restored == 0, "Could not restore file-size limit");
        expect(failed, "Configuration writer silently accepted a short write");
        expect(readText(failurePath) == "previous configuration\n",
            "A failed configuration write damaged the previous file");
        for (const auto& entry : std::filesystem::directory_iterator(directory)) {
            expect(!entry.path().filename().string().starts_with(".write-failure.conf."),
                "A failed configuration write left a temporary file");
        }
    }

    const auto linkedPath = directory / "linked.toml";
    std::filesystem::create_symlink(canonicalPath, linkedPath);
    canonicalConfig.write(linkedPath);
    expect(std::filesystem::is_symlink(linkedPath) &&
            readText(canonicalPath) == canonicalConfiguration,
        "Atomic configuration writes must preserve configured symlinks");
    const auto missingTarget = directory / "new-target.toml";
    const auto danglingPath = directory / "new-link.toml";
    std::filesystem::create_symlink(missingTarget.filename(), danglingPath);
    canonicalConfig.write(danglingPath);
    expect(std::filesystem::is_symlink(danglingPath) &&
            readText(missingTarget) == canonicalConfiguration,
        "First-time configuration writes must preserve dangling relative symlinks");
    std::filesystem::permissions(canonicalPath, std::filesystem::perms::owner_read);
    bool readOnlyRejected = false;
    try {
        canonicalConfig.write(canonicalPath);
    } catch (const std::exception&) {
        readOnlyRejected = true;
    }
    expect(readOnlyRejected && readText(canonicalPath) == canonicalConfiguration,
        "A read-only configuration must be preserved without changing permissions");
    std::filesystem::permissions(canonicalPath,
        std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);

    const auto fixedMultiplierPath = directory / "fixed-multiplier.toml";
    writeText(fixedMultiplierPath, R"(version = 2
[[profile]]
multiplier = 5
)");
    const ls::ConfigFile fixedMultiplierConfiguration(fixedMultiplierPath);
    expect(fixedMultiplierConfiguration.profiles().front().multiplier == 5,
        "The fixed multiplier must accept the supported 5x maximum");

    const auto invalidFixedMultiplierPath = directory / "invalid-fixed-multiplier.toml";
    writeText(invalidFixedMultiplierPath, R"(version = 2
[[profile]]
multiplier = 6
)");
    bool invalidFixedMultiplierRejected = false;
    try {
        static_cast<void>(ls::ConfigFile(invalidFixedMultiplierPath));
    } catch (const std::exception&) {
        invalidFixedMultiplierRejected = true;
    }
    expect(invalidFixedMultiplierRejected,
        "Fixed multipliers above the supported 5x maximum must be rejected");

    const auto partitionedPath = directory / "partitioned.toml";
    writeText(partitionedPath, R"(version = 2
[[profile]]
multiplier = 3
base_fps_cap = 40
partitioned_real_fps = 50
)");
    const ls::ConfigFile partitionedConfiguration(partitionedPath);
    const auto savedPartitionedPath = directory / "partitioned-saved.toml";
    partitionedConfiguration.write(savedPartitionedPath);
    const ls::ConfigFile savedPartitioned(savedPartitionedPath);
    expect(partitionedConfiguration.profiles().front().partitioned_real_fps == 50 &&
            partitionedConfiguration.profiles().front().base_fps_cap == 40 &&
            savedPartitioned.profiles().front().partitioned_real_fps == 50 &&
            savedPartitioned.profiles().front().base_fps_cap == 40,
        "Partitioned's real FPS must load and save beside the Real FPS Limit");
    const auto invalidPartitionedPath = directory / "invalid-partitioned.toml";
    writeText(invalidPartitionedPath, R"(version = 2
[[profile]]
partitioned_real_fps = 1001
)");
    bool invalidPartitionedRejected = false;
    try {
        static_cast<void>(ls::ConfigFile(invalidPartitionedPath));
    } catch (const std::exception&) {
        invalidPartitionedRejected = true;
    }
    expect(invalidPartitionedRejected, "Partitioned real FPS above 1000 must be rejected");

    const auto priorityPath = directory / "fractional-priority.toml";
    writeText(priorityPath, R"(version = 2
[[profile]]
adaptive = true
adaptive_auto_base_fps_cap = false
adaptive_fractional_real_frame_priority = "very-high"
)");
    const ls::ConfigFile priorityConfiguration(priorityPath);
    expect(priorityConfiguration.profiles().front()
                .adaptive_fractional_real_frame_priority ==
            ls::AdaptiveFractionalRealFramePriority::VeryHigh,
        "Fractional real-frame priority did not preserve its stable token");

    const auto invalidPriorityPath = directory / "invalid-fractional-priority.toml";
    writeText(invalidPriorityPath, R"(version = 2
[[profile]]
adaptive_fractional_real_frame_priority = "maximum"
)");
    bool invalidPriorityRejected = false;
    try {
        static_cast<void>(ls::ConfigFile(invalidPriorityPath));
    } catch (const std::exception&) {
        invalidPriorityRejected = true;
    }
    expect(invalidPriorityRejected,
        "Unknown Fractional real-frame priorities must be rejected");

    const auto vrrPath = directory / "gamescope-vrr.toml";
    writeText(vrrPath, R"(version = 2
[[profile]]
gamescope_vrr_mode = "off"
)");
    const ls::ConfigFile vrrConfiguration(vrrPath);
    expect(vrrConfiguration.profiles().front().gamescope_vrr_mode ==
            ls::GamescopeVrrMode::Off,
        "Gamescope VRR mode did not preserve the off token");
    const auto invalidVrrPath = directory / "invalid-gamescope-vrr.toml";
    writeText(invalidVrrPath, R"(version = 2
[[profile]]
gamescope_vrr_mode = "automatic"
)");
    bool invalidVrrRejected = false;
    try {
        static_cast<void>(ls::ConfigFile(invalidVrrPath));
    } catch (const std::exception&) {
        invalidVrrRejected = true;
    }
    expect(invalidVrrRejected, "Unknown Gamescope VRR modes must be rejected");

    for (const std::string_view invalidInterval : {"0.09", "4"}) {
        const auto invalidIntervalPath = directory /
            ("invalid-probe-interval-" + std::string(invalidInterval) +
             ".toml");
        writeText(invalidIntervalPath,
            "version = 2\n[[profile]]\n"
            "dynamic_cadence_probe_interval_seconds = " +
            std::string(invalidInterval) + "\n");
        bool invalidIntervalRejected = false;
        try {
            static_cast<void>(ls::ConfigFile(invalidIntervalPath));
        } catch (const std::exception&) {
            invalidIntervalRejected = true;
        }
        expect(invalidIntervalRejected,
            "Cadence probe intervals outside 0.1-3 seconds must be rejected");
    }

    for (const auto& [field, value] : {
            std::pair{"scaling_factor", "0.99"},
            std::pair{"scaling_factor", "2.01"},
            std::pair{"scaling_factor", "nan"},
            std::pair{"scaling_sharpness", "-0.01"},
            std::pair{"scaling_sharpness", "1.01"},
            std::pair{"scaling_sharpness", "inf"},
        }) {
        const auto invalidScalingPath = directory /
            ("invalid-" + std::string(field) + '-' + value + ".toml");
        writeText(invalidScalingPath,
            "version = 2\n[[profile]]\n" + std::string(field) + " = " +
            value + "\n");
        bool invalidScalingRejected = false;
        try {
            static_cast<void>(ls::ConfigFile(invalidScalingPath));
        } catch (const std::exception&) {
            invalidScalingRejected = true;
        }
        expect(invalidScalingRejected,
            "Scaling values outside their public ranges must be rejected");
    }

    const auto scalingOnlyPath = directory / "scaling-only.toml";
    writeText(scalingOnlyPath, R"(version = 2
[[profile]]
frame_generation_provisioned = false
frame_generation_enabled = false
scaling_enabled = true
scaling_factor = 1.5
scaling_sharpness = 0.5
)");
    const ls::ConfigFile scalingOnlyConfiguration(scalingOnlyPath);
    const auto& scalingOnlyProfile =
        scalingOnlyConfiguration.profiles().front();
    expect(!scalingOnlyProfile.frame_generation_provisioned &&
            !scalingOnlyProfile.frame_generation_enabled &&
            scalingOnlyProfile.scaling_enabled &&
            scalingOnlyProfile.scaling_factor == 1.5F &&
            scalingOnlyProfile.scaling_sharpness == 0.5F,
        "Scaling configuration must remain independent of frame generation");

    ls::ConfigFile detectionConfig;
    detectionConfig.profiles() = {
        ls::GameConf{.name = "mako"},
        ls::GameConf{.name = "captured", .active_in = {"CoolGame.exe"}},
    };

    setenv("MAKO_PROFILE", "captured", 1);
    const auto environmentIdentification = ls::identify();
    expect(environmentIdentification.override.has_value() &&
            environmentIdentification.override.value() == "captured",
        "MAKO_PROFILE must populate the explicit profile override");
    unsetenv("MAKO_PROFILE");
    setenv("MAKO_FOLLOW_CURRENT_PROFILE", "1", 1);
    expect(ls::identify().follow_current_profile,
        "The streaming launcher must opt in to the saved selection");
    setenv("MAKO_FOLLOW_CURRENT_PROFILE", "0", 1);
    expect(!ls::identify().follow_current_profile,
        "A disabled selection-following flag must preserve normal matching");
    unsetenv("MAKO_FOLLOW_CURRENT_PROFILE");

    ls::Identification identification{
        .fallback = "mako",
        .executable = "/games/CoolGame.exe",
        .process_name = "CoolGame.exe",
    };
    auto detectedProfile = ls::findProfile(detectionConfig, identification);
    expect(detectedProfile.has_value() &&
            detectedProfile->first == ls::IdentType::EXECUTABLE &&
            detectedProfile->second.name == "captured",
        "A captured process profile must supersede the launch-time fallback");

    identification.executable = "/games/UnknownGame";
    identification.process_name = "UnknownGame";
    detectedProfile = ls::findProfile(detectionConfig, identification);
    expect(detectedProfile.has_value() &&
            detectedProfile->first == ls::IdentType::FALLBACK &&
            detectedProfile->second.name == "mako",
        "An unknown game must retain the default renderer context");

    identification.override = "mako";
    identification.executable = "/games/CoolGame.exe";
    identification.process_name = "CoolGame.exe";
    detectedProfile = ls::findProfile(detectionConfig, identification);
    expect(detectedProfile.has_value() &&
            detectedProfile->first == ls::IdentType::OVERRIDE &&
            detectedProfile->second.name == "mako",
        "An explicit caller profile must remain a hard override");

    detectionConfig.current_profile = "captured";
    identification.follow_current_profile = true;
    detectedProfile = ls::findProfile(detectionConfig, identification);
    expect(detectedProfile && detectedProfile->second.name == "captured",
        "Opted-in clients must follow the current selection over their startup override");
    detectionConfig.current_profile = "missing";
    detectedProfile = ls::findProfile(detectionConfig, identification);
    expect(detectedProfile && detectedProfile->second.name == "mako",
        "An unavailable current selection must retain the startup profile");
    detectionConfig.current_profile = "captured";
    identification.follow_current_profile = false;
    expect(ls::findProfile(detectionConfig, identification)->second.name == "mako",
        "Ordinary explicit launch profiles must ignore editor selection changes");

    // Launchers predict the profile from the command before the game starts.
    const ls::Identification launchEnvironment{.fallback = "mako"};
    const std::vector<std::string> protonLaunch{
        "/steam/reaper", "SteamLaunch", "AppId=12345", "--",
        "/steam/Proton 11.0/proton", "waitforexitandrun",
        "/games/Cool Game/CoolGame.exe", "-dx11",
    };
    auto launchProfile = ls::findLaunchProfile(
        detectionConfig, launchEnvironment, protonLaunch);
    expect(launchProfile && launchProfile->name == "captured",
        "A launch command naming a captured executable must predict its profile");
    const std::vector<std::string> windowsPathLaunch{
        "/steam/proton", "run", "C:\\Games\\CoolGame.exe",
    };
    launchProfile = ls::findLaunchProfile(
        detectionConfig, launchEnvironment, windowsPathLaunch);
    expect(launchProfile && launchProfile->name == "captured",
        "A Windows launch path must match like Wine's executable identity");
    const std::vector<std::string> stubLaunch{
        "/steam/proton", "waitforexitandrun", "/games/Cool Game/Launcher.exe",
    };
    launchProfile = ls::findLaunchProfile(
        detectionConfig, launchEnvironment, stubLaunch);
    expect(launchProfile && launchProfile->name == "mako",
        "An unmatched launch command must keep the environment's fallback");
    expect(!ls::findLaunchProfile(detectionConfig, ls::Identification{}, stubLaunch),
        "An unmatched launch command without a fallback must predict no profile");
    launchProfile = ls::findLaunchProfile(detectionConfig,
        ls::Identification{.override = "mako"}, protonLaunch);
    expect(launchProfile && launchProfile->name == "mako",
        "An explicit profile must outrank a matching launch command");
    const std::vector<std::string> excludedThenGame{
        "/games/Cool Game/CoolGame.exe",
        std::string("/games/") + std::string(
            ls::detail::excludedWindowsLauncherExecutables.front()),
    };
    launchProfile = ls::findLaunchProfile(
        detectionConfig, launchEnvironment, excludedThenGame);
    expect(launchProfile && launchProfile->name == "captured",
        "An excluded launcher argument must not hide the game's executable");
    const std::vector<std::string> optionOnly{
        "/steam/proton", "waitforexitandrun", "/games/Launcher.exe",
        "--profile=CoolGame.exe",
    };
    launchProfile = ls::findLaunchProfile(
        detectionConfig, launchEnvironment, optionOnly);
    expect(launchProfile && launchProfile->name == "mako",
        "A launch option must not match a profile as an executable");

    const auto selectionPath = directory / "selection-following.toml";
    detectionConfig.current_profile = "mako";
    detectionConfig.write(selectionPath);
    std::optional<std::string> previousConfiguration;
    if (const auto* previous = std::getenv("MAKO_CONFIG"))
        previousConfiguration = previous;
    setenv("MAKO_CONFIG", selectionPath.c_str(), 1);
    ls::WatchedConfig selectionWatcher(directory / "unused-power-supplies");
    auto streamIdentity = identification;
    streamIdentity.follow_current_profile = true;
    const auto selectionTimestamp = std::filesystem::last_write_time(selectionPath);
    detectionConfig.current_profile = "captured";
    detectionConfig.write(selectionPath);
    std::filesystem::last_write_time(selectionPath, selectionTimestamp + std::chrono::seconds(1));
    expect(selectionWatcher.update() &&
            ls::findProfile(selectionWatcher.get(), streamIdentity)->second.name == "captured",
        "The existing watcher must follow selection-only edits with unchanged profile settings");
    if (previousConfiguration)
        setenv("MAKO_CONFIG", previousConfiguration->c_str(), 1);
    else
        unsetenv("MAKO_CONFIG");

    // Launchers inherit exactly the same profile environment as their game.
    // Neither that environment nor an older captured launcher alias may make
    // MAKO change the launcher's Vulkan device or presentation resources.
    const auto gameIdentification = identification;
    std::vector<std::string> launchers;
    for (const auto name : ls::detail::excludedWindowsLauncherExecutables) {
        launchers.emplace_back(name);
        auto upper = std::string(name);
        std::transform(upper.begin(), upper.end(), upper.begin(), [](const char c) {
            return c >= 'a' && c <= 'z' ? static_cast<char>(c - ('a' - 'A')) : c;
        });
        launchers.push_back(std::move(upper));
    }
    for (const auto& launcher : launchers) {
        detectionConfig.profiles()[1].active_in.emplace_back(launcher);
        const ls::Identification launcherIdentification{
            .override = "captured",
            .fallback = "mako",
            .executable = "/proton/files/bin/wine64-preloader",
            .wine_executable = std::string("C:\\Launcher\\") + launcher,
            .process_name = "GameThread",
            .follow_current_profile = true,
        };
        expect(!ls::findProfile(detectionConfig, launcherIdentification),
            "An excluded launcher must stay native despite an inherited override");
        auto fallbackLauncher = launcherIdentification;
        fallbackLauncher.override.reset();
        expect(!ls::findProfile(detectionConfig, fallbackLauncher),
            "Captured launcher aliases and the default fallback must not activate MAKO");
        auto fallbackOnlyConfig = detectionConfig;
        fallbackOnlyConfig.profiles()[1].active_in.clear();
        expect(!ls::findProfile(fallbackOnlyConfig, fallbackLauncher),
            "An uncaptured launcher must not activate through the default fallback");
        auto matchedLauncher = fallbackLauncher;
        matchedLauncher.fallback.reset();
        expect(!ls::findProfile(detectionConfig, matchedLauncher),
            "An explicit launcher alias alone must not activate MAKO");
        auto directLauncher = launcherIdentification;
        directLauncher.wine_executable.reset();
        directLauncher.executable = std::string("/Launcher/") + launcher;
        expect(!ls::findProfile(detectionConfig, directLauncher),
            "An exact launcher executable must stay native without a Wine path");
        setenv("MAKO_ENV", "1", 1);
        expect(!ls::findProfile(detectionConfig, launcherIdentification),
            "Environment-only profiles must not activate MAKO in a launcher");
        expect(std::getenv("MAKO_ENV") &&
                std::string_view(std::getenv("MAKO_ENV")) == "1",
            "Launcher exclusion must not strip the child's inherited activation");
        expect(ls::findProfile(detectionConfig, gameIdentification).has_value(),
            "Skipping a launcher must leave its child's environment profile active");
        unsetenv("MAKO_ENV");
    }
    for (const auto* executable : {
            "/Ubisoft/UbisoftConnect.exe/TheCrewMotorfest.exe",
            "/games/MyUbisoftConnect.exe", "/games/upc.exe.backup",
            "/games/UplayWebCoreGame.exe", "/games/UnknownGame",
            "/CDPR/REDlauncher.exe/witcher3.exe", "/games/witcher3.exe",
            "/games/MyREDlauncher.exe", "/games/REDprelauncher.exe.backup",
            "/Rockstar Games/Launcher/MaxPayne3.exe", "/games/PlayMaxPayne3.exe",
            "/games/GTA5.exe", "/games/RDR2.exe", "/games/Launcher.exe",
            "/games/MyRockstarService.exe", "/games/EADesktop.exe.backup",
        }) {
        auto game = gameIdentification;
        game.executable = "/proton/files/bin/wine64-preloader";
        game.wine_executable = executable;
        game.process_name = "upc.exe"; // A thread name is not executable proof.
        const auto childProfile = ls::findProfile(detectionConfig, game);
        expect(childProfile && childProfile->second.name == "mako",
            "Launcher directories, partial names, and inherited thread names must not block a game");
    }

    // A Wine game can rename its main thread, and so its process, to a name
    // that other games share. Only Wine's executable-derived name matches.
    ls::ConfigFile threadNameConfig;
    threadNameConfig.profiles() = {
        ls::GameConf{.name = "mako"},
        ls::GameConf{.name = "other-game", .active_in = {"Main", "Other.exe"}},
        ls::GameConf{.name = "truncated", .active_in = {"AssassinsCreedI"}},
    };
    ls::Identification renamedWineProcess{
        .fallback = "mako",
        .executable = "/proton/files/bin/wine64-preloader",
        .wine_executable = "/games/Ryse/Bin64/Ryse.exe",
        .process_name = "Main",
    };
    auto threadNameProfile = ls::findProfile(threadNameConfig, renamedWineProcess);
    expect(threadNameProfile &&
            threadNameProfile->first == ls::IdentType::FALLBACK &&
            threadNameProfile->second.name == "mako",
        "A renamed Wine main thread must not select another game's profile");
    renamedWineProcess.wine_executable = "Z:\\games\\AC2\\AssassinsCreedIIGame.exe";
    renamedWineProcess.process_name = "AssassinsCreedI";
    threadNameProfile = ls::findProfile(threadNameConfig, renamedWineProcess);
    expect(threadNameProfile &&
            threadNameProfile->first == ls::IdentType::PROCESS_NAME &&
            threadNameProfile->second.name == "truncated",
        "Wine's shortened executable name must still match a captured process");
    const ls::Identification renamedNativeProcess{
        .fallback = "mako",
        .executable = "/games/native/game-binary",
        .process_name = "Main",
    };
    threadNameProfile = ls::findProfile(threadNameConfig, renamedNativeProcess);
    expect(threadNameProfile &&
            threadNameProfile->first == ls::IdentType::PROCESS_NAME &&
            threadNameProfile->second.name == "other-game",
        "A native process without a Windows executable must keep its process name");

    setenv("MAKO_ENV", "1", 1);
    setenv("MAKO_ADAPTIVE", "0", 1);
    unsetenv("MAKO_HDR_QUALITY");
    expect(ls::WatchedConfig{}.get().profiles().front().hdr_quality == ls::HdrQuality::Performance,
        "Environment-only profiles must default to Performance HDR quality");
    for (const auto quality : {ls::HdrQuality::Quality, ls::HdrQuality::Balanced, ls::HdrQuality::Performance}) {
        setenv("MAKO_HDR_QUALITY", ls::hdrQualityName(quality), 1);
        expect(ls::WatchedConfig{}.get().profiles().front().hdr_quality == quality,
            "MAKO_HDR_QUALITY must select every HDR quality level");
    }
    unsetenv("MAKO_HDR_QUALITY");
    unsetenv("MAKO_NO_FP16");
    expect(ls::WatchedConfig{}.get().global().allow_fp16,
        "Environment-only configuration must allow FP16 by default");
    setenv("MAKO_NO_FP16", "1", 1);
    expect(!ls::WatchedConfig{}.get().global().allow_fp16,
        "MAKO_NO_FP16=1 must preserve the explicit FP32 override");
    setenv("MAKO_NO_FP16", "0", 1);
    expect(ls::WatchedConfig{}.get().global().allow_fp16,
        "MAKO_NO_FP16=0 must allow FP16");
    unsetenv("MAKO_NO_FP16");
    setenv("MAKO_BASE_FPS_CAP", "30", 1);
    setenv("MAKO_ADAPTIVE_AUTO_BASE_FPS_CAP", "1", 1);
    setenv("MAKO_ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY", "high", 1);
    setenv("MAKO_ADAPTIVE_TARGET_REFRESH_RATE", "1", 1);
    setenv("MAKO_DYNAMIC_CADENCE_RECOVERY", "1", 1);
    setenv("MAKO_DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS", "0.5", 1);
    setenv("MAKO_FRAME_GENERATION_REFRESH_THRESHOLD", "130", 1);
    setenv("MAKO_FRAME_GENERATION_PROVISIONED", "0", 1);
    setenv("MAKO_ULTRA_PERFORMANCE", "1", 1);
    setenv("MAKO_SCALING_ENABLED", "1", 1);
    setenv("MAKO_SWAPCHAIN_IMAGE_COUNT_COMPATIBILITY", "1", 1);
    setenv("MAKO_EXTRA_SWAPCHAIN_IMAGE", "1", 1);
    setenv("MAKO_MAILBOX_PRESENTATION_COMPATIBILITY", "1", 1);
    setenv("MAKO_SCALING_METHOD", "native", 1);
    setenv("MAKO_SCALING_FACTOR", "2", 1);
    setenv("MAKO_SCALING_SUPERSAMPLING", "1", 1);
    setenv("MAKO_SCALING_SHARPNESS", "0.75", 1);
    setenv("MAKO_SCALING_ANTI_ALIASING", "1", 1);
    const ls::WatchedConfig environmentConfig;
    expect(environmentConfig.get().profiles().front().adaptive_target_refresh_rate,
        "Environment profiles must accept automatic refresh targeting");
    setenv("MAKO_ADAPTIVE_TARGET_REFRESH_RATE", "0", 1);
    expect(!ls::WatchedConfig{}.get().profiles().front().adaptive_target_refresh_rate,
        "Environment profiles must accept explicitly disabled refresh targeting");
    expect(environmentConfig.get().profiles().front().dynamic_cadence_recovery &&
            environmentConfig.get().profiles().front()
                .dynamic_cadence_probe_interval_seconds == 0.5F &&
            environmentConfig.get().profiles().front().frame_generation_refresh_threshold ==
                130 &&
            !environmentConfig.get().profiles().front()
                .frame_generation_provisioned &&
            environmentConfig.get().profiles().front().base_fps_cap == 0 &&
            !environmentConfig.get().profiles().front().adaptive_auto_base_fps_cap &&
            environmentConfig.get().profiles().front()
                    .adaptive_fractional_real_frame_priority ==
                ls::AdaptiveFractionalRealFramePriority::Auto &&
            environmentConfig.get().profiles().front().ultra_performance &&
            environmentConfig.get().profiles().front().scaling_enabled &&
            environmentConfig.get().profiles().front()
                .swapchain_image_count_compatibility &&
            environmentConfig.get().profiles().front().extra_swapchain_image &&
            environmentConfig.get().profiles().front()
                .mailbox_presentation_compatibility &&
            environmentConfig.get().profiles().front().scaling_method ==
                ls::ScalingMethod::Native &&
            ls::spatialScalingRequested(
                environmentConfig.get().profiles().front()) &&
            environmentConfig.get().profiles().front().scaling_factor == 2.0F &&
            environmentConfig.get().profiles().front().scaling_supersampling &&
            environmentConfig.get().profiles().front().scaling_sharpness == 0.75F &&
            environmentConfig.get().profiles().front().scaling_anti_aliasing,
        "Environment configuration must expose scaling and cadence policy");
    unsetenv("MAKO_DYNAMIC_CADENCE_RECOVERY");
    unsetenv("MAKO_DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS");
    unsetenv("MAKO_FRAME_GENERATION_REFRESH_THRESHOLD");
    unsetenv("MAKO_FRAME_GENERATION_PROVISIONED");
    unsetenv("MAKO_ULTRA_PERFORMANCE");
    unsetenv("MAKO_SCALING_ENABLED");
    unsetenv("MAKO_SWAPCHAIN_IMAGE_COUNT_COMPATIBILITY");
    unsetenv("MAKO_EXTRA_SWAPCHAIN_IMAGE");
    unsetenv("MAKO_MAILBOX_PRESENTATION_COMPATIBILITY");
    unsetenv("MAKO_SCALING_METHOD");
    unsetenv("MAKO_SCALING_FACTOR");
    unsetenv("MAKO_SCALING_SUPERSAMPLING");
    unsetenv("MAKO_SCALING_SHARPNESS");
    unsetenv("MAKO_SCALING_ANTI_ALIASING");
    unsetenv("MAKO_ADAPTIVE");
    unsetenv("MAKO_ADAPTIVE_AUTO_BASE_FPS_CAP");
    unsetenv("MAKO_ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY");
    unsetenv("MAKO_ADAPTIVE_TARGET_REFRESH_RATE");
    unsetenv("MAKO_BASE_FPS_CAP");
    unsetenv("MAKO_ENV");

    std::filesystem::remove_all(directory);
    std::cout << "configuration watcher tests passed\n";
    return 0;
}

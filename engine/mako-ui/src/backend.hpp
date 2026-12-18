/* SPDX-License-Identifier: GPL-3.0-or-later */

#pragma once

#include <QObject>
#include <QStringListModel>
#include <QString>
#include <QVariantList>
#include <QTimer>
#include <QThread>
#include <QJsonObject>
#include <QFileSystemWatcher>
#include <QProcess>

#include "process_detection.hpp"

#include "mako-common/configuration/config.hpp"
#include "mako-common/configuration/launch.hpp"
#include "mako-common/configuration/vkbasalt.hpp"
#include "mako-common/helpers/input_devices.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <map>
#include <utility>

#define getters public
#define setters public

namespace mako::ui {

    /// Resolve the launcher installed with this UI before considering PATH.
    [[nodiscard]] QString launcherCommandForUiDirectory(
        const QString& directory);

    /// Class tying ui and configuration together
    class Backend : public QObject {
        Q_OBJECT

        Q_PROPERTY(bool support_expanded READ supportExpanded WRITE setSupportExpanded NOTIFY supportExpandedChanged)

        // Rows show MAKO Decky's friendly names; profile_name is the TOML name.
        Q_PROPERTY(QStringListModel* profiles READ calculateProfileListModel NOTIFY refreshUI)
        Q_PROPERTY(QString profile_name READ getProfileName NOTIFY refreshUI)
        Q_PROPERTY(bool separate_power_modes READ getSeparatePowerModes WRITE separatePowerModesUpdated NOTIFY refreshUI)
        Q_PROPERTY(int power_mode READ getPowerMode WRITE powerModeSelected NOTIFY refreshUI)
        Q_PROPERTY(int profile_index READ getProfileIndex WRITE profileSelected NOTIFY refreshUI)
        Q_PROPERTY(bool can_manage_profile READ canManageProfile NOTIFY refreshUI)
        Q_PROPERTY(QString profile_operation_error READ profileOperationError NOTIFY refreshUI)
        Q_PROPERTY(QVariantList running_games READ getRunningGames NOTIFY runningGamesChanged)
        Q_PROPERTY(bool scanning_games READ isScanningGames NOTIFY runningGamesChanged)
        Q_PROPERTY(bool capture_failed READ captureFailed NOTIFY runningGamesChanged)
        Q_PROPERTY(bool remote_play_busy READ remotePlayBusy NOTIFY refreshUI)
        Q_PROPERTY(bool remote_play_installed READ remotePlayInstalled NOTIFY refreshUI)
        Q_PROPERTY(bool remote_play_managed READ remotePlayManaged NOTIFY refreshUI)
        Q_PROPERTY(bool remote_play_available READ remotePlayAvailable NOTIFY refreshUI)
        Q_PROPERTY(bool remote_play_running READ remotePlayRunning NOTIFY refreshUI)
        Q_PROPERTY(QString remote_play_message READ remotePlayMessage NOTIFY refreshUI)

        Q_PROPERTY(QString dll READ getDll WRITE dllUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool lossless_scaling_missing READ isLosslessScalingMissing NOTIFY refreshUI)
        Q_PROPERTY(bool lsfg_missing READ isLsfgMissing NOTIFY refreshUI)
        Q_PROPERTY(bool ls1_missing READ isLs1Missing NOTIFY refreshUI)
        Q_PROPERTY(bool lsfg_incompatible READ isLsfgIncompatible NOTIFY refreshUI)
        Q_PROPERTY(bool lsfg_next_unavailable READ isLsfgNextUnavailable NOTIFY refreshUI)
        Q_PROPERTY(bool ls1_incompatible READ isLs1Incompatible NOTIFY refreshUI)
        Q_PROPERTY(bool lsfg_unverified READ isLsfgUnverified NOTIFY refreshUI)
        Q_PROPERTY(bool ls1_unverified READ isLs1Unverified NOTIFY refreshUI)
        Q_PROPERTY(bool lsfg_untested READ isLsfgUntested NOTIFY refreshUI)
        Q_PROPERTY(bool ls1_untested READ isLs1Untested NOTIFY refreshUI)
        Q_PROPERTY(QString lsfg_branch_advice READ lsfgBranchAdvice NOTIFY refreshUI)
        Q_PROPERTY(QString ls1_branch_advice READ ls1BranchAdvice NOTIFY refreshUI)
        Q_PROPERTY(bool mako_fg_unavailable READ isMakoFgUnavailable NOTIFY refreshUI)
        Q_PROPERTY(bool mako_fg_warning READ makoFgWarning NOTIFY refreshUI)
        Q_PROPERTY(bool fg_camera_input_unreadable READ isFgCameraInputUnreadable NOTIFY refreshUI)
        Q_PROPERTY(bool fg_movement_input_unreadable READ isFgMovementInputUnreadable NOTIFY refreshUI)
        Q_PROPERTY(QString mako_fg_shader_state READ makoFgShaderState NOTIFY makoFgShaderStatusChanged)
        Q_PROPERTY(int mako_fg_shader_completed_steps READ makoFgShaderCompletedSteps NOTIFY makoFgShaderStatusChanged)
        Q_PROPERTY(int mako_fg_shader_total_steps READ makoFgShaderTotalSteps NOTIFY makoFgShaderStatusChanged)
        Q_PROPERTY(QString mako_fg_shader_error READ makoFgShaderError NOTIFY makoFgShaderStatusChanged)
        Q_PROPERTY(bool mako_fg_shader_requested READ makoFgShaderRequested NOTIFY makoFgShaderStatusChanged)
        Q_PROPERTY(bool allow_fp16 READ getAllowFP16 WRITE allowFP16Updated NOTIFY refreshUI)
        Q_PROPERTY(bool enable_zink READ getEnableZink WRITE enableZinkUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool zink_gamescope_composition READ getZinkGamescopeComposition WRITE zinkGamescopeCompositionUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool disable_steam_overlay READ getDisableSteamOverlay WRITE disableSteamOverlayUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool enable_hdr READ getEnableHdr WRITE enableHdrUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool force_alsa_audio READ getForceAlsaAudio WRITE forceAlsaAudioUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool enable_mangohud READ getEnableMangoHud WRITE enableMangoHudUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool mangohud_available READ mangoHudAvailable NOTIFY refreshUI)
        Q_PROPERTY(bool mangohud_checking READ mangoHudChecking NOTIFY refreshUI)
        Q_PROPERTY(bool mangohud_count_real_frames READ getMangoHudCountRealFrames WRITE mangoHudCountRealFramesUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool enable_vkbasalt READ getEnableVkBasalt WRITE enableVkBasaltUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString vkbasalt_sharpening READ getVkBasaltSharpening WRITE vkBasaltSharpeningUpdated NOTIFY refreshUI)
        Q_PROPERTY(float vkbasalt_sharpness READ getVkBasaltSharpness WRITE vkBasaltSharpnessUpdated NOTIFY refreshUI)
        Q_PROPERTY(float vkbasalt_dls_denoise READ getVkBasaltDlsDenoise WRITE vkBasaltDlsDenoiseUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString vkbasalt_antialiasing READ getVkBasaltAntialiasing WRITE vkBasaltAntialiasingUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString vkbasalt_shader READ getVkBasaltShader WRITE vkBasaltShaderUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString shader_profile_name READ shaderProfileName NOTIFY refreshUI)
        Q_PROPERTY(QVariantList shader_parameter_effects READ shaderParameterEffects NOTIFY shaderParametersChanged)
        Q_PROPERTY(bool shader_parameters_loading READ shaderParametersLoading NOTIFY shaderParametersChanged)
        Q_PROPERTY(QString shader_parameter_error READ shaderParameterError NOTIFY shaderParametersChanged)
        Q_PROPERTY(QString vkbasalt_config_path READ getVkBasaltConfigPath NOTIFY refreshUI)
        Q_PROPERTY(QVariantList custom_shader_effects READ getCustomShaderEffects NOTIFY refreshUI)
        Q_PROPERTY(QString shader_load_error READ getShaderLoadError NOTIFY refreshUI)
        Q_PROPERTY(QString launch_option READ getLaunchOption NOTIFY refreshUI)

        Q_PROPERTY(bool available READ isValidProfileIndex NOTIFY refreshUI)
        Q_PROPERTY(QStringListModel* active_in READ calculateActiveInModel NOTIFY refreshUI)
        Q_PROPERTY(int active_in_index READ getActiveInIndex WRITE activeInSelected NOTIFY refreshUI)
        Q_PROPERTY(QString matched_processes READ getMatchedProcesses NOTIFY refreshUI)
        Q_PROPERTY(size_t multiplier READ getMultiplier WRITE multiplierUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool frame_generation_provisioned READ getFrameGenerationProvisioned WRITE frameGenerationProvisionedUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString frame_generation_model READ getFrameGenerationModel WRITE frameGenerationModelUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString lsfg_model READ getLsfgModel WRITE lsfgModelUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString mako_fg_mode READ getMakoFgMode WRITE makoFgModeUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString fg_camera_input READ getFgCameraInput WRITE fgCameraInputUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString fg_movement_input READ getFgMovementInput WRITE fgMovementInputUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString fg_motion_boost READ getFgMotionBoost WRITE fgMotionBoostUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool frame_generation_enabled READ getFrameGenerationEnabled WRITE frameGenerationEnabledUpdated NOTIFY refreshUI)
        Q_PROPERTY(uint frame_generation_factor_index READ getFrameGenerationFactorIndex WRITE frameGenerationFactorIndexUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool scaling_enabled READ getScalingEnabled WRITE scalingEnabledUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool swapchain_image_count_compatibility READ getSwapchainImageCountCompatibility WRITE swapchainImageCountCompatibilityUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool extra_swapchain_image READ getExtraSwapchainImage WRITE extraSwapchainImageUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool mailbox_presentation_compatibility READ getMailboxPresentationCompatibility WRITE mailboxPresentationCompatibilityUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool anti_lag READ getAntiLag WRITE antiLagUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool overlay READ getOverlay WRITE overlayUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString overlay_style READ getOverlayStyle WRITE overlayStyleUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString overlay_bar_position READ getOverlayBarPosition WRITE overlayBarPositionUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString overlay_position READ getOverlayPosition WRITE overlayPositionUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString overlay_size READ getOverlaySize WRITE overlaySizeUpdated NOTIFY refreshUI)
        Q_PROPERTY(uint overlay_opacity READ getOverlayOpacity WRITE overlayOpacityUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString scaling_method READ getScalingMethod WRITE scalingMethodUpdated NOTIFY refreshUI)
        Q_PROPERTY(float scaling_factor READ getScalingFactor WRITE scalingFactorUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool scaling_supersampling READ getScalingSupersampling WRITE scalingSupersamplingUpdated NOTIFY refreshUI)
        Q_PROPERTY(float scaling_sharpness READ getScalingSharpness WRITE scalingSharpnessUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool scaling_anti_aliasing READ getScalingAntiAliasing WRITE scalingAntiAliasingUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString hdr_quality READ getHdrQuality WRITE hdrQualityUpdated NOTIFY refreshUI)
        Q_PROPERTY(uint frame_generation_refresh_threshold READ getFrameGenerationRefreshThreshold WRITE frameGenerationRefreshThresholdUpdated NOTIFY refreshUI)
        Q_PROPERTY(uint gpu_headroom_percent READ getGpuHeadroomPercent WRITE gpuHeadroomPercentUpdated NOTIFY refreshUI)
        Q_PROPERTY(QVariantList gpu_headroom_presets READ getGpuHeadroomPresets CONSTANT)
        Q_PROPERTY(uint base_fps_cap READ getBaseFPSCap WRITE baseFPSCapUpdated NOTIFY refreshUI)
        Q_PROPERTY(uint partitioned_real_fps READ getPartitionedRealFps WRITE partitionedRealFpsUpdated NOTIFY refreshUI)
        Q_PROPERTY(uint display_refresh_hz READ displayRefreshHz NOTIFY partitionedOutputChanged)
        Q_PROPERTY(uint partitioned_output_limit_fps READ partitionedOutputLimitFps NOTIFY partitionedOutputChanged)
        Q_PROPERTY(bool adaptive READ getAdaptive WRITE adaptiveUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool fractional_adaptive READ getFractionalAdaptive WRITE fractionalAdaptiveUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString frame_generation_type READ getFrameGenerationType WRITE frameGenerationTypeUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool adaptive_auto_base_fps_cap READ getAdaptiveAutoBaseFPSCap WRITE adaptiveAutoBaseFPSCapUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString adaptive_fractional_real_frame_priority READ getAdaptiveFractionalRealFramePriority WRITE adaptiveFractionalRealFramePriorityUpdated NOTIFY refreshUI)
        Q_PROPERTY(double adaptive_fractional_real_frame_priority_cap READ getAdaptiveFractionalRealFramePriorityCap NOTIFY refreshUI)
        Q_PROPERTY(uint target_fps READ getTargetFPS WRITE targetFPSUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool adaptive_target_refresh_rate READ getAdaptiveTargetRefreshRate WRITE adaptiveTargetRefreshRateUpdated NOTIFY refreshUI)
        Q_PROPERTY(size_t adaptive_max_multiplier READ getAdaptiveMaxMultiplier WRITE adaptiveMaxMultiplierUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool adaptive_stable_cadence READ getAdaptiveStableCadence WRITE adaptiveStableCadenceUpdated NOTIFY refreshUI)
        Q_PROPERTY(QString gamescope_vrr_mode READ getGamescopeVrrMode WRITE gamescopeVrrModeUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool dynamic_cadence_recovery READ getDynamicCadenceRecovery WRITE dynamicCadenceRecoveryUpdated NOTIFY refreshUI)
        Q_PROPERTY(double dynamic_cadence_probe_interval_seconds READ getDynamicCadenceProbeIntervalSeconds WRITE dynamicCadenceProbeIntervalSecondsUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool ultra_performance READ getUltraPerformance WRITE ultraPerformanceUpdated NOTIFY refreshUI)
        Q_PROPERTY(float flow_scale READ getFlowScale WRITE flowScaleUpdated NOTIFY refreshUI)
        Q_PROPERTY(bool performance_mode READ getPerformanceMode WRITE performanceModeUpdated NOTIFY refreshUI)
        Q_PROPERTY(QStringList gpus READ calculateGPUList NOTIFY refreshUI)
        Q_PROPERTY(int gpu READ getGPU WRITE gpuUpdated NOTIFY refreshUI)

        Q_PROPERTY(uint minimum_multiplier READ getMinimumMultiplier CONSTANT)
        Q_PROPERTY(uint maximum_multiplier READ getMaximumMultiplier CONSTANT)
        Q_PROPERTY(float minimum_scaling_factor READ getMinimumScalingFactor CONSTANT)
        Q_PROPERTY(float maximum_scaling_factor READ getMaximumScalingFactor CONSTANT)
        Q_PROPERTY(float minimum_scaling_sharpness READ getMinimumScalingSharpness CONSTANT)
        Q_PROPERTY(float maximum_scaling_sharpness READ getMaximumScalingSharpness CONSTANT)
        Q_PROPERTY(uint maximum_frame_generation_refresh_threshold READ getMaximumFrameGenerationRefreshThreshold CONSTANT)
        Q_PROPERTY(uint frame_generation_refresh_threshold_preset READ getFrameGenerationRefreshThresholdPreset CONSTANT)
        Q_PROPERTY(uint minimum_base_fps_cap READ getMinimumBaseFPSCap CONSTANT)
        Q_PROPERTY(uint maximum_base_fps_cap READ getMaximumBaseFPSCap CONSTANT)
        Q_PROPERTY(uint minimum_overlay_opacity READ getMinimumOverlayOpacity CONSTANT)
        Q_PROPERTY(uint maximum_overlay_opacity READ getMaximumOverlayOpacity CONSTANT)
        Q_PROPERTY(uint minimum_target_fps READ getMinimumTargetFPS CONSTANT)
        Q_PROPERTY(uint maximum_target_fps READ getMaximumTargetFPS CONSTANT)
        Q_PROPERTY(uint minimum_adaptive_max_multiplier READ getMinimumAdaptiveMaxMultiplier CONSTANT)
        Q_PROPERTY(uint maximum_adaptive_max_multiplier READ getMaximumAdaptiveMaxMultiplier CONSTANT)
        Q_PROPERTY(double minimum_dynamic_cadence_probe_interval_seconds READ getMinimumDynamicCadenceProbeIntervalSeconds CONSTANT)
        Q_PROPERTY(double maximum_dynamic_cadence_probe_interval_seconds READ getMaximumDynamicCadenceProbeIntervalSeconds CONSTANT)
        Q_PROPERTY(QVariantList dynamic_cadence_probe_interval_presets_seconds READ getDynamicCadenceProbeIntervalPresetsSeconds CONSTANT)
        Q_PROPERTY(float minimum_flow_scale READ getMinimumFlowScale CONSTANT)
        Q_PROPERTY(float maximum_flow_scale READ getMaximumFlowScale CONSTANT)
        Q_PROPERTY(float minimum_vkbasalt_strength READ getMinimumVkBasaltStrength CONSTANT)
        Q_PROPERTY(float maximum_vkbasalt_strength READ getMaximumVkBasaltStrength CONSTANT)

    public:
        explicit Backend(std::filesystem::path procRoot = "/proc",
                         QString remotePlayHelper = {}, QString shaderHelper = {}, QString launcherHelper = {});
        ~Backend() override;

        [[nodiscard]] bool supportExpanded() const;
        void setSupportExpanded(bool expanded);
        [[nodiscard]] QVariantList getRunningGames() const;
        [[nodiscard]] bool isScanningGames() const { return m_scanning_games; }
        [[nodiscard]] bool captureFailed() const { return m_capture_failed; }
        [[nodiscard]] bool remotePlayBusy() const { return m_remote_play_process.state() != QProcess::NotRunning; }
        [[nodiscard]] bool remotePlayInstalled() const { return m_remote_play_status.value("installed").toBool(); }
        [[nodiscard]] bool remotePlayManaged() const { return m_remote_play_status.value("managed").toBool(); }
        [[nodiscard]] bool remotePlayAvailable() const { return !m_remote_play_helper.isEmpty() && m_remote_play_status.value("available").toBool(); }
        [[nodiscard]] bool remotePlayRunning() const { return m_remote_play_status.value("running").toBool(); }
        [[nodiscard]] QString remotePlayMessage() const { return m_remote_play_message; }
        Q_INVOKABLE void refreshRemotePlay();
        Q_INVOKABLE void setRemotePlayOverride(bool enabled);
        Q_INVOKABLE void refreshRunningGames(bool includeAllApplications = false);
        Q_INVOKABLE bool captureRunningGame(int index, bool createProfile);
        [[nodiscard]] bool canManageProfile() const {
            return isValidProfileIndex() && m_profiles.at(static_cast<size_t>(m_profile_index)).name != "mako";
        }
        [[nodiscard]] QString profileOperationError() const { return m_profile_operation_error; }
        Q_INVOKABLE void clearProfileOperationError() { m_profile_operation_error.clear(); emit refreshUI(); }
        Q_INVOKABLE bool openVkBasaltConfig();
        Q_INVOKABLE bool addCustomShader(const QString& path);
        Q_INVOKABLE void refreshCustomShaders();
        Q_INVOKABLE bool deleteSelectedCustomShaders();
        Q_INVOKABLE void refreshLosslessScaling();
        [[nodiscard]] bool isLosslessScalingMissing() const { return m_lossless_scaling_missing; }
        /// LSFG cannot run, so the Renderer would use MAKO FG.
        [[nodiscard]] bool isLsfgUnavailable() const;
        /// The visible selection's Lossless.dll is missing; MAKO FG or MAKO Scaler runs instead.
        [[nodiscard]] bool isLsfgMissing() const;
        [[nodiscard]] bool isLs1Missing() const;
        /// The selected LSFG 3.1 failed its check.
        [[nodiscard]] bool isLsfgIncompatible() const;
        /// The selected LSFG Next is not in this Lossless.dll.
        [[nodiscard]] bool isLsfgNextUnavailable() const;
        [[nodiscard]] bool isLs1Incompatible() const;
        /// The visible selection's check could not finish; the choice is unchanged.
        [[nodiscard]] bool isLsfgUnverified() const;
        [[nodiscard]] bool isLs1Unverified() const;
        /// The selected model loads, but MAKO was not tested with its shaders.
        [[nodiscard]] bool isLsfgUntested() const;
        [[nodiscard]] bool isLs1Untested() const;
        /// The Lossless Scaling Steam branch mako-cli suggests for a failed or
        /// untested selection; empty when switching branch would not help.
        [[nodiscard]] QString lsfgBranchAdvice() const;
        [[nodiscard]] QString ls1BranchAdvice() const;
        /// This app's MAKO Renderer has no mako-fg-host, as after a source build that
        /// staged no MAKO FG release. A sandboxed app cannot see the host's install
        /// and never reports it missing.
        [[nodiscard]] bool isMakoFgUnavailable() const { return m_mako_fg_unavailable; }
        /// Frame Generation would run the missing MAKO FG: it is the visible
        /// selection, or the Renderer would use it instead of an unavailable LSFG.
        [[nodiscard]] bool makoFgWarning() const;
        /// The mapped Camera or Movement Control's device is connected, but this
        /// user can read none of that kind, so the Renderer, which opens input
        /// devices as the game's user, cannot read it. A sandboxed app cannot
        /// see the host's devices and never reports it.
        [[nodiscard]] bool isFgCameraInputUnreadable() const;
        [[nodiscard]] bool isFgMovementInputUnreadable() const;
        /// Check which kinds of input device are connected and readable again.
        void refreshFgInputAccess();
        /// The shared MAKO FG shader cache: not-prepared, preparing, ready, failed or unavailable.
        [[nodiscard]] QString makoFgShaderState() const { return m_mako_fg_shader_state; }
        [[nodiscard]] int makoFgShaderCompletedSteps() const { return m_mako_fg_shader_completed_steps; }
        [[nodiscard]] int makoFgShaderTotalSteps() const { return m_mako_fg_shader_total_steps; }
        /// Why the last preparation failed, from its record.
        [[nodiscard]] QString makoFgShaderError() const { return m_mako_fg_shader_error; }
        /// A preparation was just requested and has not reported yet.
        [[nodiscard]] bool makoFgShaderRequested() const { return m_mako_fg_shader_requested; }
        /// Prepare now, after a failed or interrupted preparation.
        Q_INVOKABLE void prepareMakoFgShaders();

        /// Compile MAKO FG's shaders in the background after a MAKO or driver update. The app starts it;
        /// tests construct the backend without it.
        void startMakoFgShaderPreparation();

        [[nodiscard]] static bool isFractionalAdaptivePresetEnabled(
                const ls::GameConf& conf) noexcept {
            return conf.adaptive && !conf.adaptive_auto_base_fps_cap;
        }

        static void applyFractionalAdaptivePreset(
                ls::GameConf& conf, bool enabled) noexcept {
            conf.dynamic_cadence_recovery = false;
            conf.adaptive_auto_base_fps_cap = !enabled;
            if (enabled)
                conf.adaptive = true;
        }

        /// Frame Generation Type, as in MAKO Decky. Fixed multiplies every real frame; Partitioned keeps its own Real
        /// FPS and the Renderer generates the rest up to the display refresh rate, at most the multiplier; Adaptive
        /// targets an output FPS, Steady by default, with Fractional Adaptive inside it. The Real FPS Limit is separate
        /// and applies in every type; with Partitioned the lower of the two applies.
        [[nodiscard]] static QString frameGenerationType(
                const ls::GameConf& conf) {
            if (conf.adaptive)
                return QStringLiteral("adaptive");
            return conf.partitioned_real_fps > 0
                ? QStringLiteral("partitioned") : QStringLiteral("fixed");
        }

        [[nodiscard]] uint displayRefreshHz() const { return m_display_refresh_hz; }
        [[nodiscard]] uint partitionedOutputLimitFps() const { return m_partitioned_output_limit_fps; }
        Q_INVOKABLE void refreshPartitionedOutput();

        /// Start at half the available output, rounded up to a whole real frame.
        [[nodiscard]] static uint partitionedDefaultRealFps(const uint outputFps) noexcept {
            return (outputFps + 1) / 2;
        }

        /// The slider's first stop: the lowest real FPS that 5x still fills.
        [[nodiscard]] static uint partitionedSliderMinimum(const uint outputFps) noexcept {
            return (outputFps + 4) / 5;
        }

        /// The smallest multiplier that fills the display at this real FPS, as in MAKO Decky. The Renderer generates
        /// only what fits, so it is a ceiling: it matters only when the game falls short of its real FPS.
        [[nodiscard]] static size_t partitionedMultiplier(
                const uint realFps, const uint refreshHz) noexcept {
            const double needed = std::ceil(static_cast<double>(refreshHz) /
                static_cast<double>(std::max(realFps, 1U)) - 1e-9);
            return static_cast<size_t>(std::clamp(needed, 2.0, 5.0));
        }

        /// A Real FPS Limit can push the applied rate below the slider's first stop.
        [[nodiscard]] static uint partitionedAppliedRealFps(const ls::GameConf& conf, const uint refreshHz) noexcept {
            const uint applied = conf.base_fps_cap > 0
                ? std::min(conf.partitioned_real_fps, conf.base_fps_cap) : conf.partitioned_real_fps;
            return std::min(applied, refreshHz - 1);
        }

        /// The Real FPS Limit. In Partitioned a change also re-picks the smallest multiplier that fills the display at
        /// the real FPS that then applies, so a lower limit still fills it and a higher one steps back down.
        static void applyGameFpsLimit(ls::GameConf& conf, const uint limit, const uint refreshHz) noexcept {
            conf.base_fps_cap = std::min(limit, static_cast<uint>(ls::GameConfLimits::maximumBaseFpsCap));
            if (conf.base_fps_cap > 0)
                conf.dynamic_cadence_recovery = false;
            if (conf.adaptive || conf.partitioned_real_fps == 0)
                return;
            const uint refresh = refreshHz > 1 ? refreshHz : 120;
            conf.multiplier = partitionedMultiplier(partitionedAppliedRealFps(conf, refresh), refresh);
        }

        /// The slider spans the available output. Reserve the multiplier for the full display so lifting a
        /// temporary Steam limit never requires editing the profile.
        static void applyPartitionedSplit(ls::GameConf& conf, const uint realFps,
                const uint refreshHz, const uint limitFps = 0) noexcept {
            const uint refresh = refreshHz > 1 ? refreshHz : 120;
            const uint output = limitFps ? std::min(limitFps, refresh) : refresh;
            if (realFps >= output) {
                conf.frame_generation_enabled = false;
                return;
            }
            const uint minimum = partitionedSliderMinimum(output);
            // A set Real FPS Limit caps real frames in every type, so the slider stops at the limit.
            const uint cap = conf.base_fps_cap > 0 ? std::min(conf.base_fps_cap, output - 1) : output - 1;
            conf.frame_generation_enabled = true;
            conf.partitioned_real_fps = std::clamp(realFps, minimum, std::max(minimum, cap));
            conf.multiplier = partitionedMultiplier(partitionedAppliedRealFps(conf, refresh), refresh);
            conf.dynamic_cadence_recovery = false;
        }

        static bool applyFrameGenerationType(
                ls::GameConf& conf, const QString& type, const uint refreshHz = 120, const uint limitFps = 0) noexcept {
            const uint refresh = refreshHz > 1 ? refreshHz : 120;
            if (type == QStringLiteral("adaptive")) {
                // Preserve the saved Steady or Fractional preset.
                conf.adaptive = true;
            } else if (type == QStringLiteral("fixed")) {
                conf.adaptive = false;
                conf.partitioned_real_fps = 0;
            } else if (type == QStringLiteral("partitioned")) {
                conf.adaptive = false;
                if (conf.partitioned_real_fps == 0)
                    conf.partitioned_real_fps = partitionedDefaultRealFps(limitFps ? std::min(limitFps, refresh) : refresh);
                // At the real FPS that applies, so a lower Real FPS Limit still fills the display.
                conf.multiplier = partitionedMultiplier(partitionedAppliedRealFps(conf, refresh), refresh);
                conf.dynamic_cadence_recovery = false;
            } else {
                return false;
            }
            return true;
        }

        [[nodiscard]] static uint frameGenerationFactorIndex(
                const ls::GameConf& conf) noexcept {
            if (!conf.frame_generation_enabled)
                return 0;
            if (conf.adaptive) {
                return static_cast<uint>(std::clamp(
                    conf.adaptive_max_multiplier,
                    ls::GameConfLimits::minimumAdaptiveMaxMultiplier,
                    ls::GameConfLimits::maximumAdaptiveMaxMultiplier
                ) - ls::GameConfLimits::minimumAdaptiveMaxMultiplier + 1);
            }
            return static_cast<uint>(std::clamp(
                conf.multiplier,
                ls::GameConfLimits::minimumMultiplier,
                ls::GameConfLimits::maximumMultiplier
            ) - ls::GameConfLimits::minimumMultiplier + 1);
        }

        static void applyFrameGenerationFactorIndex(
                ls::GameConf& conf, const uint index) noexcept {
            if (index == 0) {
                conf.frame_generation_enabled = false;
                return;
            }
            conf.frame_generation_enabled = true;
            if (conf.adaptive) {
                conf.adaptive_max_multiplier = std::clamp(
                    ls::GameConfLimits::minimumAdaptiveMaxMultiplier + index - 1,
                    ls::GameConfLimits::minimumAdaptiveMaxMultiplier,
                    ls::GameConfLimits::maximumAdaptiveMaxMultiplier
                );
            } else {
                conf.multiplier = std::clamp(
                    ls::GameConfLimits::minimumMultiplier + index - 1,
                    ls::GameConfLimits::minimumMultiplier,
                    ls::GameConfLimits::maximumMultiplier
                );
            }
        }

    getters:
        [[nodiscard]] QStringListModel* calculateProfileListModel() const {
            return this->m_profile_list_model;
        }
        [[nodiscard]] bool getSeparatePowerModes() const {
            return isValidProfileIndex() && this->m_profiles.at(
                static_cast<size_t>(m_profile_index)).power_profiles.size() == 2;
        }
        [[nodiscard]] int getPowerMode() const { return m_power_mode; }
        [[nodiscard]] const ls::GameConf& editingProfile() const {
            const auto& base = m_profiles.at(static_cast<size_t>(m_profile_index));
            return getSeparatePowerModes() && m_power_mode > 0
                ? base.power_profiles.at(static_cast<size_t>(m_power_mode - 1)) : base;
        }
        [[nodiscard]] ls::GameConf& editingProfile() {
            auto& base = m_profiles.at(static_cast<size_t>(m_profile_index));
            return getSeparatePowerModes() && m_power_mode > 0
                ? base.power_profiles.at(static_cast<size_t>(m_power_mode - 1)) : base;
        }
        [[nodiscard]] int getProfileIndex() const {
            return this->m_profile_index;
        }

        [[nodiscard]] QString getDll() const {
            return QString::fromStdString(this->m_global.dll.value_or(""));
        }
        [[nodiscard]] bool getAllowFP16() const {
            return this->m_global.allow_fp16;
        }
        [[nodiscard]] bool getEnableZink() const {
            return this->m_launch.enable_zink;
        }
        [[nodiscard]] bool getZinkGamescopeComposition() const {
            return this->m_launch.zink_gamescope_composition;
        }
        [[nodiscard]] bool getDisableSteamOverlay() const {
            return this->m_launch.disable_steam_overlay;
        }
        [[nodiscard]] bool getEnableHdr() const {
            return !this->m_launch.disable_hdr_exposure;
        }
        [[nodiscard]] bool getForceAlsaAudio() const {
            return this->m_launch.force_alsa_audio;
        }
        [[nodiscard]] bool getEnableVkBasalt() const {
            if (!isValidProfileIndex()) return false;
            return this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).enabled;
        }
        [[nodiscard]] QString getVkBasaltSharpening() const {
            if (!isValidProfileIndex()) return QStringLiteral("cas");
            return QString::fromStdString(this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).sharpening);
        }
        [[nodiscard]] float getVkBasaltSharpness() const {
            if (!isValidProfileIndex()) return 0.5F;
            return this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).sharpness;
        }
        [[nodiscard]] float getVkBasaltDlsDenoise() const {
            if (!isValidProfileIndex()) return 0.2F;
            return this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).dls_denoise;
        }
        [[nodiscard]] QString getVkBasaltAntialiasing() const {
            if (!isValidProfileIndex()) return QStringLiteral("none");
            return QString::fromStdString(this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).antialiasing);
        }
        [[nodiscard]] QString getVkBasaltShader() const {
            if (!isValidProfileIndex()) return QStringLiteral("none");
            return QString::fromStdString(this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).shader);
        }
        [[nodiscard]] QString getVkBasaltConfigPath() const {
            if (!isValidProfileIndex()) return {};
            return QString::fromStdString(vkBasaltConfigPath(
                static_cast<size_t>(this->m_profile_index)
            ).string());
        }
        [[nodiscard]] QVariantList getCustomShaderEffects() const;
        [[nodiscard]] QString getProfileName() const { return isValidProfileIndex() ? QString::fromStdString(m_profiles.at(static_cast<size_t>(m_profile_index)).name) : QString(); }
        [[nodiscard]] QString shaderProfileName() const { return getProfileName(); }
        [[nodiscard]] QVariantList shaderParameterEffects() const { return m_shader_parameter_effects; }
        [[nodiscard]] bool shaderParametersLoading() const { return m_shader_parameters_loading; }
        [[nodiscard]] QString shaderParameterError() const { return m_shader_parameter_error; }
        Q_INVOKABLE void loadShaderParameters();
        Q_INVOKABLE bool setShaderParameters(const QVariantMap& changes);
        [[nodiscard]] QString getShaderLoadError() const { return this->m_shader_load_error; }
        [[nodiscard]] QString getLaunchOption() const;
        [[nodiscard]] bool getEnableMangoHud() const;
        [[nodiscard]] bool mangoHudAvailable() const { return m_mangohud_available; }
        [[nodiscard]] bool mangoHudChecking() const { return m_mangohud_process.state() != QProcess::NotRunning; }
        Q_INVOKABLE void refreshMangoHud();
        void enableMangoHudUpdated(bool enabled);
        [[nodiscard]] bool getMangoHudCountRealFrames() const;
        void mangoHudCountRealFramesUpdated(bool enabled);

#define VALIDATE_AND_GET_PROFILE(default) \
    if (!isValidProfileIndex()) return default; \
    auto& conf = this->editingProfile();

        [[nodiscard]] bool isValidProfileIndex() const {
            return this->m_profile_index >= 0 && std::cmp_less(this->m_profile_index, this->m_profiles.size());
        }
        [[nodiscard]] QStringListModel* calculateActiveInModel() const {
            if (!isValidProfileIndex()) return nullptr;
            return this->m_active_in_list_models.at(static_cast<size_t>(this->m_profile_index));
        }
        [[nodiscard]] int getActiveInIndex() const {
            if (!isValidProfileIndex()) return -1;
            return static_cast<int>(this->m_active_in_index);
        }
        [[nodiscard]] QString getMatchedProcesses() const {
            if (!isValidProfileIndex()) return {};
            QStringList processes;
            for (const auto& process : this->m_profiles.at(
                    static_cast<size_t>(this->m_profile_index)).active_in) {
                processes.append(QString::fromStdString(process));
            }
            return processes.join(", ");
        }

        [[nodiscard]] size_t getMultiplier() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::multiplier)
            return conf.multiplier;
        }
        [[nodiscard]] bool getFrameGenerationProvisioned() const {
            VALIDATE_AND_GET_PROFILE(
                ls::GameConfDefaults::frameGenerationProvisioned
            )
            return conf.frame_generation_provisioned;
        }
        [[nodiscard]] bool getFrameGenerationEnabled() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::frameGenerationEnabled)
            return conf.frame_generation_enabled;
        }
        [[nodiscard]] QString getGamescopeVrrMode() const {
            VALIDATE_AND_GET_PROFILE(QStringLiteral("follow-steam"))
            return QString::fromUtf8(ls::gamescopeVrrModeName(conf.gamescope_vrr_mode));
        }
        [[nodiscard]] uint getFrameGenerationFactorIndex() const {
            VALIDATE_AND_GET_PROFILE(1U)
            return frameGenerationFactorIndex(conf);
        }
        [[nodiscard]] bool getScalingEnabled() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::scalingEnabled)
            return conf.scaling_enabled;
        }
        [[nodiscard]] bool getSwapchainImageCountCompatibility() const {
            VALIDATE_AND_GET_PROFILE(
                ls::GameConfDefaults::swapchainImageCountCompatibility
            )
            return conf.swapchain_image_count_compatibility;
        }
        [[nodiscard]] bool getExtraSwapchainImage() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::extraSwapchainImage)
            return conf.extra_swapchain_image;
        }
        [[nodiscard]] bool getMailboxPresentationCompatibility() const {
            VALIDATE_AND_GET_PROFILE(
                ls::GameConfDefaults::mailboxPresentationCompatibility
            )
            return conf.mailbox_presentation_compatibility;
        }
        [[nodiscard]] bool getAntiLag() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::antiLag)
            return conf.anti_lag;
        }
        [[nodiscard]] bool getOverlay() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::overlay)
            return conf.overlay;
        }
        [[nodiscard]] QString getOverlayStyle() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::overlayStyleName(ls::GameConfDefaults::overlayStyle)))
            return QString::fromUtf8(ls::overlayStyleName(conf.overlay_style));
        }
        [[nodiscard]] QString getOverlayBarPosition() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::overlayBarPositionName(ls::GameConfDefaults::overlayBarPosition)))
            return QString::fromUtf8(ls::overlayBarPositionName(conf.overlay_bar_position));
        }
        [[nodiscard]] QString getOverlayPosition() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::overlayPositionName(ls::GameConfDefaults::overlayPosition)))
            return QString::fromUtf8(ls::overlayPositionName(conf.overlay_position));
        }
        [[nodiscard]] QString getOverlaySize() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::overlaySizeName(ls::GameConfDefaults::overlaySize)))
            return QString::fromUtf8(ls::overlaySizeName(conf.overlay_size));
        }
        [[nodiscard]] uint getOverlayOpacity() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::overlayOpacity)
            return conf.overlay_opacity;
        }
        [[nodiscard]] QString getFrameGenerationModel() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::frameGenerationModelName(ls::GameConfDefaults::frameGenerationModel)))
            return QString::fromUtf8(ls::frameGenerationModelName(conf.frame_generation_model));
        }
        [[nodiscard]] QString getLsfgModel() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::lsfgModelName(ls::GameConfDefaults::lsfgModel)))
            return QString::fromUtf8(ls::lsfgModelName(conf.lsfg_model));
        }
        [[nodiscard]] QString getMakoFgMode() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::makoFgModeName(ls::GameConfDefaults::makoFgMode)))
            return QString::fromUtf8(ls::makoFgModeName(conf.mako_fg_mode));
        }
        [[nodiscard]] QString getFgCameraInput() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::fgCameraInputName(ls::GameConfDefaults::fgCameraInput)))
            return QString::fromUtf8(ls::fgCameraInputName(conf.fg_camera_input));
        }
        [[nodiscard]] QString getFgMovementInput() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::fgMovementInputName(ls::GameConfDefaults::fgMovementInput)))
            return QString::fromUtf8(ls::fgMovementInputName(conf.fg_movement_input));
        }
        [[nodiscard]] QString getFgMotionBoost() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::fgMotionBoostName(ls::GameConfDefaults::fgMotionBoost)))
            return QString::fromUtf8(ls::fgMotionBoostName(conf.fg_motion_boost));
        }
        [[nodiscard]] QString getScalingMethod() const {
            VALIDATE_AND_GET_PROFILE(
                QString::fromUtf8(
                    ls::scalingMethodName(ls::GameConfDefaults::scalingMethod)
                )
            )
            return QString::fromUtf8(
                ls::scalingMethodName(ls::effectiveScalingMethod(conf))
            );
        }
        [[nodiscard]] float getScalingFactor() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::scalingFactor)
            return conf.scaling_factor;
        }
        [[nodiscard]] bool getScalingSupersampling() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::scalingSupersampling)
            return conf.scaling_supersampling;
        }
        [[nodiscard]] QString getHdrQuality() const {
            VALIDATE_AND_GET_PROFILE(QString::fromUtf8(ls::hdrQualityName(ls::GameConfDefaults::hdrQuality)))
            return QString::fromUtf8(ls::hdrQualityName(conf.hdr_quality));
        }
        [[nodiscard]] float getScalingSharpness() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::scalingSharpness)
            return conf.scaling_sharpness;
        }
        [[nodiscard]] bool getScalingAntiAliasing() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::scalingAntiAliasing)
            return conf.scaling_anti_aliasing;
        }
        [[nodiscard]] uint getFrameGenerationRefreshThreshold() const {
            VALIDATE_AND_GET_PROFILE(
                ls::GameConfDefaults::frameGenerationRefreshThreshold
            )
            return conf.frame_generation_refresh_threshold;
        }
        [[nodiscard]] QVariantList getGpuHeadroomPresets() const {
            QVariantList values;
            for (const auto value : ls::GameConfLimits::gpuHeadroomPercentPresets)
                values.append(value);
            return values;
        }
        [[nodiscard]] uint getGpuHeadroomPercent() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::gpuHeadroomPercent)
            return conf.gpu_headroom_percent;
        }
        [[nodiscard]] uint getBaseFPSCap() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::baseFpsCap)
            return conf.base_fps_cap;
        }
        [[nodiscard]] bool getAdaptive() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::adaptive)
            return conf.adaptive;
        }
        [[nodiscard]] bool getFractionalAdaptive() const {
            VALIDATE_AND_GET_PROFILE(false)
            return isFractionalAdaptivePresetEnabled(conf);
        }
        [[nodiscard]] uint getPartitionedRealFps() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::partitionedRealFps)
            return conf.partitioned_real_fps;
        }
        [[nodiscard]] QString getFrameGenerationType() const {
            VALIDATE_AND_GET_PROFILE(QStringLiteral("fixed"))
            return frameGenerationType(conf);
        }
        [[nodiscard]] bool getAdaptiveAutoBaseFPSCap() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::adaptiveAutoBaseFpsCap)
            return conf.adaptive_auto_base_fps_cap;
        }
        [[nodiscard]] QString getAdaptiveFractionalRealFramePriority() const {
            VALIDATE_AND_GET_PROFILE(QStringLiteral("auto"))
            return QString::fromUtf8(
                ls::adaptiveFractionalRealFramePriorityName(
                    conf.adaptive_fractional_real_frame_priority
                )
            );
        }
        [[nodiscard]] double getAdaptiveFractionalRealFramePriorityCap() const {
            VALIDATE_AND_GET_PROFILE(0.0)
            if (!isFractionalAdaptivePresetEnabled(conf))
                return 0.0;
            return ls::adaptiveFractionalRealFramePriorityCap(
                conf.adaptive_fractional_real_frame_priority,
                conf.target_fps
            );
        }
        Q_INVOKABLE double fractionalRealFramePriorityCapFor(
                const QString& priority) const {
            VALIDATE_AND_GET_PROFILE(0.0)
            const auto parsed = ls::adaptiveFractionalRealFramePriorityFromName(
                priority.toStdString()
            );
            return parsed ? ls::adaptiveFractionalRealFramePriorityCap(
                *parsed, conf.target_fps
            ) : 0.0;
        }
        [[nodiscard]] uint getTargetFPS() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::targetFps)
            return conf.target_fps;
        }
        [[nodiscard]] bool getAdaptiveTargetRefreshRate() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::adaptiveTargetRefreshRate)
            return conf.adaptive_target_refresh_rate;
        }
        [[nodiscard]] size_t getAdaptiveMaxMultiplier() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::adaptiveMaxMultiplier)
            return conf.adaptive_max_multiplier;
        }
        [[nodiscard]] bool getAdaptiveStableCadence() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::adaptiveStableCadence)
            return conf.adaptive_stable_cadence;
        }
        [[nodiscard]] bool getDynamicCadenceRecovery() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::dynamicCadenceRecovery)
            return conf.dynamic_cadence_recovery;
        }
        [[nodiscard]] double getDynamicCadenceProbeIntervalSeconds() const {
            VALIDATE_AND_GET_PROFILE(
                ls::GameConfDefaults::dynamicCadenceProbeIntervalSeconds
            )
            return conf.dynamic_cadence_probe_interval_seconds;
        }
        [[nodiscard]] bool getUltraPerformance() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::ultraPerformance)
            return conf.ultra_performance;
        }
        [[nodiscard]] float getFlowScale() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::flowScale)
            return ls::effectiveFlowScale(conf);
        }
        [[nodiscard]] bool getPerformanceMode() const {
            VALIDATE_AND_GET_PROFILE(ls::GameConfDefaults::performanceMode)
            return ls::effectivePerformanceMode(conf);
        }
        [[nodiscard]] QStringList calculateGPUList() const {
            return this->m_gpu_list;
        }
        [[nodiscard]] int getGPU() const {
            VALIDATE_AND_GET_PROFILE(0)
            auto gpu = QString::fromStdString(conf.gpu.value_or("Default"));
            return static_cast<int>(this->m_gpu_list.indexOf(gpu));
        }

        [[nodiscard]] uint getMinimumMultiplier() const noexcept {
            return static_cast<uint>(ls::GameConfLimits::minimumMultiplier);
        }
        [[nodiscard]] uint getMaximumMultiplier() const noexcept {
            return static_cast<uint>(ls::GameConfLimits::maximumMultiplier);
        }
        [[nodiscard]] float getMinimumScalingFactor() const noexcept {
            return ls::GameConfLimits::minimumScalingFactor;
        }
        [[nodiscard]] float getMaximumScalingFactor() const noexcept {
            return ls::GameConfLimits::maximumScalingFactor;
        }
        [[nodiscard]] float getMinimumScalingSharpness() const noexcept {
            return ls::GameConfLimits::minimumScalingSharpness;
        }
        [[nodiscard]] float getMaximumScalingSharpness() const noexcept {
            return ls::GameConfLimits::maximumScalingSharpness;
        }
        [[nodiscard]] uint getMaximumFrameGenerationRefreshThreshold()
                const noexcept {
            return ls::GameConfLimits::maximumFrameGenerationRefreshThreshold;
        }
        [[nodiscard]] uint getFrameGenerationRefreshThresholdPreset()
                const noexcept {
            return 60;
        }
        [[nodiscard]] uint getMinimumBaseFPSCap() const noexcept {
            return ls::GameConfLimits::minimumBaseFpsCap;
        }
        [[nodiscard]] uint getMinimumOverlayOpacity() const noexcept {
            return ls::GameConfLimits::minimumOverlayOpacityPercent;
        }
        [[nodiscard]] uint getMaximumOverlayOpacity() const noexcept {
            return ls::GameConfLimits::maximumOverlayOpacityPercent;
        }
        [[nodiscard]] uint getMaximumBaseFPSCap() const noexcept {
            return ls::GameConfLimits::maximumBaseFpsCap;
        }
        [[nodiscard]] uint getMinimumTargetFPS() const noexcept {
            return ls::GameConfLimits::minimumTargetFps;
        }
        [[nodiscard]] uint getMaximumTargetFPS() const noexcept {
            return ls::GameConfLimits::maximumTargetFps;
        }
        [[nodiscard]] uint getMinimumAdaptiveMaxMultiplier() const noexcept {
            return static_cast<uint>(
                ls::GameConfLimits::minimumAdaptiveMaxMultiplier
            );
        }
        [[nodiscard]] uint getMaximumAdaptiveMaxMultiplier() const noexcept {
            return static_cast<uint>(
                ls::GameConfLimits::maximumAdaptiveMaxMultiplier
            );
        }
        [[nodiscard]] double getMinimumDynamicCadenceProbeIntervalSeconds()
                const noexcept {
            return ls::GameConfLimits::
                minimumDynamicCadenceProbeIntervalSeconds;
        }
        [[nodiscard]] double getMaximumDynamicCadenceProbeIntervalSeconds()
                const noexcept {
            return ls::GameConfLimits::
                maximumDynamicCadenceProbeIntervalSeconds;
        }
        [[nodiscard]] QVariantList
                getDynamicCadenceProbeIntervalPresetsSeconds() const {
            QVariantList presets;
            presets.reserve(static_cast<qsizetype>(ls::GameConfLimits::
                dynamicCadenceProbeIntervalPresetsSeconds.size()));
            for (const float seconds : ls::GameConfLimits::
                    dynamicCadenceProbeIntervalPresetsSeconds) {
                presets.append(static_cast<double>(seconds));
            }
            return presets;
        }
        [[nodiscard]] float getMinimumFlowScale() const noexcept {
            return ls::GameConfLimits::minimumFlowScale;
        }
        [[nodiscard]] float getMaximumFlowScale() const noexcept {
            return ls::GameConfLimits::maximumFlowScale;
        }
        [[nodiscard]] float getMinimumVkBasaltStrength() const noexcept {
            return ls::vkBasaltStrengthMinimum;
        }
        [[nodiscard]] float getMaximumVkBasaltStrength() const noexcept {
            return ls::vkBasaltStrengthMaximum;
        }

#undef VALIDATE_AND_GET_PROFILE

    setters:
        void profileSelected(int idx);

        void activeInSelected(int idx) {
            this->m_active_in_index = idx;
            emit refreshUI();
        }

#define MARK_DIRTY() \
    this->m_config_dirty = true; \
    this->m_save_timer.start(); \
    emit refreshUI();

#define MARK_LAUNCH_DIRTY() \
    this->m_launch_dirty = true; \
    this->m_save_timer.start(); \
    emit refreshUI();

#define MARK_SHADER_DIRTY() \
    this->m_vkbasalt_dirty = true; \
    this->m_save_timer.start(); \
    emit refreshUI();

        void dllUpdated(const QString& dll) {
            auto& conf = this->m_global;
            if (dll.trimmed().isEmpty())
                conf.dll = std::nullopt;
            else
                conf.dll = dll.toStdString();
            refreshLosslessScaling();
            MARK_DIRTY()
        }
        void allowFP16Updated(bool allow_fp16) {
            auto& conf = this->m_global;
            conf.allow_fp16 = allow_fp16;
            MARK_DIRTY()
        }
        void enableZinkUpdated(bool enable_zink) {
            this->m_launch.enable_zink = enable_zink;
            MARK_LAUNCH_DIRTY()
        }
        void zinkGamescopeCompositionUpdated(bool composition) {
            this->m_launch.zink_gamescope_composition = composition;
            MARK_LAUNCH_DIRTY()
        }
        void disableSteamOverlayUpdated(bool disabled) {
            this->m_launch.disable_steam_overlay = disabled;
            MARK_LAUNCH_DIRTY()
        }
        void enableHdrUpdated(bool enabled) {
            // Preserve the launcher format and existing saved HDR choices.
            this->m_launch.disable_hdr_exposure = !enabled;
            MARK_LAUNCH_DIRTY()
        }
        void forceAlsaAudioUpdated(bool force_alsa_audio) {
            this->m_launch.force_alsa_audio = force_alsa_audio;
            MARK_LAUNCH_DIRTY()
        }
        void enableVkBasaltUpdated(bool enabled) {
            if (!isValidProfileIndex()) return;
            setExternalVulkanLayer(enabled ? QStringLiteral("vkbasalt") :
                (getEnableMangoHud() ? QStringLiteral("mangohud") : QString{}));
        }
        void vkBasaltSharpeningUpdated(const QString& sharpening) {
            const auto value = sharpening.toStdString();
            if (!ls::isVkBasaltSharpening(value)) return;
            if (!isValidProfileIndex()) return;
            this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).sharpening = value;
            MARK_SHADER_DIRTY()
        }
        void vkBasaltSharpnessUpdated(float sharpness) {
            if (!std::isfinite(sharpness)) return;
            if (!isValidProfileIndex()) return;
            this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).sharpness = std::clamp(
                sharpness,
                ls::vkBasaltStrengthMinimum,
                ls::vkBasaltStrengthMaximum
            );
            MARK_SHADER_DIRTY()
        }
        void vkBasaltDlsDenoiseUpdated(float denoise) {
            if (!std::isfinite(denoise)) return;
            if (!isValidProfileIndex()) return;
            this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).dls_denoise = std::clamp(
                denoise,
                ls::vkBasaltStrengthMinimum,
                ls::vkBasaltStrengthMaximum
            );
            MARK_SHADER_DIRTY()
        }
        void vkBasaltAntialiasingUpdated(const QString& antialiasing) {
            const auto value = antialiasing.toStdString();
            if (!ls::isVkBasaltAntialiasing(value)) return;
            if (!isValidProfileIndex()) return;
            this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).antialiasing = value;
            MARK_SHADER_DIRTY()
        }
        void vkBasaltShaderUpdated(const QString& shader) {
            const auto value = shader.toStdString();
            if (!ls::isVkBasaltShader(value)) return;
            if (!isValidProfileIndex()) return;
            this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).shader = value;
            this->m_vkbasalt_profiles.at(
                static_cast<size_t>(this->m_profile_index)
            ).manage_custom_shaders = true;
            MARK_SHADER_DIRTY()
        }

#define VALIDATE_AND_GET_PROFILE() \
    if (!isValidProfileIndex()) return; \
    auto& conf = this->editingProfile();

        void powerModeSelected(int mode) {
            if (mode < 0 || mode > 2 || (mode > 0 && !getSeparatePowerModes())) return;
            m_power_mode = mode;
            emit refreshUI();
        }
        void separatePowerModesUpdated(bool enabled) {
            if (!isValidProfileIndex()) return;
            auto& base = m_profiles.at(static_cast<size_t>(m_profile_index));
            if (enabled && base.power_profiles.empty()) {
                auto copy = base;
                base.power_profiles = {copy, copy};
                m_power_mode = ls::detectPowerSource() == ls::PowerSource::Docked ? 2 : 1;
            } else if (!enabled) {
                base.power_profiles.clear();
                m_power_mode = 0;
            }
            MARK_DIRTY()
        }

        void multiplierUpdated(size_t multiplier) {
            VALIDATE_AND_GET_PROFILE()
            conf.multiplier = std::clamp(
                multiplier,
                ls::GameConfLimits::minimumMultiplier,
                ls::GameConfLimits::maximumMultiplier
            );
            MARK_DIRTY()
        }
        void frameGenerationProvisionedUpdated(
                bool frame_generation_provisioned) {
            VALIDATE_AND_GET_PROFILE()
            conf.frame_generation_provisioned = frame_generation_provisioned;
            MARK_DIRTY()
        }
        void frameGenerationEnabledUpdated(bool frame_generation_enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.frame_generation_enabled = frame_generation_enabled;
            MARK_DIRTY()
        }
        void gamescopeVrrModeUpdated(const QString& value) {
            VALIDATE_AND_GET_PROFILE()
            const auto mode = ls::gamescopeVrrModeFromName(value.toStdString());
            if (!mode) return;
            conf.gamescope_vrr_mode = *mode;
            MARK_DIRTY()
        }
        void frameGenerationFactorIndexUpdated(uint index) {
            VALIDATE_AND_GET_PROFILE()
            applyFrameGenerationFactorIndex(conf, index);
            MARK_DIRTY()
        }
        void scalingEnabledUpdated(bool scaling_enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.scaling_enabled = scaling_enabled;
            MARK_DIRTY()
        }
        void hdrQualityUpdated(const QString& value) {
            const auto quality = ls::hdrQualityFromName(value.toStdString());
            if (!quality)
                return;
            VALIDATE_AND_GET_PROFILE()
            conf.hdr_quality = *quality;
            MARK_DIRTY()
        }
        void swapchainImageCountCompatibilityUpdated(bool enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.swapchain_image_count_compatibility = enabled;
            MARK_DIRTY()
        }
        void extraSwapchainImageUpdated(bool enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.extra_swapchain_image = enabled;
            MARK_DIRTY()
        }
        void mailboxPresentationCompatibilityUpdated(bool enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.mailbox_presentation_compatibility = enabled;
            MARK_DIRTY()
        }
        void antiLagUpdated(bool enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.anti_lag = enabled;
            MARK_DIRTY()
        }
        void overlayUpdated(bool enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.overlay = enabled;
            MARK_DIRTY()
        }
        void overlayStyleUpdated(const QString& value) {
            const auto parsed = ls::overlayStyleFromName(value.toStdString());
            if (!parsed)
                return;
            VALIDATE_AND_GET_PROFILE()
            conf.overlay_style = *parsed;
            MARK_DIRTY()
        }
        void overlayBarPositionUpdated(const QString& value) {
            const auto parsed = ls::overlayBarPositionFromName(value.toStdString());
            if (!parsed)
                return;
            VALIDATE_AND_GET_PROFILE()
            conf.overlay_bar_position = *parsed;
            MARK_DIRTY()
        }
        void overlayPositionUpdated(const QString& value) {
            const auto position = ls::overlayPositionFromName(value.toStdString());
            if (!position)
                return;
            VALIDATE_AND_GET_PROFILE()
            conf.overlay_position = *position;
            MARK_DIRTY()
        }
        void overlaySizeUpdated(const QString& value) {
            const auto size = ls::overlaySizeFromName(value.toStdString());
            if (!size)
                return;
            VALIDATE_AND_GET_PROFILE()
            conf.overlay_size = *size;
            MARK_DIRTY()
        }
        void overlayOpacityUpdated(uint percent) {
            VALIDATE_AND_GET_PROFILE()
            conf.overlay_opacity = std::clamp<uint>(percent,
                ls::GameConfLimits::minimumOverlayOpacityPercent,
                ls::GameConfLimits::maximumOverlayOpacityPercent);
            MARK_DIRTY()
        }
        void makoFgModeUpdated(const QString& value) {
            VALIDATE_AND_GET_PROFILE()
            const auto mode = ls::makoFgModeFromName(value.toStdString());
            if (!mode) return;
            conf.mako_fg_mode = *mode;
            MARK_DIRTY()
        }
        void fgCameraInputUpdated(const QString& value) {
            VALIDATE_AND_GET_PROFILE()
            const auto mapping = ls::fgCameraInputFromName(value.toStdString());
            if (!mapping) return;
            conf.fg_camera_input = *mapping;
            this->refreshFgInputAccess();
            MARK_DIRTY()
        }
        void fgMovementInputUpdated(const QString& value) {
            VALIDATE_AND_GET_PROFILE()
            const auto mapping = ls::fgMovementInputFromName(value.toStdString());
            if (!mapping) return;
            conf.fg_movement_input = *mapping;
            this->refreshFgInputAccess();
            MARK_DIRTY()
        }
        void fgMotionBoostUpdated(const QString& value) {
            VALIDATE_AND_GET_PROFILE()
            const auto boost = ls::fgMotionBoostFromName(value.toStdString());
            if (!boost || conf.fg_motion_boost == *boost) return;
            conf.fg_motion_boost = *boost;
            MARK_DIRTY()
        }
        void frameGenerationModelUpdated(const QString& value) {
            VALIDATE_AND_GET_PROFILE()
            const auto model = ls::frameGenerationModelFromName(value.toStdString());
            if (!model) return;
            conf.frame_generation_model = *model;
            if (conf.ultra_performance) conf.flow_scale = ls::effectiveFlowScale(conf);
            MARK_DIRTY()
        }
        // Lossless Scaling's model generation; restart-bound like the model.
        void lsfgModelUpdated(const QString& value) {
            VALIDATE_AND_GET_PROFILE()
            const auto model = ls::lsfgModelFromName(value.toStdString());
            if (!model) return;
            conf.lsfg_model = *model;
            MARK_DIRTY()
        }
        void scalingMethodUpdated(const QString& scaling_method) {
            VALIDATE_AND_GET_PROFILE()
            if (conf.scaling_enabled && conf.ultra_performance) return;
            const auto parsed = ls::scalingMethodFromName(
                scaling_method.toStdString()
            );
            if (!parsed) return;
            conf.scaling_method = *parsed;
            MARK_DIRTY()
        }
        void scalingFactorUpdated(float scaling_factor) {
            VALIDATE_AND_GET_PROFILE()
            if (!std::isfinite(scaling_factor)) return;
            conf.scaling_factor = std::clamp(
                scaling_factor,
                ls::GameConfLimits::minimumScalingFactor,
                ls::GameConfLimits::maximumScalingFactor
            );
            MARK_DIRTY()
        }
        void scalingSupersamplingUpdated(bool scaling_supersampling) {
            VALIDATE_AND_GET_PROFILE()
            conf.scaling_supersampling = scaling_supersampling;
            MARK_DIRTY()
        }
        void scalingSharpnessUpdated(float scaling_sharpness) {
            VALIDATE_AND_GET_PROFILE()
            if (!std::isfinite(scaling_sharpness)) return;
            conf.scaling_sharpness = std::clamp(
                scaling_sharpness,
                ls::GameConfLimits::minimumScalingSharpness,
                ls::GameConfLimits::maximumScalingSharpness
            );
            MARK_DIRTY()
        }
        void scalingAntiAliasingUpdated(bool scaling_anti_aliasing) {
            VALIDATE_AND_GET_PROFILE()
            conf.scaling_anti_aliasing = scaling_anti_aliasing;
            MARK_DIRTY()
        }
        void frameGenerationRefreshThresholdUpdated(
                uint frame_generation_refresh_threshold) {
            VALIDATE_AND_GET_PROFILE()
            conf.frame_generation_refresh_threshold = std::min(
                frame_generation_refresh_threshold,
                ls::GameConfLimits::maximumFrameGenerationRefreshThreshold
            );
            MARK_DIRTY()
        }
        void gpuHeadroomPercentUpdated(uint value) {
            VALIDATE_AND_GET_PROFILE()
            if (value > 20 || value % 5 != 0)
                return;
            conf.gpu_headroom_percent = value;
            if (value > 0)
                conf.dynamic_cadence_recovery = false;
            MARK_DIRTY()
        }
        void baseFPSCapUpdated(uint base_fps_cap) {
            VALIDATE_AND_GET_PROFILE()
            applyGameFpsLimit(conf, base_fps_cap, 120);
            MARK_DIRTY()
        }
        /// Set the Real FPS Limit from its entry, which knows its screen's refresh for Partitioned's multiplier.
        Q_INVOKABLE void setGameFpsLimit(uint base_fps_cap, uint refresh_hz) {
            VALIDATE_AND_GET_PROFILE()
            applyGameFpsLimit(conf, base_fps_cap, refresh_hz);
            MARK_DIRTY()
        }
        void partitionedRealFpsUpdated(uint partitioned_real_fps) {
            VALIDATE_AND_GET_PROFILE()
            conf.partitioned_real_fps = std::min(
                partitioned_real_fps,
                static_cast<uint>(ls::GameConfLimits::maximumBaseFpsCap)
            );
            if (conf.partitioned_real_fps > 0)
                conf.dynamic_cadence_recovery = false;
            MARK_DIRTY()
        }
        void adaptiveUpdated(bool adaptive) {
            VALIDATE_AND_GET_PROFILE()
            conf.adaptive = adaptive;
            MARK_DIRTY()
        }
        void fractionalAdaptiveUpdated(bool fractional_adaptive) {
            VALIDATE_AND_GET_PROFILE()
            applyFractionalAdaptivePreset(conf, fractional_adaptive);
            MARK_DIRTY()
        }
        /// The picker and the slider use the same live limit. Only direct edits save a split.
        Q_INVOKABLE void selectFrameGenerationType(const QString& type, uint refresh_hz) {
            VALIDATE_AND_GET_PROFILE()
            if (!applyFrameGenerationType(conf, type, refresh_hz, partitionedOutputLimitFps())) return;
            MARK_DIRTY()
        }
        Q_INVOKABLE void setPartitionedSplit(uint real_fps, uint refresh_hz) {
            VALIDATE_AND_GET_PROFILE()
            applyPartitionedSplit(conf, real_fps, refresh_hz, partitionedOutputLimitFps());
            MARK_DIRTY()
        }
        void frameGenerationTypeUpdated(const QString& type) {
            VALIDATE_AND_GET_PROFILE()
            if (!applyFrameGenerationType(conf, type)) return;
            MARK_DIRTY()
        }
        void adaptiveAutoBaseFPSCapUpdated(bool adaptive_auto_base_fps_cap) {
            VALIDATE_AND_GET_PROFILE()
            conf.adaptive_auto_base_fps_cap = adaptive_auto_base_fps_cap;
            if (adaptive_auto_base_fps_cap)
                conf.dynamic_cadence_recovery = false;
            MARK_DIRTY()
        }
        void adaptiveFractionalRealFramePriorityUpdated(
                const QString& priority) {
            VALIDATE_AND_GET_PROFILE()
            const auto parsed = ls::adaptiveFractionalRealFramePriorityFromName(
                priority.toStdString()
            );
            if (!parsed)
                return;
            conf.adaptive_fractional_real_frame_priority = *parsed;
            conf.dynamic_cadence_recovery = false;
            MARK_DIRTY()
        }
        void targetFPSUpdated(uint target_fps) {
            VALIDATE_AND_GET_PROFILE()
            conf.target_fps = std::clamp(
                target_fps,
                static_cast<uint>(ls::GameConfLimits::minimumTargetFps),
                static_cast<uint>(ls::GameConfLimits::maximumTargetFps)
            );
            MARK_DIRTY()
        }
        void adaptiveTargetRefreshRateUpdated(bool enabled) {
            VALIDATE_AND_GET_PROFILE()
            conf.adaptive_target_refresh_rate = enabled;
            MARK_DIRTY()
        }
        void adaptiveMaxMultiplierUpdated(size_t adaptive_max_multiplier) {
            VALIDATE_AND_GET_PROFILE()
            conf.adaptive_max_multiplier = std::clamp(
                adaptive_max_multiplier,
                ls::GameConfLimits::minimumAdaptiveMaxMultiplier,
                ls::GameConfLimits::maximumAdaptiveMaxMultiplier
            );
            MARK_DIRTY()
        }
        void adaptiveStableCadenceUpdated(bool adaptive_stable_cadence) {
            VALIDATE_AND_GET_PROFILE()
            conf.adaptive_stable_cadence = adaptive_stable_cadence;
            MARK_DIRTY()
        }
        void dynamicCadenceRecoveryUpdated(bool dynamic_cadence_recovery) {
            VALIDATE_AND_GET_PROFILE()
            conf.dynamic_cadence_recovery = dynamic_cadence_recovery;
            if (dynamic_cadence_recovery) {
                conf.adaptive_auto_base_fps_cap = false;
                conf.adaptive_fractional_real_frame_priority =
                    ls::AdaptiveFractionalRealFramePriority::Auto;
                conf.base_fps_cap = 0;
                conf.partitioned_real_fps = 0;
                conf.gpu_headroom_percent = 0;
            }
            MARK_DIRTY()
        }
        void dynamicCadenceProbeIntervalSecondsUpdated(
                double dynamic_cadence_probe_interval_seconds) {
            VALIDATE_AND_GET_PROFILE()
            conf.dynamic_cadence_probe_interval_seconds = static_cast<float>(
                std::clamp(
                    dynamic_cadence_probe_interval_seconds,
                    static_cast<double>(ls::GameConfLimits::
                        minimumDynamicCadenceProbeIntervalSeconds),
                    static_cast<double>(ls::GameConfLimits::
                        maximumDynamicCadenceProbeIntervalSeconds)
                )
            );
            MARK_DIRTY()
        }
        void ultraPerformanceUpdated(bool ultra_performance) {
            VALIDATE_AND_GET_PROFILE()
            conf.ultra_performance = ultra_performance;
            conf.flow_scale = ultra_performance
                ? ls::effectiveFlowScale(conf)
                : ls::GameConfDefaults::flowScale;
            conf.performance_mode = ultra_performance;
            MARK_DIRTY()
        }
        void flowScaleUpdated(float flow_scale) {
            VALIDATE_AND_GET_PROFILE()
            if (conf.ultra_performance) return;
            conf.flow_scale = flow_scale;
            MARK_DIRTY()
        }
        void performanceModeUpdated(bool performance_mode) {
            VALIDATE_AND_GET_PROFILE()
            if (conf.ultra_performance) return;
            conf.performance_mode = performance_mode;
            MARK_DIRTY()
        }
        void gpuUpdated(int gpu_idx) {
            VALIDATE_AND_GET_PROFILE()
            const auto& gpu = this->m_gpu_list.at(gpu_idx);
            if (gpu.trimmed().isEmpty() || gpu == "Default")
                conf.gpu = std::nullopt;
            else
                conf.gpu.emplace(gpu.toStdString());
            MARK_DIRTY()
        }

        Q_INVOKABLE void addActiveIn(const QString& name) {
            if (name.trimmed().isEmpty()) return;
            if (!isValidProfileIndex()) return;
            auto& conf = m_profiles.at(static_cast<size_t>(m_profile_index));
            auto& active_in = conf.active_in;
            active_in.push_back(name.toStdString());

            auto& model = this->m_active_in_list_models
                .at(static_cast<size_t>(this->m_profile_index));
            model->insertRow(model->rowCount());
            model->setData(model->index(model->rowCount() - 1), name);
            MARK_DIRTY()
        }
        Q_INVOKABLE void removeActiveIn() {
            if (!isValidProfileIndex()) return;
            auto& conf = m_profiles.at(static_cast<size_t>(m_profile_index));
            if (this->m_active_in_index < 0 || std::cmp_greater_equal(static_cast<size_t>(this->m_active_in_index), conf.active_in.size()))
                return;

            auto& active_in = conf.active_in;
            active_in.erase(active_in.begin() + this->m_active_in_index);
            auto& model = this->m_active_in_list_models
                .at(static_cast<size_t>(this->m_profile_index));
            model->removeRow(this->m_active_in_index);
            if (!active_in.empty())
                this->m_active_in_index = 0;
            else
                this->m_active_in_index = -1;
            MARK_DIRTY()
        }

        Q_INVOKABLE bool createProfile(const QString& name);
        Q_INVOKABLE bool renameProfile(const QString& name);
        /// Restore the selected profile's settings to the Renderer defaults,
        /// keeping its name, process matches, Decky metadata, custom shaders
        /// and advanced shader options.
        Q_INVOKABLE bool resetProfile();
        Q_INVOKABLE bool deleteProfile();

#undef VALIDATE_AND_GET_PROFILE
#undef MARK_DIRTY
#undef MARK_LAUNCH_DIRTY
#undef MARK_SHADER_DIRTY

    signals:
        void supportExpandedChanged();
        void shaderParametersChanged();
        void refreshUI();
        void runningGamesChanged();
        void partitionedOutputChanged();
        void makoFgShaderStatusChanged();

    private:
        void initializePartitionedOutput();
        QFileSystemWatcher m_runtime_watcher{this};
        QString m_runtime_profile;
        uint m_display_refresh_hz{0};
        uint m_partitioned_output_limit_fps{0};

        std::filesystem::path m_proc_root;
        std::vector<RunningGame> m_running_games;
        std::unique_ptr<QThread> m_detection_thread;
        bool m_scanning_games{false};
        bool m_capture_failed{false};

        int m_power_mode{0};
        QString m_launcher_helper;
        QProcess m_mangohud_process;
        QTimer m_mangohud_timeout;
        bool m_mangohud_available{false};
        void initializeMangoHud();
        void setExternalVulkanLayer(const QString& layer);
        QString m_remote_play_helper;
        QProcess m_remote_play_process;
        QVariantList m_shader_parameter_effects;
        QProcess* m_shader_parameter_process{nullptr};
        bool m_shader_parameters_loading{false};
        QString m_shader_parameter_error;
        QString m_shader_helper;
        std::filesystem::path m_shader_parameter_path;
        std::string m_shader_parameter_content;
        QJsonObject m_remote_play_status;
        QString m_remote_play_message;
        void runRemotePlayAction(const QString& action);
        void initializeRemotePlay();
        ls::GlobalConf m_global;
        std::vector<ls::GameConf> m_profiles;
        ls::LaunchConf m_launch;
        std::vector<ls::VkBasaltConf> m_vkbasalt_profiles;

        QStringListModel* m_profile_list_model;
        bool m_lossless_scaling_missing{false};
        enum class ModelInspectionState { Unchecked, Checking, Available, Unavailable, Unknown };
        struct ModelInspection {
            QString key;
            QStringList arguments;
            ModelInspectionState state{ModelInspectionState::Unchecked};
            qint64 checkedAt{0};
            bool untested{false};
            QString branchAdvice;
        };
        // Each LSFG model keeps its own result, so switching between them warns at once.
        ModelInspection m_lsfg_inspection;
        ModelInspection m_lsfg_next_inspection;
        ModelInspection m_ls1_inspection;
        QString m_model_dll_path;
        QString m_model_cli;
        QTimer m_model_inspection_timer{this};
        QProcess* m_model_inspection_process{nullptr};
        QString m_model_inspection_request_key;
        ModelInspection* m_model_inspecting{nullptr};
        void initializeModelInspection();
        void updateModelInspectionKeys();
        void inspectSelectedModels();
        [[nodiscard]] bool losslessFrameGenerationShown() const;
        [[nodiscard]] bool losslessScalingShown() const;
        [[nodiscard]] bool lsfgNextSelected() const;
        /// The result for the edited profile's LSFG model.
        [[nodiscard]] const ModelInspection& lsfgInspection() const;
        [[nodiscard]] bool inspectionShown(const ModelInspection& inspection) const;
        bool m_mako_fg_unavailable{false};
        std::optional<ls::FgInputDeviceAccess> m_fg_input_access;
        QString m_mako_fg_shader_state{QStringLiteral("not-prepared")};
        int m_mako_fg_shader_completed_steps{0};
        int m_mako_fg_shader_total_steps{0};
        QString m_mako_fg_shader_error;
        bool m_mako_fg_shader_requested{false};
        qint64 m_mako_fg_shader_requested_until{0};
        QTimer m_mako_fg_shader_timer{this};
        void initializeMakoFgShaders();
        void refreshMakoFgShaderStatus();
        int m_profile_index{-1};

        std::vector<QStringListModel*> m_active_in_list_models;
        int m_active_in_index{-1};

        QStringList m_gpu_list;

        bool savePendingChanges(bool writeShaderFiles = true);
        std::filesystem::path m_config_path;
        std::filesystem::path m_launch_path;
        std::filesystem::path m_vkbasalt_profile_settings_path;
        std::filesystem::path m_profile_metadata_path;
        std::filesystem::path m_vkbasalt_profile_config_directory;
        std::filesystem::path m_vkbasalt_global_config_path;
        std::filesystem::path m_vkbasalt_shader_source_directory;
        std::filesystem::path m_vkbasalt_shader_directory;
        QJsonObject m_wrapper_settings_root;
        QJsonObject m_profile_metadata_root;
        std::map<std::string, std::string> m_profile_steam_ids;
        QTimer m_save_timer{this};
        bool m_config_dirty{false};
        bool m_launch_dirty{false};
        bool m_vkbasalt_dirty{false};
        QString m_shader_load_error;
        QString m_profile_operation_error;
        bool m_profile_metadata_dirty{false};

        bool validateProfileName(const QString& name, bool renaming = false);
        bool applyProfileChange(const std::function<void()>& change,
            const std::vector<std::filesystem::path>& additionalPaths = {}, bool rebuildModels = true);
        void rebuildProfileModels();

        void loadVkBasaltProfiles();
        void writeVkBasaltShaderAssets() const;
        void writeVkBasaltProfiles();
        void writeSelectedVkBasaltConfig() const;
        void writeProfileMetadata() const;
        /// Profile list rows: MAKO Decky's friendly names, or TOML names,
        /// with clashing names told apart by ls::profileListLabels.
        [[nodiscard]] QStringList profileLabels() const;
        void renameVkBasaltProfile(
            const std::string& oldName,
            const std::string& newName
        );
        void deleteVkBasaltProfile(size_t profileIndex);
        [[nodiscard]] std::filesystem::path vkBasaltConfigPath(
            size_t profileIndex
        ) const;
        [[nodiscard]] std::filesystem::path vkBasaltConfigPathForName(
            const std::string& profileName, bool useSteamIdentity = true
        ) const;
    };

}

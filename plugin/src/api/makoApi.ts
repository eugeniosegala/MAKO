import { callable } from "@decky/api";
import type {
  ConfigurationData,
  ConfigurationPatch,
  FlatpakRuntimeStatusField,
  FlatpakRuntimeVersion,
  ProfileKind,
} from "../config/configSchema";
export {
  DEFAULT_MAKO_WRAPPER_PATH,
  DEFAULT_STEAM_LAUNCH_OPTION,
} from "../config/runtimePaths";
export type Nullable<T> = T | null;

// Type definitions for API responses
export interface InstallationResult {
  success: boolean;
  error: Nullable<string>;
  message: string;
  removed_files?: Nullable<string[]>;
  flatpak_extensions_updated?: FlatpakRuntimeVersion[];
  flatpak_refresh_error?: string;
}

export interface InstallationStatus {
  installed: boolean;
  lib_exists: boolean;
  json_exists: boolean;
  script_exists: boolean;
  lib_path: string;
  json_path: string;
  script_path: string;
  installed_engine_version: Nullable<string>;
  expected_engine_version: Nullable<string>;
  engine_version_known: boolean;
  engine_update_required: boolean;
  host_architecture: Nullable<string>;
  host_architecture_supported: boolean;
  system_renderer_notice: Nullable<string>;
  error: Nullable<string>;
}

export interface DllDetectionResult {
  detected: boolean;
  path: Nullable<string>;
  source: Nullable<string>;
  message: Nullable<string>;
  error: Nullable<string>;
}

export interface ModelStatusResult {
  compatible: boolean | null;
  reason: string | null;
  /** Only for a compatible model: whether MAKO was tested with these shaders. */
  tested: boolean | null;
  /** The Lossless Scaling Steam branch to suggest, or null when it would not help. */
  branch_advice: string | null;
}

// Use centralized configuration data type
export type MakoConfig = ConfigurationData;

export interface CustomShaderEffect {
  id: string;
  name: string;
  path: string;
}

export interface ShaderParameterPresentation {
  widget:
    | ""
    | "input"
    | "drag"
    | "slider"
    | "combo"
    | "radio"
    | "list"
    | "color"
    | "button";
  group: string;
  label: string;
  component: number;
  count: number;
}

export interface ShaderParameter {
  key: string;
  label: string;
  description: string;
  category: string;
  type: "bool" | "int" | "uint" | "float";
  default: number;
  value: number;
  min: number | null;
  max: number | null;
  step: number | null;
  items: string[];
  presentation?: ShaderParameterPresentation;
  resettable?: boolean;
}

export interface ShaderEffectParameters {
  id: string;
  name: string;
  path: string;
  parameters: ShaderParameter[];
  error: string | null;
}

export interface ShaderParametersResult {
  success: boolean;
  message: string;
  error: string | null;
  effects: ShaderEffectParameters[];
}

export const getShaderParameters = callable<[string], ShaderParametersResult>(
  "get_shader_parameters",
);
export const setShaderParameters = callable<
  [string, Record<string, number | null>],
  ShaderParametersResult
>("set_shader_parameters");

export interface ConfigResult {
  success: boolean;
  config: Nullable<MakoConfig>;
  vkbasalt_config_path?: string;
  custom_shader_effects?: CustomShaderEffect[];
  separate_power_modes?: boolean;
  power_mode?: string;
  power_source?: string;
  message: string;
  error: Nullable<string>;
}

export type ConfigUpdateResult = ConfigResult;

export interface LaunchOptionResult {
  launch_option: string;
  wrapper_path: string;
  instructions: string;
  explanation: string;
}

export interface FgmodCheckResult {
  success: boolean;
  exists: boolean;
  path?: string;
  error?: Nullable<string>;
}

// Flatpak management interfaces
export type FlatpakExtensionStatus = {
  success: boolean;
  message: string;
  error: Nullable<string>;
} & Record<FlatpakRuntimeStatusField, boolean>;

export interface FlatpakApp {
  app_id: string;
  app_name: string;
  wrapper_path: string;
  runtime_version: Nullable<FlatpakRuntimeVersion>;
  has_filesystem_override: boolean;
  has_wrapper_override: boolean;
  has_env_override: boolean;
  has_required_env_override: boolean;
}

export interface FlatpakAppInfo {
  success: boolean;
  message: string;
  error: Nullable<string>;
  apps: FlatpakApp[];
  total_apps: number;
}

export interface FlatpakOperationResult {
  success: boolean;
  message: string;
  error: Nullable<string>;
  app_id?: string;
  operation?: string;
}

// Profile management interfaces
export interface ProfileDetails {
  profile_name: string;
  display_name: string;
  kind: ProfileKind | string;
  steam_app_id: string | null;
  processes: string[];
}

export interface ProfilesResult {
  success: boolean;
  profiles: Nullable<string[]>;
  current_profile: Nullable<string>;
  profile_details: Nullable<ProfileDetails[]>;
  message: string;
  error: Nullable<string>;
}

export interface ProfileResult {
  success: boolean;
  profile_name?: Nullable<string>;
  current_profile?: Nullable<string>;
  profile?: Nullable<ProfileDetails>;
  changed?: Nullable<boolean>;
  game_running?: Nullable<boolean>;
  power_source?: string;
  remote_play_running?: Nullable<boolean>;
  message: string;
  error: Nullable<string>;
}

export type RuntimeApplicationPhase =
  | "inactive"
  | "active"
  | "debouncing"
  | "preparing"
  | "draining"
  | "failed"
  | "swapchain-recreation"
  | "process-restart";

export interface RuntimeProfileSnapshot {
  name: string;
  gpu: Nullable<string>;
  multiplier: number;
  frame_generation_provisioned: boolean;
  frame_generation_model?: string;
  /** Lossless Scaling model; absent means LSFG 3.1. */
  lsfg_model?: string;
  frame_generation_enabled: boolean;
  scaling_enabled: boolean;
  scaling_method: string;
  scaling_factor: number;
  scaling_supersampling: boolean;
  scaling_sharpness: number;
  scaling_anti_aliasing: boolean;
  hdr_quality: "quality" | "balanced" | "performance";
  frame_generation_refresh_threshold: number;
  base_fps_cap: number;
  partitioned_real_fps: number;
  gpu_headroom_percent: number;
  adaptive: boolean;
  adaptive_auto_base_fps_cap: boolean;
  adaptive_fractional_real_frame_priority: string;
  target_fps: number;
  adaptive_target_refresh_rate: boolean;
  adaptive_max_multiplier: number;
  adaptive_stable_cadence: boolean;
  dynamic_cadence_recovery: boolean;
  dynamic_cadence_probe_interval_seconds: number;
  ultra_performance: boolean;
  flow_scale: number;
  effective_flow_scale: number;
  performance_mode: boolean;
  effective_performance_mode: boolean;
  pacing: string;
  required_generated_capacity: number;
}

export interface RuntimePendingFrameGenerationPolicy {
  adaptive: boolean;
  multiplier: number;
  // The requested Partitioned Real FPS, or 0 for Fixed, Adaptive or an older Renderer.
  partitioned_real_fps: number;
}

export interface RuntimePendingState {
  frame_generation_private: boolean;
  spatial_private: boolean;
  swapchain_recreation: boolean;
  process_restart: boolean;
  frame_generation_policy: Nullable<RuntimePendingFrameGenerationPolicy>;
}

export type RuntimeScalingMethod =
  "native" | "mako" | "ls1" | "ls1-performance";

export type RuntimeScalingPipeline =
  "inactive" | "pre-frame-generation" | "post-frame-generation";

export interface RuntimeFrameGenerationUnavailable {
  reason: string;
}

export interface RuntimeSpatialScalingState {
  active: boolean;
  activation_supported: boolean;
  inactive_reason: Nullable<string>;
  constraint_reason: Nullable<string>;
  source_width: number;
  source_height: number;
  presentation_width: number;
  presentation_height: number;
  gamescope_target_width: number;
  gamescope_target_height: number;
  requested_method: RuntimeScalingMethod;
  active_method: RuntimeScalingMethod;
  effective_factor: number;
  pipeline: RuntimeScalingPipeline;
  supersampling_active: boolean;
  fallback_reason: Nullable<string>;
  anti_aliasing_active: boolean;
  /** hdr-output, setup-failed or scaler-unavailable; older or defensive builds may name others. */
  anti_aliasing_inactive_reason: Nullable<string>;
  non_supersampling_factor_ceiling: Nullable<number>;
}

export interface RuntimeContextState {
  pid: number;
  process_start_ticks: number;
  context: number;
  role: "frame-generation" | "spatial-scaling";
  updated_unix_ms: number;
  state_revision: number;
  phase: RuntimeApplicationPhase;
  reason: string;
  pending: RuntimePendingState;
  applied_generated_capacity: number;
  frame_generation_active: boolean;
  frame_generation_unavailable: Nullable<RuntimeFrameGenerationUnavailable>;
  gpu_headroom_state: string;
  /** The display refresh Partitioned fills, or null when the Renderer reports none. */
  display_refresh_hz: Nullable<number>;
  partitioned_output_limit_fps: Nullable<number>;
  spatial_scaling: RuntimeSpatialScalingState;
  requested: RuntimeProfileSnapshot;
  applied: RuntimeProfileSnapshot;
  error: Nullable<string>;
}

export interface RuntimeStatusResult {
  success: boolean;
  phase: RuntimeApplicationPhase;
  contexts: RuntimeContextState[];
  message: string;
  error: Nullable<string>;
}

export function configFailureResult(error: string): ConfigResult {
  return { success: false, config: null, message: "", error };
}

export function profilesFailureResult(error: string): ProfilesResult {
  return {
    success: false,
    profiles: null,
    current_profile: null,
    profile_details: null,
    message: "",
    error,
  };
}

export function profileFailureResult(
  error: string,
  fields: Partial<Omit<ProfileResult, "success" | "message" | "error">> = {},
): ProfileResult {
  return { success: false, message: "", error, ...fields };
}

export type MakoFgShaderState =
  | "not-prepared"
  | "preparing"
  | "ready"
  | "failed"
  | "unavailable";
export interface MakoFgShaderStatusResult {
  success: boolean;
  state: MakoFgShaderState;
  completed_steps: number;
  total_steps: number;
  seconds: Nullable<number>;
  finished_at: Nullable<number>;
  error: Nullable<string>;
}
export interface MakoFgShaderPreparationResult {
  success: boolean;
  error: Nullable<string>;
}

// API functions
export const installMako = callable<[], InstallationResult>("install_mako");
export const uninstallMako = callable<[], InstallationResult>("uninstall_mako");
export const checkMakoInstalled = callable<[], InstallationStatus>(
  "check_mako_installed",
);
export const getMakoFgShaderStatus = callable<[], MakoFgShaderStatusResult>(
  "get_mako_fg_shader_status",
);
export const prepareMakoFgShaders = callable<[], MakoFgShaderPreparationResult>(
  "prepare_mako_fg_shaders",
);
export const checkLosslessScalingDll = callable<[string?], DllDetectionResult>(
  "check_lossless_scaling_dll",
);
export const checkScalingModel = callable<
  [string, string, number, boolean],
  ModelStatusResult
>("check_scaling_model");
/** Omit the LSFG model for LSFG 3.1, which older backends check without it. */
export const checkFrameGenerationModel = callable<
  [dll: string, allowFp16: boolean, lsfgModel?: string],
  ModelStatusResult
>("check_frame_generation_model");

export interface FrameRecordingSummary {
  name: string;
  complete: boolean;
  frames?: number;
  dropped?: number;
  width?: number;
  height?: number;
  end_reason?: string;
}
export interface FrameRecordingArmedGame {
  process: string;
  mode: "burst" | "ring";
  seconds: number;
  delay: number;
}
export interface FrameRecordingRequestResult {
  success: boolean;
  directory?: string;
  error?: string;
}
export interface FrameRecordingStatusResult {
  success: boolean;
  pending?: boolean;
  status?: string;
  armed?: FrameRecordingArmedGame[];
  launch_option?: string;
  recordings?: FrameRecordingSummary[];
  directory?: string;
  error?: string;
}
export const requestFrameRecording = callable<[], FrameRecordingRequestResult>(
  "request_frame_recording",
);
export const getFrameRecordingStatus = callable<
  [],
  FrameRecordingStatusResult
>("get_frame_recording_status");
export const getMakoConfig = callable<[], ConfigResult>("get_mako_config");
export const getProfileConfig = callable<[string, string?], ConfigResult>(
  "get_profile_config",
);

export const reloadProfileShaders = callable<[string], ConfigResult>(
  "reload_profile_shaders",
);
export const addProfileShader = callable<[string, string], ConfigResult>(
  "add_profile_shader",
);
export const deleteProfileShaders = callable<[string, string[]], ConfigResult>(
  "delete_profile_shaders",
);
export const getRuntimeStatus = callable<
  [profileName?: string, appId?: string],
  RuntimeStatusResult
>("get_runtime_status");
export const setSteamFrameLimit = callable<
  [appId: number, fps: number | null],
  boolean
>("set_steam_frame_limit");
export interface RemotePlayResult {
  success: boolean;
  message: string;
  error: Nullable<string>;
  installed: boolean;
  managed: boolean;
  available: boolean;
  running: boolean;
  frame_generation_active: boolean;
  profile_name: string;
  pids: number[];
  conflict: boolean;
  steam_updated: boolean;
}
export const getRemotePlayStatus = callable<[], RemotePlayResult>(
  "get_remote_play_status",
);
export const installRemotePlayOverride = callable<[], RemotePlayResult>(
  "install_remote_play_override",
);
export const removeRemotePlayOverride = callable<[], RemotePlayResult>(
  "remove_remote_play_override",
);
export const getLaunchOption = callable<[], LaunchOptionResult>(
  "get_launch_option",
);
export const checkFgmodDirectory = callable<[], FgmodCheckResult>(
  "check_fgmod_directory",
);

// Flatpak management API functions
export const checkFlatpakExtensionStatus = callable<[], FlatpakExtensionStatus>(
  "check_flatpak_extension_status",
);
export const installFlatpakExtension = callable<
  [FlatpakRuntimeVersion],
  FlatpakOperationResult
>("install_flatpak_extension");
export const uninstallFlatpakExtension = callable<
  [FlatpakRuntimeVersion],
  FlatpakOperationResult
>("uninstall_flatpak_extension");
export const getFlatpakApps = callable<[], FlatpakAppInfo>("get_flatpak_apps");
export const setFlatpakAppOverride = callable<[string], FlatpakOperationResult>(
  "set_flatpak_app_override",
);
export const removeFlatpakAppOverride = callable<
  [string],
  FlatpakOperationResult
>("remove_flatpak_app_override");

// Updated config function using object-based configuration (single source of truth)
export const updateMakoConfig = callable<
  [ConfigurationData],
  ConfigUpdateResult
>("update_mako_config");

// Object-based configuration helper
export const updateMakoConfigFromObject = async (
  config: ConfigurationData,
): Promise<ConfigUpdateResult> => {
  return updateMakoConfig(config);
};

// Self-updater API functions
// Profile management API functions
export const getProfiles = callable<[], ProfilesResult>("get_profiles");
export const createProfile = callable<[string, string?], ProfileResult>(
  "create_profile",
);
export const deleteProfile = callable<[string], ProfileResult>(
  "delete_profile",
);
export const renameProfile = callable<[string, string], ProfileResult>(
  "rename_profile",
);
export const captureGameProfile = callable<
  [string, string, string?],
  ProfileResult
>("capture_game_profile");
export const setCurrentProfile = callable<[string], ProfileResult>(
  "set_current_profile",
);
export const syncCurrentProfile = callable<[string], ProfileResult>(
  "sync_current_profile",
);
export const updateProfileConfig = callable<
  [string, ConfigurationData],
  ConfigUpdateResult
>("update_profile_config");
export const updateProfileConfigFields = callable<
  [string, ConfigurationPatch, string?],
  ConfigUpdateResult
>("update_profile_config_fields");

export const setProfilePowerModes = callable<[string, boolean], ConfigResult>(
  "set_profile_power_modes",
);
export const resetProfileConfig = callable<[string], ConfigResult>(
  "reset_profile_config",
);

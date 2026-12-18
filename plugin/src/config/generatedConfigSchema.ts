// src/config/generatedConfigSchema.ts
// Stable cross-language profile contract
export const DEFAULT_PROFILE_NAME = "mako" as const;
export const MAKO_WRAPPER_RELATIVE_PATH = ".local/bin/mako-run" as const;
export const PER_GAME_WRAPPER_FLATPAK_APP_IDS = [
  "com.heroicgameslauncher.hgl",
  "net.lutris.Lutris",
] as const;
export const PROFILE_KIND_DEFAULT = "default" as const;
export const PROFILE_KIND_GAME = "game" as const;
export const PROFILE_KIND_PROCESS = "process" as const;
export const PROFILE_KIND_MANUAL = "manual" as const;
export const PROFILE_KIND_VALUES = [
  PROFILE_KIND_DEFAULT,
  PROFILE_KIND_GAME,
  PROFILE_KIND_PROCESS,
  PROFILE_KIND_MANUAL,
] as const;
export type ProfileKind = (typeof PROFILE_KIND_VALUES)[number];

// Ordered Flatpak runtime contract generated from shared_config.py
export const SUPPORTED_FLATPAK_RUNTIMES = [
  { version: "23.08", statusField: "installed_23_08", i18nKey: "FLATPAK_RUNTIME_VERSION" },
  { version: "24.08", statusField: "installed_24_08", i18nKey: "FLATPAK_RUNTIME_VERSION" },
  { version: "25.08", statusField: "installed_25_08", i18nKey: "FLATPAK_RUNTIME_VERSION" },
  { version: "26.08", statusField: "installed_26_08", i18nKey: "FLATPAK_RUNTIME_VERSION" },
] as const;
export type FlatpakRuntimeVersion =
  (typeof SUPPORTED_FLATPAK_RUNTIMES)[number]["version"];
export type FlatpakRuntimeStatusField =
  (typeof SUPPORTED_FLATPAK_RUNTIMES)[number]["statusField"];
export type FlatpakRuntimeI18nKey =
  (typeof SUPPORTED_FLATPAK_RUNTIMES)[number]["i18nKey"];

// Shared backend validation and Decky UI limits
export const BASE_FPS_CAP_MIN = 0 as const;
export const BASE_FPS_CAP_MAX = 1000 as const;
export const BASE_FPS_CAP_UI_MAX = 120 as const;
export const PARTITIONED_REAL_FPS_MAX = 1000 as const;
export const GPU_HEADROOM_PERCENT_VALUES = [0, 5, 10, 15, 20] as const;
export const TARGET_FPS_MIN = 30 as const;
export const TARGET_FPS_MAX = 1000 as const;
export const TARGET_FPS_UI_MAX = 240 as const;
export const ADAPTIVE_MAX_MULTIPLIER_MIN = 2 as const;
export const ADAPTIVE_MAX_MULTIPLIER_MAX = 5 as const;
export const ADAPTIVE_MINIMUM_BASE_FPS = 10 as const;
export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO = "auto" as const;
export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW = "low" as const;
export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM = "medium" as const;
export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH = "high" as const;
export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH = "very-high" as const;
export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES = [
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH,
  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH,
] as const;
export type AdaptiveFractionalRealFramePriority =
  (typeof ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES)[number];
export const DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN = 0.1 as const;
export const DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX = 3 as const;
export const DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_VALUES = [
  0.1,
  0.2,
  0.25,
  0.5,
  0.75,
  1.0,
  1.5,
  2.0,
  3.0,
] as const;
export const FLOW_SCALE_MIN = 0.25 as const;
export const FLOW_SCALE_MAX = 1.0 as const;
export const SCALING_FACTOR_MIN = 1.0 as const;
export const SCALING_FACTOR_MAX = 2.0 as const;
export const SCALING_METHOD_NATIVE = "native" as const;
export const SCALING_METHOD_MAKO = "mako" as const;
export const SCALING_METHOD_LS1 = "ls1" as const;
export const SCALING_METHOD_LS1_PERFORMANCE = "ls1-performance" as const;
export const SCALING_METHOD_VALUES = [
  SCALING_METHOD_NATIVE,
  SCALING_METHOD_MAKO,
  SCALING_METHOD_LS1,
  SCALING_METHOD_LS1_PERFORMANCE,
] as const;
export type ScalingMethod = (typeof SCALING_METHOD_VALUES)[number];
export const OVERLAY_STYLE_RECTANGLE = "rectangle" as const;
export const OVERLAY_STYLE_BAR = "bar" as const;
export const OVERLAY_STYLE_FPS_ONLY = "fps-only" as const;
export const OVERLAY_BAR_POSITION_TOP = "top" as const;
export const OVERLAY_BAR_POSITION_BOTTOM = "bottom" as const;
export const OVERLAY_POSITION_TOP_LEFT = "top-left" as const;
export const OVERLAY_POSITION_TOP_CENTER = "top-center" as const;
export const OVERLAY_POSITION_TOP_RIGHT = "top-right" as const;
export const OVERLAY_POSITION_CENTER = "center" as const;
export const OVERLAY_POSITION_BOTTOM_LEFT = "bottom-left" as const;
export const OVERLAY_POSITION_BOTTOM_CENTER = "bottom-center" as const;
export const OVERLAY_POSITION_BOTTOM_RIGHT = "bottom-right" as const;
export const OVERLAY_POSITION_VALUES = [
  OVERLAY_POSITION_TOP_LEFT,
  OVERLAY_POSITION_TOP_CENTER,
  OVERLAY_POSITION_TOP_RIGHT,
  OVERLAY_POSITION_CENTER,
  OVERLAY_POSITION_BOTTOM_LEFT,
  OVERLAY_POSITION_BOTTOM_CENTER,
  OVERLAY_POSITION_BOTTOM_RIGHT,
] as const;
export type OverlayPosition = (typeof OVERLAY_POSITION_VALUES)[number];
export const OVERLAY_SIZE_SMALL = "small" as const;
export const OVERLAY_SIZE_MEDIUM = "medium" as const;
export const OVERLAY_SIZE_LARGE = "large" as const;
export const OVERLAY_SIZE_VALUES = [
  OVERLAY_SIZE_SMALL,
  OVERLAY_SIZE_MEDIUM,
  OVERLAY_SIZE_LARGE,
] as const;
export type OverlaySize = (typeof OVERLAY_SIZE_VALUES)[number];
export const OVERLAY_OPACITY_MIN = 10 as const;
export const OVERLAY_OPACITY_MAX = 100 as const;
export const OVERLAY_OPACITY_STEP = 5 as const;
export const SCALING_SHARPNESS_MIN = 0.0 as const;
export const SCALING_SHARPNESS_MAX = 1.0 as const;
export const ULTRA_PERFORMANCE_FLOW_SCALE = 0.7 as const;
export const ULTRA_PERFORMANCE_MAKO_FG_FLOW_SCALE = 0.6 as const;
export const FIXED_MULTIPLIER_MIN = 2 as const;
export const FIXED_MULTIPLIER_UI_MIN = 2 as const;
export const FIXED_MULTIPLIER_UI_MAX = 5 as const;
export const FRAME_GENERATION_REFRESH_THRESHOLD_MIN = 0 as const;
export const FRAME_GENERATION_REFRESH_THRESHOLD_MAX = 240 as const;
export const FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN = 30 as const;
export const FRAME_GENERATION_REFRESH_THRESHOLD_PRESET = 60 as const;

// Stable persisted values for the optional post-process Vulkan layer
export const EXTERNAL_VULKAN_LAYER_NONE = "" as const;
export const EXTERNAL_VULKAN_LAYER_MANGOHUD = "mangohud" as const;
export const EXTERNAL_VULKAN_LAYER_VKBASALT = "vkbasalt" as const;
export const EXTERNAL_VULKAN_LAYER_VALUES = [
  EXTERNAL_VULKAN_LAYER_NONE,
  EXTERNAL_VULKAN_LAYER_MANGOHUD,
  EXTERNAL_VULKAN_LAYER_VKBASALT,
] as const;
export type ExternalVulkanLayer =
  (typeof EXTERNAL_VULKAN_LAYER_VALUES)[number];

// Decky-owned vkBasalt controls
export const VKBASALT_SHARPENING_NONE = "none" as const;
export const VKBASALT_SHARPENING_CAS = "cas" as const;
export const VKBASALT_SHARPENING_DLS = "dls" as const;
export const VKBASALT_ANTIALIASING_NONE = "none" as const;
export const VKBASALT_ANTIALIASING_FXAA = "fxaa" as const;
export const VKBASALT_ANTIALIASING_SMAA = "smaa" as const;
export const VKBASALT_SHADER_NONE = "none" as const;
export const VKBASALT_SHADER_VIBRANCE = "vibrance" as const;
export const VKBASALT_SHADER_CURVES = "curves" as const;
export const VKBASALT_SHADER_DEBAND = "deband" as const;
export const VKBASALT_SHADER_TECHNICOLOR = "technicolor" as const;
export const VKBASALT_SHADER_SEPIA = "sepia" as const;
export const VKBASALT_SHADER_MONOCHROME = "monochrome" as const;
export const VKBASALT_SHADER_VIGNETTE = "vignette" as const;
export const VKBASALT_SHADER_HDR_LOOK = "hdr_look" as const;
export const VKBASALT_SHADER_COLOURFULNESS = "colourfulness" as const;
export const VKBASALT_SHADER_TECHNICOLOR2 = "technicolor2" as const;
export const VKBASALT_SHADER_DPX = "dpx" as const;
export const VKBASALT_SHADER_BLEACH_BYPASS = "bleach_bypass" as const;
export const VKBASALT_SHADER_NOIR = "noir" as const;
export const VKBASALT_SHADER_FILM_GRAIN = "film_grain" as const;
export const VKBASALT_SHADER_CARTOON = "cartoon" as const;
export const VKBASALT_SHADER_NOSTALGIA = "nostalgia" as const;
export const VKBASALT_SHADER_CHROMATIC_ABERRATION = "chromatic_aberration" as const;
export const VKBASALT_SHADER_CROP_STRETCH = "crop_stretch" as const;
export const VKBASALT_SHADER_CLARITY = "clarity" as const;
export const VKBASALT_SHADER_LEVELS_PLUS = "levels_plus" as const;
export const VKBASALT_STRENGTH_MIN = 0.0 as const;
export const VKBASALT_STRENGTH_MAX = 1.0 as const;

// Configuration field type enum - matches Python
export enum ConfigFieldType {
  BOOLEAN = "boolean",
  INTEGER = "integer",
  FLOAT = "float",
  STRING = "string"
}

// Field name constants for type-safe access
export const FRAME_GENERATION_MODEL = "frame_generation_model" as const;
export const LSFG_MODEL = "lsfg_model" as const;
export const MAKO_FG_MODE = "mako_fg_mode" as const;
export const FG_CAMERA_INPUT = "fg_camera_input" as const;
export const FG_MOVEMENT_INPUT = "fg_movement_input" as const;
export const FG_MOTION_BOOST = "fg_motion_boost" as const;
export const DLL = "dll" as const;
export const ALLOW_FP16 = "allow_fp16" as const;
export const SCALING_ENABLED = "scaling_enabled" as const;
export const SCALING_METHOD = "scaling_method" as const;
export const SCALING_FACTOR = "scaling_factor" as const;
export const SCALING_SUPERSAMPLING = "scaling_supersampling" as const;
export const SCALING_SHARPNESS = "scaling_sharpness" as const;
export const SCALING_ANTI_ALIASING = "scaling_anti_aliasing" as const;
export const FRAME_GENERATION_PROVISIONED = "frame_generation_provisioned" as const;
export const FRAME_GENERATION_ENABLED = "frame_generation_enabled" as const;
export const FRAME_GENERATION_REFRESH_THRESHOLD = "frame_generation_refresh_threshold" as const;
export const GPU_HEADROOM_PERCENT = "gpu_headroom_percent" as const;
export const BASE_FPS_CAP = "base_fps_cap" as const;
export const PARTITIONED_REAL_FPS = "partitioned_real_fps" as const;
export const MULTIPLIER = "multiplier" as const;
export const ADAPTIVE = "adaptive" as const;
export const ADAPTIVE_AUTO_BASE_FPS_CAP = "adaptive_auto_base_fps_cap" as const;
export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY = "adaptive_fractional_real_frame_priority" as const;
export const TARGET_FPS = "target_fps" as const;
export const ADAPTIVE_TARGET_REFRESH_RATE = "adaptive_target_refresh_rate" as const;
export const ADAPTIVE_MAX_MULTIPLIER = "adaptive_max_multiplier" as const;
export const ADAPTIVE_STABLE_CADENCE = "adaptive_stable_cadence" as const;
export const GAMESCOPE_VRR_MODE = "gamescope_vrr_mode" as const;
export const DYNAMIC_CADENCE_RECOVERY = "dynamic_cadence_recovery" as const;
export const DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS = "dynamic_cadence_probe_interval_seconds" as const;
export const ULTRA_PERFORMANCE = "ultra_performance" as const;
export const FLOW_SCALE = "flow_scale" as const;
export const PERFORMANCE_MODE = "performance_mode" as const;
export const PACING = "pacing" as const;
export const OVERLAY = "overlay" as const;
export const OVERLAY_STYLE = "overlay_style" as const;
export const OVERLAY_BAR_POSITION = "overlay_bar_position" as const;
export const OVERLAY_POSITION = "overlay_position" as const;
export const OVERLAY_SIZE = "overlay_size" as const;
export const OVERLAY_OPACITY = "overlay_opacity" as const;
export const ACTIVE_IN = "active_in" as const;
export const GPU = "gpu" as const;
export const DISABLE_MAKO = "disable_mako" as const;
export const HDR_QUALITY = "hdr_quality" as const;
export const DISABLE_HDR_EXPOSURE = "disable_hdr_exposure" as const;
export const GAMESCOPE_WSI_COMPATIBILITY = "gamescope_wsi_compatibility" as const;
export const SWAPCHAIN_IMAGE_COUNT_COMPATIBILITY = "swapchain_image_count_compatibility" as const;
export const EXTRA_SWAPCHAIN_IMAGE = "extra_swapchain_image" as const;
export const MAILBOX_PRESENTATION_COMPATIBILITY = "mailbox_presentation_compatibility" as const;
export const EXTERNAL_VULKAN_LAYER = "external_vulkan_layer" as const;
export const MANGOHUD_COUNT_REAL_FRAMES = "mangohud_count_real_frames" as const;
export const VKBASALT_SHARPENING = "vkbasalt_sharpening" as const;
export const VKBASALT_SHARPNESS = "vkbasalt_sharpness" as const;
export const VKBASALT_DLS_DENOISE = "vkbasalt_dls_denoise" as const;
export const VKBASALT_ANTIALIASING = "vkbasalt_antialiasing" as const;
export const VKBASALT_SHADER = "vkbasalt_shader" as const;
export const VKBASALT_MANAGE_CUSTOM_SHADERS = "vkbasalt_manage_custom_shaders" as const;
export const DISABLE_STEAMDECK_MODE = "disable_steamdeck_mode" as const;
export const DISABLE_STEAM_OVERLAY = "disable_steam_overlay" as const;
export const ENABLE_ZINK = "enable_zink" as const;
export const ZINK_GAMESCOPE_COMPOSITION = "zink_gamescope_composition" as const;
export const FORCE_ALSA_AUDIO = "force_alsa_audio" as const;
export const ANTI_LAG = "anti_lag" as const;

// Configuration field definition
export interface ConfigField {
  name: string;
  fieldType: ConfigFieldType;
  default: boolean | number | string;
  description: string;
}

// Configuration schema - auto-generated from Python
export const CONFIG_SCHEMA: Record<string, ConfigField> = {
  frame_generation_model: {
    name: "frame_generation_model",
    fieldType: ConfigFieldType.STRING,
    default: "mako-fg",
    description: "per-game frame generation model: lossless-scaling or mako-fg; requires a game restart"
  },
  lsfg_model: {
    name: "lsfg_model",
    fieldType: ConfigFieldType.STRING,
    default: "lsfg-3.1",
    description: "Lossless Scaling frame generation model used by lossless-scaling: lsfg-3.1 or lsfg-next; LSFG Next runs only when Lossless.dll contains it, otherwise MAKO FG runs; requires a game restart"
  },
  mako_fg_mode: {
    name: "mako_fg_mode",
    fieldType: ConfigFieldType.STRING,
    default: "balanced",
    description: "how often MAKO FG solves motion: quality, balanced, performance or extra-performance; higher modes free GPU time and can add artifacts"
  },
  fg_camera_input: {
    name: "fg_camera_input",
    fieldType: ConfigFieldType.STRING,
    default: "off",
    description: "optional control that turns the camera, read by MAKO FG: off, right-stick, left-stick or mouse"
  },
  fg_movement_input: {
    name: "fg_movement_input",
    fieldType: ConfigFieldType.STRING,
    default: "off",
    description: "optional control that moves the character, read by MAKO FG: off, left-stick, right-stick, wasd or arrows"
  },
  fg_motion_boost: {
    name: "fg_motion_boost",
    fieldType: ConfigFieldType.STRING,
    default: "off",
    description: "motion smoothing on MAKO FG generated frames: off, medium, strong or extreme"
  },
  dll: {
    name: "dll",
    fieldType: ConfigFieldType.STRING,
    default: "",
    description: "optional full path to Lossless.dll; leave blank for automatic discovery"
  },
  allow_fp16: {
    name: "allow_fp16",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "select FP16 for supported LSFG model and MAKO Scaler arithmetic; false selects FP32; LS1 always uses FP32"
  },
  scaling_enabled: {
    name: "scaling_enabled",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "restart-bound scaling engine switch independent of Gamescope WSI compatibility"
  },
  scaling_method: {
    name: "scaling_method",
    fieldType: ConfigFieldType.STRING,
    default: "mako",
    description: "live spatial selection inside a provisioned engine: Native Resolution, MAKO Scaler, LS1 Quality, or LS1 Performance"
  },
  scaling_factor: {
    name: "scaling_factor",
    fieldType: ConfigFieldType.FLOAT,
    default: 1.5,
    description: "output scaling factor from 1.0x to 2.0x"
  },
  scaling_supersampling: {
    name: "scaling_supersampling",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "allow quality supersampling beyond the proven display target while retaining Vulkan and memory safety ceilings"
  },
  scaling_sharpness: {
    name: "scaling_sharpness",
    fieldType: ConfigFieldType.FLOAT,
    default: 0.8,
    description: "scaling sharpness from zero to one"
  },
  scaling_anti_aliasing: {
    name: "scaling_anti_aliasing",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "anti-alias SDR frames with SMAA before MAKO Scaler reconstructs them; dormant for other methods"
  },
  frame_generation_provisioned: {
    name: "frame_generation_provisioned",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "restart-bound Frame Generation provisioning switch; disable to omit LSFG interop and backend resources"
  },
  frame_generation_enabled: {
    name: "frame_generation_enabled",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "live Frame Generation execution switch represented by 0x in the factor control"
  },
  frame_generation_refresh_threshold: {
    name: "frame_generation_refresh_threshold",
    fieldType: ConfigFieldType.INTEGER,
    default: 0,
    description: "pause frame generation at or below a confirmed Gamescope refresh rate, or outside Gamescope the X11 game window's display refresh rate; zero disables the guard"
  },
  gpu_headroom_percent: {
    name: "gpu_headroom_percent",
    fieldType: ConfigFieldType.INTEGER,
    default: 0,
    description: "live FG-only soft GPU utilization reserve: 0 (off), 5, 10, 15 or 20 percent; supported AMD telemetry required"
  },
  base_fps_cap: {
    name: "base_fps_cap",
    fieldType: ConfigFieldType.INTEGER,
    default: 0,
    description: "backend-independent real framerate cap applied before frame generation"
  },
  partitioned_real_fps: {
    name: "partitioned_real_fps",
    fieldType: ConfigFieldType.INTEGER,
    default: 0,
    description: "Partitioned real FPS outside Adaptive: another real framerate cap, the lower of it and base_fps_cap applies, and generation fills the display refresh up to the multiplier; zero is Fixed"
  },
  multiplier: {
    name: "multiplier",
    fieldType: ConfigFieldType.INTEGER,
    default: 2,
    description: "change the fps multiplier"
  },
  adaptive: {
    name: "adaptive",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "dynamically vary generated frames to approach a target framerate"
  },
  adaptive_auto_base_fps_cap: {
    name: "adaptive_auto_base_fps_cap",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "start at a half-target real FPS cap and let Smooth Cadence align validated integer-ratio rungs"
  },
  adaptive_fractional_real_frame_priority: {
    name: "adaptive_fractional_real_frame_priority",
    fieldType: ConfigFieldType.STRING,
    default: "auto",
    description: "optional Fractional Adaptive real-frame cap selected from cadence-friendly target ratios"
  },
  target_fps: {
    name: "target_fps",
    fieldType: ConfigFieldType.INTEGER,
    default: 90,
    description: "target displayed framerate for adaptive frame generation"
  },
  adaptive_target_refresh_rate: {
    name: "adaptive_target_refresh_rate",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "follow confirmed display refresh in Adaptive while retaining Target FPS as the fallback"
  },
  adaptive_max_multiplier: {
    name: "adaptive_max_multiplier",
    fieldType: ConfigFieldType.INTEGER,
    default: 3,
    description: "ceiling for generated frames in adaptive mode"
  },
  adaptive_stable_cadence: {
    name: "adaptive_stable_cadence",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "prefer an even display-divisor cadence; may lower real-frame cadence and increase input lag"
  },
  gamescope_vrr_mode: {
    name: "gamescope_vrr_mode",
    fieldType: ConfigFieldType.STRING,
    default: "follow-steam",
    description: "live Gamescope VRR preference during a matched MAKO game; follow Steam by default"
  },
  dynamic_cadence_recovery: {
    name: "dynamic_cadence_recovery",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "mode-independent compatibility recovery for native frame-rate switches; Fixed follows confirmed refresh, enabling clears both base FPS caps, and choosing an incompatible preset or cap disables recovery"
  },
  dynamic_cadence_probe_interval_seconds: {
    name: "dynamic_cadence_probe_interval_seconds",
    fieldType: ConfigFieldType.FLOAT,
    default: 2.0,
    description: "seconds between Dynamic Cadence Recovery probes; shorter intervals react faster but can make brief pacing hitches more frequent"
  },
  ultra_performance: {
    name: "ultra_performance",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "restart-bound low-power preset for either FG model with 60% flow scale for MAKO FG and 70% for Lossless Scaling, active-policy resource allocation, the lighter LSFG model for Lossless Scaling and MAKO Scaler when scaling is enabled, while respecting the global precision choice; compatible controls remain available after startup"
  },
  flow_scale: {
    name: "flow_scale",
    fieldType: ConfigFieldType.FLOAT,
    default: 0.8,
    description: "adjust Frame Generation motion-estimation resolution; lower values reduce GPU work and higher values favour quality"
  },
  performance_mode: {
    name: "performance_mode",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "use a lighter Frame Generation model to reduce GPU work at the cost of more visual artifacts"
  },
  pacing: {
    name: "pacing",
    fieldType: ConfigFieldType.STRING,
    default: "none",
    description: "frame pacing mode (currently only 'none' supported)"
  },
  overlay: {
    name: "overlay",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "live MAKO Overlay with frame rates, frame times, model, scaling, shader and GPU details"
  },
  overlay_style: {
    name: "overlay_style",
    fieldType: ConfigFieldType.STRING,
    default: "rectangle",
    description: "live MAKO Overlay style (rectangle, bar or fps-only)"
  },
  overlay_bar_position: {
    name: "overlay_bar_position",
    fieldType: ConfigFieldType.STRING,
    default: "top",
    description: "screen edge for the horizontal MAKO Overlay bar (top or bottom)"
  },
  overlay_position: {
    name: "overlay_position",
    fieldType: ConfigFieldType.STRING,
    default: "top-left",
    description: "position of the rectangular MAKO Overlay (top-left, top-center, top-right, center, bottom-left, bottom-center or bottom-right)"
  },
  overlay_size: {
    name: "overlay_size",
    fieldType: ConfigFieldType.STRING,
    default: "medium",
    description: "live MAKO Overlay size: small, medium or large"
  },
  overlay_opacity: {
    name: "overlay_opacity",
    fieldType: ConfigFieldType.INTEGER,
    default: 100,
    description: "live opacity of the entire MAKO Overlay in percent, 10 to 100"
  },
  active_in: {
    name: "active_in",
    fieldType: ConfigFieldType.STRING,
    default: "",
    description: "optional executable or process names, separated by commas"
  },
  gpu: {
    name: "gpu",
    fieldType: ConfigFieldType.STRING,
    default: "",
    description: "optional GPU name, vendor:device ID, or PCI bus ID"
  },
  disable_mako: {
    name: "disable_mako",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "troubleshooting: prevent MAKO Renderer loading on the next game launch"
  },
  hdr_quality: {
    name: "hdr_quality",
    fieldType: ConfigFieldType.STRING,
    default: "performance",
    description: "live HDR quality: quality, balanced (compact buffers), or performance (compact buffers and approximate HDR10 generation)"
  },
  disable_hdr_exposure: {
    name: "disable_hdr_exposure",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "disable game HDR exposure on the next launch"
  },
  gamescope_wsi_compatibility: {
    name: "gamescope_wsi_compatibility",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "enable the restart-bound Gamescope WSI compatibility layer independently of scaling"
  },
  swapchain_image_count_compatibility: {
    name: "swapchain_image_count_compatibility",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "preserve the application's requested swapchain image minimum for games that cannot start with generated-output headroom"
  },
  extra_swapchain_image: {
    name: "extra_swapchain_image",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "request one extra FIFO image with Game Swapchain Images for unscaled Fixed 2x or capped Fixed with scaling off or Native Resolution"
  },
  mailbox_presentation_compatibility: {
    name: "mailbox_presentation_compatibility",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "present Frame Generation through MAILBOX instead of ordered FIFO for games that cannot run with FIFO backpressure"
  },
  external_vulkan_layer: {
    name: "external_vulkan_layer",
    fieldType: ConfigFieldType.STRING,
    default: "",
    description: "optional guarded post-process Vulkan layer: MangoHud or vkBasalt"
  },
  mangohud_count_real_frames: {
    name: "mangohud_count_real_frames",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "order 64-bit MangoHud above MAKO so it counts the game's own frames instead of every output frame"
  },
  vkbasalt_sharpening: {
    name: "vkbasalt_sharpening",
    fieldType: ConfigFieldType.STRING,
    default: "cas",
    description: "MAKO-managed vkBasalt sharpening effect: none, CAS, or DLS"
  },
  vkbasalt_sharpness: {
    name: "vkbasalt_sharpness",
    fieldType: ConfigFieldType.FLOAT,
    default: 0.5,
    description: "MAKO-managed vkBasalt CAS or DLS sharpening strength"
  },
  vkbasalt_dls_denoise: {
    name: "vkbasalt_dls_denoise",
    fieldType: ConfigFieldType.FLOAT,
    default: 0.2,
    description: "MAKO-managed vkBasalt DLS denoise strength"
  },
  vkbasalt_antialiasing: {
    name: "vkbasalt_antialiasing",
    fieldType: ConfigFieldType.STRING,
    default: "none",
    description: "MAKO-managed vkBasalt anti-aliasing effect: none, FXAA, or SMAA"
  },
  vkbasalt_shader: {
    name: "vkbasalt_shader",
    fieldType: ConfigFieldType.STRING,
    default: "none",
    description: "Ordered colon-separated bundled effects or custom/<profile effect name>, or none"
  },
  vkbasalt_manage_custom_shaders: {
    name: "vkbasalt_manage_custom_shaders",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "Use the UI effect selection for custom shaders after the first explicit effect edit; false preserves legacy advanced chains"
  },
  disable_steamdeck_mode: {
    name: "disable_steamdeck_mode",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "disable Steam Deck mode (unlocks hidden settings in some games)"
  },
  disable_steam_overlay: {
    name: "disable_steam_overlay",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "disable Steam overlay hooks at launch to improve smoothness; may affect Steam Input and overlay features; restart required"
  },
  enable_zink: {
    name: "enable_zink",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "Enable Zink (Vulkan-based OpenGL implementation) for OpenGL games"
  },
  zink_gamescope_composition: {
    name: "zink_gamescope_composition",
    fieldType: ConfigFieldType.BOOLEAN,
    default: true,
    description: "with Zink, ask Gamescope to composite the game instead of scanning it out directly; restart required"
  },
  force_alsa_audio: {
    name: "force_alsa_audio",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "may improve compatibility with modes such as Zink and reduce audio stuttering or sudden loud sounds; restart required"
  },
  anti_lag: {
    name: "anti_lag",
    fieldType: ConfigFieldType.BOOLEAN,
    default: false,
    description: "minimize input lag in DXVK and VKD3D-Proton games by stopping them queuing frames ahead, and in DXVK 2.6 to 3.1 by starting each frame just in time; may lower FPS or make pacing less even in GPU-heavy games; launchers apply it before the game starts, so it requires a restart"
  },
};

// Type-safe configuration data structure
export interface ConfigurationData {
  frame_generation_model: string;
  lsfg_model: string;
  mako_fg_mode: string;
  fg_camera_input: string;
  fg_movement_input: string;
  fg_motion_boost: string;
  dll: string;
  allow_fp16: boolean;
  scaling_enabled: boolean;
  scaling_method: string;
  scaling_factor: number;
  scaling_supersampling: boolean;
  scaling_sharpness: number;
  scaling_anti_aliasing: boolean;
  frame_generation_provisioned: boolean;
  frame_generation_enabled: boolean;
  frame_generation_refresh_threshold: number;
  gpu_headroom_percent: number;
  base_fps_cap: number;
  partitioned_real_fps: number;
  multiplier: number;
  adaptive: boolean;
  adaptive_auto_base_fps_cap: boolean;
  adaptive_fractional_real_frame_priority: string;
  target_fps: number;
  adaptive_target_refresh_rate: boolean;
  adaptive_max_multiplier: number;
  adaptive_stable_cadence: boolean;
  gamescope_vrr_mode: string;
  dynamic_cadence_recovery: boolean;
  dynamic_cadence_probe_interval_seconds: number;
  ultra_performance: boolean;
  flow_scale: number;
  performance_mode: boolean;
  pacing: string;
  overlay: boolean;
  overlay_style: string;
  overlay_bar_position: string;
  overlay_position: string;
  overlay_size: string;
  overlay_opacity: number;
  active_in: string;
  gpu: string;
  disable_mako: boolean;
  hdr_quality: string;
  disable_hdr_exposure: boolean;
  gamescope_wsi_compatibility: boolean;
  swapchain_image_count_compatibility: boolean;
  extra_swapchain_image: boolean;
  mailbox_presentation_compatibility: boolean;
  external_vulkan_layer: string;
  mangohud_count_real_frames: boolean;
  vkbasalt_sharpening: string;
  vkbasalt_sharpness: number;
  vkbasalt_dls_denoise: number;
  vkbasalt_antialiasing: string;
  vkbasalt_shader: string;
  vkbasalt_manage_custom_shaders: boolean;
  disable_steamdeck_mode: boolean;
  disable_steam_overlay: boolean;
  enable_zink: boolean;
  zink_gamescope_composition: boolean;
  force_alsa_audio: boolean;
  anti_lag: boolean;
}

// Validated partial profile update sent through Decky's RPC boundary
export type ConfigurationPatch = Partial<ConfigurationData>;

// Helper functions
export function getFieldNames(): string[] {
  return Object.keys(CONFIG_SCHEMA);
}

export function getDefaults(): ConfigurationData {
  return {
    frame_generation_model: "mako-fg",
    lsfg_model: "lsfg-3.1",
    mako_fg_mode: "balanced",
    fg_camera_input: "off",
    fg_movement_input: "off",
    fg_motion_boost: "off",
    dll: "",
    allow_fp16: true,
    scaling_enabled: false,
    scaling_method: "mako",
    scaling_factor: 1.5,
    scaling_supersampling: false,
    scaling_sharpness: 0.8,
    scaling_anti_aliasing: false,
    frame_generation_provisioned: true,
    frame_generation_enabled: true,
    frame_generation_refresh_threshold: 0,
    gpu_headroom_percent: 0,
    base_fps_cap: 0,
    partitioned_real_fps: 0,
    multiplier: 2,
    adaptive: false,
    adaptive_auto_base_fps_cap: true,
    adaptive_fractional_real_frame_priority: "auto",
    target_fps: 90,
    adaptive_target_refresh_rate: false,
    adaptive_max_multiplier: 3,
    adaptive_stable_cadence: true,
    gamescope_vrr_mode: "follow-steam",
    dynamic_cadence_recovery: false,
    dynamic_cadence_probe_interval_seconds: 2.0,
    ultra_performance: false,
    flow_scale: 0.8,
    performance_mode: false,
    pacing: "none",
    overlay: false,
    overlay_style: "rectangle",
    overlay_bar_position: "top",
    overlay_position: "top-left",
    overlay_size: "medium",
    overlay_opacity: 100,
    active_in: "",
    gpu: "",
    disable_mako: false,
    hdr_quality: "performance",
    disable_hdr_exposure: true,
    gamescope_wsi_compatibility: false,
    swapchain_image_count_compatibility: false,
    extra_swapchain_image: false,
    mailbox_presentation_compatibility: false,
    external_vulkan_layer: "",
    mangohud_count_real_frames: false,
    vkbasalt_sharpening: "cas",
    vkbasalt_sharpness: 0.5,
    vkbasalt_dls_denoise: 0.2,
    vkbasalt_antialiasing: "none",
    vkbasalt_shader: "none",
    vkbasalt_manage_custom_shaders: false,
    disable_steamdeck_mode: false,
    disable_steam_overlay: true,
    enable_zink: false,
    zink_gamescope_composition: true,
    force_alsa_audio: false,
    anti_lag: false,
  };
}

export function getFieldTypes(): Record<string, ConfigFieldType> {
  return {
    frame_generation_model: ConfigFieldType.STRING,
    lsfg_model: ConfigFieldType.STRING,
    mako_fg_mode: ConfigFieldType.STRING,
    fg_camera_input: ConfigFieldType.STRING,
    fg_movement_input: ConfigFieldType.STRING,
    fg_motion_boost: ConfigFieldType.STRING,
    dll: ConfigFieldType.STRING,
    allow_fp16: ConfigFieldType.BOOLEAN,
    scaling_enabled: ConfigFieldType.BOOLEAN,
    scaling_method: ConfigFieldType.STRING,
    scaling_factor: ConfigFieldType.FLOAT,
    scaling_supersampling: ConfigFieldType.BOOLEAN,
    scaling_sharpness: ConfigFieldType.FLOAT,
    scaling_anti_aliasing: ConfigFieldType.BOOLEAN,
    frame_generation_provisioned: ConfigFieldType.BOOLEAN,
    frame_generation_enabled: ConfigFieldType.BOOLEAN,
    frame_generation_refresh_threshold: ConfigFieldType.INTEGER,
    gpu_headroom_percent: ConfigFieldType.INTEGER,
    base_fps_cap: ConfigFieldType.INTEGER,
    partitioned_real_fps: ConfigFieldType.INTEGER,
    multiplier: ConfigFieldType.INTEGER,
    adaptive: ConfigFieldType.BOOLEAN,
    adaptive_auto_base_fps_cap: ConfigFieldType.BOOLEAN,
    adaptive_fractional_real_frame_priority: ConfigFieldType.STRING,
    target_fps: ConfigFieldType.INTEGER,
    adaptive_target_refresh_rate: ConfigFieldType.BOOLEAN,
    adaptive_max_multiplier: ConfigFieldType.INTEGER,
    adaptive_stable_cadence: ConfigFieldType.BOOLEAN,
    gamescope_vrr_mode: ConfigFieldType.STRING,
    dynamic_cadence_recovery: ConfigFieldType.BOOLEAN,
    dynamic_cadence_probe_interval_seconds: ConfigFieldType.FLOAT,
    ultra_performance: ConfigFieldType.BOOLEAN,
    flow_scale: ConfigFieldType.FLOAT,
    performance_mode: ConfigFieldType.BOOLEAN,
    pacing: ConfigFieldType.STRING,
    overlay: ConfigFieldType.BOOLEAN,
    overlay_style: ConfigFieldType.STRING,
    overlay_bar_position: ConfigFieldType.STRING,
    overlay_position: ConfigFieldType.STRING,
    overlay_size: ConfigFieldType.STRING,
    overlay_opacity: ConfigFieldType.INTEGER,
    active_in: ConfigFieldType.STRING,
    gpu: ConfigFieldType.STRING,
    disable_mako: ConfigFieldType.BOOLEAN,
    hdr_quality: ConfigFieldType.STRING,
    disable_hdr_exposure: ConfigFieldType.BOOLEAN,
    gamescope_wsi_compatibility: ConfigFieldType.BOOLEAN,
    swapchain_image_count_compatibility: ConfigFieldType.BOOLEAN,
    extra_swapchain_image: ConfigFieldType.BOOLEAN,
    mailbox_presentation_compatibility: ConfigFieldType.BOOLEAN,
    external_vulkan_layer: ConfigFieldType.STRING,
    mangohud_count_real_frames: ConfigFieldType.BOOLEAN,
    vkbasalt_sharpening: ConfigFieldType.STRING,
    vkbasalt_sharpness: ConfigFieldType.FLOAT,
    vkbasalt_dls_denoise: ConfigFieldType.FLOAT,
    vkbasalt_antialiasing: ConfigFieldType.STRING,
    vkbasalt_shader: ConfigFieldType.STRING,
    vkbasalt_manage_custom_shaders: ConfigFieldType.BOOLEAN,
    disable_steamdeck_mode: ConfigFieldType.BOOLEAN,
    disable_steam_overlay: ConfigFieldType.BOOLEAN,
    enable_zink: ConfigFieldType.BOOLEAN,
    zink_gamescope_composition: ConfigFieldType.BOOLEAN,
    force_alsa_audio: ConfigFieldType.BOOLEAN,
    anti_lag: ConfigFieldType.BOOLEAN,
  };
}

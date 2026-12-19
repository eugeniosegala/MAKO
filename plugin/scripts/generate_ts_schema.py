#!/usr/bin/env python3
"""
Generate TypeScript schema from Python shared_config.py

This script reads the canonical schema from shared_config.py and generates
the corresponding TypeScript files, ensuring single source of truth.
"""

import sys
import subprocess
from pathlib import Path

# Add project root to path to import shared_config
project_root = Path(__file__).parent.parent
sys.path.insert(0, str(project_root))

from shared_config import (
    ADAPTIVE_MAX_MULTIPLIER_MAX,
    ADAPTIVE_MAX_MULTIPLIER_MIN,
    ADAPTIVE_MINIMUM_BASE_FPS,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH,
    BASE_FPS_CAP_MAX,
    BASE_FPS_CAP_MIN,
    BASE_FPS_CAP_UI_MAX,
    PARTITIONED_REAL_FPS_MAX,
    GPU_HEADROOM_PERCENT_VALUES,
    CONFIG_SCHEMA_DEF,
    DEFAULT_PROFILE_NAME,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_VALUES,
    EXTERNAL_VULKAN_LAYER_MANGOHUD,
    EXTERNAL_VULKAN_LAYER_NONE,
    EXTERNAL_VULKAN_LAYER_VKBASALT,
    FIXED_MULTIPLIER_MIN,
    FIXED_MULTIPLIER_UI_MAX,
    FIXED_MULTIPLIER_UI_MIN,
    FLOW_SCALE_MAX,
    FLOW_SCALE_MIN,
    FRAME_GENERATION_REFRESH_THRESHOLD_MAX,
    FRAME_GENERATION_REFRESH_THRESHOLD_MIN,
    FRAME_GENERATION_REFRESH_THRESHOLD_PRESET,
    FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN,
    MAKO_WRAPPER_RELATIVE_PATH,
    OVERLAY_OPACITY_MAX,
    OVERLAY_OPACITY_MIN,
    OVERLAY_OPACITY_STEP,
    OVERLAY_STYLE_RECTANGLE,
    OVERLAY_STYLE_BAR,
    OVERLAY_STYLE_FPS_ONLY,
    OVERLAY_BAR_POSITION_TOP,
    OVERLAY_BAR_POSITION_BOTTOM,
    OVERLAY_POSITION_BOTTOM_CENTER,
    OVERLAY_POSITION_BOTTOM_LEFT,
    OVERLAY_POSITION_BOTTOM_RIGHT,
    OVERLAY_POSITION_CENTER,
    OVERLAY_POSITION_TOP_CENTER,
    OVERLAY_POSITION_TOP_LEFT,
    OVERLAY_POSITION_TOP_RIGHT,
    OVERLAY_SIZE_LARGE,
    OVERLAY_SIZE_MEDIUM,
    OVERLAY_SIZE_SMALL,
    PER_GAME_WRAPPER_FLATPAK_APP_IDS,
    PROFILE_KIND_VALUES,
    SCALING_FACTOR_MAX,
    SCALING_FACTOR_MIN,
    SCALING_METHOD_CROSS12,
    SCALING_METHOD_CROSS12_SMAA,
    SCALING_METHOD_LS1,
    SCALING_METHOD_LS1_PERFORMANCE,
    SCALING_METHOD_MAKO,
    SCALING_METHOD_NATIVE,
    SCALING_SHARPNESS_MAX,
    SCALING_SHARPNESS_MIN,
    SUPPORTED_FLATPAK_RUNTIME_VERSIONS,
    TARGET_FPS_MAX,
    TARGET_FPS_UI_MAX,
    TARGET_FPS_MIN,
    ULTRA_PERFORMANCE_FLOW_SCALE,
    ULTRA_PERFORMANCE_MAKO_FG_FLOW_SCALE,
    VKBASALT_ANTIALIASING_FXAA,
    VKBASALT_ANTIALIASING_NONE,
    VKBASALT_ANTIALIASING_SMAA,
    VKBASALT_SHARPENING_CAS,
    VKBASALT_SHARPENING_DLS,
    VKBASALT_SHARPENING_NONE,
    VKBASALT_SHADER_BLEACH_BYPASS,
    VKBASALT_SHADER_CARTOON,
    VKBASALT_SHADER_CHROMATIC_ABERRATION,
    VKBASALT_SHADER_CROP_STRETCH,
    VKBASALT_SHADER_CLARITY,
    VKBASALT_SHADER_COLOURFULNESS,
    VKBASALT_SHADER_CURVES,
    VKBASALT_SHADER_DEBAND,
    VKBASALT_SHADER_DPX,
    VKBASALT_SHADER_FILM_GRAIN,
    VKBASALT_SHADER_HDR_LOOK,
    VKBASALT_SHADER_LEVELS_PLUS,
    VKBASALT_SHADER_MONOCHROME,
    VKBASALT_SHADER_NOIR,
    VKBASALT_SHADER_NONE,
    VKBASALT_SHADER_NOSTALGIA,
    VKBASALT_SHADER_SEPIA,
    VKBASALT_SHADER_TECHNICOLOR,
    VKBASALT_SHADER_TECHNICOLOR2,
    VKBASALT_SHADER_VIBRANCE,
    VKBASALT_SHADER_VIGNETTE,
    VKBASALT_STRENGTH_MAX,
    VKBASALT_STRENGTH_MIN,
    ConfigFieldType,
)


def generate_typescript_schema():
    """Generate generatedConfigSchema.ts from Python schema"""

    runtime_descriptors = []
    for version in SUPPORTED_FLATPAK_RUNTIME_VERSIONS:
        major, separator, minor = version.partition(".")
        if not separator or not major.isdigit() or not minor.isdigit():
            raise ValueError(f"Invalid Flatpak runtime version: {version}")
        status_field = f"installed_{major}_{minor}"
        i18n_key = "FLATPAK_RUNTIME_VERSION"
        runtime_descriptors.append(
            "  { "
            f'version: "{version}", '
            f'statusField: "{status_field}", '
            f'i18nKey: "{i18n_key}" '
            "},"
        )

    profile_kind_constants = [
        f'export const PROFILE_KIND_{kind.upper()} = "{kind}" as const;'
        for kind in PROFILE_KIND_VALUES
    ]
    profile_kind_references = [
        f"  PROFILE_KIND_{kind.upper()},"
        for kind in PROFILE_KIND_VALUES
    ]

    # Generate field name constants
    field_constants = []
    for field_name in CONFIG_SCHEMA_DEF.keys():
        const_name = field_name.upper()
        field_constants.append(f'export const {const_name} = "{field_name}" as const;')

    # Generate enum
    enum_lines = [
        "// src/config/generatedConfigSchema.ts",
        "// Stable cross-language profile contract",
        f'export const DEFAULT_PROFILE_NAME = "{DEFAULT_PROFILE_NAME}" as const;',
        "export const MAKO_WRAPPER_RELATIVE_PATH = "
        f'"{MAKO_WRAPPER_RELATIVE_PATH}" as const;',
        "export const PER_GAME_WRAPPER_FLATPAK_APP_IDS = [",
        *(
            f'  "{app_id}",'
            for app_id in PER_GAME_WRAPPER_FLATPAK_APP_IDS
        ),
        "] as const;",
        *profile_kind_constants,
        "export const PROFILE_KIND_VALUES = [",
        *profile_kind_references,
        "] as const;",
        "export type ProfileKind = (typeof PROFILE_KIND_VALUES)[number];",
        "",
        "// Ordered Flatpak runtime contract generated from shared_config.py",
        "export const SUPPORTED_FLATPAK_RUNTIMES = [",
        *runtime_descriptors,
        "] as const;",
        "export type FlatpakRuntimeVersion =",
        "  (typeof SUPPORTED_FLATPAK_RUNTIMES)[number][\"version\"];",
        "export type FlatpakRuntimeStatusField =",
        "  (typeof SUPPORTED_FLATPAK_RUNTIMES)[number][\"statusField\"];",
        "export type FlatpakRuntimeI18nKey =",
        "  (typeof SUPPORTED_FLATPAK_RUNTIMES)[number][\"i18nKey\"];",
        "",
        "// Shared backend validation and Decky UI limits",
        f"export const BASE_FPS_CAP_MIN = {BASE_FPS_CAP_MIN} as const;",
        f"export const BASE_FPS_CAP_MAX = {BASE_FPS_CAP_MAX} as const;",
        f"export const BASE_FPS_CAP_UI_MAX = {BASE_FPS_CAP_UI_MAX} as const;",
        f"export const PARTITIONED_REAL_FPS_MAX = {PARTITIONED_REAL_FPS_MAX} as const;",
        f"export const GPU_HEADROOM_PERCENT_VALUES = {list(GPU_HEADROOM_PERCENT_VALUES)} as const;",
        f"export const TARGET_FPS_MIN = {TARGET_FPS_MIN} as const;",
        f"export const TARGET_FPS_MAX = {TARGET_FPS_MAX} as const;",
        f"export const TARGET_FPS_UI_MAX = {TARGET_FPS_UI_MAX} as const;",
        "export const ADAPTIVE_MAX_MULTIPLIER_MIN = "
        f"{ADAPTIVE_MAX_MULTIPLIER_MIN} as const;",
        "export const ADAPTIVE_MAX_MULTIPLIER_MAX = "
        f"{ADAPTIVE_MAX_MULTIPLIER_MAX} as const;",
        "export const ADAPTIVE_MINIMUM_BASE_FPS = "
        f"{ADAPTIVE_MINIMUM_BASE_FPS} as const;",
        "export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO = "
        f'"{ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO}" as const;',
        "export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW = "
        f'"{ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_LOW}" as const;',
        "export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM = "
        f'"{ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_MEDIUM}" as const;',
        "export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH = "
        f'"{ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_HIGH}" as const;',
        "export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH = "
        f'"{ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VERY_HIGH}" as const;',
        "export const ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES = [",
        *(
            "  ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_" +
            value.replace("-", "_").upper() + ","
            for value in ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES
        ),
        "] as const;",
        "export type AdaptiveFractionalRealFramePriority =",
        "  (typeof ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES)[number];",
        "export const DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN = "
        f"{DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN} as const;",
        "export const DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX = "
        f"{DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX} as const;",
        "export const DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_VALUES = [",
        *(
            f"  {value},"
            for value in DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_VALUES
        ),
        "] as const;",
        f"export const FLOW_SCALE_MIN = {FLOW_SCALE_MIN} as const;",
        f"export const FLOW_SCALE_MAX = {FLOW_SCALE_MAX} as const;",
        f"export const SCALING_FACTOR_MIN = {SCALING_FACTOR_MIN} as const;",
        f"export const SCALING_FACTOR_MAX = {SCALING_FACTOR_MAX} as const;",
        f'export const SCALING_METHOD_NATIVE = "{SCALING_METHOD_NATIVE}" as const;',
        f'export const SCALING_METHOD_MAKO = "{SCALING_METHOD_MAKO}" as const;',
        "export const SCALING_METHOD_CROSS12 = "
        f'"{SCALING_METHOD_CROSS12}" as const;',
        "export const SCALING_METHOD_CROSS12_SMAA = "
        f'"{SCALING_METHOD_CROSS12_SMAA}" as const;',
        f'export const SCALING_METHOD_LS1 = "{SCALING_METHOD_LS1}" as const;',
        "export const SCALING_METHOD_LS1_PERFORMANCE = "
        f'"{SCALING_METHOD_LS1_PERFORMANCE}" as const;',
        "export const SCALING_METHOD_VALUES = [",
        "  SCALING_METHOD_NATIVE,",
        "  SCALING_METHOD_MAKO,",
        "  SCALING_METHOD_CROSS12,",
        "  SCALING_METHOD_CROSS12_SMAA,",
        "  SCALING_METHOD_LS1,",
        "  SCALING_METHOD_LS1_PERFORMANCE,",
        "] as const;",
        "export type ScalingMethod = (typeof SCALING_METHOD_VALUES)[number];",
        f'export const OVERLAY_STYLE_RECTANGLE = "{OVERLAY_STYLE_RECTANGLE}" as const;',
        f'export const OVERLAY_STYLE_BAR = "{OVERLAY_STYLE_BAR}" as const;',
        f'export const OVERLAY_STYLE_FPS_ONLY = "{OVERLAY_STYLE_FPS_ONLY}" as const;',
        f'export const OVERLAY_BAR_POSITION_TOP = "{OVERLAY_BAR_POSITION_TOP}" as const;',
        f'export const OVERLAY_BAR_POSITION_BOTTOM = "{OVERLAY_BAR_POSITION_BOTTOM}" as const;',
        "export const OVERLAY_POSITION_TOP_LEFT = "
        f'"{OVERLAY_POSITION_TOP_LEFT}" as const;',
        "export const OVERLAY_POSITION_TOP_CENTER = "
        f'"{OVERLAY_POSITION_TOP_CENTER}" as const;',
        "export const OVERLAY_POSITION_TOP_RIGHT = "
        f'"{OVERLAY_POSITION_TOP_RIGHT}" as const;',
        "export const OVERLAY_POSITION_CENTER = "
        f'"{OVERLAY_POSITION_CENTER}" as const;',
        "export const OVERLAY_POSITION_BOTTOM_LEFT = "
        f'"{OVERLAY_POSITION_BOTTOM_LEFT}" as const;',
        "export const OVERLAY_POSITION_BOTTOM_CENTER = "
        f'"{OVERLAY_POSITION_BOTTOM_CENTER}" as const;',
        "export const OVERLAY_POSITION_BOTTOM_RIGHT = "
        f'"{OVERLAY_POSITION_BOTTOM_RIGHT}" as const;',
        "export const OVERLAY_POSITION_VALUES = [",
        "  OVERLAY_POSITION_TOP_LEFT,",
        "  OVERLAY_POSITION_TOP_CENTER,",
        "  OVERLAY_POSITION_TOP_RIGHT,",
        "  OVERLAY_POSITION_CENTER,",
        "  OVERLAY_POSITION_BOTTOM_LEFT,",
        "  OVERLAY_POSITION_BOTTOM_CENTER,",
        "  OVERLAY_POSITION_BOTTOM_RIGHT,",
        "] as const;",
        "export type OverlayPosition = (typeof OVERLAY_POSITION_VALUES)[number];",
        f'export const OVERLAY_SIZE_SMALL = "{OVERLAY_SIZE_SMALL}" as const;',
        f'export const OVERLAY_SIZE_MEDIUM = "{OVERLAY_SIZE_MEDIUM}" as const;',
        f'export const OVERLAY_SIZE_LARGE = "{OVERLAY_SIZE_LARGE}" as const;',
        "export const OVERLAY_SIZE_VALUES = [",
        "  OVERLAY_SIZE_SMALL,",
        "  OVERLAY_SIZE_MEDIUM,",
        "  OVERLAY_SIZE_LARGE,",
        "] as const;",
        "export type OverlaySize = (typeof OVERLAY_SIZE_VALUES)[number];",
        f"export const OVERLAY_OPACITY_MIN = {OVERLAY_OPACITY_MIN} as const;",
        f"export const OVERLAY_OPACITY_MAX = {OVERLAY_OPACITY_MAX} as const;",
        f"export const OVERLAY_OPACITY_STEP = {OVERLAY_OPACITY_STEP} as const;",
        "export const SCALING_SHARPNESS_MIN = "
        f"{SCALING_SHARPNESS_MIN} as const;",
        "export const SCALING_SHARPNESS_MAX = "
        f"{SCALING_SHARPNESS_MAX} as const;",
        "export const ULTRA_PERFORMANCE_FLOW_SCALE = "
        f"{ULTRA_PERFORMANCE_FLOW_SCALE} as const;",
        "export const ULTRA_PERFORMANCE_MAKO_FG_FLOW_SCALE = "
        f"{ULTRA_PERFORMANCE_MAKO_FG_FLOW_SCALE} as const;",
        f"export const FIXED_MULTIPLIER_MIN = {FIXED_MULTIPLIER_MIN} as const;",
        "export const FIXED_MULTIPLIER_UI_MIN = "
        f"{FIXED_MULTIPLIER_UI_MIN} as const;",
        "export const FIXED_MULTIPLIER_UI_MAX = "
        f"{FIXED_MULTIPLIER_UI_MAX} as const;",
        "export const FRAME_GENERATION_REFRESH_THRESHOLD_MIN = "
        f"{FRAME_GENERATION_REFRESH_THRESHOLD_MIN} as const;",
        "export const FRAME_GENERATION_REFRESH_THRESHOLD_MAX = "
        f"{FRAME_GENERATION_REFRESH_THRESHOLD_MAX} as const;",
        "export const FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN = "
        f"{FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN} as const;",
        "export const FRAME_GENERATION_REFRESH_THRESHOLD_PRESET = "
        f"{FRAME_GENERATION_REFRESH_THRESHOLD_PRESET} as const;",
        "",
        "// Stable persisted values for the optional post-process Vulkan layer",
        "export const EXTERNAL_VULKAN_LAYER_NONE = "
        f'"{EXTERNAL_VULKAN_LAYER_NONE}" as const;',
        "export const EXTERNAL_VULKAN_LAYER_MANGOHUD = "
        f'"{EXTERNAL_VULKAN_LAYER_MANGOHUD}" as const;',
        "export const EXTERNAL_VULKAN_LAYER_VKBASALT = "
        f'"{EXTERNAL_VULKAN_LAYER_VKBASALT}" as const;',
        "export const EXTERNAL_VULKAN_LAYER_VALUES = [",
        "  EXTERNAL_VULKAN_LAYER_NONE,",
        "  EXTERNAL_VULKAN_LAYER_MANGOHUD,",
        "  EXTERNAL_VULKAN_LAYER_VKBASALT,",
        "] as const;",
        "export type ExternalVulkanLayer =",
        "  (typeof EXTERNAL_VULKAN_LAYER_VALUES)[number];",
        "",
        "// Decky-owned vkBasalt controls",
        "export const VKBASALT_SHARPENING_NONE = "
        f'"{VKBASALT_SHARPENING_NONE}" as const;',
        "export const VKBASALT_SHARPENING_CAS = "
        f'"{VKBASALT_SHARPENING_CAS}" as const;',
        "export const VKBASALT_SHARPENING_DLS = "
        f'"{VKBASALT_SHARPENING_DLS}" as const;',
        "export const VKBASALT_ANTIALIASING_NONE = "
        f'"{VKBASALT_ANTIALIASING_NONE}" as const;',
        "export const VKBASALT_ANTIALIASING_FXAA = "
        f'"{VKBASALT_ANTIALIASING_FXAA}" as const;',
        "export const VKBASALT_ANTIALIASING_SMAA = "
        f'"{VKBASALT_ANTIALIASING_SMAA}" as const;',
        "export const VKBASALT_SHADER_NONE = "
        f'"{VKBASALT_SHADER_NONE}" as const;',
        "export const VKBASALT_SHADER_VIBRANCE = "
        f'"{VKBASALT_SHADER_VIBRANCE}" as const;',
        "export const VKBASALT_SHADER_CURVES = "
        f'"{VKBASALT_SHADER_CURVES}" as const;',
        "export const VKBASALT_SHADER_DEBAND = "
        f'"{VKBASALT_SHADER_DEBAND}" as const;',
        "export const VKBASALT_SHADER_TECHNICOLOR = "
        f'"{VKBASALT_SHADER_TECHNICOLOR}" as const;',
        "export const VKBASALT_SHADER_SEPIA = "
        f'"{VKBASALT_SHADER_SEPIA}" as const;',
        "export const VKBASALT_SHADER_MONOCHROME = "
        f'"{VKBASALT_SHADER_MONOCHROME}" as const;',
        "export const VKBASALT_SHADER_VIGNETTE = "
        f'"{VKBASALT_SHADER_VIGNETTE}" as const;',
        "export const VKBASALT_SHADER_HDR_LOOK = "
        f'"{VKBASALT_SHADER_HDR_LOOK}" as const;',
        "export const VKBASALT_SHADER_COLOURFULNESS = "
        f'"{VKBASALT_SHADER_COLOURFULNESS}" as const;',
        "export const VKBASALT_SHADER_TECHNICOLOR2 = "
        f'"{VKBASALT_SHADER_TECHNICOLOR2}" as const;',
        "export const VKBASALT_SHADER_DPX = "
        f'"{VKBASALT_SHADER_DPX}" as const;',
        "export const VKBASALT_SHADER_BLEACH_BYPASS = "
        f'"{VKBASALT_SHADER_BLEACH_BYPASS}" as const;',
        "export const VKBASALT_SHADER_NOIR = "
        f'"{VKBASALT_SHADER_NOIR}" as const;',
        "export const VKBASALT_SHADER_FILM_GRAIN = "
        f'"{VKBASALT_SHADER_FILM_GRAIN}" as const;',
        "export const VKBASALT_SHADER_CARTOON = "
        f'"{VKBASALT_SHADER_CARTOON}" as const;',
        "export const VKBASALT_SHADER_NOSTALGIA = "
        f'"{VKBASALT_SHADER_NOSTALGIA}" as const;',
        "export const VKBASALT_SHADER_CHROMATIC_ABERRATION = "
        f'"{VKBASALT_SHADER_CHROMATIC_ABERRATION}" as const;',
        "export const VKBASALT_SHADER_CROP_STRETCH = "
        f'"{VKBASALT_SHADER_CROP_STRETCH}" as const;',
        "export const VKBASALT_SHADER_CLARITY = "
        f'"{VKBASALT_SHADER_CLARITY}" as const;',
        "export const VKBASALT_SHADER_LEVELS_PLUS = "
        f'"{VKBASALT_SHADER_LEVELS_PLUS}" as const;',
        f"export const VKBASALT_STRENGTH_MIN = {VKBASALT_STRENGTH_MIN} as const;",
        f"export const VKBASALT_STRENGTH_MAX = {VKBASALT_STRENGTH_MAX} as const;",
        "",
        "// Configuration field type enum - matches Python",
        "export enum ConfigFieldType {",
        "  BOOLEAN = \"boolean\",",
        "  INTEGER = \"integer\",",
        "  FLOAT = \"float\",",
        "  STRING = \"string\"",
        "}",
        "",
        "// Field name constants for type-safe access",
    ] + field_constants + [
        "",
        "// Configuration field definition",
        "export interface ConfigField {",
        "  name: string;",
        "  fieldType: ConfigFieldType;",
        "  default: boolean | number | string;",
        "  description: string;",
        "}",
        "",
        "// Configuration schema - auto-generated from Python",
        "export const CONFIG_SCHEMA: Record<string, ConfigField> = {"
    ]

    # Generate schema entries
    schema_entries = []
    interface_fields = []
    defaults_fields = []
    field_types = []

    for field_name, field_def in CONFIG_SCHEMA_DEF.items():
        # Schema entry
        default_value = field_def["default"]
        if isinstance(default_value, str):
            default_str = f'"{default_value}"'
        elif isinstance(default_value, bool):
            default_str = "true" if default_value else "false"
        else:
            default_str = str(default_value)

        schema_entries.append(f'  {field_name}: {{')
        schema_entries.append(f'    name: "{field_name}",')
        schema_entries.append(f'    fieldType: ConfigFieldType.{field_def["fieldType"].upper()},')
        schema_entries.append(f'    default: {default_str},')
        schema_entries.append(f'    description: "{field_def["description"]}"')
        schema_entries.append('  },')

        # Interface field
        if field_def["fieldType"] == ConfigFieldType.BOOLEAN:
            ts_type = "boolean"
        elif field_def["fieldType"] == ConfigFieldType.INTEGER:
            ts_type = "number"
        elif field_def["fieldType"] == ConfigFieldType.FLOAT:
            ts_type = "number"
        elif field_def["fieldType"] == ConfigFieldType.STRING:
            ts_type = "string"
        else:
            ts_type = "any"

        interface_fields.append(f'  {field_name}: {ts_type};')
        defaults_fields.append(f'    {field_name}: {default_str},')
        field_types.append(f'    {field_name}: ConfigFieldType.{field_def["fieldType"].upper()},')

    # Complete the file
    all_lines = enum_lines + schema_entries + [
        "};",
        "",
        "// Type-safe configuration data structure",
        "export interface ConfigurationData {",
    ] + interface_fields + [
        "}",
        "",
        "// Validated partial profile update sent through Decky's RPC boundary",
        "export type ConfigurationPatch = Partial<ConfigurationData>;",
        "",
        "// Helper functions",
        "export function getFieldNames(): string[] {",
        "  return Object.keys(CONFIG_SCHEMA);",
        "}",
        "",
        "export function getDefaults(): ConfigurationData {",
        "  return {",
    ] + defaults_fields + [
        "  };",
        "}",
        "",
        "export function getFieldTypes(): Record<string, ConfigFieldType> {",
        "  return {",
    ] + field_types + [
        "  };",
        "}",
        ""
    ]

    return "\n".join(all_lines)


def main():
    """Main function to generate TypeScript schema and Python boilerplate"""
    try:
        subprocess.run(
            [sys.executable, str(project_root.parent / "scripts/generate-flatpak-runtimes.py"),
             "--check"],
            check=True,
        )
        # Generate the TypeScript content
        ts_content = generate_typescript_schema()

        # Write to the target file
        target_file = project_root / "src" / "config" / "generatedConfigSchema.ts"
        target_file.write_text(ts_content)

        print(f"✅ Generated {target_file} from shared_config.py")
        print(f"   Fields: {len(CONFIG_SCHEMA_DEF)}")

        # Also generate Python boilerplate
        print("\n🔄 Generating Python boilerplate...")
        from pathlib import Path

        boilerplate_script = project_root / "scripts" / "generate_python_boilerplate.py"
        result = subprocess.run(
            [sys.executable, str(boilerplate_script)],
            capture_output=True,
            text=True,
            check=True,
        )
        print(result.stdout)

    except Exception as e:
        print(f"❌ Error generating schema: {e}")
        sys.exit(1)


if __name__ == "__main__":
    main()

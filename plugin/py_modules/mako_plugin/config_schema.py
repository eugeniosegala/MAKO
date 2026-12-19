"""MAKO Renderer configuration and Decky profile management."""

import json
from copy import deepcopy
import logging
import re
import tomllib
from dataclasses import dataclass
from typing import Any, Dict, TypedDict, Union, NotRequired, cast

from shared_config import (
    ADAPTIVE_MAX_MULTIPLIER_MAX,
    ADAPTIVE_MAX_MULTIPLIER_MIN,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO,
    ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES,
    BASE_FPS_CAP_MAX,
    BASE_FPS_CAP_MIN,
    PARTITIONED_REAL_FPS_MAX,
    GPU_HEADROOM_PERCENT_VALUES,
    CONFIG_SCHEMA_DEF,
    DEFAULT_PROFILE_NAME,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN,
    EXTERNAL_VULKAN_LAYER_VALUES,
    FIXED_MULTIPLIER_MIN,
    FLOW_SCALE_MAX,
    FLOW_SCALE_MIN,
    FRAME_GENERATION_REFRESH_THRESHOLD_MAX,
    FRAME_GENERATION_REFRESH_THRESHOLD_MIN,
    FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN,
    GAMESCOPE_VRR_MODE_VALUES,
    FRAME_GENERATION_MODEL_VALUES,
    LEGACY_LSFG_MODEL_NAMES,
    LSFG_MODEL_VALUES,
    MAKO_FG_MODE_VALUES,
    FG_CAMERA_INPUT_VALUES,
    FG_MOVEMENT_INPUT_VALUES,
    FG_MOTION_BOOST_VALUES,
    PROFILE_KIND_DEFAULT,
    PROFILE_KIND_GAME,
    PROFILE_KIND_MANUAL,
    PROFILE_KIND_PROCESS,
    SCALING_FACTOR_MAX,
    SCALING_FACTOR_MIN,
    SCALING_METHOD_VALUES,
    OVERLAY_OPACITY_MAX,
    OVERLAY_OPACITY_MIN,
    OVERLAY_STYLE_VALUES,
    OVERLAY_BAR_POSITION_VALUES,
    OVERLAY_POSITION_VALUES,
    OVERLAY_SIZE_VALUES,
    SCALING_SHARPNESS_MAX,
    SCALING_SHARPNESS_MIN,
    TARGET_FPS_MAX,
    TARGET_FPS_MIN,
    VKBASALT_ANTIALIASING_VALUES,
    VKBASALT_SHADER_VALUES,
    VKBASALT_SHARPENING_VALUES,
    VKBASALT_STRENGTH_MAX,
    VKBASALT_STRENGTH_MIN,
    ConfigFieldType,
    get_defaults,
)
from .config_schema_generated import ConfigurationData, ConfigurationPatch


@dataclass
class ConfigField:
    name: str
    field_type: ConfigFieldType
    default: Union[bool, int, float, str]
    description: str


CONFIG_SCHEMA: Dict[str, ConfigField] = {
    name: ConfigField(
        name=name,
        field_type=ConfigFieldType(definition["fieldType"]),
        default=definition["default"],
        description=definition["description"],
    )
    for name, definition in CONFIG_SCHEMA_DEF.items()
}
GLOBAL_SECTION_FIELDS = {
    name for name, definition in CONFIG_SCHEMA_DEF.items()
    if definition["location"] == "global"
}
SCRIPT_ONLY_FIELDS = {
    name for name, definition in CONFIG_SCHEMA_DEF.items()
    if definition["location"] == "script"
}
PROFILE_TOML_FIELDS = {
    name for name, definition in CONFIG_SCHEMA_DEF.items()
    if definition["location"] in {"toml", "profile"}
}
CONFIG_FORMAT_VERSION = 2
CURRENT_PROFILE_COMMENT_KEY = "decky-current-profile"
CURRENT_PROFILE_COMMENT = re.compile(
    rf'^\s*#\s*{re.escape(CURRENT_PROFILE_COMMENT_KEY)}\s*=\s*"([^"]+)"\s*$'
)


POWER_PROFILE_FIELDS = PROFILE_TOML_FIELDS - {"active_in"}
POWER_MODES = ("handheld", "docked")
# Resetting a profile keeps its process matching and the fields all profiles share.
PROFILE_RESET_PRESERVED_FIELDS = GLOBAL_SECTION_FIELDS | {"active_in"}


class PowerProfileSettings(TypedDict):
    handheld: ConfigurationPatch
    docked: ConfigurationPatch


class ProfileData(TypedDict):
    current_profile: str
    profiles: Dict[str, ConfigurationData]
    global_config: Dict[str, Any]
    power_profiles: NotRequired[Dict[str, PowerProfileSettings]]


def _toml_string(value: str) -> str:
    return json.dumps(value)


class ConfigurationManager:
    """Read and write the configuration format accepted by MAKO Renderer."""

    @staticmethod
    def get_defaults() -> ConfigurationData:
        return cast(ConfigurationData, dict(get_defaults()))

    @staticmethod
    def get_defaults_with_dll_detection(dll_detection_service=None) -> ConfigurationData:
        defaults = ConfigurationManager.get_defaults()
        if dll_detection_service:
            try:
                result = dll_detection_service.check_lossless_scaling_dll()
                if result.get("detected") and result.get("path"):
                    defaults["dll"] = result["path"]
            except (OSError, IOError, KeyError, TypeError) as error:
                logging.getLogger(__name__).debug("DLL detection failed: %s", error)
        return defaults

    @staticmethod
    def _copy_profiles(
            profiles: Dict[str, ConfigurationData],
    ) -> Dict[str, ConfigurationData]:
        """Copy the profile collection without retaining mutable config aliases."""
        return {
            name: cast(ConfigurationData, dict(config))
            for name, config in profiles.items()
        }

    @staticmethod
    def _with_power_profiles(source: ProfileData, result: ProfileData) -> ProfileData:
        """Preserve surviving power sets without mutable aliases to the source."""
        variants = {
            name: deepcopy(settings)
            for name, settings in source.get("power_profiles", {}).items()
            if name in result["profiles"]
        }
        if variants:
            result["power_profiles"] = variants
        return result

    @staticmethod
    def get_field_names() -> list[str]:
        return list(CONFIG_SCHEMA)

    @staticmethod
    def validate_config(config: Dict[str, Any]) -> ConfigurationData:
        """Return current-schema values and deliberately discard unknown keys.

        Unknown or removed profile options must never become active implicitly.
        A setting whose meaning changes belongs in an explicit migration before
        canonical validation, rather than being retained as untyped state.
        """
        validated: Dict[str, Any] = {}
        raw_headroom = config.get("gpu_headroom_percent", 0)
        if isinstance(raw_headroom, bool) or (isinstance(raw_headroom, float) and not raw_headroom.is_integer()):
            raise ValueError("gpu_headroom_percent must be 0, 5, 10, 15 or 20")
        # The Renderer rejects a fractional opacity, so do not truncate one.
        raw_opacity = config.get("overlay_opacity", OVERLAY_OPACITY_MAX)
        if isinstance(raw_opacity, bool) or (isinstance(raw_opacity, float) and not raw_opacity.is_integer()):
            raise ValueError(
                "overlay_opacity must be an integer between "
                f"{OVERLAY_OPACITY_MIN} and {OVERLAY_OPACITY_MAX}"
            )
        for name, field in CONFIG_SCHEMA.items():
            value = config.get(name, field.default)
            if field.field_type == ConfigFieldType.BOOLEAN:
                if isinstance(value, str):
                    value = value.lower() in {"true", "1", "yes", "on"}
                else:
                    value = bool(value)
            elif field.field_type == ConfigFieldType.INTEGER:
                value = int(value)
            elif field.field_type == ConfigFieldType.FLOAT:
                value = float(value)
            else:
                value = str(value)
            validated[name] = value

        if validated["multiplier"] < FIXED_MULTIPLIER_MIN:
            raise ValueError(
                f"multiplier must be {FIXED_MULTIPLIER_MIN} or greater"
            )
        if validated["gpu_headroom_percent"] not in GPU_HEADROOM_PERCENT_VALUES:
            raise ValueError("gpu_headroom_percent must be 0, 5, 10, 15 or 20")
        if not BASE_FPS_CAP_MIN <= validated["base_fps_cap"] <= BASE_FPS_CAP_MAX:
            raise ValueError(
                "base_fps_cap must be between "
                f"{BASE_FPS_CAP_MIN} and {BASE_FPS_CAP_MAX}"
            )
        if not 0 <= validated["partitioned_real_fps"] <= PARTITIONED_REAL_FPS_MAX:
            raise ValueError(
                "partitioned_real_fps must be between "
                f"0 and {PARTITIONED_REAL_FPS_MAX}"
            )
        refresh_threshold = validated["frame_generation_refresh_threshold"]
        if refresh_threshold != FRAME_GENERATION_REFRESH_THRESHOLD_MIN and not (
            FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN
            <= refresh_threshold
            <= FRAME_GENERATION_REFRESH_THRESHOLD_MAX
        ):
            raise ValueError(
                "frame_generation_refresh_threshold must be 0 or between "
                f"{FRAME_GENERATION_REFRESH_THRESHOLD_UI_MIN} and "
                f"{FRAME_GENERATION_REFRESH_THRESHOLD_MAX}"
            )
        if not TARGET_FPS_MIN <= validated["target_fps"] <= TARGET_FPS_MAX:
            raise ValueError(
                f"target_fps must be between {TARGET_FPS_MIN} and {TARGET_FPS_MAX}"
            )
        fractional_priority = validated[
            "adaptive_fractional_real_frame_priority"
        ].strip().lower()
        if fractional_priority not in ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_VALUES:
            raise ValueError(
                "adaptive_fractional_real_frame_priority must be one of "
                "'auto', 'low', 'medium', 'high', or 'very-high'"
            )
        validated["adaptive_fractional_real_frame_priority"] = (
            fractional_priority
        )
        model = validated["frame_generation_model"].strip().lower()
        if model not in FRAME_GENERATION_MODEL_VALUES:
            raise ValueError("frame_generation_model must be 'lossless-scaling' or 'mako-fg'")
        validated["frame_generation_model"] = model
        lsfg_model = validated["lsfg_model"].strip().lower()
        # The next canonical write saves the current name.
        lsfg_model = LEGACY_LSFG_MODEL_NAMES.get(lsfg_model, lsfg_model)
        if lsfg_model not in LSFG_MODEL_VALUES:
            raise ValueError("lsfg_model must be 'lsfg-3.1' or 'lsfg-4.0'")
        validated["lsfg_model"] = lsfg_model
        mako_fg_mode = validated["mako_fg_mode"].strip().lower()
        if mako_fg_mode not in MAKO_FG_MODE_VALUES:
            raise ValueError(
                "mako_fg_mode must be 'quality', 'balanced', 'performance', or 'extra-performance'"
            )
        validated["mako_fg_mode"] = mako_fg_mode
        for field, values in (("fg_camera_input", FG_CAMERA_INPUT_VALUES),
                              ("fg_movement_input", FG_MOVEMENT_INPUT_VALUES),
                              ("fg_motion_boost", FG_MOTION_BOOST_VALUES)):
            mapping = validated[field].strip().lower()
            if field == "fg_motion_boost" and mapping == "mild":
                mapping = "medium"
            if mapping not in values:
                raise ValueError(f"{field} must be one of " + ", ".join(f"'{v}'" for v in values))
            validated[field] = mapping
        hdr_quality = validated["hdr_quality"].strip().lower()
        if hdr_quality not in ("quality", "balanced", "performance"):
            raise ValueError("hdr_quality must be 'quality', 'balanced', or 'performance'")
        validated["hdr_quality"] = hdr_quality

        vrr_mode = validated["gamescope_vrr_mode"].strip().lower()
        if vrr_mode not in GAMESCOPE_VRR_MODE_VALUES:
            raise ValueError(
                "gamescope_vrr_mode must be 'follow-steam', 'on', or 'off'"
            )
        validated["gamescope_vrr_mode"] = vrr_mode
        if not (
            ADAPTIVE_MAX_MULTIPLIER_MIN
            <= validated["adaptive_max_multiplier"]
            <= ADAPTIVE_MAX_MULTIPLIER_MAX
        ):
            raise ValueError(
                "adaptive_max_multiplier must be between "
                f"{ADAPTIVE_MAX_MULTIPLIER_MIN} and "
                f"{ADAPTIVE_MAX_MULTIPLIER_MAX}"
            )
        if not (
            DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN
            <= validated["dynamic_cadence_probe_interval_seconds"]
            <= DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX
        ):
            raise ValueError(
                "dynamic_cadence_probe_interval_seconds must be between "
                f"{DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN} and "
                f"{DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX}"
            )
        if not FLOW_SCALE_MIN <= validated["flow_scale"] <= FLOW_SCALE_MAX:
            raise ValueError(
                f"flow_scale must be between {FLOW_SCALE_MIN} and {FLOW_SCALE_MAX}"
            )
        if not (
            SCALING_FACTOR_MIN
            <= validated["scaling_factor"]
            <= SCALING_FACTOR_MAX
        ):
            raise ValueError(
                "scaling_factor must be between "
                f"{SCALING_FACTOR_MIN} and {SCALING_FACTOR_MAX}"
            )
        scaling_method = validated["scaling_method"].strip().lower()
        if scaling_method not in SCALING_METHOD_VALUES:
            raise ValueError(
                "scaling_method must be 'native', 'mako', 'ls1', or "
                "'ls1-performance'"
            )
        validated["scaling_method"] = scaling_method
        overlay_style = validated["overlay_style"].strip().lower()
        if overlay_style not in OVERLAY_STYLE_VALUES:
            raise ValueError("overlay_style must be 'rectangle', 'bar' or 'fps-only'")
        validated["overlay_style"] = overlay_style
        overlay_bar_position = validated["overlay_bar_position"].strip().lower()
        if overlay_bar_position not in OVERLAY_BAR_POSITION_VALUES:
            raise ValueError("overlay_bar_position must be 'top' or 'bottom'")
        validated["overlay_bar_position"] = overlay_bar_position
        overlay_position = validated["overlay_position"].strip().lower()
        if overlay_position not in OVERLAY_POSITION_VALUES:
            raise ValueError(
                "overlay_position must be 'top-left', 'top-center', 'top-right', "
                "'center', 'bottom-left', 'bottom-center', or 'bottom-right'"
            )
        validated["overlay_position"] = overlay_position
        overlay_size = validated["overlay_size"].strip().lower()
        if overlay_size not in OVERLAY_SIZE_VALUES:
            raise ValueError("overlay_size must be 'small', 'medium', or 'large'")
        validated["overlay_size"] = overlay_size
        if not OVERLAY_OPACITY_MIN <= validated["overlay_opacity"] <= OVERLAY_OPACITY_MAX:
            raise ValueError(
                "overlay_opacity must be between "
                f"{OVERLAY_OPACITY_MIN} and {OVERLAY_OPACITY_MAX}"
            )
        if not (
            SCALING_SHARPNESS_MIN
            <= validated["scaling_sharpness"]
            <= SCALING_SHARPNESS_MAX
        ):
            raise ValueError(
                "scaling_sharpness must be between "
                f"{SCALING_SHARPNESS_MIN} and {SCALING_SHARPNESS_MAX}"
            )
        if validated["pacing"] != CONFIG_SCHEMA["pacing"].default:
            raise ValueError("only pacing = 'none' is currently available")
        external_vulkan_layer = validated["external_vulkan_layer"].strip().lower()
        if external_vulkan_layer not in EXTERNAL_VULKAN_LAYER_VALUES:
            raise ValueError(
                "external_vulkan_layer must be empty, 'mangohud', or "
                "'vkbasalt'"
            )
        validated["external_vulkan_layer"] = external_vulkan_layer
        vkbasalt_sharpening = validated["vkbasalt_sharpening"].strip().lower()
        if vkbasalt_sharpening not in VKBASALT_SHARPENING_VALUES:
            raise ValueError(
                "vkbasalt_sharpening must be 'none', 'cas', or 'dls'"
            )
        validated["vkbasalt_sharpening"] = vkbasalt_sharpening
        if not (
            VKBASALT_STRENGTH_MIN
            <= validated["vkbasalt_sharpness"]
            <= VKBASALT_STRENGTH_MAX
        ):
            raise ValueError(
                "vkbasalt_sharpness must be between "
                f"{VKBASALT_STRENGTH_MIN} and {VKBASALT_STRENGTH_MAX}"
            )
        if not (
            VKBASALT_STRENGTH_MIN
            <= validated["vkbasalt_dls_denoise"]
            <= VKBASALT_STRENGTH_MAX
        ):
            raise ValueError(
                "vkbasalt_dls_denoise must be between "
                f"{VKBASALT_STRENGTH_MIN} and {VKBASALT_STRENGTH_MAX}"
            )
        vkbasalt_antialiasing = (
            validated["vkbasalt_antialiasing"].strip().lower()
        )
        if vkbasalt_antialiasing not in VKBASALT_ANTIALIASING_VALUES:
            raise ValueError(
                "vkbasalt_antialiasing must be 'none', 'fxaa', or 'smaa'"
            )
        validated["vkbasalt_antialiasing"] = vkbasalt_antialiasing
        vkbasalt_shader = validated["vkbasalt_shader"].strip()
        # Custom aliases are case-sensitive vkBasalt assignment keys.
        vkbasalt_shader = ":".join(
            item if "/" in item else item.lower()
            for item in vkbasalt_shader.split(":")
        )
        shader_effects = vkbasalt_shader.split(":")
        if not shader_effects or any(
                (effect not in VKBASALT_SHADER_VALUES and
                 re.fullmatch(r"custom/[A-Za-z][A-Za-z0-9_]{0,127}", effect) is None) or
                (effect == "none" and len(shader_effects) != 1)
                for effect in shader_effects
        ) or len(set(shader_effects)) != len(shader_effects):
            raise ValueError(
                "vkbasalt_shader must be a unique ordered list of supported effects"
            )
        validated["vkbasalt_shader"] = ":".join(shader_effects)
        if validated["dynamic_cadence_recovery"]:
            validated["adaptive_auto_base_fps_cap"] = False
            validated["adaptive_fractional_real_frame_priority"] = (
                ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY_AUTO
            )
            validated["base_fps_cap"] = 0
            validated["partitioned_real_fps"] = 0
            validated["gpu_headroom_percent"] = 0
        return cast(ConfigurationData, validated)

    @staticmethod
    def _config_from_profile(profile: Dict[str, Any], global_config: Dict[str, Any]) -> ConfigurationData:
        config = ConfigurationManager.get_defaults()
        for field in PROFILE_TOML_FIELDS | SCRIPT_ONLY_FIELDS:
            if field not in profile:
                continue
            value = profile[field]
            if field == "active_in" and isinstance(value, list):
                value = ", ".join(str(item) for item in value)
            config[field] = value
        for field in GLOBAL_SECTION_FIELDS:
            if field in global_config:
                config[field] = global_config[field]
        return ConfigurationManager.validate_config(config)

    @staticmethod
    def generate_toml_content(config: ConfigurationData) -> str:
        data: ProfileData = {
            "current_profile": DEFAULT_PROFILE_NAME,
            "profiles": {DEFAULT_PROFILE_NAME: config},
            "global_config": {field: config[field] for field in GLOBAL_SECTION_FIELDS},
        }
        return ConfigurationManager.generate_toml_content_multi_profile(data)

    @staticmethod
    def _renderer_profile_lines(config: ConfigurationData) -> list[str]:
        """Use the schema's native fields for both base and power tables."""
        lines: list[str] = []
        for field in CONFIG_SCHEMA_DEF:
            if field not in POWER_PROFILE_FIELDS:
                continue
            value = config[field]
            if field == "gpu" and not value:
                continue
            if isinstance(value, bool):
                literal = str(value).lower()
            elif isinstance(value, str):
                literal = _toml_string(value)
            else:
                literal = str(value)
            lines.append(f"{field} = {literal}")
        return lines

    @staticmethod
    def generate_toml_content_multi_profile(profile_data: ProfileData) -> str:
        global_config = profile_data["global_config"]
        lines = [
            f"version = {CONFIG_FORMAT_VERSION}",
            f"current_profile = {_toml_string(profile_data['current_profile'])}",
            "",
            "[global]",
        ]
        if global_config.get("dll"):
            lines.append(f"dll = {_toml_string(str(global_config['dll']))}")
        lines.append(f"allow_fp16 = {str(bool(global_config.get('allow_fp16', True))).lower()}")

        for profile_name, raw_config in profile_data["profiles"].items():
            config = ConfigurationManager.validate_config({**raw_config, **global_config})
            lines.extend(["", "[[profile]]", f"name = {_toml_string(profile_name)}"])
            active_in = [entry.strip() for entry in config["active_in"].split(",") if entry.strip()]
            if len(active_in) == 1:
                lines.append(f"active_in = {_toml_string(active_in[0])}")
            elif active_in:
                lines.append("active_in = [" + ", ".join(_toml_string(entry) for entry in active_in) + "]")
            lines.extend(ConfigurationManager._renderer_profile_lines(config))
            for mode, overrides in profile_data.get("power_profiles", {}).get(profile_name, {}).items():
                if mode not in POWER_MODES:
                    raise ValueError("unsupported power profile mode")
                variant = ConfigurationManager.validate_config({**config, **overrides})
                lines.extend(["", f"[profile.{mode}]"])
                if not variant["gpu"]:
                    lines.append('gpu = ""')
                lines.extend(ConfigurationManager._renderer_profile_lines(variant))
        return "\n".join(lines) + "\n"

    @staticmethod
    def parse_toml_content_multi_profile(content: str) -> ProfileData:
        """Parse supported config data without rewriting the source file.

        Unknown keys in a supported format version are inert. They disappear
        only when a MAKO editor or migration later writes canonical config.
        """
        data = tomllib.loads(content)
        if data.get("version") != CONFIG_FORMAT_VERSION:
            raise ValueError("unsupported MAKO Renderer configuration version")
        global_config = dict(data.get("global", {}))
        global_config = {
            "dll": str(global_config.get("dll", "")),
            "allow_fp16": bool(global_config.get("allow_fp16", True)),
        }
        profiles: Dict[str, ConfigurationData] = {}
        power_profiles: Dict[str, PowerProfileSettings] = {}
        for profile in data.get("profile", []):
            name = str(profile.get("name", DEFAULT_PROFILE_NAME))
            profiles[name] = ConfigurationManager._config_from_profile(profile, global_config)
            if any(mode in profile for mode in POWER_MODES):
                variants = {}
                for mode in POWER_MODES:
                    raw = profile.get(mode)
                    if not isinstance(raw, dict):
                        raise ValueError("power profiles require handheld and docked tables")
                    if set(raw) & {"name", "active_in", "handheld", "docked"}:
                        raise ValueError("power profile identity must remain shared")
                    merged = ConfigurationManager._config_from_profile({**profile, **raw}, global_config)
                    variants[mode] = {key: merged[key] for key in POWER_PROFILE_FIELDS}
                power_profiles[name] = cast(PowerProfileSettings, variants)
        if not profiles:
            profiles[DEFAULT_PROFILE_NAME] = ConfigurationManager.get_defaults()
        current = DEFAULT_PROFILE_NAME if DEFAULT_PROFILE_NAME in profiles else next(iter(profiles))
        for line in content.splitlines():
            match = CURRENT_PROFILE_COMMENT.match(line)
            if match and match.group(1) in profiles:
                current = match.group(1)
                break
        if isinstance(data.get("current_profile"), str) and data["current_profile"] in profiles:
            current = data["current_profile"]
        result = ProfileData(current_profile=current, profiles=profiles, global_config=global_config)
        if power_profiles:
            result["power_profiles"] = power_profiles
        return result

    @staticmethod
    def parse_toml_content(content: str) -> ConfigurationData:
        profile_data = ConfigurationManager.parse_toml_content_multi_profile(content)
        return profile_data["profiles"][profile_data["current_profile"]]

    @staticmethod
    def normalize_profile_name(profile_name: str) -> str:
        return re.sub(r"\s+", "-", profile_name.strip()).strip("-")

    @staticmethod
    def validate_profile_name(profile_name: str) -> bool:
        normalized = ConfigurationManager.normalize_profile_name(profile_name)
        return bool(normalized) and not any(char in '\t\n\r\'"\\/$|&;()<>{}[]`*?' for char in normalized) and normalized.lower() not in {"global", "profile"}

    @staticmethod
    def create_profile(profile_data: ProfileData, profile_name: str, source_profile: str = None) -> ProfileData:
        if not ConfigurationManager.validate_profile_name(profile_name):
            raise ValueError(f"Invalid profile name: {profile_name}")
        name = ConfigurationManager.normalize_profile_name(profile_name)
        if name in profile_data["profiles"]:
            raise ValueError(f"Profile '{name}' already exists")
        source = source_profile if source_profile in profile_data["profiles"] else profile_data["current_profile"]
        profiles = ConfigurationManager._copy_profiles(profile_data["profiles"])
        profiles[name] = cast(ConfigurationData, dict(profiles[source]))
        result = ConfigurationManager._with_power_profiles(profile_data, ProfileData(current_profile=profile_data["current_profile"], profiles=profiles, global_config=dict(profile_data["global_config"])))
        if source in profile_data.get("power_profiles", {}):
            result.setdefault("power_profiles", {})[name] = deepcopy(profile_data["power_profiles"][source])
        return result

    @staticmethod
    def delete_profile(profile_data: ProfileData, profile_name: str) -> ProfileData:
        if profile_name == DEFAULT_PROFILE_NAME:
            raise ValueError("Cannot delete the default profile")
        if profile_name not in profile_data["profiles"]:
            raise ValueError(f"Profile '{profile_name}' does not exist")
        profiles = ConfigurationManager._copy_profiles(profile_data["profiles"])
        del profiles[profile_name]
        current = profile_data["current_profile"]
        if current == profile_name:
            current = DEFAULT_PROFILE_NAME if DEFAULT_PROFILE_NAME in profiles else next(iter(profiles))
        result = ConfigurationManager._with_power_profiles(profile_data, ProfileData(current_profile=current, profiles=profiles, global_config=dict(profile_data["global_config"])))
        return result

    @staticmethod
    def rename_profile(profile_data: ProfileData, old_name: str, new_name: str) -> ProfileData:
        if old_name == DEFAULT_PROFILE_NAME:
            raise ValueError("Cannot rename the default profile")
        if old_name not in profile_data["profiles"] or not ConfigurationManager.validate_profile_name(new_name):
            raise ValueError("Invalid profile rename")
        normalized = ConfigurationManager.normalize_profile_name(new_name)
        if normalized in profile_data["profiles"]:
            raise ValueError(f"Profile '{normalized}' already exists")
        profiles = {
            normalized if name == old_name else name: config
            for name, config in ConfigurationManager._copy_profiles(
                profile_data["profiles"]
            ).items()
        }
        current = normalized if profile_data["current_profile"] == old_name else profile_data["current_profile"]
        result = ConfigurationManager._with_power_profiles(profile_data, ProfileData(current_profile=current, profiles=profiles, global_config=dict(profile_data["global_config"])))
        if old_name in profile_data.get("power_profiles", {}):
            result.setdefault("power_profiles", {})[normalized] = deepcopy(profile_data["power_profiles"][old_name])
        return result

    @staticmethod
    def set_current_profile(profile_data: ProfileData, profile_name: str) -> ProfileData:
        if profile_name not in profile_data["profiles"]:
            raise ValueError(f"Profile '{profile_name}' does not exist")
        return ConfigurationManager._with_power_profiles(profile_data, ProfileData(
            current_profile=profile_name,
            profiles=ConfigurationManager._copy_profiles(
                profile_data["profiles"]
            ),
            global_config=dict(profile_data["global_config"]),
        ))

"""Pure generation of MAKO Decky's managed game-launch wrapper.

The wrapper is disposable generated cache. Canonical profile and sidecar data
enter through explicit arguments, and this module returns shell text without
reading or writing user files. Compatibility migrations remain in the service
that owns those persisted inputs.
"""

from dataclasses import dataclass
from pathlib import Path
import re
import shlex
from typing import Any, Callable, Dict, Optional, cast

from .config_schema import DEFAULT_PROFILE_NAME, ProfileData
from .config_schema_generated import (
    ConfigurationData,
    get_script_generation_logic,
)
from .constants import (
    ANTI_LAG_DXVK_CONFIG_ENV,
    ANTI_LAG_DXVK_OPTIONS,
    ANTI_LAG_MARKER_ENV,
    ANTI_LAG_VKD3D_FRAMES,
    ANTI_LAG_VKD3D_FRAMES_ENV,
    COMPETING_LSFG_DISABLE_ENVS,
    DXVK_HDR_ENV,
    EXTERNAL_VULKAN_LAYER_ENV,
    EXTERNAL_VULKAN_LAYER_MANGOHUD,
    EXTERNAL_VULKAN_LAYER_VKBASALT,
    GAMESCOPE_WSI_DISABLE_ENV,
    GAMESCOPE_WSI_ENABLE_ENV,
    GAMESCOPE_WSI_LAYER_NAME_64,
    GAMESCOPE_WAYLAND_DISPLAY_ENV,
    HDR_EXPOSURE_DISABLE_ENV,
    MAKO_CONFIG_ENV,
    MAKO_LAYER_DISABLE_ENV,
    MAKO_LAYER_ENABLE_ENV,
    MAKO_LAYER_NAME,
    MAKO_PROFILE_ENV,
    MAKO_PROFILE_FALLBACK_ENV,
    MAKO_SPLIT_LAYER_CHAIN_COMBINED_PIPELINE,
    MAKO_SPLIT_LAYER_CHAIN_ENV,
    MANGOHUD_CONFIG_FILENAME,
    MANGOHUD_CONFIG_FILE_ENV,
    MANGOHUD_LAYER_NAME_32,
    MANGOHUD_LAYER_NAME_64,
    PRESENT_ACQUIRE_TIMEOUT_ENV,
    PRESENT_ACQUIRE_TIMEOUT_MS,
    PRESENT_DIAGNOSTICS_ENV,
    PRESENT_DIAGNOSTICS_LOG_ENV,
    PRESENT_DIAGNOSTICS_LOG_FILENAME,
    PRESENT_DIAGNOSTICS_RETAINED_SESSION_COUNT,
    SPATIAL_SCALING_LAYER_DISABLE_ENV,
    SPATIAL_SCALING_LAYER_ENABLE_ENV,
    SPATIAL_SCALING_LAYER_NAME,
    STEAM_APP_ID_ENV_KEYS,
    VK_ADD_IMPLICIT_LAYER_PATH_ENV,
    VK_IMPLICIT_LAYER_PATH_ENV,
    VK_INSTANCE_LAYERS_ENV,
    VKBASALT_CONFIG_FILE_ENV,
    VKBASALT_CONFIG_RELOAD_ENV,
    VKBASALT_LAYER_DISABLE_ENV,
    VKBASALT_LAYER_ENABLE_ENV,
    VKBASALT_LAYER_NAME_64,
    WAYLAND_DISPLAY_ENV,
    WINE_CHILD_WINDOW_SWITCH_ENV,
)
from .profile_storage import (
    ProfileMetadata,
    WrapperProfileSettings,
    config_for_profile,
    metadata_steam_app_id,
    processes_for_config,
    vkbasalt_config_path,
)
from .process_detection import is_matchable_process_name


WRAPPER_FORMAT_VERSION = 90
WRAPPER_FORMAT_MARKER = f"# mako-wrapper-format: {WRAPPER_FORMAT_VERSION}"
HOST_COMPATIBILITY_MARKER = "# mako-host-compatibility: aarch64-passthrough-v1"
AARCH64_SUPPORTED_MARKER = "# mako-host-compatibility: aarch64-native-v1"
DIAGNOSTICS_DEFAULT_MARKER = (
    "# development presentation diagnostics default: disabled"
)
REQUIRED_WRAPPER_EXPORTS = (
    f"export {PRESENT_ACQUIRE_TIMEOUT_ENV}=",
    f"export {PRESENT_DIAGNOSTICS_ENV}=",
    f"export {MAKO_LAYER_ENABLE_ENV}=1",
    "mako_renderer_required=",
    "mako_renderer_enabled=",
    f"unset {MAKO_SPLIT_LAYER_CHAIN_ENV}",
    f"export {MAKO_SPLIT_LAYER_CHAIN_ENV}={MAKO_SPLIT_LAYER_CHAIN_COMBINED_PIPELINE}",
    *(f"export {variable}=1" for variable in COMPETING_LSFG_DISABLE_ENVS),
    f"export {GAMESCOPE_WSI_DISABLE_ENV}=1",
    f"unset {GAMESCOPE_WSI_ENABLE_ENV}",
    f"export {WINE_CHILD_WINDOW_SWITCH_ENV}=1",
    "mako_gamescope_wsi_required=",
    "mako_gamescope_wsi_session=",
    "mako_gamescope_wsi_skip_log=",
    f"export {SPATIAL_SCALING_LAYER_DISABLE_ENV}=1",
    f"unset {SPATIAL_SCALING_LAYER_ENABLE_ENV}",
    f"export {VKBASALT_LAYER_DISABLE_ENV}=1",
    f"unset {VKBASALT_LAYER_ENABLE_ENV}",
    f"unset {VKBASALT_CONFIG_RELOAD_ENV}",
    "mako_spatial_scaling_required=",
    f"export {EXTERNAL_VULKAN_LAYER_ENV}=",
    f"export {MANGOHUD_CONFIG_FILE_ENV}=",
    "mako_vkbasalt_config=",
    "mako_vkbasalt_enabled=",
    "mako_managed_instance_layers=",
    f"export {VK_INSTANCE_LAYERS_ENV}=",
    f"export {VK_IMPLICIT_LAYER_PATH_ENV}=",
    f"unset {VK_ADD_IMPLICIT_LAYER_PATH_ENV}",
    "mako_steam_overlay_layers=",
    "mako_disable_steam_overlay=",
    "mako_mangohud_real_frames=",
    "mako_mangohud_fps_limit_configured() {",
    "mako_steam_overlay_preload_removed=0",
    'mako_steam_overlay_preload_filter_requested="${mako_disable_steam_overlay:-1}"',
    f"export {MAKO_PROFILE_FALLBACK_ENV}=",
    "mako_diagnostics_default=",
)


def steam_overlay_preload_policy_lines() -> list[str]:
    """Apply the saved launch-time Steam overlay Performance setting.

    Independently installed launchers retain native declarations; the preload
    contract checks byte-identical policy and real exec behavior in both owners.
    """
    return r"""mako_steam_overlay_preload_removed=0
mako_steam_overlay_preload_filter_requested="${mako_disable_steam_overlay:-1}"
if [[ "$mako_steam_overlay_preload_filter_requested" == 1 ]]; then
    export DISABLE_VK_LAYER_VALVE_steam_overlay_1=1
    unset ENABLE_VK_LAYER_VALVE_steam_overlay_1
    mako_overlay_instance_layers=":${VK_INSTANCE_LAYERS:-}:"
    for mako_overlay_layer in VK_LAYER_VALVE_steam_overlay_64 VK_LAYER_VALVE_steam_overlay_32; do
        while [[ "$mako_overlay_instance_layers" == *":$mako_overlay_layer:"* ]]; do
            mako_overlay_instance_layers="${mako_overlay_instance_layers/:$mako_overlay_layer:/:}"
        done
    done
    mako_overlay_instance_layers="${mako_overlay_instance_layers#:}"
    mako_overlay_instance_layers="${mako_overlay_instance_layers%:}"
    if [[ -n "$mako_overlay_instance_layers" ]]; then
        export VK_INSTANCE_LAYERS="$mako_overlay_instance_layers"
    else
        unset VK_INSTANCE_LAYERS
    fi
    mako_preload_list="${LD_PRELOAD:-}"
    mako_preload_list="${mako_preload_list//[$' \t\n\r\v\f:']/ }"
    IFS=' ' read -r -a mako_preload_entries <<< "$mako_preload_list"
    mako_retained_preloads=""
    for mako_preload_entry in "${mako_preload_entries[@]}"; do
        if [[ "${mako_preload_entry##*/}" == gameoverlayrenderer.so ]]; then
            mako_steam_overlay_preload_removed=$((mako_steam_overlay_preload_removed + 1))
        else
            mako_retained_preloads="${mako_retained_preloads:+$mako_retained_preloads:}$mako_preload_entry"
        fi
    done
    if ((mako_steam_overlay_preload_removed > 0)); then
        if [[ -n "$mako_retained_preloads" ]]; then
            export LD_PRELOAD="$mako_retained_preloads"
        else
            unset LD_PRELOAD
        fi
    fi
    unset mako_overlay_instance_layers mako_overlay_layer
    unset mako_preload_list mako_preload_entries mako_preload_entry mako_retained_preloads
fi""".splitlines()


def mangohud_fps_limit_policy_lines() -> list[str]:
    """Detect a MangoHud fps_limit that must cap real frames, not output.

    Below the Renderer, MangoHud's limiter would also hold generated frames.
    The standalone launcher keeps a byte-identical native copy, checked by the
    wrapper contract, because neither component imports the other.
    """
    return r"""# Match MangoHud's effective limit at launch. Its global files are alternatives,
# and an explicitly set config variable (even empty) takes precedence.
mako_mangohud_fps_limit_configured() {
    local mako_system_file=/etc/MangoHud.conf mako_file= mako_bytes
    if [[ ! -v MANGOHUD_CONFIG || "$MANGOHUD_CONFIG" == *read_cfg* ]]; then
        if [[ -v MANGOHUD_CONFIGFILE ]]; then
            mako_file="$MANGOHUD_CONFIGFILE"
        elif [[ -f "$mako_system_file" && -r "$mako_system_file" ]]; then
            mako_file="$mako_system_file"
        else
            mako_file="${XDG_CONFIG_HOME:-${HOME:-}/.config}/MangoHud/MangoHud.conf"
        fi
        if [[ -f "$mako_file" && -r "$mako_file" ]]; then
            # Bound a launch-time read, including a file with no newlines.
            mako_bytes=$(stat -Lc %s -- "$mako_file") || mako_file=
            if ((mako_bytes > 16777216)); then mako_file=; fi
        else
            mako_file=
        fi
    fi
    [[ -n "$mako_file${MANGOHUD_CONFIG:-}${MANGOHUD_FPS_LIMIT:-}" ]] || return 1
    MAKO_MANGOHUD_LIMIT_FILE="$mako_file" LC_ALL=C awk '
        function trim(s) {
            sub(/^[[:space:]]+/, "", s)
            sub(/[[:space:]]+$/, "", s)
            return s
        }
        # Escaped delimiters inside values are literal. Only keep the two
        # options that affect the limiter, taking their last assignments.
        function inline_options(s,    i, c, key, value, assigned) {
            for (i = 1; i <= length(s) + 1; ++i) {
                c = substr(s, i, 1)
                if (assigned && c == "\\" && substr(s, i+1, 1) ~ /^[,:;=]$/) {
                    value = value substr(s, ++i, 1)
                } else if (!assigned && c == "=") {
                    assigned = 1
                } else if (c == "" || c ~ /[,:;=]/) {
                    key = trim(key)
                    if (key == "fps_limit" || key == "read_cfg")
                        options[key] = assigned ? trim(value) : "1"
                    key = value = ""
                    assigned = 0
                } else if (assigned) {
                    value = value c
                } else {
                    key = key c
                }
            }
        }
        BEGIN {
            has_inline = "MANGOHUD_CONFIG" in ENVIRON
            inline_options(ENVIRON["MANGOHUD_CONFIG"])
            # The boolean reader uses strtol with base zero.
            read_cfg = options["read_cfg"] ~ /^[+-]?([1-9]|0+[1-7]|0[xX]0*[1-9a-fA-F])/
            file = ENVIRON["MAKO_MANGOHUD_LIMIT_FILE"]
            if ("fps_limit" in options) {
                limit = options["fps_limit"]
            } else if (file != "" && (!has_inline || read_cfg)) {
                while ((getline line < file) > 0) {
                    sub(/#.*/, "", line)
                    equal = index(line, "=")
                    if (trim(equal ? substr(line, 1, equal-1) : line) == "fps_limit")
                        limit = equal ? substr(line, equal+1) : "1"
                }
                close(file)
            }
            count = split(limit, limits, /[,:+]/)
            for (i = 1; i <= count; ++i) {
                value = trim(limits[i])
                if (value !~ /^-?([0-9]|\.[0-9])/) continue
                last = value + 0
                if (last > 0) exit 0
                ++parsed
            }
            # MangoHud 33c2c7dd uses the integer environment cap only when
            # the configured list is empty or consists of a single zero.
            fallback = !parsed || (parsed == 1 && last == 0)
            exit !(fallback && ENVIRON["MANGOHUD_FPS_LIMIT"] + 0 >= 1)
        }
    ' </dev/null
}""".splitlines()


def is_current_wrapper(
        content: str,
        wrapper_format_marker: str = WRAPPER_FORMAT_MARKER,
        host_compatibility_marker: str = HOST_COMPATIBILITY_MARKER,
        diagnostics_default_marker: str = DIAGNOSTICS_DEFAULT_MARKER,
        required_exports: tuple[str, ...] = REQUIRED_WRAPPER_EXPORTS,
) -> bool:
    """Return whether generated cache satisfies every current safety marker."""
    return (
        wrapper_format_marker in content
        and host_compatibility_marker in content
        and diagnostics_default_marker in content
        and all(export in content for export in required_exports)
    )


@dataclass(frozen=True)
class WrapperGenerationContext:
    """Paths and compatibility inputs embedded in one generated wrapper."""

    wrapper_format_marker: str
    host_compatibility_marker: str
    diagnostics_default_marker: str
    config_dir: Path
    config_file_path: Path
    local_share_dir: Path
    renderer_bin_dir: Path
    user_vulkan_layer_dir: Path
    spatial_scaling_layer_dir: Path
    gamescope_wsi_compatibility_dir: Path
    mangohud_layer_dir: Path
    vkbasalt_layer_dir: Path
    vkbasalt_global_config_path: Path
    vkbasalt_profile_config_dir: Path
    flatpak_implicit_layer_dir: str
    gamescope_wsi_manifest_filename_64: str
    spatial_scaling_manifest_filename_64: str
    mangohud_manifest_filename_64: str
    mangohud_manifest_filename_32: str
    vkbasalt_manifest_filename_64: str
    vkbasalt_manifest_filename_32: str
    armada_device_env: Path
    armada_game_launch: Path
    aarch64_supported: bool = False
    droiddeck: bool = False


def has_active_in(config: ConfigurationData) -> bool:
    """Return whether an engine profile can select itself by process name."""
    active_in = config.get("active_in", "")
    if isinstance(active_in, (list, tuple)):
        return bool(active_in)
    return bool(str(active_in).strip())


def profile_selection_lines(
        profile_name: str,
        config: ConfigurationData,
        automatic_matching_enabled: Optional[bool] = None,
        active_predicate: Callable[
            [ConfigurationData], bool
        ] = has_active_in,
) -> list[str]:
    """Keep the renderer active while allowing automatic live matching."""
    if automatic_matching_enabled is None:
        automatic_matching_enabled = active_predicate(config)

    matching_comment = (
        "# MAKO Renderer prefers active_in matches and uses this profile only as a fallback."
        if automatic_matching_enabled
        else "# Keep the default renderer context active so a newly captured profile can take over live."
    )
    return [
        matching_comment,
        f"# A caller-provided {MAKO_PROFILE_ENV} remains an explicit hard override.",
        f'if [ -z "${{{MAKO_PROFILE_ENV}:-}}" ]; then',
        f"    export {MAKO_PROFILE_FALLBACK_ENV}={shlex.quote(profile_name)}",
        "fi",
    ]


def hdr_activation_lines(config: Dict[str, Any]) -> list[str]:
    """Select HDR exposure before Vulkan starts without opting into full WSI."""
    if not config.get("disable_hdr_exposure", True) and not config.get("disable_mako", False):
        return [
            f"export {HDR_EXPOSURE_DISABLE_ENV}=0",
            f"export {DXVK_HDR_ENV}=1",
        ]
    return [
        f"export {HDR_EXPOSURE_DISABLE_ENV}=1",
        f"unset {DXVK_HDR_ENV}",
    ]


def script_configuration_lines(
        config: ConfigurationData,
        hdr_lines: Callable[
            [Dict[str, Any]], list[str]
        ] = hdr_activation_lines,
) -> list[str]:
    """Generate wrapper settings without repeating forced compatibility exports."""
    lines = get_script_generation_logic()(config)
    # WSI is an independent, restart-only compatibility choice. Without it,
    # the combined Renderer owns scaling and Frame Generation. Only an
    # explicitly selected WSI path needs the lower spatial role for scaling.
    lines.append(
        "mako_gamescope_wsi_required="
        f"{1 if config.get('gamescope_wsi_compatibility', False) else 0}"
    )
    lines.append(
        "mako_renderer_required="
        f"{1 if (config.get('frame_generation_provisioned', True) or config.get('scaling_enabled', False) or not config.get('disable_hdr_exposure', True)) else 0}"
    )
    lines.append(
        "mako_spatial_scaling_required="
        f"{1 if (config.get('scaling_enabled', False) and config.get('gamescope_wsi_compatibility', False)) else 0}"
    )
    for line in hdr_lines(config):
        if line not in lines:
            lines.append(line)
    return lines


def vkbasalt_profile_environment_lines(
        profile_name: str,
        config: ConfigurationData,
        global_config_path: Path,
        profile_config_dir: Path,
        steam_app_id: Optional[str] = None,
) -> list[str]:
    """Select the automatic global or saved-profile vkBasalt config."""
    config_path = ""
    if config.get("external_vulkan_layer") == EXTERNAL_VULKAN_LAYER_VKBASALT:
        config_path = str(
            vkbasalt_config_path(
                profile_name,
                global_config_path,
                profile_config_dir,
                steam_app_id,
            )
        )
    lines = [f"mako_vkbasalt_config={shlex.quote(config_path)}"]
    if profile_name == DEFAULT_PROFILE_NAME and config_path:
        # vkBasalt watches its launch-time filename. Give an uncaptured Steam
        # game its final filename now; capture atomically replaces the Default
        # alias with the new profile without changing any other game's input.
        lines.extend([
            f'mako_vkbasalt_app_id="{steam_app_id_expression()}"',
            'if [ -z "${MAKO_PROFILE:-}" ] && [[ "$mako_vkbasalt_app_id" =~ ^[0-9]+$ ]]; then',
            f'    mako_vkbasalt_game_config={shlex.quote(str(profile_config_dir))}/steam-"$mako_vkbasalt_app_id".conf',
            f'    if mkdir -p -- {shlex.quote(str(profile_config_dir))}; then',
            '        ln -sT -- "$mako_vkbasalt_config" "$mako_vkbasalt_game_config" 2>/dev/null || true',
            '        if { [ -L "$mako_vkbasalt_game_config" ] && [ "$(readlink -- "$mako_vkbasalt_game_config")" = "$mako_vkbasalt_config" ]; } ||',
            '                { [ ! -L "$mako_vkbasalt_game_config" ] && [ -f "$mako_vkbasalt_game_config" ]; }; then',
            '            mako_vkbasalt_config="$mako_vkbasalt_game_config"',
            '        fi',
            '    fi',
            'fi',
            'unset mako_vkbasalt_app_id mako_vkbasalt_game_config',
        ])
    return lines


def steam_app_id_expression() -> str:
    """Use the same Steam identity for launcher settings and shader filenames."""
    expression = ""
    for environment_name in reversed(STEAM_APP_ID_ENV_KEYS):
        expression = f"${{{environment_name}:-{expression}}}"
    return expression


def unsupported_host_passthrough_lines(
        armada_device_env: Path,
        armada_game_launch: Path,
        indent: str = "",
) -> list[str]:
    """Disable MAKO and preserve Armada's launcher exactly once."""
    device_env = armada_device_env.as_posix()
    game_launch = armada_game_launch.as_posix()
    return [
        f"{indent}unset {MAKO_LAYER_ENABLE_ENV}",
        f"{indent}export {MAKO_LAYER_DISABLE_ENV}=1",
        f'{indent}armada_game_launch="{game_launch}"',
        f'{indent}if [ -f "{device_env}" ] && [ -x "$armada_game_launch" ]; then',
        f'{indent}    for argument in "$@"; do',
        f'{indent}        if [ "$argument" = "$armada_game_launch" ]; then',
        f'{indent}            exec "$@"',
        f"{indent}        fi",
        f"{indent}    done",
        f'{indent}    exec "$armada_game_launch" "$@"',
        f"{indent}fi",
        f'{indent}exec "$@"',
    ]


def host_compatibility_guard_lines(
        armada_device_env: Path,
        armada_game_launch: Path,
        compatibility_marker: str = HOST_COMPATIBILITY_MARKER,
        passthrough_lines: Optional[list[str]] = None,
        aarch64_supported: bool = False,
) -> list[str]:
    """Bypass MAKO before any exports on unsupported AArch64 hosts."""
    if aarch64_supported:
        return [
            compatibility_marker,
            AARCH64_SUPPORTED_MARKER,
            "# This package includes a native AArch64 Renderer.",
        ]
    device_env = armada_device_env.as_posix()
    return [
        compatibility_marker,
        'mako_native_arch="$(uname -m 2>/dev/null || true)"',
        f'if [ -f "{device_env}" ] || [ "$mako_native_arch" = "aarch64" ] || [ "$mako_native_arch" = "arm64" ]; then',
        "    # This release has no validated native AArch64 Renderer.",
        *(
            passthrough_lines
            if passthrough_lines is not None
            else unsupported_host_passthrough_lines(
                armada_device_env,
                armada_game_launch,
                "    ",
            )
        ),
        "fi",
    ]


def droiddeck_environment_lines() -> list[str]:
    """Keep DroidDeck's own presentation path and leave Gamescope WSI off."""
    return [
        'if [ -x /usr/local/bin/droiddeck-game-env ] || [ -d /root/.config/droiddeck ] || [ -d "${HOME:-}/.config/droiddeck" ]; then',
        "    # DroidDeck presents through its own WSI/hybris layers. Gamescope",
        "    # WSI is disabled by the session and would steal frames from MAKO.",
        f"    export {GAMESCOPE_WSI_DISABLE_ENV}=1",
        f"    export {GAMESCOPE_WSI_ENABLE_ENV}=0",
        "    export MAKO_DROIDDECK=1",
        "fi",
    ]


def layer_environment_lines(context: WrapperGenerationContext) -> list[str]:
    """Activate MAKO through its deterministic Vulkan discovery boundary."""
    if PRESENT_DIAGNOSTICS_RETAINED_SESSION_COUNT < 1:
        raise ValueError("managed diagnostics must retain at least one session")
    droiddeck_lines = droiddeck_environment_lines()
    diagnostics_log_path = context.config_dir / PRESENT_DIAGNOSTICS_LOG_FILENAME
    mangohud_config_path = shlex.quote(str(context.config_dir / MANGOHUD_CONFIG_FILENAME))
    diagnostics_history_paths = " ".join(
        '"$mako_diagnostics_log' + (f".{index}" if index else "") + '"'
        for index in range(PRESENT_DIAGNOSTICS_RETAINED_SESSION_COUNT)
    )
    diagnostics_rotation_lines: list[str] = []
    for retained_index in range(
            PRESENT_DIAGNOSTICS_RETAINED_SESSION_COUNT - 1,
            0,
            -1,
    ):
        source_suffix = "" if retained_index == 1 else f".{retained_index - 1}"
        target_suffix = f".{retained_index}"
        diagnostics_rotation_lines.extend([
            (
                '        if [ "$mako_diagnostics_rotation_ready" = 1 ] && '
                f'[ -f "$mako_diagnostics_log{source_suffix}" ] && ! mv -fT -- '
                f'"$mako_diagnostics_log{source_suffix}" '
                f'"$mako_diagnostics_log{target_suffix}" 2>/dev/null; then'
            ),
            "            mako_diagnostics_rotation_ready=0",
            "        fi",
        ])
    gamescope_wsi_manifest = shlex.quote(str(
        context.gamescope_wsi_compatibility_dir /
        context.gamescope_wsi_manifest_filename_64
    ))
    gamescope_wsi_layer_dir = shlex.quote(str(
        context.gamescope_wsi_compatibility_dir
    ))
    spatial_scaling_manifest = shlex.quote(str(
        context.spatial_scaling_layer_dir /
        context.spatial_scaling_manifest_filename_64
    ))
    spatial_scaling_layer_dir = shlex.quote(str(
        context.spatial_scaling_layer_dir
    ))
    mangohud_manifest = shlex.quote(str(
        context.mangohud_layer_dir / context.mangohud_manifest_filename_64
    ))
    mangohud_manifest32 = shlex.quote(str(
        context.mangohud_layer_dir / context.mangohud_manifest_filename_32
    ))
    mangohud_layer_dir = shlex.quote(str(context.mangohud_layer_dir))
    vkbasalt_manifest = shlex.quote(str(
        context.vkbasalt_layer_dir / context.vkbasalt_manifest_filename_64
    ))
    vkbasalt_manifest32 = shlex.quote(str(
        context.vkbasalt_layer_dir / context.vkbasalt_manifest_filename_32
    ))
    vkbasalt_layer_dir = shlex.quote(str(context.vkbasalt_layer_dir))
    steam_overlay_manifest64 = shlex.quote(str(
        context.user_vulkan_layer_dir / "steamoverlay_x86_64.json"
    ))
    steam_overlay_manifest32 = shlex.quote(str(
        context.user_vulkan_layer_dir / "steamoverlay_i386.json"
    ))
    user_vulkan_layer_dir = shlex.quote(str(context.user_vulkan_layer_dir))
    inherited_managed_layer_removal_lines: list[str] = []
    for layer_name in (
        MAKO_LAYER_NAME,
        SPATIAL_SCALING_LAYER_NAME,
        GAMESCOPE_WSI_LAYER_NAME_64,
        VKBASALT_LAYER_NAME_64,
    ):
        inherited_managed_layer_removal_lines.extend((
            (
                'while [[ "$mako_existing_instance_layers" == *":'
                f'{layer_name}:"* ]]; do'
            ),
            (
                '    mako_existing_instance_layers="'
                '${mako_existing_instance_layers/:'
                f'{layer_name}:/:}}"'
            ),
            "done",
        ))
    return [
        *droiddeck_lines,
        f'export {PRESENT_ACQUIRE_TIMEOUT_ENV}="${{{PRESENT_ACQUIRE_TIMEOUT_ENV}:-{PRESENT_ACQUIRE_TIMEOUT_MS}}}"',
        # Presentation logging is intentionally opt-in for every build.
        # Slow-path records are synchronous and can distort the timing problem
        # being measured when a compositor is already congested.
        f'export {PRESENT_DIAGNOSTICS_ENV}="${{{PRESENT_DIAGNOSTICS_ENV}:-0}}"',
        "mako_renderer_enabled=0",
        'if [ "${mako_renderer_required:-0}" = 1 ] && '
        f'[ "${{{MAKO_LAYER_DISABLE_ENV}:-0}}" != 1 ]; then',
        f"    unset {MAKO_LAYER_DISABLE_ENV}",
        f"    export {MAKO_LAYER_ENABLE_ENV}=1",
        "    mako_renderer_enabled=1",
        "else",
        f"    unset {MAKO_LAYER_ENABLE_ENV}",
        f"    export {MAKO_LAYER_DISABLE_ENV}=1",
        "fi",
        # Set before Wine initializes its X11 driver; explicit values win.
        'if [ "${mako_renderer_enabled:-0}" = 1 ] && '
        f'[ -z "${{{WINE_CHILD_WINDOW_SWITCH_ENV}+set}}" ]; then',
        f"    export {WINE_CHILD_WINDOW_SWITCH_ENV}=1",
        "fi",
        f"unset {MAKO_SPLIT_LAYER_CHAIN_ENV}",
        *(f"export {variable}=1" for variable in COMPETING_LSFG_DISABLE_ENVS),
        f"export {GAMESCOPE_WSI_DISABLE_ENV}=1",
        f"unset {GAMESCOPE_WSI_ENABLE_ENV}",
        f"export {SPATIAL_SCALING_LAYER_DISABLE_ENV}=1",
        f"unset {SPATIAL_SCALING_LAYER_ENABLE_ENV}",
        f'mako_existing_instance_layers=":${{{VK_INSTANCE_LAYERS_ENV}:-}}:"',
        *inherited_managed_layer_removal_lines,
        'mako_existing_instance_layers="${mako_existing_instance_layers#:}"',
        'mako_existing_instance_layers="${mako_existing_instance_layers%:}"',
        'if [ -n "$mako_existing_instance_layers" ]; then',
        f'    export {VK_INSTANCE_LAYERS_ENV}="$mako_existing_instance_layers"',
        "else",
        f"    unset {VK_INSTANCE_LAYERS_ENV}",
        "fi",
        "mako_managed_instance_layers=",
        "mako_managed_external_layer=",
        "mako_mangohud_instance_layers=",
        "mako_mangohud_gates=0",
        "mako_mangohud_position=off",
        "mako_mangohud_fps_limit=0",
        "mako_mangohud_order_log=",
        "mako_steam_overlay_layers=",
        "mako_gamescope_wsi_session=0",
        "mako_gamescope_wsi_skip_log=",
        f'if [ -n "${{{GAMESCOPE_WAYLAND_DISPLAY_ENV}:-}}" ] && '
        f'{{ [ -z "${{{WAYLAND_DISPLAY_ENV}:-}}" ] || '
        f'[ "${{{WAYLAND_DISPLAY_ENV}}}" = "${{{GAMESCOPE_WAYLAND_DISPLAY_ENV}}}" ]; }}; then',
        "    mako_gamescope_wsi_session=1",
        "fi",
        f'mako_external_vulkan_layer="${{{EXTERNAL_VULKAN_LAYER_ENV}:-}}"',
        f"unset {EXTERNAL_VULKAN_LAYER_ENV}",
        f"mako_gamescope_wsi_layer_dir={gamescope_wsi_layer_dir}",
        f"mako_spatial_scaling_layer_dir={spatial_scaling_layer_dir}",
        f"mako_mangohud_layer_dir={mangohud_layer_dir}",
        f"mako_vkbasalt_layer_dir={vkbasalt_layer_dir}",
        "mako_vkbasalt_enabled=0",
        "mako_flatpak_runtime=0",
        "mako_flatpak_launch=0",
        'if [ "${1##*/}" = flatpak ] && [ "${2:-}" = run ]; then',
        "    mako_flatpak_launch=1",
        "fi",
        "unset MANGOHUD",
        f"unset {VKBASALT_CONFIG_FILE_ENV}",
        f"unset {VKBASALT_CONFIG_RELOAD_ENV}",
        f"export {VKBASALT_LAYER_DISABLE_ENV}=1",
        f"unset {VKBASALT_LAYER_ENABLE_ENV}",
        f"if [ -d {shlex.quote(context.flatpak_implicit_layer_dir)} ] || "
        '[ "$mako_flatpak_launch" = 1 ]; then',
        f"    mako_implicit_layer_path={shlex.quote(context.flatpak_implicit_layer_dir)}",
        "    mako_flatpak_runtime=1",
        "    mako_spatial_scaling_manifest=\"$mako_implicit_layer_path/"
        f"{context.spatial_scaling_manifest_filename_64}\"",
        "    mako_vkbasalt_manifest=\"$mako_implicit_layer_path/"
        f"{context.vkbasalt_manifest_filename_64}\"",
        "    mako_vkbasalt_manifest32=\"$mako_implicit_layer_path/"
        f"{context.vkbasalt_manifest_filename_32}\"",
        '    mako_vkbasalt_layer_dir="$mako_implicit_layer_path"',
        "else",
        f"    mako_implicit_layer_path={shlex.quote(str(context.local_share_dir))}",
        f"    mako_spatial_scaling_manifest={spatial_scaling_manifest}",
        f"    mako_vkbasalt_manifest={vkbasalt_manifest}",
        f"    mako_vkbasalt_manifest32={vkbasalt_manifest32}",
        "fi",
        # Preserve the established Renderer -> Gamescope WSI -> spatial order.
        # Flatpak preparation stages the host's own WSI binary beside its
        # guarded manifest, so Heroic and EmuDeck use this same chain without
        # exposing or searching the host's global Vulkan layer directory.
        'if [ "$mako_renderer_enabled" = 1 ] && '
        '[ "${mako_gamescope_wsi_required:-0}" = 1 ] && '
        '[ "$mako_gamescope_wsi_session" = 1 ] && [ -r '
        f"{gamescope_wsi_manifest} ] && "
        '( [ "${mako_spatial_scaling_required:-0}" != 1 ] || '
        '[ -r "$mako_spatial_scaling_manifest" ] || '
        '[ "$mako_flatpak_launch" = 1 ] ) && '
        f'[ "${{{MAKO_LAYER_DISABLE_ENV}:-0}}" != 1 ]; then',
        '    if [ "${mako_spatial_scaling_required:-0}" = 1 ]; then',
        f"        export {MAKO_SPLIT_LAYER_CHAIN_ENV}={MAKO_SPLIT_LAYER_CHAIN_COMBINED_PIPELINE}",
        "    fi",
        f"    unset {GAMESCOPE_WSI_DISABLE_ENV}",
        f"    export {GAMESCOPE_WSI_ENABLE_ENV}=1",
        "    export NODEVICE_SELECT=1",
        "    export DISABLE_LAYER_MESA_ANTI_LAG=1",
        f"    mako_managed_instance_layers={MAKO_LAYER_NAME}:{GAMESCOPE_WSI_LAYER_NAME_64}",
        '    mako_implicit_layer_path="$mako_implicit_layer_path:$mako_gamescope_wsi_layer_dir"',
        '    if [ "${mako_spatial_scaling_required:-0}" = 1 ]; then',
        f"        unset {SPATIAL_SCALING_LAYER_DISABLE_ENV}",
        f"        export {SPATIAL_SCALING_LAYER_ENABLE_ENV}=1",
        f'        mako_managed_instance_layers="$mako_managed_instance_layers:{SPATIAL_SCALING_LAYER_NAME}"',
        '        if [ "$mako_flatpak_runtime" != 1 ]; then',
        '            mako_implicit_layer_path="$mako_implicit_layer_path:$mako_spatial_scaling_layer_dir"',
        "        fi",
        "    fi",
        'elif [ "$mako_renderer_enabled" = 1 ] && '
        '[ "${mako_gamescope_wsi_required:-0}" = 1 ] && '
        '[ "$mako_gamescope_wsi_session" != 1 ]; then',
        '    mako_gamescope_wsi_skip_log="MAKO Decky: Gamescope WSI skipped: no active Gamescope session; continuing with the managed WSI and spatial chain disabled."',
        "fi",
        *mangohud_fps_limit_policy_lines(),
        'case "$mako_external_vulkan_layer" in',
        f"        {EXTERNAL_VULKAN_LAYER_MANGOHUD})",
        '            if [ "$mako_flatpak_runtime" != 1 ] && '
        f"{{ [ -r {mangohud_manifest} ] || [ -r {mangohud_manifest32} ]; }}; then",
        "                unset DISABLE_MANGOHUD",
        "                export MANGOHUD=1",
        "                mako_mangohud_position=implicit",
        # This opt-in file wins over inherited configuration (including Steam's
        # Gamescope preset file). Check at launch so edits need no regeneration.
        # Keep MangoHud's MANGOHUD_CONFIG precedence; never source this file.
        f"                if [ -f {mangohud_config_path} ] && [ -r {mangohud_config_path} ]; then",
        f"                    export {MANGOHUD_CONFIG_FILE_ENV}={mangohud_config_path}",
        "                fi",
        "                export NODEVICE_SELECT=1",
        "                export DISABLE_LAYER_MESA_ANTI_LAG=1",
        '                mako_implicit_layer_path="$mako_implicit_layer_path:$mako_mangohud_layer_dir"',
        f"                if [ -r {mangohud_manifest} ]; then",
        f"                    mako_managed_external_layer={MANGOHUD_LAYER_NAME_64}",
        f"                    mako_mangohud_instance_layers={MANGOHUD_LAYER_NAME_64}",
        # Listing the guarded 32-bit identity keeps MangoHud for 32-bit
        # games once the explicit list replaces the activation gate; the
        # loader skips it in 64-bit processes by its library_arch.
        f"                    if [ -r {mangohud_manifest32} ]; then",
        '                        mako_mangohud_instance_layers="$mako_mangohud_instance_layers:'
        f'{MANGOHUD_LAYER_NAME_32}"',
        "                    fi",
        "                fi",
        "            fi",
        "            ;;",
        f"        {EXTERNAL_VULKAN_LAYER_VKBASALT})",
        "            if { [ -z \"$mako_vkbasalt_config\" ] || "
        "[ -r \"$mako_vkbasalt_config\" ]; } && "
        "{ [ -r \"$mako_vkbasalt_manifest\" ] || "
        "[ -r \"$mako_vkbasalt_manifest32\" ] || "
        "[ \"$mako_flatpak_launch\" = 1 ]; }; then",
        '                if [ -n "$mako_vkbasalt_config" ]; then',
        f'                    export {VKBASALT_CONFIG_FILE_ENV}="$mako_vkbasalt_config"',
        f"                    export {VKBASALT_CONFIG_RELOAD_ENV}=1",
        "                fi",
        f"                unset {VKBASALT_LAYER_DISABLE_ENV}",
        f"                export {VKBASALT_LAYER_ENABLE_ENV}=1",
        "                mako_vkbasalt_enabled=1",
        "                export NODEVICE_SELECT=1",
        "                export DISABLE_LAYER_MESA_ANTI_LAG=1",
        '                if [ "$mako_flatpak_runtime" != 1 ]; then',
        '                    mako_implicit_layer_path="$mako_implicit_layer_path:$mako_vkbasalt_layer_dir"',
        "                fi",
        '                if [ -r "$mako_vkbasalt_manifest" ] || '
        '[ "$mako_flatpak_launch" = 1 ]; then',
        f"                    mako_managed_external_layer={VKBASALT_LAYER_NAME_64}",
        "                fi",
        "            fi",
        "            ;;",
        "esac",
        # Below the Renderer, an fps_limit would also hold generated frames
        # and roughly halve the game's own rate at 2x. Any configured limit
        # therefore selects the game's side, as Count Real Frames Only does.
        f'if [ "$mako_managed_external_layer" = "{MANGOHUD_LAYER_NAME_64}" ] && '
        '[ "$mako_renderer_enabled" = 1 ] && mako_mangohud_fps_limit_configured; then',
        "    mako_mangohud_fps_limit=1",
        '    if [ "${mako_mangohud_real_frames:-0}" != 1 ]; then',
        "        mako_mangohud_real_frames=1",
        '        mako_mangohud_order_log="MAKO Decky: MangoHud fps_limit is set; MangoHud runs before Frame Generation so the limit caps real frames."',
        "    fi",
        "fi",
        # Steam installs its architecture-specific overlay manifests in the
        # standard per-user implicit directory. MAKO keeps that directory out
        # of implicit discovery. When overlay removal is off, Desktop Mode can
        # expose it as an explicit-layer source after MAKO. This keeps
        # Steam's FPS counter without admitting Fossilize or arbitrary implicit
        # layers. Gaming Mode retains its compositor-owned performance path.
        'if [ "${mako_disable_steam_overlay:-1}" != 1 ] && '
        f'[ "${{ENABLE_VK_LAYER_VALVE_steam_overlay_1:-0}}" = 1 ] && '
        '[ "$mako_gamescope_wsi_session" != 1 ] && '
        '[ "$mako_flatpak_runtime" != 1 ] && '
        f'{{ [ -r {steam_overlay_manifest64} ] || '
        f'[ -r {steam_overlay_manifest32} ]; }}; then',
        f"    if [ -r {steam_overlay_manifest64} ]; then",
        "        mako_steam_overlay_layers=VK_LAYER_VALVE_steam_overlay_64",
        "    fi",
        f"    if [ -r {steam_overlay_manifest32} ]; then",
        '        mako_steam_overlay_layers="${mako_steam_overlay_layers:+$mako_steam_overlay_layers:}VK_LAYER_VALVE_steam_overlay_32"',
        "    fi",
        f"    mako_steam_overlay_layer_dir={user_vulkan_layer_dir}",
        '    export VK_LAYER_PATH="$mako_steam_overlay_layer_dir${VK_LAYER_PATH:+:$VK_LAYER_PATH}"',
        "    for mako_steam_overlay_layer in VK_LAYER_VALVE_steam_overlay_64 VK_LAYER_VALVE_steam_overlay_32; do",
        '        mako_existing_instance_layers=":$mako_existing_instance_layers:"',
        '        while [[ "$mako_existing_instance_layers" == *":$mako_steam_overlay_layer:"* ]]; do',
        '            mako_existing_instance_layers="${mako_existing_instance_layers/:$mako_steam_overlay_layer:/:}"',
        "        done",
        '        mako_existing_instance_layers="${mako_existing_instance_layers#:}"',
        '        mako_existing_instance_layers="${mako_existing_instance_layers%:}"',
        "    done",
        '    if [ "$mako_renderer_enabled" = 1 ] && [ -z "$mako_managed_instance_layers" ]; then',
        f"        mako_managed_instance_layers={MAKO_LAYER_NAME}",
        "    fi",
        "fi",
        # MangoHud's side of the Renderer decides what it counts, so order it
        # explicitly on every path. Older loaders, such as 1.3.239, never
        # enable an implicit layer from this list alone, so both activation
        # gates stay set here. With gates set, the Steam Linux Runtime's
        # loader uses discovery order instead, so the guarded directories
        # follow the list.
        f'if [ "$mako_managed_external_layer" = "{MANGOHUD_LAYER_NAME_64}" ] && '
        '[ "$mako_renderer_enabled" = 1 ] && '
        '[ -z "$mako_managed_instance_layers" ]; then',
        f"    mako_managed_instance_layers={MAKO_LAYER_NAME}",
        "    mako_mangohud_gates=1",
        '    if [ "${mako_mangohud_real_frames:-0}" = 1 ]; then',
        '        mako_implicit_layer_path="$mako_mangohud_layer_dir:${mako_implicit_layer_path%:"$mako_mangohud_layer_dir"}"',
        "    fi",
        "fi",
        'if [ -n "$mako_managed_instance_layers" ]; then',
        # Below the Renderer, MangoHud counts every output frame; above it,
        # only the game's own presents. vkBasalt stays below MAKO so its
        # effects shade every output frame, generated ones included.
        '    if [ "$mako_managed_external_layer" = "'
        f'{MANGOHUD_LAYER_NAME_64}" ]; then',
        '        if [ "${mako_mangohud_real_frames:-0}" = 1 ]; then',
        '            mako_managed_instance_layers="$mako_mangohud_instance_layers:$mako_managed_instance_layers"',
        "            mako_mangohud_position=above-renderer",
        "        else",
        '            mako_managed_instance_layers="$mako_managed_instance_layers:$mako_mangohud_instance_layers"',
        "            mako_mangohud_position=below-renderer",
        "        fi",
        '    elif [ -n "$mako_managed_external_layer" ]; then',
        '        mako_managed_instance_layers="$mako_managed_instance_layers:$mako_managed_external_layer"',
        "    fi",
        '    if [ -n "$mako_steam_overlay_layers" ]; then',
        '        mako_managed_instance_layers="$mako_managed_instance_layers:$mako_steam_overlay_layers"',
        "    fi",
        '    if [ -n "$mako_existing_instance_layers" ]; then',
        f'        export {VK_INSTANCE_LAYERS_ENV}="$mako_managed_instance_layers:$mako_existing_instance_layers"',
        "    else",
        f'        export {VK_INSTANCE_LAYERS_ENV}="$mako_managed_instance_layers"',
        "    fi",
        # Prevent the same manifests from joining first through their implicit
        # activation gates. The explicit list above is the only owner of the
        # managed WSI/scaling order on this supported 64-bit path.
        '    if [ "$mako_mangohud_gates" != 1 ]; then',
        f"        unset {MAKO_LAYER_ENABLE_ENV}",
        "    fi",
        f"    unset {GAMESCOPE_WSI_ENABLE_ENV}",
        f"    unset {SPATIAL_SCALING_LAYER_ENABLE_ENV}",
        '    if [ "$mako_managed_external_layer" = "'
        f'{MANGOHUD_LAYER_NAME_64}" ] && [ "$mako_mangohud_gates" != 1 ]; then',
        "        unset MANGOHUD",
        '    elif [ "$mako_managed_external_layer" = "'
        f'{VKBASALT_LAYER_NAME_64}" ]; then',
        f"        unset {VKBASALT_LAYER_ENABLE_ENV}",
        "    fi",
        'elif [ -n "$mako_steam_overlay_layers" ]; then',
        '    if [ -n "$mako_existing_instance_layers" ]; then',
        f'        export {VK_INSTANCE_LAYERS_ENV}="$mako_steam_overlay_layers:$mako_existing_instance_layers"',
        "    else",
        f'        export {VK_INSTANCE_LAYERS_ENV}="$mako_steam_overlay_layers"',
        "    fi",
        "fi",
        "unset mako_gamescope_wsi_required",
        "unset mako_gamescope_wsi_session",
        "unset mako_spatial_scaling_required",
        "unset mako_external_vulkan_layer",
        "unset mako_gamescope_wsi_layer_dir",
        "unset mako_spatial_scaling_layer_dir",
        "unset mako_mangohud_layer_dir",
        "unset mako_vkbasalt_layer_dir",
        "unset mako_steam_overlay_layer_dir",
        "unset mako_steam_overlay_layer",
        "unset mako_steam_overlay_layers",
        "unset mako_existing_instance_layers",
        "unset mako_managed_instance_layers",
        "unset mako_managed_external_layer",
        "unset mako_mangohud_instance_layers",
        "unset mako_mangohud_gates",
        "unset mako_mangohud_real_frames",
        "unset mako_spatial_scaling_manifest",
        "unset mako_vkbasalt_manifest",
        "unset mako_vkbasalt_manifest32",
        f'export {VK_IMPLICIT_LAYER_PATH_ENV}="$mako_implicit_layer_path"',
        f"unset {VK_ADD_IMPLICIT_LAYER_PATH_ENV}",
        *steam_overlay_preload_policy_lines(),
        f"export {MAKO_CONFIG_ENV}={shlex.quote(str(context.config_file_path))}",
        # A direct EmuDeck/Flatpak shortcut executes this wrapper on the host.
        # Per-launch Flatpak options must override its persisted app-wide
        # preparation so the explicit managed chain and the selected bundled
        # vkBasalt profile survive into the sandbox.
        'if [ "${1##*/}" = flatpak ] && [ "${2:-}" = run ]; then',
        '    mako_flatpak_command="$1"',
        "    shift",
        '    mako_flatpak_subcommand="$1"',
        "    shift",
        '    set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={VK_IMPLICIT_LAYER_PATH_ENV}="${{{VK_IMPLICIT_LAYER_PATH_ENV}}}" '
        f'--env={MAKO_CONFIG_ENV}="${{{MAKO_CONFIG_ENV}}}" '
        f'--unset-env={VK_ADD_IMPLICIT_LAYER_PATH_ENV} '
        '"$@"',
        f'    if [ "${{{HDR_EXPOSURE_DISABLE_ENV}:-1}}" = 0 ]; then',
        '        set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={HDR_EXPOSURE_DISABLE_ENV}=0 --env={DXVK_HDR_ENV}=1 "${{@:3}}"',
        '    else',
        '        set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={HDR_EXPOSURE_DISABLE_ENV}=1 --unset-env={DXVK_HDR_ENV} "${{@:3}}"',
        '    fi',
        '    if [ "$mako_renderer_enabled" = 1 ] && '
        f'[ -z "${{{VK_INSTANCE_LAYERS_ENV}:-}}" ]; then',
        '        set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={MAKO_LAYER_ENABLE_ENV}=1 '
        f'--unset-env={MAKO_LAYER_DISABLE_ENV} '
        '"${@:3}"',
        '    elif [ "$mako_renderer_enabled" != 1 ]; then',
        '        set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--unset-env={MAKO_LAYER_ENABLE_ENV} '
        f'--env={MAKO_LAYER_DISABLE_ENV}=1 '
        '"${@:3}"',
        "    fi",
        f'    if [ -n "${{{VK_INSTANCE_LAYERS_ENV}:-}}" ]; then',
        '        set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={VK_INSTANCE_LAYERS_ENV}="${{{VK_INSTANCE_LAYERS_ENV}}}" '
        f'--unset-env={MAKO_LAYER_ENABLE_ENV} '
        f'--unset-env={MAKO_LAYER_DISABLE_ENV} '
        f'--unset-env={GAMESCOPE_WSI_ENABLE_ENV} '
        f'--unset-env={GAMESCOPE_WSI_DISABLE_ENV} '
        f'--unset-env={SPATIAL_SCALING_LAYER_ENABLE_ENV} '
        f'--unset-env={SPATIAL_SCALING_LAYER_DISABLE_ENV} '
        '"${@:3}"',
        "    fi",
        f'    if [ -n "${{{MAKO_SPLIT_LAYER_CHAIN_ENV}:-}}" ]; then',
        '        set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={MAKO_SPLIT_LAYER_CHAIN_ENV}="${{{MAKO_SPLIT_LAYER_CHAIN_ENV}}}" '
        '"${@:3}"',
        "    fi",
        '    if [ "$mako_vkbasalt_enabled" = 1 ]; then',
        '        set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--unset-env={VKBASALT_LAYER_DISABLE_ENV} '
        '"${@:3}"',
        f'        if [ "${{{VKBASALT_LAYER_ENABLE_ENV}:-0}}" = 1 ]; then',
        '            set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={VKBASALT_LAYER_ENABLE_ENV}=1 "${{@:3}}"',
        "        fi",
        f'        if [ -n "${{{VKBASALT_CONFIG_FILE_ENV}:-}}" ]; then',
        '            set -- "$mako_flatpak_command" "$mako_flatpak_subcommand" '
        f'--env={VKBASALT_CONFIG_FILE_ENV}="${{{VKBASALT_CONFIG_FILE_ENV}}}" '
        f'--env={VKBASALT_CONFIG_RELOAD_ENV}=1 '
        '"${@:3}"',
        "        fi",
        "    fi",
        "    unset mako_flatpak_command",
        "    unset mako_flatpak_subcommand",
        "fi",
        "unset mako_vkbasalt_config",
        "unset mako_vkbasalt_enabled",
        "unset mako_renderer_required",
        "unset mako_renderer_enabled",
        "unset mako_flatpak_runtime",
        "unset mako_flatpak_launch",
        "# Heroic can discard a game's stderr. Capture opt-in engine diagnostics here instead.",
        f"mako_diagnostics_default={shlex.quote(str(diagnostics_log_path))}",
        f'if [ "${{{PRESENT_DIAGNOSTICS_ENV}:-0}}" != "0" ]; then',
        f'    mako_diagnostics_log="${{{PRESENT_DIAGNOSTICS_LOG_ENV}:-$mako_diagnostics_default}}"',
        "    mako_diagnostics_rotation_ready=1",
        f"    for mako_diagnostics_entry in {diagnostics_history_paths}; do",
        '        if [ -L "$mako_diagnostics_entry" ] || { [ -e "$mako_diagnostics_entry" ] && { [ ! -f "$mako_diagnostics_entry" ] || [ ! -O "$mako_diagnostics_entry" ]; }; }; then',
        "            mako_diagnostics_rotation_ready=0",
        "            break",
        "        fi",
        "    done",
        '    if [ "$mako_diagnostics_rotation_ready" = 1 ] && [ -f "$mako_diagnostics_log" ]; then',
        *diagnostics_rotation_lines,
        "    fi",
        (
            '    if [ "$mako_diagnostics_rotation_ready" = 1 ] && '
            '(set -C; : > "$mako_diagnostics_log") 2>/dev/null; then'
        ),
        '        exec 2>> "$mako_diagnostics_log"',
        "    fi",
        "fi",
        "unset mako_diagnostics_entry",
        'if [ -n "${mako_gamescope_wsi_skip_log:-}" ]; then',
        '    printf "%s\\n" "$mako_gamescope_wsi_skip_log" >&2',
        "fi",
        "unset mako_gamescope_wsi_skip_log",
        'if [ -n "${mako_mangohud_order_log:-}" ]; then',
        '    printf "%s\\n" "$mako_mangohud_order_log" >&2',
        "fi",
        "unset mako_mangohud_order_log",
        f'if [ "${{{PRESENT_DIAGNOSTICS_ENV}:-0}}" != 0 ]; then',
        # With PROTON_LOG set and a Steam game ID, Proton sends the game's
        # output, MAKO's records included, to its own log file instead.
        "    mako_proton_log=0",
        '    if [ -n "${PROTON_LOG:-}" ] && [ "$PROTON_LOG" != 0 ] && '
        '[ -n "${SteamGameId+set}" ]; then',
        '        mako_proton_log="1 proton_log_file=${PROTON_LOG_DIR-$HOME}/steam-$SteamGameId.log"',
        "    fi",
        "    printf 'MAKO Renderer: present diagnostics: operation=launch-environment pid=%s steam_overlay_preload_filter_requested=%s steam_overlay_preload_removed=%s mangohud_position=%s mangohud_fps_limit=%s proton_log=%s\\n' "
        '"$$" "$mako_steam_overlay_preload_filter_requested" "$mako_steam_overlay_preload_removed" '
        '"$mako_mangohud_position" "$mako_mangohud_fps_limit" "$mako_proton_log" >&2',
        "    unset mako_proton_log",
        "fi",
        "unset mako_mangohud_position mako_mangohud_fps_limit",
        "unset mako_steam_overlay_preload_removed",
        "unset mako_steam_overlay_preload_filter_requested mako_disable_steam_overlay",
    ]


def wrapper_profile_configuration_lines(
        profile_data: ProfileData,
        profile_settings: WrapperProfileSettings,
        metadata: ProfileMetadata,
        vkbasalt_global_config_path: Optional[Path] = None,
        vkbasalt_profile_config_dir: Optional[Path] = None,
        profile_config: Callable[
            [ProfileData, str, WrapperProfileSettings], ConfigurationData
        ] = config_for_profile,
        config_lines: Callable[
            [ConfigurationData], list[str]
        ] = script_configuration_lines,
) -> list[str]:
    """Select launcher-only settings by explicit profile or Steam app ID."""
    global_config_path = (
        vkbasalt_global_config_path
        if vkbasalt_global_config_path is not None
        else Path("/nonexistent/vkBasalt.conf")
    )
    profile_config_dir = (
        vkbasalt_profile_config_dir
        if vkbasalt_profile_config_dir is not None
        else Path("/nonexistent/mako-vkbasalt")
    )
    def launch_config(profile_name: str) -> ConfigurationData:
        config = dict(profile_config(profile_data, profile_name, profile_settings))
        variants = profile_data.get("power_profiles", {}).get(profile_name, {})
        # Layer discovery is fixed at launch. Keep every lane that any saved
        # power mode may need; the Renderer selects the actual startup profile.
        for field in ("frame_generation_provisioned", "scaling_enabled"):
            config[field] = config[field] or any(
                settings.get(field, config[field]) for settings in variants.values()
            )
        return cast(ConfigurationData, config)

    current_profile = profile_data["current_profile"]
    app_profiles = [
        (entry.get("steam_app_id"), profile_name)
        for profile_name, entry in metadata.items()
        if re.fullmatch(r"\d+", str(entry.get("steam_app_id") or ""))
    ]
    process_profiles: list[tuple[str, list[str]]] = []
    for profile_name, config in profile_data["profiles"].items():
        if profile_name == DEFAULT_PROFILE_NAME:
            continue
        # Older captures can contain shared launcher/helper aliases. Apply
        # the capture policy before promoting an argument match to an override.
        processes = [
            name for name in processes_for_config(config)
            if is_matchable_process_name(name)
        ]
        if processes:
            process_profiles.append((profile_name, processes))

    lines = [
        f'mako_wrapper_profile="${{{MAKO_PROFILE_ENV}:-}}"',
        "mako_wrapper_profile_from_identity=0",
        f'mako_wrapper_app_id="{steam_app_id_expression()}"',
        'if [ -z "$mako_wrapper_profile" ]; then',
        '    if [ -n "$mako_wrapper_app_id" ]; then',
        '        case "$mako_wrapper_app_id" in',
    ]
    for app_id, profile_name in app_profiles:
        lines.extend([
            f"            {app_id})",
            f"                mako_wrapper_profile={shlex.quote(profile_name)}",
            "                mako_wrapper_profile_from_identity=1",
            "                ;;",
        ])
    lines.extend([
        "            *)",
        f"                mako_wrapper_profile={shlex.quote(DEFAULT_PROFILE_NAME if DEFAULT_PROFILE_NAME in profile_data['profiles'] else current_profile)}",
        "                ;;",
        "        esac",
        "    else",
        '        case " $* " in',
    ])
    for profile_name, processes in process_profiles:
        patterns = "|".join(
            f"*{shlex.quote(process_name)}*" for process_name in processes
        )
        lines.extend([
            f"            {patterns})",
            f"                mako_wrapper_profile={shlex.quote(profile_name)}",
            "                mako_wrapper_profile_from_identity=1",
            "                ;;",
        ])
    lines.extend([
        "            *)",
        f"                mako_wrapper_profile={shlex.quote(current_profile)}",
        "                ;;",
        "        esac",
        "    fi",
        "fi",
        'case "$mako_wrapper_profile" in',
    ])

    for profile_name in profile_data["profiles"]:
        config = launch_config(profile_name)
        lines.append(f"    {shlex.quote(profile_name)})")
        lines.extend(
            f"        {line}" for line in config_lines(config)
        )
        lines.extend(
            f"        {line}" for line in vkbasalt_profile_environment_lines(
                profile_name,
                config,
                global_config_path,
                profile_config_dir,
                metadata_steam_app_id(metadata, profile_name),
            )
        )
        lines.append("        ;;")

    fallback_config = launch_config(current_profile)
    lines.append("    *)")
    lines.extend(
        f"        {line}"
        for line in config_lines(fallback_config)
    )
    lines.extend(
        f"        {line}" for line in vkbasalt_profile_environment_lines(
            current_profile,
            fallback_config,
            global_config_path,
            profile_config_dir,
            metadata_steam_app_id(metadata, current_profile),
        )
    )
    lines.extend([
        "        ;;",
        "esac",
        'if [ "$mako_wrapper_profile_from_identity" = "1" ]; then',
        f'    export {MAKO_PROFILE_ENV}="$mako_wrapper_profile"',
        "fi",
    ])
    # The shared Remote Play entry reads current canonical settings at launch,
    # including edits made by Qt while this generated cache remains installed.
    # Keep activation/ordering in this existing owner and consume inputs once.
    lines.extend([
        'if [ -n "${MAKO_PROFILE:-}" ] && [ -n "${MAKO_LAUNCH_RENDERER_REQUIRED:-}" ]; then',
        '    mako_renderer_required="$MAKO_LAUNCH_RENDERER_REQUIRED"',
        '    mako_spatial_scaling_required="${MAKO_LAUNCH_SPATIAL_REQUIRED:-0}"',
        '    mako_gamescope_wsi_required="${MAKO_LAUNCH_WSI_REQUIRED:-0}"',
        '    export MAKO_EXTERNAL_VULKAN_LAYER="${MAKO_LAUNCH_EXTERNAL_LAYER:-}"',
        '    mako_vkbasalt_config="${MAKO_LAUNCH_VKBASALT_CONFIG:-}"',
        'fi',
        'unset MAKO_LAUNCH_RENDERER_REQUIRED MAKO_LAUNCH_SPATIAL_REQUIRED MAKO_LAUNCH_WSI_REQUIRED MAKO_LAUNCH_EXTERNAL_LAYER MAKO_LAUNCH_VKBASALT_CONFIG',
    ])
    return lines


def assemble_script_content(
        context: WrapperGenerationContext,
        host_guard_lines: list[str],
        configuration_lines: list[str],
        layer_lines: list[str],
        selection_lines: list[str],
) -> str:
    """Assemble a single-profile wrapper from explicit generated sections."""
    lines = [
        "#!/bin/bash",
        context.wrapper_format_marker,
        context.diagnostics_default_marker,
        "# mako launch script generated by MAKO Decky",
        "# This script sets up the environment for mako to work with the plugin configuration",
    ]
    lines.extend(host_guard_lines)
    lines.extend(configuration_lines)
    lines.extend(layer_lines)
    lines.extend(selection_lines)
    lines.extend(anti_lag_lines(context))
    lines.extend(vrr_lease_lines(context))
    lines.append('exec "$@"')
    return "\n".join(lines) + "\n"


def assemble_profile_script_content(
        current_profile: str,
        context: WrapperGenerationContext,
        host_guard_lines: list[str],
        profile_configuration_lines: list[str],
        layer_lines: list[str],
        selection_lines: list[str],
) -> str:
    """Assemble a multi-profile wrapper from explicit generated sections."""
    lines = [
        "#!/bin/bash",
        context.wrapper_format_marker,
        context.diagnostics_default_marker,
        f"# Current profile: {current_profile}",
    ]
    lines.extend(host_guard_lines)
    lines.extend(profile_configuration_lines)
    lines.extend(layer_lines)
    lines.extend(selection_lines)
    lines.extend(anti_lag_lines(context))
    lines.extend(vrr_lease_lines(context))
    lines.append('exec "$@"')
    return "\n".join(lines) + "\n"


def anti_lag_lines(context: WrapperGenerationContext) -> list[str]:
    """Apply the predicted profile's Anti-Lag before the game starts.

    Anti-Lag lives in the shared Renderer profile, which Qt can edit while
    this generated cache stays installed, so the Renderer's own profile
    matcher reads it at launch after the profile environment is final. A
    missing tool, invalid configuration or no match leaves the game unchanged;
    the MAKO Overlay reports a profile it could not apply to.
    """
    tool = shlex.quote(str(context.renderer_bin_dir / "mako-cli"))
    return [
        'mako_launch_profile_settings=""',
        f"if [ -x {tool} ]; then",
        f'    mako_launch_profile_settings="$({tool} launch-profile -- "$@" 2>/dev/null)" ||',
        '        mako_launch_profile_settings=""',
        "fi",
        "if [[ $'\\n'\"$mako_launch_profile_settings\"$'\\n' == *$'\\n'anti_lag=1$'\\n'* ]]; then",
        f'    export {ANTI_LAG_DXVK_CONFIG_ENV}="{ANTI_LAG_DXVK_OPTIONS}${{{ANTI_LAG_DXVK_CONFIG_ENV}:+; ${ANTI_LAG_DXVK_CONFIG_ENV}}}"',
        f'    export {ANTI_LAG_VKD3D_FRAMES_ENV}="${{{ANTI_LAG_VKD3D_FRAMES_ENV}:-{ANTI_LAG_VKD3D_FRAMES}}}"',
        f"    export {ANTI_LAG_MARKER_ENV}=1",
        "fi",
        "unset mako_launch_profile_settings",
    ]


def vrr_lease_lines(context: WrapperGenerationContext) -> list[str]:
    """Attach a detached live Gamescope lease without changing exec semantics."""
    helper = shlex.quote(str(context.renderer_bin_dir / "mako-vrr-lease"))
    return [
        f'if [ -n "${{{GAMESCOPE_WAYLAND_DISPLAY_ENV}:-}}" ] && '
        f'{{ [ -z "${{{WAYLAND_DISPLAY_ENV}:-}}" ] || '
        f'[ "${{{WAYLAND_DISPLAY_ENV}}}" = "${{{GAMESCOPE_WAYLAND_DISPLAY_ENV}}}" ]; }} && '
        f'[ -x {helper} ]; then',
        '    export MAKO_VRR_LEASE_TOKEN="$$-$RANDOM-$RANDOM"',
        f'    {helper} --start "$$" "$MAKO_VRR_LEASE_TOKEN" || :',
        'fi',
    ]


def generate_script_content(
        config: ConfigurationData,
        context: WrapperGenerationContext,
) -> str:
    """Generate the isolated single-profile launch script."""
    return assemble_script_content(
        context,
        host_compatibility_guard_lines(
            context.armada_device_env,
            context.armada_game_launch,
            context.host_compatibility_marker,
            aarch64_supported=context.aarch64_supported,
        ),
        [
            *script_configuration_lines(config),
            *vkbasalt_profile_environment_lines(
                DEFAULT_PROFILE_NAME,
                config,
                context.vkbasalt_global_config_path,
                context.vkbasalt_profile_config_dir,
            ),
        ],
        layer_environment_lines(context),
        profile_selection_lines(DEFAULT_PROFILE_NAME, config),
    )


def generate_profile_script_content(
        profile_data: ProfileData,
        profile_settings: WrapperProfileSettings,
        metadata: ProfileMetadata,
        context: WrapperGenerationContext,
) -> str:
    """Generate the isolated multi-profile launch script."""
    current_profile = profile_data["current_profile"]
    fallback_profile = (
        DEFAULT_PROFILE_NAME
        if DEFAULT_PROFILE_NAME in profile_data["profiles"]
        else current_profile
    )
    fallback_config = config_for_profile(
        profile_data,
        fallback_profile,
        profile_settings,
    )
    automatic_matching_enabled = any(
        has_active_in(profile_config)
        for profile_config in profile_data["profiles"].values()
    )
    return assemble_profile_script_content(
        current_profile,
        context,
        host_compatibility_guard_lines(
            context.armada_device_env,
            context.armada_game_launch,
            context.host_compatibility_marker,
            aarch64_supported=context.aarch64_supported,
        ),
        wrapper_profile_configuration_lines(
            profile_data,
            profile_settings,
            metadata,
            context.vkbasalt_global_config_path,
            context.vkbasalt_profile_config_dir,
        ),
        layer_environment_lines(context),
        profile_selection_lines(
            fallback_profile,
            fallback_config,
            automatic_matching_enabled,
        ),
    )

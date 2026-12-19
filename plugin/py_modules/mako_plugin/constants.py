"""
Constants for the MAKO Decky.
"""

from pathlib import Path
from typing import NamedTuple

from shared_config import (
    EXTERNAL_VULKAN_LAYER_MANGOHUD,
    EXTERNAL_VULKAN_LAYER_VKBASALT,
    MAKO_WRAPPER_RELATIVE_PATH,
    PER_GAME_WRAPPER_FLATPAK_APP_IDS,
    SUPPORTED_FLATPAK_RUNTIME_VERSIONS,
)

from .package_paths import PLUGIN_ROOT


PER_GAME_WRAPPER_FLATPAK_APPS = frozenset(PER_GAME_WRAPPER_FLATPAK_APP_IDS)

MAKO_ROOT = ".local/share/mako-render"
LOCAL_LIB = f"{MAKO_ROOT}/lib"
LOCAL_LIB32 = f"{MAKO_ROOT}/lib32"
VULKAN_LAYER_DIR = f"{MAKO_ROOT}/vulkan/implicit_layer.d"
SPATIAL_SCALING_LAYER_DIR = f"{MAKO_ROOT}/vulkan/spatial_scaling.d"
GAMESCOPE_WSI_COMPATIBILITY_LAYER_DIR = (
    f"{MAKO_ROOT}/vulkan/gamescope_wsi_compatibility.d"
)
MANGOHUD_LAYER_DIR = f"{MAKO_ROOT}/vulkan/mangohud.d"
VKBASALT_LAYER_DIR = f"{MAKO_ROOT}/vulkan/vkbasalt.d"
VKBASALT_LIB_DIR = f"{LOCAL_LIB}/vkbasalt"
VKBASALT_LIB32_DIR = f"{LOCAL_LIB32}/vkbasalt"
VKBASALT_SHADER_DIR = f"{MAKO_ROOT}/vkbasalt-shaders"
VKBASALT_SHADER_ASSET_FILENAMES = (
    "BleachBypass.fx",
    "Cartoon.fx",
    "ChromaticAberration.fx",
    "Clarity.fx",
    "Colourfulness.fx",
    "CropStretch.fx",
    "Curves.fx",
    "DPX.fx",
    "FakeHDR.fx",
    "FilmGrain.fx",
    "LICENSE-Colourfulness",
    "LICENSE-SweetFX",
    "LevelsPlus.fx",
    "Monochrome.fx",
    "Noir.fx",
    "Nostalgia.fx",
    "ReShade.fxh",
    "SOURCE.md",
    "Sepia.fx",
    "Technicolor.fx",
    "Technicolor2.fx",
    "Vibrance.fx",
    "Vignette.fx",
)
USER_VULKAN_LAYER_DIR = ".local/share/vulkan/implicit_layer.d"
CONFIG_DIR = ".config/mako-render"
RUNTIME_STATE_DIRNAME = "runtime-state"
STEAM_FRAME_LIMIT_FILENAME = "steam-frame-limit"
# Steam installation folders below the user's home, in the Renderer's search
# order (ls::steamRootFragments in engine/mako-common's paths.hpp).
STEAM_ROOT_DIRECTORIES = (
    ".local/share/Steam",
    ".steam/steam",
    ".steam/debian-installation",
    ".var/app/com.valvesoftware.Steam/.local/share/Steam",
    "snap/steam/common/.local/share/Steam",
    ".steam/root",
    ".var/app/com.valvesoftware.Steam/data/Steam",
)
# Steam Linux Runtime folders in a Steam library's steamapps/common. The
# Renderer loads libvkd3d-shader from them to translate Lossless Scaling 3.3's
# DirectX models (engine/mako-backend/src/extraction/dxbc_translation.cpp).
TRANSLATOR_RUNTIME_DIRECTORIES = (
    "SteamLinuxRuntime_4",
    "SteamLinuxRuntime_sniper",
    "SteamLinuxRuntime_soldier",
    "SteamLinuxRuntime",
)

SCRIPT_NAME = MAKO_WRAPPER_RELATIVE_PATH
DIAGNOSTICS_SCRIPT_NAME = ".local/bin/mako-diagnostics"
DIAGNOSTICS_HELPER_FILENAME = Path(DIAGNOSTICS_SCRIPT_NAME).name
ACTIVE_RENDERER_STATE_FILENAME = "active-renderer.json"
ACTIVE_RENDERER_STATE_SCHEMA_VERSION = 1
ACTIVE_RENDERER_OWNER_DECKY = "decky"
ACTIVE_RENDERER_OWNER_STANDALONE = "standalone"
# What MAKO Decky last installed into each Flatpak runtime branch.
FLATPAK_RUNTIME_STATE_FILENAME = "flatpak-runtimes.json"
FLATPAK_RUNTIME_STATE_SCHEMA_VERSION = 1
# Default prefix of the standalone archive installer, beside Decky's MAKO_ROOT.
STANDALONE_INSTALL_PREFIX = ".local"
STANDALONE_INSTALLER_STATE_RELATIVE_PATH = (
    f"{MAKO_ROOT}/installer/installed-files.sha256"
)

# Avoid persistent Gamescope presentation stalls by giving the generated-image
# acquisition path a bounded first wait. During backoff, the engine probes
# availability before scheduling inference and periodically reuses this bound
# to avoid missing the compositor's image-release window indefinitely.
PRESENT_ACQUIRE_TIMEOUT_MS = 50
PRESENT_ACQUIRE_TIMEOUT_ENV = "MAKO_PRESENT_ACQUIRE_TIMEOUT_MS"
PRESENT_DIAGNOSTICS_ENV = "MAKO_PRESENT_DIAGNOSTICS"
PRESENT_DIAGNOSTICS_LOG_ENV = "MAKO_PRESENT_DIAGNOSTICS_LOG"
PRESENT_DIAGNOSTICS_LOG_FILENAME = "present-diagnostics.log"
PRESENT_DIAGNOSTICS_RETAINED_SESSION_COUNT = 10
MAKO_PROFILE_ENV = "MAKO_PROFILE"
MAKO_PROFILE_FALLBACK_ENV = "MAKO_PROFILE_FALLBACK"
STEAM_APP_ID_ENV_KEYS = (
    "SteamAppId",
    "SteamGameId",
    "STEAM_COMPAT_APP_ID",
)
UMU_STEAM_GAME_ID_ENV = "UMU_STEAM_GAME_ID"
STEAM_DECK_MODE_ENV = "SteamDeck"
ZINK_GLX_VENDOR_ENV = "__GLX_VENDOR_LIBRARY_NAME"
ZINK_MESA_LOADER_ENV = "MESA_LOADER_DRIVER_OVERRIDE"
ZINK_GALLIUM_DRIVER_ENV = "GALLIUM_DRIVER"
ZINK_GLX_VENDOR_VALUE = "mesa"
ZINK_DRIVER_VALUE = "zink"
# Zink games showed colour speckles only while Gamescope scanned their images
# out directly. Keep RADV's display compression off for them.
ZINK_RADV_DEBUG_ENV = "RADV_DEBUG"
ZINK_RADV_DEBUG_VALUE = "nodisplaydcc"
# Gamescope's direct scan-out also tore Zink images without MAKO. Unless the
# profile turns Gamescope Composition off, the launch helper asks Gamescope to
# composite the game while it runs.
ZINK_COMPOSITE_FORCE_ENV = "MAKO_GAMESCOPE_COMPOSITE_FORCE"
SDL_AUDIO_DRIVER_ENV = "SDL_AUDIODRIVER"
SDL_AUDIO_DRIVER_ALSA_VALUE = "alsa"
# Anti-Lag stops DXVK (D3D9-D3D11) and VKD3D-Proton (D3D12) games queuing
# frames ahead of the display. Interpolation already holds each real frame
# for one interval; a queue of several frames on top made Fixed 3x at 40 real
# FPS feel laggy in Final Fantasy VII Remake on 25 Nov 2026. DXVK 2.6 to 3.1's
# latency sleep also starts each frame just in time (DXVK 3.2 removed it and
# ignores dxvk.latencySleep and dxvk.disableNvLowLatency2). It runs above
# MAKO and sees only real frames, so the driver-level NV_low_latency2 path,
# which would also see generated presents, stays off (older DXVK reads the
# disable option, newer DXVK the enable option). Caller DXVK options follow
# MAKO's, so DXVK applies them last; a caller VKD3D value stays.
ANTI_LAG_DXVK_CONFIG_ENV = "DXVK_CONFIG"
ANTI_LAG_DXVK_OPTIONS = (
    "dxgi.maxFrameLatency = 1; d3d9.maxFrameLatency = 1; "
    "dxvk.latencySleep = True; dxvk.disableNvLowLatency2 = True; "
    "dxvk.enableNvLowLatency2 = False"
)
ANTI_LAG_VKD3D_FRAMES_ENV = "VKD3D_SWAPCHAIN_LATENCY_FRAMES"
ANTI_LAG_VKD3D_FRAMES = "1"
# Tells the MAKO Overlay that Anti-Lag was requested for this launch.
ANTI_LAG_MARKER_ENV = "MAKO_ANTI_LAG"
WINE_DLL_OVERRIDES_ENV = "WINEDLLOVERRIDES"
# Bypass Wine's offscreen child-window copy before starting the game.
WINE_CHILD_WINDOW_SWITCH_ENV = "WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK"
CONFIG_FILENAME = "conf.toml"
# The engine reads conf.toml directly, so Decky-only launcher settings must be
# stored separately rather than adding unknown keys to an upstream profile.
WRAPPER_PROFILE_SETTINGS_FILENAME = "profile-wrapper-settings.json"
# Saved-profile vkBasalt configurations live beside MAKO's other profile data.
# The Default profile instead merges into ~/.config/vkBasalt/vkBasalt.conf.
VKBASALT_PROFILE_CONFIG_DIRNAME = "vkbasalt"
# Friendly game identity and Steam app matching for Decky's versioned profile
# model. Renderer settings remain in conf.toml, their canonical engine format.
PROFILE_METADATA_FILENAME = "profile-metadata.json"
# Bundled MAKO Renderer payload filenames. Published packages read the archive
# identity from remote_binary; self-contained local packages use
# bundled_renderer so Decky Loader does not attempt an impossible download.
LIB_FILENAME = "libmako-render.so"
# MAKO FG's separate program and model. One 64-bit program serves both Renderer architectures.
MAKO_FG_DIRECTORY = "mako-fg"
MAKO_FG_HOST_FILENAME = "mako-fg-host"
MAKO_FG_FILES = (
    MAKO_FG_HOST_FILENAME, "version.json", "model/weights.bin", "model/ops.spv",
    "model/transport.spv", "model/mixture.spv",
)
MAKO_FG_DOC_DIR = "share/doc/mako-render/mako-fg"
MAKO_FG_DOCUMENTS = ("MODEL_CARD.md", "mako-fg-banner.webp", "mako-fg-logo.webp", "LICENSE", "THIRD_PARTY_NOTICES")
SPATIAL_SCALING_LIB_FILENAME = "libmako-render-scaling.so"
MAKO_LAYER_NAME = "VK_LAYER_MAKO_render"
MAKO_LAYER_ENABLE_ENV = "ENABLE_MAKO"
MAKO_LAYER_DISABLE_ENV = "DISABLE_MAKO"
SPATIAL_SCALING_LAYER_NAME = "VK_LAYER_MAKO_spatial_scaling"
SPATIAL_SCALING_LAYER_ENABLE_ENV = "ENABLE_MAKO_SPATIAL_SCALING"
SPATIAL_SCALING_LAYER_DISABLE_ENV = "DISABLE_MAKO_SPATIAL_SCALING"
# Internal ownership boundary for Decky's split application layer chain. The
# standalone Renderer keeps its established combined-library behavior unless
# its launcher deliberately opts into the same topology.
MAKO_SPLIT_LAYER_CHAIN_ENV = "MAKO_SPLIT_LAYER_CHAIN"
MAKO_SPLIT_LAYER_CHAIN_COMBINED_PIPELINE = "2"
# Process-start presentation policy. Keep native wrappers and direct Flatpak
# overrides on the same supported SDR/WSI-isolated boundary.
GAMESCOPE_WSI_DISABLE_ENV = "DISABLE_GAMESCOPE_WSI"
GAMESCOPE_WSI_ENABLE_ENV = "ENABLE_GAMESCOPE_WSI"
GAMESCOPE_WSI_LAYER_NAME_64 = "VK_LAYER_FROG_gamescope_wsi_x86_64"
GAMESCOPE_WAYLAND_DISPLAY_ENV = "GAMESCOPE_WAYLAND_DISPLAY"
WAYLAND_DISPLAY_ENV = "WAYLAND_DISPLAY"
HDR_EXPOSURE_DISABLE_ENV = "MAKO_DISABLE_HDR_EXPOSURE"
DXVK_HDR_ENV = "DXVK_HDR"
# MAKO and the public LSFG-VK releases are separate frame-generation layers.
# Loading either public identity alongside MAKO would make both layers
# intercept the same swapchain and presentation calls. Disable only those
# known competitors in the per-game launcher as defence in depth. They remain
# excluded when an explicitly selected external tool temporarily admits the
# guarded system manifest directory alongside MAKO's private directory.
COMPETING_LSFG_DISABLE_ENVS = (
    "DISABLE_LSFG",  # LSFG-VK 1.x
    "DISABLE_LSFGVK",  # LSFG-VK 2.x
)
HOST_SYSTEM_IMPLICIT_LAYER_DIR = Path("/usr/share/vulkan/implicit_layer.d")
GAMESCOPE_WSI_MANIFEST_FILENAME_64 = "VkLayer_FROG_gamescope_wsi.x86_64.json"
GAMESCOPE_WSI_LIBRARY_FILENAME_64 = (
    "libVkLayer_FROG_gamescope_wsi_x86_64.so"
)
MANGOHUD_MANIFEST_FILENAME_64 = "MangoHud.x86_64.json"
MANGOHUD_MANIFEST_FILENAME_32 = "MangoHud.x86.json"
MANGOHUD_LAYER_NAME_64 = "VK_LAYER_MANGOHUD_overlay_x86_64"
MANGOHUD_LAYER_NAME_32 = "VK_LAYER_MANGOHUD_overlay_x86"
MANGOHUD_CONFIG_FILENAME = "mangohud.conf"
MANGOHUD_CONFIG_FILE_ENV = "MANGOHUD_CONFIGFILE"
VKBASALT_MANIFEST_FILENAME_64 = "vkBasalt.json"
VKBASALT_MANIFEST_FILENAME_32 = "vkBasalt.x86.json"
VKBASALT_LAYER_NAME_64 = "VK_LAYER_VKBASALT_post_processing"
VKBASALT_LAYER_NAME_32 = VKBASALT_LAYER_NAME_64
VKBASALT_LIB_FILENAME = "libvkbasalt.so"
VKBASALT_LAYER_ENABLE_ENV = "ENABLE_VKBASALT"
VKBASALT_LAYER_DISABLE_ENV = "DISABLE_VKBASALT"
VKBASALT_CONFIG_FILE_ENV = "VKBASALT_CONFIG_FILE"
VKBASALT_CONFIG_RELOAD_ENV = "VKBASALT_CONFIG_RELOAD"
EXTERNAL_VULKAN_LAYER_ENV = "MAKO_EXTERNAL_VULKAN_LAYER"
MAKO_LAYER_BUILD_MARKER = (
    f"MAKO Renderer: render layer active; identity={MAKO_LAYER_NAME}; build="
).encode("ascii")
SPATIAL_SCALING_LAYER_BUILD_MARKER = (
    "MAKO Renderer: render layer active; "
    f"identity={SPATIAL_SCALING_LAYER_NAME}; build="
).encode("ascii")
# Decky's generated wrapper relies on the renderer understanding this
# low-priority profile selector. Keep it as a payload compatibility marker so
# an older same-name renderer cannot be installed alongside a newer wrapper
# and silently remain inactive in Heroic or an emulator Flatpak.
MAKO_PROFILE_FALLBACK_MARKER = MAKO_PROFILE_FALLBACK_ENV.encode("ascii")
JSON_FILENAME = "VkLayer_MAKO_render.json"
JSON32_FILENAME = "VkLayer_MAKO_render.x86.json"
SPATIAL_SCALING_JSON_FILENAME = "VkLayer_MAKO_spatial_scaling.json"
SPATIAL_SCALING_JSON32_FILENAME = (
    "VkLayer_MAKO_spatial_scaling.x86.json"
)
CLI_FILENAME = "mako-cli"
SHADER_TOOL_FILENAME = "mako-shader-tool"
VRR_LEASE_FILENAME = "mako-vrr-lease"
# The Renderer helper binds Flatpak VRR discovery to this backend process ID.
VRR_WATCH_PARENT_ENV = "MAKO_VRR_WATCH_PARENT"
CLI_DIR = f"{MAKO_ROOT}/bin"

# The shader cache every mako-fg-host shares, which `mako-cli prepare-mako-fg`
# fills and describes in its record. Games that Steam starts have no
# XDG_CACHE_HOME, so their MAKO FG program resolves this path under HOME.
MAKO_FG_SHADER_CACHE_DIR = ".cache/mako-render/mako-fg"
MAKO_FG_SHADER_RECORD = "prepared.json"
MAKO_FG_SHADER_LOCK = "prepare.lock"
MAKO_FG_SHADER_RECORD_SCHEMA = 1

# The standalone uninstaller mirrors this fixed list so removing MAKO Renderer
# also removes a Decky-supplied native payload. A cross-component contract test
# keeps the independently packaged Python and shell implementations aligned.
DECKY_NATIVE_RENDERER_RELATIVE_PATHS = (
    ".local/bin/mako-installer",
    ".local/bin/mako-remote-play",
    ".local/share/applications/io.github.eugeniosegala.mako.uninstaller.desktop",
    *(f"{MAKO_ROOT}/mako_remote_play/{name}" for name in (
        "__init__.py", "remote_play_core.py", "remote_play_launch.py", "managed_files.py",
    )),
    f"{MAKO_ROOT}/mako_remote_play/libmako-remote-play-sdr.so",
    f"{LOCAL_LIB}/{LIB_FILENAME}",
    f"{LOCAL_LIB32}/{LIB_FILENAME}",
    f"{LOCAL_LIB}/{SPATIAL_SCALING_LIB_FILENAME}",
    f"{LOCAL_LIB32}/{SPATIAL_SCALING_LIB_FILENAME}",
    f"{VKBASALT_LIB_DIR}/{VKBASALT_LIB_FILENAME}",
    f"{VKBASALT_LIB32_DIR}/{VKBASALT_LIB_FILENAME}",
    *(f"{LOCAL_LIB}/{MAKO_FG_DIRECTORY}/{name}" for name in MAKO_FG_FILES),
    *(f"{MAKO_ROOT}/{MAKO_FG_DOC_DIR}/{name}" for name in MAKO_FG_DOCUMENTS),
    f"{VULKAN_LAYER_DIR}/{JSON_FILENAME}",
    f"{VULKAN_LAYER_DIR}/{JSON32_FILENAME}",
    f"{SPATIAL_SCALING_LAYER_DIR}/{SPATIAL_SCALING_JSON_FILENAME}",
    f"{SPATIAL_SCALING_LAYER_DIR}/{SPATIAL_SCALING_JSON32_FILENAME}",
    f"{GAMESCOPE_WSI_COMPATIBILITY_LAYER_DIR}/{GAMESCOPE_WSI_MANIFEST_FILENAME_64}",
    f"{GAMESCOPE_WSI_COMPATIBILITY_LAYER_DIR}/{GAMESCOPE_WSI_LIBRARY_FILENAME_64}",
    f"{MANGOHUD_LAYER_DIR}/{MANGOHUD_MANIFEST_FILENAME_64}",
    f"{MANGOHUD_LAYER_DIR}/{MANGOHUD_MANIFEST_FILENAME_32}",
    f"{VKBASALT_LAYER_DIR}/{VKBASALT_MANIFEST_FILENAME_64}",
    f"{VKBASALT_LAYER_DIR}/{VKBASALT_MANIFEST_FILENAME_32}",
    *(f"{VKBASALT_SHADER_DIR}/{name}"
      for name in VKBASALT_SHADER_ASSET_FILENAMES),
    f"{CLI_DIR}/{CLI_FILENAME}",
    f"{CLI_DIR}/{SHADER_TOOL_FILENAME}",
    f"{CLI_DIR}/{VRR_LEASE_FILENAME}",
    f"{MAKO_ROOT}/installed-engine.json",
    f"{MAKO_ROOT}/{ACTIVE_RENDERER_STATE_FILENAME}",
    MAKO_WRAPPER_RELATIVE_PATH,
    DIAGNOSTICS_SCRIPT_NAME,
    f"{USER_VULKAN_LAYER_DIR}/{JSON_FILENAME}",
    f"{USER_VULKAN_LAYER_DIR}/{JSON32_FILENAME}",
    f"{USER_VULKAN_LAYER_DIR}/{SPATIAL_SCALING_JSON_FILENAME}",
    f"{USER_VULKAN_LAYER_DIR}/{SPATIAL_SCALING_JSON32_FILENAME}",
)

BIN_DIR = "bin"

# Flatpak uses a dedicated MAKO Renderer extension ID and mount point.
FLATPAK_EXTENSION_NAME = "org.freedesktop.Platform.VulkanLayer.makorender"
FLATPAK_HOST_ARCHITECTURE = "x86_64"
FLATPAK_EXTENSION_PREFIX = "/usr/lib/extensions/vulkan/makorender"
FLATPAK_IMPLICIT_LAYER_DIR = f"{FLATPAK_EXTENSION_PREFIX}/share/vulkan/implicit_layer.d"


class FlatpakRuntimeBundle(NamedTuple):
    """Identity of one bundled Freedesktop Vulkan-layer runtime."""

    filename: str
    extension_id: str


FLATPAK_RUNTIME_BUNDLES = {
    version: FlatpakRuntimeBundle(
        filename=f"{FLATPAK_EXTENSION_NAME}-{version}.flatpak",
        extension_id=(
            f"{FLATPAK_EXTENSION_NAME}/{FLATPAK_HOST_ARCHITECTURE}/{version}"
        ),
    )
    for version in SUPPORTED_FLATPAK_RUNTIME_VERSIONS
}

MAKO_CONFIG_ENV = "MAKO_CONFIG"
VK_INSTANCE_LAYERS_ENV = "VK_INSTANCE_LAYERS"
VK_IMPLICIT_LAYER_PATH_ENV = "VK_IMPLICIT_LAYER_PATH"
VK_ADD_IMPLICIT_LAYER_PATH_ENV = "VK_ADD_IMPLICIT_LAYER_PATH"

# Armada runs Steam through FEX and requires its host launcher to apply the
# game-specific runtime and controller configuration.
ARMADA_DEVICE_ENV = Path("/usr/libexec/armada/device-env")
ARMADA_GAME_LAUNCH = Path("/usr/libexec/armada/armada-game-launch")

LOSSLESS_SCALING_DIRECTORY = Path("Lossless Scaling")
LOSSLESS_DLL_NAME = "Lossless.dll"
STEAM_COMMON_PATH = Path("steamapps/common") / LOSSLESS_SCALING_DIRECTORY

ENV_MAKO_DLL_PATH = "MAKO_DLL_PATH"
ENV_XDG_DATA_HOME = "XDG_DATA_HOME"
ENV_HOME = "HOME"

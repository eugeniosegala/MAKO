"""Configuration service for MAKO Renderer TOML and Decky profiles."""

import json
import copy
import re
import subprocess
import time
from pathlib import Path
from threading import RLock
from typing import Dict, Any, Optional, cast

from .build_flavor import LOCAL_DEVELOPMENT_BUILD
from .base_service import BaseService
from .config_schema import (
    ConfigurationManager,
    ProfileData,
    DEFAULT_PROFILE_NAME,
    PROFILE_KIND_GAME,
    PROFILE_KIND_PROCESS,
    POWER_PROFILE_FIELDS,
    POWER_MODES,
    PROFILE_RESET_PRESERVED_FIELDS,
)
from .config_schema_generated import (
    ConfigurationData,
    ConfigurationPatch,
)
from .constants import (
    ARMADA_DEVICE_ENV,
    ARMADA_GAME_LAUNCH,
    SHADER_TOOL_FILENAME,
    FLATPAK_IMPLICIT_LAYER_DIR,
    GAMESCOPE_WSI_MANIFEST_FILENAME_64,
    SPATIAL_SCALING_JSON_FILENAME,
    MANGOHUD_MANIFEST_FILENAME_64,
    MANGOHUD_MANIFEST_FILENAME_32,
    VKBASALT_MANIFEST_FILENAME_64,
    VKBASALT_MANIFEST_FILENAME_32,
    VKBASALT_SHADER_ASSET_FILENAMES,
)
from .host_environment import detect_droiddeck, detect_power_source
from .package_paths import packaged_host_architectures
from .managed_files import managed_install_transaction, write_managed_text_atomically
from .process_detection import (
    detect_processes_for_steam_app,
    is_matchable_process_name,
)
from . import shader_parameters
from . import profile_storage
from . import wrapper_generation
from .types import ConfigurationResponse, ProfilesResponse, ProfileResponse, ShaderParametersResponse


class ConfigurationService(BaseService):
    """Service for managing MAKO Renderer TOML configuration."""

    # Three of the frontend's 2-second polls.
    GAME_SIGHTING_GRACE_SECONDS = 6.0
    _WRAPPER_FORMAT_VERSION = wrapper_generation.WRAPPER_FORMAT_VERSION
    _WRAPPER_FORMAT_MARKER = wrapper_generation.WRAPPER_FORMAT_MARKER
    _HOST_COMPATIBILITY_MARKER = (
        wrapper_generation.HOST_COMPATIBILITY_MARKER
    )
    _WRAPPER_PROFILE_SETTINGS_VERSION = 1
    _PROFILE_METADATA_VERSION = 1
    _REQUIRED_WRAPPER_EXPORTS = wrapper_generation.REQUIRED_WRAPPER_EXPORTS
    _VKBASALT_SHADER_ASSET_DIR = Path(__file__).with_name("vkbasalt_shaders")
    _VKBASALT_SHADER_ASSETS = VKBASALT_SHADER_ASSET_FILENAMES

    def __init__(
            self,
            logger: Optional[Any] = None,
            development_build: Optional[bool] = None):
        super().__init__(logger=logger)
        self.development_build = (
            LOCAL_DEVELOPMENT_BUILD
            if development_build is None
            else development_build
        )
        self._configuration_write_lock = RLock()
        # The last Steam app seen with a live game process: (app ID, selected
        # profile, monotonic seconds). It bridges a single missed sighting.
        self._recent_game: Optional[tuple[str, str, float]] = None
        self._clock = time.monotonic
        self._shader_parameter_cache: dict[str, tuple[str, list[shader_parameters.ShaderEffectParameters]]] = {}
        self._shader_parameter_generation = 0

    def _diagnostics_default_marker(self) -> str:
        return wrapper_generation.DIAGNOSTICS_DEFAULT_MARKER

    def _wrapper_generation_context(
            self) -> wrapper_generation.WrapperGenerationContext:
        """Capture current managed paths for one pure wrapper-generation call."""
        return wrapper_generation.WrapperGenerationContext(
            wrapper_format_marker=self._WRAPPER_FORMAT_MARKER,
            host_compatibility_marker=self._HOST_COMPATIBILITY_MARKER,
            diagnostics_default_marker=self._diagnostics_default_marker(),
            config_dir=self.config_dir,
            config_file_path=self.config_file_path,
            local_share_dir=self.local_share_dir,
            renderer_bin_dir=self._selected_renderer_bin_dir(),
            user_vulkan_layer_dir=self.user_vulkan_layer_dir,
            spatial_scaling_layer_dir=self.spatial_scaling_layer_dir,
            gamescope_wsi_compatibility_dir=(
                self.gamescope_wsi_compatibility_dir
            ),
            mangohud_layer_dir=self.mangohud_layer_dir,
            vkbasalt_layer_dir=self.vkbasalt_layer_dir,
            vkbasalt_global_config_path=self.vkbasalt_global_config_path,
            vkbasalt_profile_config_dir=self.vkbasalt_profile_config_dir,
            flatpak_implicit_layer_dir=FLATPAK_IMPLICIT_LAYER_DIR,
            gamescope_wsi_manifest_filename_64=(
                GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ),
            spatial_scaling_manifest_filename_64=(
                SPATIAL_SCALING_JSON_FILENAME
            ),
            mangohud_manifest_filename_64=MANGOHUD_MANIFEST_FILENAME_64,
            mangohud_manifest_filename_32=MANGOHUD_MANIFEST_FILENAME_32,
            vkbasalt_manifest_filename_64=VKBASALT_MANIFEST_FILENAME_64,
            vkbasalt_manifest_filename_32=VKBASALT_MANIFEST_FILENAME_32,
            armada_device_env=ARMADA_DEVICE_ENV,
            armada_game_launch=ARMADA_GAME_LAUNCH,
            aarch64_supported="aarch64" in packaged_host_architectures(),
            droiddeck=detect_droiddeck(),
        )

    @staticmethod
    def _wrapper_settings_defaults() -> profile_storage.WrapperSettingsData:
        return profile_storage.wrapper_settings_defaults()

    @staticmethod
    def _normalize_wrapper_settings(
            raw_settings: Dict[str, Any],
    ) -> profile_storage.WrapperSettingsData:
        """Allowlist current wrapper settings without polluting engine TOML.

        Removed and unknown fields are intentionally discarded so profile data
        can never create an environment export unless the current schema and
        wrapper generator both support it.
        """
        return profile_storage.normalize_wrapper_settings(raw_settings)

    def _read_wrapper_profile_settings(
            self,
    ) -> profile_storage.WrapperProfileSettings:
        """Read persisted per-profile launcher settings, falling back safely."""
        return profile_storage.read_wrapper_profile_settings(
            self.wrapper_profile_settings_path,
            self._WRAPPER_PROFILE_SETTINGS_VERSION,
            self.log,
            self._normalize_wrapper_settings,
        )

    def _write_wrapper_profile_settings(
            self,
            profile_settings: profile_storage.WrapperProfileSettings,
            metadata: Optional[profile_storage.ProfileMetadata] = None,
    ) -> None:
        resolved_metadata = metadata
        if resolved_metadata is None:
            profile_data = self._get_profile_data()
            resolved_metadata = self._read_profile_metadata(profile_data)
        normalized_profiles = {
            profile_name: self._normalize_wrapper_settings(settings)
            for profile_name, settings in profile_settings.items()
        }
        expected_profile_configs = self._write_vkbasalt_profile_configs(
            normalized_profiles,
            resolved_metadata,
        )
        profile_storage.write_wrapper_profile_settings(
            self.config_dir,
            self.wrapper_profile_settings_path,
            self._WRAPPER_PROFILE_SETTINGS_VERSION,
            normalized_profiles,
            self._write_file,
            self._normalize_wrapper_settings,
        )
        self._remove_stale_vkbasalt_profile_configs(expected_profile_configs)
        self._write_selected_shader_config(metadata=resolved_metadata)

    @property
    def selected_shader_config_path(self) -> Path:
        return self.vkbasalt_profile_config_dir / "current-profile.conf"

    def _write_selected_shader_config(
            self, profile_data: Optional[ProfileData] = None,
            metadata: Optional[profile_storage.ProfileMetadata] = None,
    ) -> None:
        """Refresh the launch-time shader filename for selection-following clients."""
        data = profile_data or self._get_profile_data()
        name = data["current_profile"]
        config = self._config_for_profile(data, name)
        content = (self._profile_shader_content(name, metadata)
                   if profile_storage.uses_vkbasalt(config) else "")
        write_managed_text_atomically(
            self.selected_shader_config_path, content or "effects = none\n", 0o644, self.log,
        )

    def _write_vkbasalt_profile_configs(
            self,
            profile_settings: profile_storage.WrapperProfileSettings,
            metadata: Optional[profile_storage.ProfileMetadata] = None,
    ) -> set[str]:
        """Merge enabled configs while retaining files for existing profiles."""
        resolved_metadata = metadata or {}
        previous_settings = self._read_wrapper_profile_settings()
        if any(profile_storage.uses_vkbasalt(value) for value in profile_settings.values()):
            self._write_vkbasalt_shader_assets()
        expected_names = {
            profile_storage.vkbasalt_profile_config_filename(
                profile_name,
                profile_storage.metadata_steam_app_id(
                    resolved_metadata,
                    profile_name,
                ),
            )
            for profile_name in profile_settings
            if profile_name != DEFAULT_PROFILE_NAME
        }
        for profile_name, settings in profile_settings.items():
            steam_app_id = profile_storage.metadata_steam_app_id(
                resolved_metadata,
                profile_name,
            )
            if not profile_storage.uses_vkbasalt(settings) and not (
                    settings["vkbasalt_manage_custom_shaders"] and
                    profile_storage.vkbasalt_config_path(profile_name, self.vkbasalt_global_config_path, self.vkbasalt_profile_config_dir, steam_app_id).is_file()):
                continue
            config_path = profile_storage.vkbasalt_config_path(
                profile_name,
                self.vkbasalt_global_config_path,
                self.vkbasalt_profile_config_dir,
                steam_app_id,
            )
            config_path.parent.mkdir(
                parents=True,
                exist_ok=True,
            )
            existing_content = (
                config_path.read_text(encoding="utf-8")
                if config_path.is_file()
                else ""
            )
            write_managed_text_atomically(
                config_path,
                profile_storage.merge_vkbasalt_config_content(
                    existing_content,
                    settings,
                    self.vkbasalt_shader_dir,
                    self._wrapper_settings_for_profile(profile_name, previous_settings)["vkbasalt_shader"],
                ),
                0o644,
                self.log,
            )
        return expected_names

    def _write_vkbasalt_shader_assets(self) -> None:
        """Install the immutable shader sources shared by every profile."""
        for filename in self._VKBASALT_SHADER_ASSETS:
            source = self._VKBASALT_SHADER_ASSET_DIR / filename
            write_managed_text_atomically(
                self.vkbasalt_shader_dir / filename,
                source.read_text(encoding="utf-8"),
                0o644,
                self.log,
            )

    def _move_vkbasalt_profile_config_identity(
            self,
            profile_name: str,
            old_steam_app_id: Optional[str],
            new_steam_app_id: Optional[str],
    ) -> None:
        """Keep advanced edits when a profile gains a Steam identity."""
        old_path = profile_storage.vkbasalt_config_path(
            profile_name,
            self.vkbasalt_global_config_path,
            self.vkbasalt_profile_config_dir,
            old_steam_app_id,
        )
        new_path = profile_storage.vkbasalt_config_path(
            profile_name,
            self.vkbasalt_global_config_path,
            self.vkbasalt_profile_config_dir,
            new_steam_app_id,
        )
        if old_path == new_path:
            return
        with self._configuration_write_lock:
            if not old_path.is_file() or (
                    new_path.exists() and not self._is_default_shader_alias(new_path)):
                return
            new_path.parent.mkdir(parents=True, exist_ok=True)
            old_path.replace(new_path)
        self.log.info(
            "Moved MAKO vkBasalt config identity from %s to %s",
            old_path,
            new_path,
        )

    def _vkbasalt_config_path(
            self,
            profile_name: str,
            metadata: Optional[profile_storage.ProfileMetadata] = None,
    ) -> Path:
        """Return the advanced-edit file associated with one profile."""
        resolved_metadata = metadata
        if resolved_metadata is None and profile_name != DEFAULT_PROFILE_NAME:
            profile_data = self._get_profile_data()
            resolved_metadata = self._read_profile_metadata(profile_data)
        steam_app_id = profile_storage.metadata_steam_app_id(
            resolved_metadata or {},
            profile_name,
        )
        return profile_storage.vkbasalt_config_path(
            profile_name,
            self.vkbasalt_global_config_path,
            self.vkbasalt_profile_config_dir,
            steam_app_id,
        )

    def _rename_vkbasalt_profile_config(
            self,
            old_name: str,
            new_name: str,
            metadata: profile_storage.ProfileMetadata,
    ) -> None:
        """Keep advanced edits with a saved profile when it is renamed."""
        steam_app_id = profile_storage.metadata_steam_app_id(
            metadata,
            old_name,
        )
        old_path = self._vkbasalt_config_path(old_name, metadata)
        new_path = profile_storage.vkbasalt_config_path(
            new_name,
            self.vkbasalt_global_config_path,
            self.vkbasalt_profile_config_dir,
            steam_app_id,
        )
        if old_path == new_path:
            return
        if not old_path.is_file():
            return
        new_path.parent.mkdir(parents=True, exist_ok=True)
        old_path.replace(new_path)
        self.log.info(
            "Moved MAKO vkBasalt config from %s to %s",
            old_path,
            new_path,
        )

    def _remove_stale_vkbasalt_profile_configs(
            self,
            expected_names: set[str],
    ) -> None:
        """Remove only generated configs no longer referenced by the sidecar."""
        if not self.vkbasalt_profile_config_dir.is_dir():
            return
        for path in self.vkbasalt_profile_config_dir.iterdir():
            if (
                path.is_file()
                and re.fullmatch(
                    r"(?:[0-9a-f]{24}|profile-[0-9a-f]{12}|steam-[0-9]+)\.conf",
                    path.name,
                )
                and path.name not in expected_names
                and not self._is_default_shader_alias(path)
            ):
                path.unlink()
                self.log.info("Removed stale MAKO vkBasalt config %s", path)

    def _is_default_shader_alias(self, path: Path) -> bool:
        """Keep launch-time Default aliases until their game is captured."""
        if not re.fullmatch(r"steam-[0-9]+\.conf", path.name):
            return False
        try:
            return path.readlink() == self.vkbasalt_global_config_path
        except OSError:
            return False

    def _wrapper_settings_for_profile(
            self,
            profile_name: str,
            profile_settings: profile_storage.WrapperProfileSettings = None,
    ) -> profile_storage.WrapperSettingsData:
        return profile_storage.wrapper_settings_for_profile(
            profile_name,
            profile_settings or self._read_wrapper_profile_settings(),
            self._wrapper_settings_defaults,
            self._normalize_wrapper_settings,
        )

    @staticmethod
    def _processes_for_config(config: Dict[str, Any]) -> list[str]:
        return profile_storage.processes_for_config(config)

    @classmethod
    def _default_profile_metadata(
            cls, profile_data: ProfileData) -> profile_storage.ProfileMetadata:
        return profile_storage.default_profile_metadata(
            profile_data,
            cls._processes_for_config,
        )

    def _write_profile_metadata(
            self, metadata: profile_storage.ProfileMetadata) -> None:
        profile_storage.write_profile_metadata(
            self.config_dir,
            self.profile_metadata_path,
            self._PROFILE_METADATA_VERSION,
            metadata,
            self._write_file,
        )

    def _read_profile_metadata(
            self,
            profile_data: ProfileData = None,
    ) -> profile_storage.ProfileMetadata:
        profile_data = profile_data or self._get_profile_data()
        return profile_storage.read_profile_metadata(
            self.profile_metadata_path,
            self._PROFILE_METADATA_VERSION,
            profile_data,
            self._default_profile_metadata,
        )

    def migrate_profile_metadata_if_needed(self) -> bool:
        """Create/synchronise the first public game/process profile model."""
        profile_data = self._get_profile_data()
        metadata = self._read_profile_metadata(profile_data)
        expected_payload = {
            "version": self._PROFILE_METADATA_VERSION,
            "profiles": metadata,
        }
        if self.profile_metadata_path.exists():
            current_payload = json.loads(
                self.profile_metadata_path.read_text(encoding="utf-8")
            )
            if current_payload == expected_payload:
                return False
        self._write_profile_metadata(metadata)
        return True

    def migrate_captured_aliases_if_needed(self) -> bool:
        """Remove automatic process matches that capture no longer saves.

        Older captures saved MAKO FG's host and renamed Wine main threads
        (profile_storage.stale_captured_aliases). The Renderer and Decky
        ignore both, but the user still sees them in Matched Processes and a
        shared name such as "Main" can match another launch's command line.
        Like recapture, this keeps every match the capture did not record,
        except the MAKO FG host.
        """
        with self._configuration_write_lock:
            profile_data = self._get_profile_data()
            metadata = self._read_profile_metadata(profile_data)
            changed = False
            for profile_name, config in profile_data["profiles"].items():
                captured = profile_storage.metadata_captured_processes(
                    metadata, profile_name
                )
                stale = profile_storage.stale_captured_aliases(captured)
                processes = self._processes_for_config(config)
                kept = [
                    name for name in processes if name.casefold() not in stale
                ]
                if kept != processes:
                    config["active_in"] = ", ".join(kept)
                    changed = True
                kept_captured = [
                    name for name in captured if name.casefold() not in stale
                ]
                if kept_captured != captured:
                    profile_storage.replace_captured_processes(
                        metadata[profile_name], kept_captured
                    )
                    changed = True
            if not changed:
                return False
            # A failed launcher refresh restores all three files, so the next
            # startup retries instead of keeping the old matches in the launcher.
            refresh_launcher = self.mako_script_path.exists()
            with managed_install_transaction([
                    self.config_file_path,
                    self.profile_metadata_path,
                    self.mako_script_path,
            ], self.log):
                self._save_profile_data(profile_data)
                # The rollback needs the sidecar replaced, not rewritten in place.
                profile_storage.write_profile_metadata(
                    self.config_dir,
                    self.profile_metadata_path,
                    self._PROFILE_METADATA_VERSION,
                    metadata,
                    lambda path, content, mode: write_managed_text_atomically(
                        path, content, mode, self.log
                    ),
                )
                if refresh_launcher:
                    script_result = self.update_mako_script_from_profile_data(
                        profile_data
                    )
                    if not script_result["success"]:
                        raise OSError(
                            script_result.get("error")
                            or "could not update launch wrapper"
                        )
            return True

    def _profile_details(
            self,
            profile_data: ProfileData,
            metadata: profile_storage.ProfileMetadata,
    ) -> list[profile_storage.ProfileDetails]:
        return profile_storage.profile_details(
            profile_data,
            metadata,
            self._processes_for_config,
        )

    def _config_for_profile(
            self,
            profile_data: ProfileData,
            profile_name: str,
            profile_settings: profile_storage.WrapperProfileSettings = None,
    ) -> ConfigurationData:
        """Merge MAKO Renderer TOML, global, and Decky wrapper fields for one profile."""
        return profile_storage.config_for_profile(
            profile_data,
            profile_name,
            profile_settings or self._read_wrapper_profile_settings(),
            self._wrapper_settings_for_profile,
        )

    @staticmethod
    def _has_active_in(config: ConfigurationData) -> bool:
        """Return whether an engine profile can select itself by process name."""
        return wrapper_generation.has_active_in(config)

    @classmethod
    def _profile_selection_lines(
            cls,
            profile_name: str,
            config: ConfigurationData,
            automatic_matching_enabled: bool = None,
    ) -> list[str]:
        """Keep the renderer active while allowing automatic live matching.

        A caller-provided ``MAKO_PROFILE`` deliberately overrides both Decky's
        selected profile and mako's ``active_in`` matching. Without an explicit
        override, expose Decky's selected profile only as a fallback. The
        renderer checks executable/process matches first, so a profile captured
        while the game is running can replace this fallback without restarting.
        """
        return wrapper_generation.profile_selection_lines(
            profile_name,
            config,
            automatic_matching_enabled,
            cls._has_active_in,
        )

    def get_config(self) -> ConfigurationResponse:
        """Read current TOML configuration merged with launch script environment variables

        Returns:
            ConfigurationResponse with current configuration or error
        """
        try:
            profile_data = self._get_profile_data()
            profile_name = profile_data["current_profile"]
            metadata = self._read_profile_metadata(profile_data)
            config = self._config_for_profile(
                profile_data, profile_name
            )
            content = self._profile_shader_content(profile_name, metadata)
            config["vkbasalt_shader"] = profile_storage.vkbasalt_shader_selection(
                content, self._normalize_wrapper_settings(config)
            )

            return self._success_response(
                ConfigurationResponse,
                config=config,
                custom_shader_effects=profile_storage.custom_shader_effects(content),
                vkbasalt_config_path=str(
                    self._vkbasalt_config_path(profile_name, metadata)
                ),
            )

        except (OSError, IOError) as e:
            error_msg = f"Error reading MAKO Renderer config: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ConfigurationResponse, str(e), config=None)
        except Exception as e:
            error_msg = f"Error parsing config file: {str(e)}"
            self.log.error(error_msg)
            from .dll_detection import DllDetectionService
            dll_service = DllDetectionService(self.log)
            config = ConfigurationManager.get_defaults_with_dll_detection(dll_service)
            return self._success_response(ConfigurationResponse,
                                        f"Using default configuration due to parse error: {str(e)}",
                                        config=config)

    def get_profile_config(self, profile_name: str, power_mode: str = "") -> ConfigurationResponse:
        """Read one saved profile without changing the runtime selection."""
        try:
            profile_data = self._get_profile_data()
            if profile_name not in profile_data["profiles"]:
                return self._error_response(
                    ConfigurationResponse,
                    f"Profile '{profile_name}' does not exist",
                    config=None,
                )

            metadata = self._read_profile_metadata(profile_data)
            source = detect_power_source()
            variants = profile_data.get("power_profiles", {}).get(profile_name)
            mode = power_mode or source
            if mode not in (*POWER_MODES, "", "shared"):
                raise ValueError("unsupported power profile mode")
            config = self._config_for_profile(profile_data, profile_name)
            if variants and mode in POWER_MODES:
                config = ConfigurationManager.validate_config({**config, **variants[mode]})
            content = self._profile_shader_content(profile_name, metadata)
            config["vkbasalt_shader"] = profile_storage.vkbasalt_shader_selection(
                content, self._normalize_wrapper_settings(config)
            )
            return self._success_response(
                ConfigurationResponse,
                f"Profile '{profile_name}' retrieved successfully",
                config=config,
                custom_shader_effects=profile_storage.custom_shader_effects(content),
                separate_power_modes=bool(variants),
                power_mode=mode if variants and mode in POWER_MODES else "shared",
                power_source=source,
                vkbasalt_config_path=str(
                    self._vkbasalt_config_path(profile_name, metadata)
                ),
            )
        except (OSError, IOError, ValueError, TypeError, json.JSONDecodeError) as error:
            self.log.error("Error reading profile '%s': %s", profile_name, error)
            return self._error_response(
                ConfigurationResponse,
                str(error),
                config=None,
            )

    def _profile_shader_content(self, profile_name: str, metadata: profile_storage.ProfileMetadata | None = None) -> str:
        path = self._vkbasalt_config_path(profile_name, metadata)
        return path.read_text(encoding="utf-8") if path.is_file() else ""

    def delete_profile_shaders(self, profile_name: str, shader_ids: list[str]) -> ConfigurationResponse:
        """Delete selected custom registrations without deleting external FX files."""
        with self._configuration_write_lock:
            try:
                if not isinstance(shader_ids, list) or any(
                        not isinstance(shader_id, str) or
                        not re.fullmatch(r"custom/[A-Za-z][A-Za-z0-9_]{0,127}", shader_id)
                        for shader_id in shader_ids):
                    raise ValueError("Only custom shader IDs can be deleted")
                # Reject bundled/reserved aliases through the storage owner,
                # before profile discovery can migrate any persisted files.
                profile_storage.remove_custom_shader_content("", set(shader_ids))
                data = self._get_profile_data()
                if profile_name not in data["profiles"]:
                    raise ValueError(f"Profile '{profile_name}' does not exist")
                metadata = self._read_profile_metadata(data)
                config = self._config_for_profile(data, profile_name)
                content = self._profile_shader_content(profile_name, metadata)
                selection = profile_storage.vkbasalt_shader_selection(
                    content, self._normalize_wrapper_settings(config)
                ).split(":")
                deleted = set(shader_ids).intersection(selection)
                if not deleted:
                    return self.get_profile_config(profile_name)
                path = self._vkbasalt_config_path(profile_name, metadata)
                # The normal settings writer also merges other profile files.
                # Reuse the file rollback owner for the complete touched state.
                paths = [self.config_file_path, self.wrapper_profile_settings_path,
                         self.selected_shader_config_path,
                         self.mako_script_path, *(
                             self._vkbasalt_config_path(name, metadata)
                             for name in data["profiles"]
                         )]
                with managed_install_transaction(paths, self.log):
                    write_managed_text_atomically(path,
                        profile_storage.remove_custom_shader_content(content, deleted),
                        0o644, self.log)
                    result = self._update_profile_config_fields(profile_name, {
                        "vkbasalt_shader": ":".join(
                            shader_id for shader_id in selection if shader_id not in deleted
                        ) or "none",
                    })
                    if not result["success"]:
                        raise ValueError(result.get("error") or "Unable to delete custom shaders")
                return self.get_profile_config(profile_name)
            except (OSError, ValueError, TypeError) as error:
                return self._error_response(ConfigurationResponse, str(error), config=None)

    def get_shader_parameters(self, profile_name: str) -> ShaderParametersResponse:
        try:
            with self._configuration_write_lock:
                self._shader_parameter_generation += 1
                generation = self._shader_parameter_generation
                self._shader_parameter_cache.clear()
                data = self._get_profile_data()
                if profile_name not in data["profiles"]:
                    raise ValueError("Profile does not exist")
                metadata = self._read_profile_metadata(data)
                path = self._vkbasalt_config_path(profile_name, metadata)
                tool = self._selected_renderer_bin_dir() / SHADER_TOOL_FILENAME
                content = self._profile_shader_content(profile_name, metadata)
            # Shader compilation can be slow. Do not block ordinary profile RPCs
            # on the plugin event loop while the discovery worker is running.
            effects = shader_parameters.discover(tool, path)
            with self._configuration_write_lock:
                data = self._get_profile_data()
                metadata = self._read_profile_metadata(data)
                # Cache only one open editor. Full configuration identity prevents
                # applying a stale control after a chain/import/profile change.
                if (generation != self._shader_parameter_generation or
                        profile_name not in data["profiles"] or
                        path != self._vkbasalt_config_path(profile_name, metadata) or
                        content != self._profile_shader_content(profile_name, metadata)):
                    raise ValueError("Shader settings changed; reopen the editor")
                self._shader_parameter_cache = {profile_name: (content, copy.deepcopy(effects))}
                return self._success_response(ShaderParametersResponse, "Shader parameters loaded", effects=effects)
        except (OSError, ValueError, TypeError, subprocess.SubprocessError) as error:
            return self._error_response(ShaderParametersResponse, str(error), effects=[])

    def set_shader_parameters(self, profile_name: str, changes: dict[str, float | None]) -> ShaderParametersResponse:
        with self._configuration_write_lock:
            try:
                data = self._get_profile_data()
                if profile_name not in data["profiles"]:
                    raise ValueError("Profile does not exist")
                metadata = self._read_profile_metadata(data)
                path = self._vkbasalt_config_path(profile_name, metadata)
                content = self._profile_shader_content(profile_name, metadata)
                cached = self._shader_parameter_cache.get(profile_name)
                if cached is None or cached[0] != content:
                    raise ValueError("Shader settings changed; reopen the editor")
                values = shader_parameters.validate_changes(cached[1], changes)
                updated = profile_storage.update_shader_parameters(content, values)
                with managed_install_transaction([path, self.selected_shader_config_path], self.log):
                    write_managed_text_atomically(path, updated, 0o644, self.log)
                    self._write_selected_shader_config(data, metadata)
                effects = copy.deepcopy(cached[1])
                for effect in effects:
                    for parameter in effect["parameters"]:
                        if parameter["key"] in values:
                            saved = values[parameter["key"]]
                            parameter["value"] = parameter["default"] if saved == "default" else float(saved)
                self._shader_parameter_cache[profile_name] = (updated, copy.deepcopy(effects))
                return self._success_response(ShaderParametersResponse, "Shader parameters saved", effects=effects)
            except (OSError, ValueError, TypeError) as error:
                return self._error_response(ShaderParametersResponse, str(error), effects=[])

    def reload_profile_shaders(self, profile_name: str) -> ConfigurationResponse:
        """Refresh the catalog and explicitly rebuild the active dependency graph."""
        with self._configuration_write_lock:
            try:
                data = self._get_profile_data()
                if profile_name not in data["profiles"]:
                    raise ValueError("Profile does not exist")
                metadata = self._read_profile_metadata(data)
                path = self._vkbasalt_config_path(profile_name, metadata)
                content = self._profile_shader_content(profile_name, metadata)
                paths = [self.config_file_path, self.wrapper_profile_settings_path,
                         self.mako_script_path, self.selected_shader_config_path, *(
                             self._vkbasalt_config_path(name, metadata)
                             for name in data["profiles"]
                         )]
                with managed_install_transaction(paths, self.log):
                    write_managed_text_atomically(path, profile_storage.reload_vkbasalt_content(content), 0o644, self.log)
                    # Reuse canonical persistence so every launch-time projection
                    # receives the generation, including selection-following streams.
                    result = self._update_profile_config_fields(profile_name, {})
                    if not result["success"]:
                        raise ValueError(result.get("error") or "Unable to reload shaders")
                return result
            except (OSError, ValueError, TypeError) as error:
                return self._error_response(ConfigurationResponse, str(error), config=None)

    def add_profile_shader(self, profile_name: str, shader_path: str) -> ConfigurationResponse:
        """Register one FX file without enabling it or changing its source files."""
        with self._configuration_write_lock:
            try:
                data = self._get_profile_data()
                if profile_name not in data["profiles"]:
                    raise ValueError("Profile does not exist")
                metadata = self._read_profile_metadata(data)
                path = self._vkbasalt_config_path(profile_name, metadata)
                content = self._profile_shader_content(profile_name, metadata)
                updated = profile_storage.add_custom_shader_content(content, Path(shader_path))
                with managed_install_transaction([path, self.selected_shader_config_path], self.log):
                    write_managed_text_atomically(path, updated, 0o644, self.log)
                    self._write_selected_shader_config(data, metadata)
                return self.get_profile_config(profile_name)
            except (OSError, ValueError, TypeError) as error:
                return self._error_response(ConfigurationResponse, str(error), config=None)

    def update_config_from_dict(self, config: ConfigurationData) -> ConfigurationResponse:
        """Update TOML configuration from configuration dictionary (eliminates parameter duplication)

        Args:
            config: Complete configuration data dictionary

        Returns:
            ConfigurationResponse with success status
        """
        try:
            profile_data = self._get_profile_data()
            current_profile = profile_data["current_profile"]

            return self.update_profile_config(current_profile, config)

        except (OSError, IOError) as e:
            error_msg = f"Error updating MAKO Renderer config: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ConfigurationResponse, str(e), config=None)
        except ValueError as e:
            error_msg = f"Invalid configuration arguments: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ConfigurationResponse, str(e), config=None)

    def enforce_unsupported_host_passthrough_if_needed(self) -> bool:
        """Replace an existing wrapper with a configuration-free safe bypass.

        This is called only after the installation service proves the packaged
        Renderer is incompatible with the native host. It runs before profile
        migrations so a stale pre-boundary wrapper can never expose MAKO while
        parsing or migration is failing.
        """
        if not self.mako_script_path.exists():
            return False

        lines = [
            "#!/bin/bash",
            self._WRAPPER_FORMAT_MARKER,
            self._HOST_COMPATIBILITY_MARKER,
            "# MAKO Renderer is unavailable for this native host in this release.",
        ]
        lines.extend(self._generate_unsupported_host_passthrough_lines())
        content = "\n".join(lines) + "\n"
        try:
            if self.mako_script_path.read_text(encoding="utf-8") == content:
                return False
        except OSError:
            pass
        write_managed_text_atomically(
            self.mako_script_path,
            content,
            0o755,
            self.log,
        )
        return True

    def _generate_script_content(self, config: ConfigurationData) -> str:
        """Generate the content for the isolated per-game launch script

        Args:
            config: Configuration data to apply to the script

        Returns:
            The complete script content as a string
        """
        return wrapper_generation.assemble_script_content(
            self._wrapper_generation_context(),
            self._generate_host_compatibility_guard_lines(),
            [
                *self._script_configuration_lines(config),
                *wrapper_generation.vkbasalt_profile_environment_lines(
                    DEFAULT_PROFILE_NAME,
                    config,
                    self.vkbasalt_global_config_path,
                    self.vkbasalt_profile_config_dir,
                ),
            ],
            self._generate_layer_environment_lines(),
            self._profile_selection_lines(DEFAULT_PROFILE_NAME, config),
        )

    def _generate_script_content_for_profile(self, profile_data: ProfileData) -> str:
        """Generate the isolated per-game launch script with profile support

        Args:
            profile_data: Profile data containing current profile and configurations

        Returns:
            The complete script content as a string
        """
        current_profile = profile_data["current_profile"]
        fallback_profile = (
            DEFAULT_PROFILE_NAME
            if DEFAULT_PROFILE_NAME in profile_data["profiles"]
            else current_profile
        )
        fallback_config = self._config_for_profile(
            profile_data,
            fallback_profile,
        )
        automatic_matching_enabled = any(
            self._has_active_in(profile_config)
            for profile_config in profile_data["profiles"].values()
        )
        return wrapper_generation.assemble_profile_script_content(
            current_profile,
            self._wrapper_generation_context(),
            self._generate_host_compatibility_guard_lines(),
            self._wrapper_profile_configuration_lines(profile_data),
            self._generate_layer_environment_lines(),
            self._profile_selection_lines(
                fallback_profile,
                fallback_config,
                automatic_matching_enabled,
            ),
        )

    def _wrapper_profile_configuration_lines(
            self, profile_data: ProfileData) -> list[str]:
        """Select launcher-only settings by explicit profile or Steam app ID."""
        return wrapper_generation.wrapper_profile_configuration_lines(
            profile_data,
            self._read_wrapper_profile_settings(),
            self._read_profile_metadata(profile_data),
            vkbasalt_global_config_path=self.vkbasalt_global_config_path,
            vkbasalt_profile_config_dir=self.vkbasalt_profile_config_dir,
            profile_config=self._config_for_profile,
            config_lines=self._script_configuration_lines,
        )

    @classmethod
    def _script_configuration_lines(cls, config: ConfigurationData) -> list[str]:
        """Generate wrapper settings without repeating forced compatibility exports."""
        return wrapper_generation.script_configuration_lines(
            config,
            cls._hdr_activation_lines,
        )

    @staticmethod
    def _hdr_activation_lines(config: Dict[str, Any]) -> list[str]:
        """Apply the saved restart-only HDR exposure policy."""
        return wrapper_generation.hdr_activation_lines(config)

    def _generate_layer_environment_lines(self) -> list[str]:
        """Activate MAKO through its deterministic Vulkan discovery boundary.

        The same wrapper is used in Steam launch options and as Heroic's
        per-game wrapper command. Give the Vulkan loader one deterministic
        implicit-layer directory before it constructs the chain: the mounted
        MAKO extension in Flatpak, or Decky's private MAKO manifest directory
        on the host. This restores the v2 SDR boundary that is proven to
        intercept Wine's swapchain without Gamescope WSI, Steam's Vulkan
        Fossilize/overlay layers, or system-wide ordering changing the dispatch
        chain. A profile may admit the guarded host system directory for exactly
        one selected external tool, or the bounded Gamescope WSI
        compatibility lane. The Gamescope compositor and Steam/Game Mode UI
        remain outside the default application layer chain. The explicit LSFG,
        Gamescope, Mesa, and HDR guards provide defence in depth.
        """
        return wrapper_generation.layer_environment_lines(
            self._wrapper_generation_context()
        )

    def migrate_launch_script_if_needed(self) -> bool:
        """Replace stale generated cache from canonical profile/config state.

        Only the current wrapper is supported in place. Any non-current,
        incomplete, or contaminated wrapper is regenerated atomically; do not
        add format-specific transforms here. Migrate unique user state before
        calling this method.
        """
        if not self.mako_script_path.exists():
            return False

        try:
            current_content = self.mako_script_path.read_text(encoding="utf-8")
            wrapper_is_current = wrapper_generation.is_current_wrapper(
                current_content,
                self._WRAPPER_FORMAT_MARKER,
                self._HOST_COMPATIBILITY_MARKER,
                self._diagnostics_default_marker(),
                self._REQUIRED_WRAPPER_EXPORTS,
            )
            # Either installer can select another native Renderer without
            # regenerating this cache; keep its helper on the selected owner.
            selected_vrr_lines = "\n".join(wrapper_generation.vrr_lease_lines(
                self._wrapper_generation_context()
            ))
            if wrapper_is_current and selected_vrr_lines in current_content:
                return False

            profile_data = self._get_profile_data()
            result = self.update_mako_script_from_profile_data(profile_data)
            if not result["success"]:
                raise OSError(result.get("error") or "could not refresh launch wrapper")

            self.log.info(
                "Upgraded installed MAKO launch wrapper to format %s",
                self._WRAPPER_FORMAT_VERSION,
            )
            return True
        except OSError:
            raise
        except Exception as error:
            raise OSError(f"Could not upgrade MAKO Renderer launch wrapper: {error}") from error

    @staticmethod
    def _generate_unsupported_host_passthrough_lines(
            indent: str = "") -> list[str]:
        """Disable MAKO and preserve Armada's launcher exactly once."""
        return wrapper_generation.unsupported_host_passthrough_lines(
            ARMADA_DEVICE_ENV,
            ARMADA_GAME_LAUNCH,
            indent,
        )

    @staticmethod
    def _generate_host_compatibility_guard_lines() -> list[str]:
        """Bypass MAKO before any exports on unsupported AArch64 hosts.

        Current release packages contain only native x86_64 Renderer payloads.
        Keep games launchable through Armada/FEX without exposing that x86
        layer to a native AArch64 Vulkan stack. The root-owned Armada marker
        handles translated ``uname`` results; the architecture check covers an
        ordinary native AArch64 shell. This branch executes before MAKO, Vulkan
        path, diagnostics, HDR, or competing-layer variables are changed.
        """
        return wrapper_generation.host_compatibility_guard_lines(
            ARMADA_DEVICE_ENV,
            ARMADA_GAME_LAUNCH,
            ConfigurationService._HOST_COMPATIBILITY_MARKER,
            ConfigurationService._generate_unsupported_host_passthrough_lines(
                "    "
            ),
            aarch64_supported="aarch64" in packaged_host_architectures(),
        )

    def _get_profile_data(self) -> ProfileData:
        """Get current profile data from config file"""
        if not self.config_file_path.exists():
            from .dll_detection import DllDetectionService
            dll_service = DllDetectionService(self.log)
            default_config = ConfigurationManager.get_defaults_with_dll_detection(dll_service)
            return ProfileData(
                current_profile=DEFAULT_PROFILE_NAME,
                profiles={DEFAULT_PROFILE_NAME: default_config},
                global_config={
                    "dll": default_config.get("dll", ""),
                    "allow_fp16": default_config.get("allow_fp16", True)
                }
            )

        content = self.config_file_path.read_text(encoding='utf-8')
        return ConfigurationManager.parse_toml_content_multi_profile(content)

    def _save_profile_data(self, profile_data: ProfileData) -> None:
        """Save profile data to config file"""
        toml_content = ConfigurationManager.generate_toml_content_multi_profile(profile_data)

        self.config_dir.mkdir(parents=True, exist_ok=True)

        write_managed_text_atomically(
            self.config_file_path,
            toml_content,
            0o644,
            self.log,
        )

    def get_profiles(self) -> ProfilesResponse:
        """Get list of all profiles and current profile

        Returns:
            ProfilesResponse with profile list and current profile
        """
        try:
            profile_data = self._get_profile_data()
            self.migrate_profile_metadata_if_needed()
            metadata = self._read_profile_metadata(profile_data)

            return self._success_response(ProfilesResponse,
                                        "Profiles retrieved successfully",
                                        profiles=list(profile_data["profiles"].keys()),
                                        current_profile=profile_data["current_profile"],
                                        profile_details=self._profile_details(
                                            profile_data, metadata
                                        ))

        except Exception as e:
            error_msg = f"Error getting profiles: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfilesResponse, str(e),
                                       profiles=None, current_profile=None,
                                       profile_details=None)

    def create_profile(self, profile_name: str, source_profile: str = None) -> ProfileResponse:
        """Create a new profile

        Args:
            profile_name: Name for the new profile (spaces will be converted to dashes)
            source_profile: Optional source profile to copy from (default: current profile)

        Returns:
            ProfileResponse with success status and the normalized profile name
        """
        try:
            profile_data = self._get_profile_data()
            self.migrate_profile_metadata_if_needed()
            metadata = self._read_profile_metadata(profile_data)

            if not source_profile:
                source_profile = profile_data["current_profile"]

            # Get the normalized name that will be used for storage
            normalized_name = ConfigurationManager.normalize_profile_name(profile_name)

            new_profile_data = ConfigurationManager.create_profile(profile_data, profile_name, source_profile)
            profile_settings = self._read_wrapper_profile_settings()
            profile_settings[normalized_name] = dict(
                self._wrapper_settings_for_profile(source_profile, profile_settings)
            )
            metadata[normalized_name] = profile_storage.profile_metadata_entry(
                profile_name.strip(), PROFILE_KIND_PROCESS
            )
            shader_content = self._profile_shader_content(source_profile, metadata)
            if shader_content:
                write_managed_text_atomically(self._vkbasalt_config_path(normalized_name, metadata), shader_content, 0o644, self.log)
            self._save_profile_data(new_profile_data)
            self._write_wrapper_profile_settings(profile_settings, metadata)
            self._write_profile_metadata(metadata)

            self.log.info(f"Created profile '{normalized_name}' from '{source_profile}'")

            # Return the normalized name so frontend can use the actual stored name
            return self._success_response(ProfileResponse,
                                        f"Profile '{normalized_name}' created successfully",
                                        profile_name=normalized_name)

        except ValueError as e:
            error_msg = f"Invalid profile operation: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)
        except Exception as e:
            error_msg = f"Error creating profile: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)

    def delete_profile(self, profile_name: str) -> ProfileResponse:
        """Delete a profile

        Args:
            profile_name: Name of the profile to delete

        Returns:
            ProfileResponse with success status
        """
        try:
            profile_data = self._get_profile_data()
            self.migrate_profile_metadata_if_needed()
            metadata = self._read_profile_metadata(profile_data)
            profile_settings = self._read_wrapper_profile_settings()
            new_profile_data = ConfigurationManager.delete_profile(profile_data, profile_name)
            profile_settings.pop(profile_name, None)
            metadata.pop(profile_name, None)
            self._save_profile_data(new_profile_data)
            if self.wrapper_profile_settings_path.exists() or profile_settings:
                self._write_wrapper_profile_settings(profile_settings, metadata)
            self._write_profile_metadata(metadata)

            script_result = self.update_mako_script_from_profile_data(new_profile_data)
            if not script_result["success"]:
                self.log.warning(f"Failed to update launch script: {script_result['error']}")

            self.log.info(f"Deleted profile '{profile_name}'")

            return self._success_response(ProfileResponse,
                                        f"Profile '{profile_name}' deleted successfully",
                                        profile_name=profile_name,
                                        current_profile=new_profile_data["current_profile"])

        except ValueError as e:
            error_msg = f"Invalid profile operation: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)
        except Exception as e:
            error_msg = f"Error deleting profile: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)

    def rename_profile(self, old_name: str, new_name: str) -> ProfileResponse:
        """Rename a profile

        Args:
            old_name: Current profile name
            new_name: New profile name (spaces will be converted to dashes)

        Returns:
            ProfileResponse with success status and the normalized profile name
        """
        try:
            profile_data = self._get_profile_data()
            self.migrate_profile_metadata_if_needed()
            metadata = self._read_profile_metadata(profile_data)

            # Get the normalized name that will be used for storage
            normalized_name = ConfigurationManager.normalize_profile_name(new_name)

            new_profile_data = ConfigurationManager.rename_profile(profile_data, old_name, new_name)
            profile_settings = self._read_wrapper_profile_settings()
            if old_name in profile_settings:
                profile_settings[normalized_name] = profile_settings.pop(old_name)
            self._rename_vkbasalt_profile_config(
                old_name,
                normalized_name,
                metadata,
            )
            profile_storage.rename_profile_metadata(
                metadata, old_name, normalized_name, new_name.strip()
            )
            self._save_profile_data(new_profile_data)
            if self.wrapper_profile_settings_path.exists() or profile_settings:
                self._write_wrapper_profile_settings(profile_settings, metadata)
            self._write_profile_metadata(metadata)

            script_result = self.update_mako_script_from_profile_data(new_profile_data)
            if not script_result["success"]:
                self.log.warning(f"Failed to update launch script: {script_result['error']}")

            self.log.info(f"Renamed profile '{old_name}' to '{normalized_name}'")

            # Return the normalized name so frontend can use the actual stored name
            return self._success_response(ProfileResponse,
                                        f"Profile renamed from '{old_name}' to '{normalized_name}' successfully",
                                        profile_name=normalized_name)

        except ValueError as e:
            error_msg = f"Invalid profile operation: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)
        except Exception as e:
            error_msg = f"Error renaming profile: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)

    def capture_game_profile(
            self,
            app_id: str,
            display_name: str,
            source_profile: str = None,
    ) -> ProfileResponse:
        """Create or refresh a persistent profile for one running Steam app."""
        normalized_app_id = str(app_id).strip()
        friendly_name = str(display_name).strip()
        if not re.fullmatch(r"\d+", normalized_app_id) or not friendly_name:
            return self._error_response(
                ProfileResponse,
                "The running game identity is incomplete",
                profile_name=None,
                profile=None,
            )

        processes = [
            process_name
            for process_name in detect_processes_for_steam_app(normalized_app_id)
            if is_matchable_process_name(process_name)
        ]
        if not processes:
            return self._error_response(
                ProfileResponse,
                "No game process was detected yet. Wait until gameplay has loaded, then try again.",
                profile_name=None,
                profile=None,
            )

        try:
            profile_data = self._get_profile_data()
            self.migrate_profile_metadata_if_needed()
            metadata = self._read_profile_metadata(profile_data)
            profile_settings = self._read_wrapper_profile_settings()

            target_profile = next((
                profile_name
                for profile_name in metadata
                if profile_storage.metadata_steam_app_id(
                    metadata, profile_name
                ) == normalized_app_id
            ), None)

            detected_names = {name.casefold() for name in processes}
            if target_profile is None:
                for profile_name, config in profile_data["profiles"].items():
                    if profile_name == DEFAULT_PROFILE_NAME:
                        continue
                    # Process-name matching may adopt a legacy or manually
                    # created profile, but it must never repurpose a profile
                    # already bound to a different Steam game. Many unrelated
                    # games use the same generic executable name.
                    if profile_storage.metadata_steam_app_id(
                            metadata, profile_name):
                        continue
                    configured_names = {
                        name.casefold() for name in self._processes_for_config(config)
                    }
                    if configured_names & detected_names:
                        target_profile = profile_name
                        break

            created = target_profile is None
            if created:
                source = (
                    source_profile
                    if source_profile in profile_data["profiles"]
                    else profile_data["current_profile"]
                )
                cloned_shader_content = self._profile_shader_content(source, metadata)
                base_name = ConfigurationManager.normalize_profile_name(friendly_name)
                if not ConfigurationManager.validate_profile_name(base_name):
                    base_name = f"game-{normalized_app_id}"
                if base_name == DEFAULT_PROFILE_NAME:
                    base_name = f"{base_name}-game"
                target_profile = base_name
                suffix = 2
                while target_profile in profile_data["profiles"]:
                    target_profile = f"{base_name}-{suffix}"
                    suffix += 1
                profile_data = ConfigurationManager.create_profile(
                    profile_data, target_profile, source
                )
                profile_settings[target_profile] = dict(
                    self._wrapper_settings_for_profile(source, profile_settings)
                )

            existing_processes = self._processes_for_config(
                profile_data["profiles"][target_profile]
            )
            previous_captured = {
                name.casefold()
                for name in profile_storage.metadata_captured_processes(
                    metadata, target_profile
                )
            }
            # Refresh automatically captured identities, while retaining any
            # aliases the user added manually in Matched Processes.
            merged_processes = [
                name for name in existing_processes
                if name.casefold() not in previous_captured
            ]
            known = {name.casefold() for name in merged_processes}
            for process_name in processes:
                if process_name.casefold() not in known:
                    merged_processes.append(process_name)
                    known.add(process_name.casefold())
            profile_data["profiles"][target_profile]["active_in"] = ", ".join(
                merged_processes
            )
            profile_data = ConfigurationManager.set_current_profile(
                profile_data, target_profile
            )
            previous_app_id = profile_storage.metadata_steam_app_id(
                metadata,
                target_profile,
            )
            self._move_vkbasalt_profile_config_identity(
                target_profile,
                previous_app_id,
                normalized_app_id,
            )
            metadata[target_profile] = profile_storage.profile_metadata_entry(
                friendly_name,
                PROFILE_KIND_GAME,
                normalized_app_id,
                processes,
            )

            if created and cloned_shader_content:
                write_managed_text_atomically(self._vkbasalt_config_path(target_profile, metadata), cloned_shader_content, 0o644, self.log)
            self._save_profile_data(profile_data)
            self._write_wrapper_profile_settings(profile_settings, metadata)
            self._write_profile_metadata(metadata)
            script_result = self.update_mako_script_from_profile_data(profile_data)
            if not script_result["success"]:
                raise OSError(script_result.get("error") or "could not update launch wrapper")

            detail = next(
                item for item in self._profile_details(profile_data, metadata)
                if item["profile_name"] == target_profile
            )
            action = "created" if created else "updated"
            return self._success_response(
                ProfileResponse,
                f"Profile for '{friendly_name}' {action} successfully",
                profile_name=target_profile,
                profile=detail,
            )
        except (OSError, IOError, ValueError, TypeError, json.JSONDecodeError) as error:
            self.log.error("Error capturing game profile: %s", error)
            return self._error_response(
                ProfileResponse,
                str(error),
                profile_name=None,
                profile=None,
            )

    def set_current_profile(self, profile_name: str) -> ProfileResponse:
        """Set the current active profile

        Args:
            profile_name: Name of the profile to set as current

        Returns:
            ProfileResponse with success status
        """
        try:
            with self._configuration_write_lock:
                profile_data = self._get_profile_data()
                new_profile_data = ConfigurationManager.set_current_profile(profile_data, profile_name)
                with managed_install_transaction([
                        self.config_file_path, self.mako_script_path,
                        self.selected_shader_config_path], self.log):
                    self._save_profile_data(new_profile_data)
                    self._write_selected_shader_config(new_profile_data)
                    script_result = self.update_mako_script_from_profile_data(new_profile_data)
                    if not script_result["success"]:
                        raise OSError(script_result.get("error") or "could not update launch wrapper")

            self.log.info(f"Set current profile to '{profile_name}'")

            return self._success_response(ProfileResponse,
                                        f"Current profile set to '{profile_name}' successfully",
                                        profile_name=profile_name)

        except ValueError as e:
            error_msg = f"Invalid profile operation: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)
        except Exception as e:
            error_msg = f"Error setting current profile: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ProfileResponse, str(e), profile_name=None)

    def sync_current_profile(self, app_id: str = "", remote_running: bool = False, remote_enabled: bool = False) -> ProfileResponse:
        """Select a live game's match or preserve the chosen stream profile.

        remote_running is supplied internally after exact native-client detection.
        Read the selection under the write lock, rather than restoring a profile
        name sampled before a concurrent Create Profile selection completed.
        A Steam running-app record can outlive its game process briefly. Never
        retain or select a game profile from the app ID alone: require at least
        one live process carrying that ID, then prefer the previously captured
        app profile and fall back to matching its configured process aliases.
        A game seen live keeps its selection for GAME_SIGHTING_GRACE_SECONDS
        while Steam reports the same app or none: a starting game can briefly
        have no process, and Steam can briefly report no running app. Without
        this, one poll would select Default and rewrite the launch files.
        An enabled native override preserves the editor selection while idle.
        Other sessions restore the default profile with no live match.
        """
        with self._configuration_write_lock:
            return self._sync_current_profile_locked(app_id, remote_running, remote_enabled)

    def _sync_current_profile_locked(self, app_id: str, remote_running: bool, remote_enabled: bool) -> ProfileResponse:
        try:
            profile_data = self._get_profile_data()
            self.migrate_profile_metadata_if_needed()
            metadata = self._read_profile_metadata(profile_data)

            normalized_app_id = str(app_id or "").strip()
            detected_processes = []
            if not remote_running and re.fullmatch(r"\d+", normalized_app_id) and normalized_app_id != "0":
                detected_processes = detect_processes_for_steam_app(
                    normalized_app_id
                )

            target_profile = profile_data["current_profile"] if remote_running or remote_enabled else DEFAULT_PROFILE_NAME
            if detected_processes and not remote_running:
                target_profile = next((
                    profile_name
                    for profile_name in metadata
                    if profile_name != DEFAULT_PROFILE_NAME
                    and profile_storage.metadata_steam_app_id(
                        metadata, profile_name
                    ) == normalized_app_id
                ), None)

                if target_profile is None:
                    detected_names = {
                        process_name.casefold()
                        for process_name in detected_processes
                    }
                    target_profile = next((
                        profile_name
                        for profile_name, config in profile_data["profiles"].items()
                        if profile_name != DEFAULT_PROFILE_NAME
                        and not profile_storage.metadata_steam_app_id(
                            metadata, profile_name
                        )
                        and detected_names & {
                            process_name.casefold()
                            for process_name in self._processes_for_config(config)
                        }
                    ), DEFAULT_PROFILE_NAME)

            game_running = bool(detected_processes)
            now = self._clock()
            if remote_running:
                self._recent_game = None
            elif detected_processes:
                self._recent_game = (normalized_app_id, target_profile, now)
            elif self._recent_game is not None:
                recent_app, recent_profile, seen = self._recent_game
                if (
                    normalized_app_id in ("", recent_app)
                    and now - seen < self.GAME_SIGHTING_GRACE_SECONDS
                    and recent_profile in profile_data["profiles"]
                ):
                    target_profile = recent_profile
                    game_running = True
                else:
                    self._recent_game = None

            changed = profile_data["current_profile"] != target_profile
            if changed:
                profile_data = ConfigurationManager.set_current_profile(
                    profile_data, target_profile
                )
                selection_result = self.set_current_profile(target_profile)
                if not selection_result["success"]:
                    raise OSError(
                        selection_result.get("error")
                        or "could not update launch wrapper"
                    )
                self.log.info(
                    "Automatically selected profile '%s' for app '%s'",
                    target_profile,
                    normalized_app_id or "none",
                )

            detail = next(
                item for item in self._profile_details(profile_data, metadata)
                if item["profile_name"] == target_profile
            )
            return self._success_response(
                ProfileResponse,
                (
                    f"Selected profile '{target_profile}'"
                    if changed
                    else f"Profile '{target_profile}' is already selected"
                ),
                profile_name=target_profile,
                profile=detail,
                changed=changed,
                game_running=game_running or remote_running,
                remote_play_running=remote_running,
                power_source=detect_power_source(),
            )
        except (OSError, IOError, ValueError, TypeError, json.JSONDecodeError) as error:
            self.log.error("Error synchronising current profile: %s", error)
            return self._error_response(
                ProfileResponse,
                str(error),
                profile_name=None,
                profile=None,
                changed=False,
                game_running=None,
            )

    def update_profile_config(
            self, profile_name: str, config: ConfigurationData
    ) -> ConfigurationResponse:
        """Serialize a complete profile replacement with field patches."""
        with self._configuration_write_lock:
            return self._persist_profile_config(profile_name, config)

    def _persist_profile_config(
            self, profile_name: str, config: ConfigurationData,
            profile_data: Optional[ProfileData] = None,
    ) -> ConfigurationResponse:
        """Update configuration for a specific profile

        Args:
            profile_name: Name of the profile to update
            config: Configuration data to apply

        Returns:
            ConfigurationResponse with success status
        """
        try:
            profile_data = profile_data if profile_data is not None else self._get_profile_data()

            if profile_name not in profile_data["profiles"]:
                return self._error_response(ConfigurationResponse,
                                          f"Profile '{profile_name}' does not exist",
                                          config=None)

            # Update the profile's config
            profile_data["profiles"][profile_name] = config

            # Update global config fields if they're in the config
            for field_name in ["dll", "allow_fp16"]:
                if field_name in config:
                    profile_data["global_config"][field_name] = config[field_name]
            profile_settings = self._read_wrapper_profile_settings()
            profile_settings[profile_name] = self._normalize_wrapper_settings(config)
            metadata = self._read_profile_metadata(profile_data)
            self._save_profile_data(profile_data)
            self._write_wrapper_profile_settings(profile_settings, metadata)

            # The wrapper embeds compatibility settings for every saved
            # profile, not only the currently active renderer profile.
            script_result = self.update_mako_script_from_profile_data(profile_data)
            if not script_result["success"]:
                self.log.warning(f"Failed to update launch script: {script_result['error']}")

            field_values = ", ".join(f"{k}={repr(v)}" for k, v in config.items())
            self.log.info(f"Updated profile '{profile_name}' configuration: {field_values}")

            content = self._profile_shader_content(profile_name, metadata)
            display_config = cast(ConfigurationData, dict(config))
            display_config["vkbasalt_shader"] = profile_storage.vkbasalt_shader_selection(
                content, self._normalize_wrapper_settings(display_config)
            )
            return self._success_response(ConfigurationResponse,
                                        f"Profile '{profile_name}' configuration updated successfully",
                                        config=display_config,
                                        custom_shader_effects=profile_storage.custom_shader_effects(content),
                                        vkbasalt_config_path=str(self._vkbasalt_config_path(profile_name, metadata)))

        except Exception as e:
            error_msg = f"Error updating profile configuration: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ConfigurationResponse, str(e), config=None)

    def set_profile_power_modes(self, profile_name: str, enabled: bool) -> ConfigurationResponse:
        """Opt in by cloning current Renderer settings; opt out preserves fallback."""
        with self._configuration_write_lock:
            try:
                if not isinstance(enabled, bool):
                    raise ValueError("enabled must be a boolean")
                data = self._get_profile_data()
                if profile_name not in data["profiles"]:
                    raise ValueError("profile does not exist")
                variants = data.setdefault("power_profiles", {})
                if enabled and profile_name not in variants:
                    config = self._config_for_profile(data, profile_name)
                    settings = cast(ConfigurationPatch, {
                        key: config[key] for key in POWER_PROFILE_FIELDS
                    })
                    variants[profile_name] = {
                        "handheld": settings.copy(),
                        "docked": settings.copy(),
                    }
                elif not enabled:
                    variants.pop(profile_name, None)
                self._save_profile_data(data)
                script_result = self.update_mako_script_from_profile_data(data)
                if not script_result["success"]:
                    raise OSError(script_result["error"] or "could not update launch wrapper")
                return self.get_profile_config(profile_name)
            except (OSError, ValueError, TypeError) as error:
                return self._error_response(ConfigurationResponse, str(error), config=None)

    def reset_profile_config(self, profile_name: str) -> ConfigurationResponse:
        """Restore one profile's settings to the schema defaults.

        The profile keeps its name, metadata and matched processes, and the
        global fields stay shared. The Shaders controls reset through the usual
        merge, so custom shaders stay registered but unticked, and every other
        line of the shader file, shader parameters included, stays. Separate
        power settings are removed, as on a new profile.
        """
        with self._configuration_write_lock:
            try:
                data = self._get_profile_data()
                if profile_name not in data["profiles"]:
                    raise ValueError(f"Profile '{profile_name}' does not exist")
                metadata = self._read_profile_metadata(data)
                current = self._config_for_profile(data, profile_name)
                config = ConfigurationManager.validate_config({
                    **ConfigurationManager.get_defaults(),
                    **{key: current[key] for key in PROFILE_RESET_PRESERVED_FIELDS},
                    # An explicit effect edit, so custom effects are unticked too.
                    "vkbasalt_manage_custom_shaders": True,
                })
                data.get("power_profiles", {}).pop(profile_name, None)
                paths = [self.config_file_path, self.wrapper_profile_settings_path,
                         self.mako_script_path, self.selected_shader_config_path, *(
                             self._vkbasalt_config_path(name, metadata)
                             for name in data["profiles"]
                         )]
                with managed_install_transaction(paths, self.log):
                    result = self._persist_profile_config(profile_name, config, data)
                    if not result["success"]:
                        raise ValueError(result.get("error") or "Unable to reset profile")
                self.log.info(f"Reset profile '{profile_name}' to default settings")
                return self.get_profile_config(profile_name)
            except (OSError, ValueError, TypeError) as error:
                self.log.error("Error resetting profile '%s': %s", profile_name, error)
                return self._error_response(ConfigurationResponse, str(error), config=None)

    def update_profile_config_fields(
            self, profile_name: str, changes: ConfigurationPatch, power_mode: str = ""
    ) -> ConfigurationResponse:
        """Merge validated field changes into the latest saved profile.

        Decky's controls update independently and some writes are deliberately
        deferred. Reading the canonical profile here prevents an older frontend
        snapshot from reverting unrelated fields or writing into another
        profile after the editor selection changes.
        """
        with self._configuration_write_lock:
            return self._update_profile_config_fields(
                profile_name, changes, *([power_mode] if power_mode else [])
            )

    def _update_profile_config_fields(
            self, profile_name: str, changes: ConfigurationPatch, power_mode: str = ""
    ) -> ConfigurationResponse:
        """Execute one profile patch while holding the write lock."""
        try:
            if "vkbasalt_shader" in changes:
                changes = {**changes, "vkbasalt_manage_custom_shaders": True}
            profile_data = self._get_profile_data()
            if profile_name not in profile_data["profiles"]:
                return self._error_response(
                    ConfigurationResponse,
                    f"Profile '{profile_name}' does not exist",
                    config=None,
                )

            unknown_fields = sorted(
                set(changes) - set(ConfigurationManager.get_field_names())
            )
            if unknown_fields:
                return self._error_response(
                    ConfigurationResponse,
                    "Unknown configuration fields: " + ", ".join(unknown_fields),
                    config=None,
                )

            variants = profile_data.get("power_profiles", {}).get(profile_name)
            mode = power_mode or detect_power_source() or "shared"
            if mode not in (*POWER_MODES, "shared"):
                raise ValueError("unsupported power profile mode")
            if power_mode in POWER_MODES and not variants:
                raise ValueError("separate power settings are no longer enabled")
            current_config = self._config_for_profile(profile_data, profile_name)
            current_config["vkbasalt_shader"] = profile_storage.vkbasalt_shader_selection(
                self._profile_shader_content(profile_name, self._read_profile_metadata(profile_data)),
                self._normalize_wrapper_settings(current_config),
            )
            if variants and mode in POWER_MODES:
                current_config.update(variants[mode])
            merged_config = ConfigurationManager.validate_config({
                **current_config,
                **changes,
            })
            if variants and mode in POWER_MODES:
                variants[mode] = cast(ConfigurationPatch, {
                    key: merged_config[key] for key in POWER_PROFILE_FIELDS
                })
                shared = self._config_for_profile(profile_data, profile_name)
                shared["vkbasalt_shader"] = current_config["vkbasalt_shader"]
                shared.update({
                    key: value for key, value in changes.items()
                    if key not in POWER_PROFILE_FIELDS
                })
                # Keep the common fallback intact; the Renderer resolves power at runtime.
                result = self._persist_profile_config(
                    profile_name, ConfigurationManager.validate_config(shared), profile_data
                )
                if result["success"] and result["config"] is not None:
                    merged_config["vkbasalt_shader"] = result["config"]["vkbasalt_shader"]
                result["config"] = merged_config if result["success"] else None
                return result
            return self._persist_profile_config(profile_name, merged_config)
        except (OSError, IOError, ValueError, TypeError) as error:
            self.log.error(
                "Error updating profile '%s' fields: %s",
                profile_name,
                error,
            )
            return self._error_response(
                ConfigurationResponse,
                str(error),
                config=None,
            )

    def update_mako_script_from_profile_data(self, profile_data: ProfileData) -> ConfigurationResponse:
        """Update the isolated per-game launch script from profile data

        Args:
            profile_data: Profile data to apply to the script

        Returns:
            ConfigurationResponse indicating success or failure
        """
        try:
            script_content = self._generate_script_content_for_profile(profile_data)

            # Write the script file
            script_changed = write_managed_text_atomically(
                self.mako_script_path,
                script_content,
                0o755,
                self.log,
            )

            if script_changed:
                self.log.info(f"Updated MAKO launch script at {self.mako_script_path} for profile '{profile_data['current_profile']}'")

            # Get current profile config for response
            current_config = self._config_for_profile(
                profile_data, profile_data["current_profile"]
            )

            return self._success_response(ConfigurationResponse,
                                        "Launch script updated successfully",
                                        config=current_config)

        except Exception as e:
            error_msg = f"Error updating launch script: {str(e)}"
            self.log.error(error_msg)
            return self._error_response(ConfigurationResponse, str(e), config=None)

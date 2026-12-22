"""Tests for installing the matching 64-bit and 32-bit Vulkan layers."""

import io
import hashlib
import json
import os
import subprocess
from pathlib import Path
import re
import sys
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch


class _Logger:
    def __getattr__(self, _name):
        return lambda *_args, **_kwargs: None


sys.modules.setdefault("decky", SimpleNamespace(logger=_Logger()))

from py_modules.mako_plugin.constants import (  # noqa: E402
    ACTIVE_RENDERER_OWNER_DECKY,
    ACTIVE_RENDERER_OWNER_STANDALONE,
    ACTIVE_RENDERER_STATE_SCHEMA_VERSION,
    MAKO_LAYER_DISABLE_ENV,
    MAKO_LAYER_ENABLE_ENV,
    MAKO_LAYER_BUILD_MARKER,
    MAKO_PROFILE_FALLBACK_MARKER,
    MAKO_LAYER_NAME,
    SPATIAL_SCALING_LAYER_BUILD_MARKER,
    SPATIAL_SCALING_LAYER_DISABLE_ENV,
    SPATIAL_SCALING_LAYER_ENABLE_ENV,
    SPATIAL_SCALING_LAYER_NAME,
    SPATIAL_SCALING_JSON32_FILENAME,
    SPATIAL_SCALING_JSON_FILENAME,
    SPATIAL_SCALING_LIB_FILENAME,
    GAMESCOPE_WSI_DISABLE_ENV,
    GAMESCOPE_WSI_ENABLE_ENV,
    GAMESCOPE_WSI_LAYER_NAME_64,
    GAMESCOPE_WSI_MANIFEST_FILENAME_64,
    MANGOHUD_LAYER_NAME_64,
    MANGOHUD_MANIFEST_FILENAME_64,
    MANGOHUD_LAYER_NAME_32,
    MANGOHUD_MANIFEST_FILENAME_32,
    VKBASALT_LAYER_NAME_64,
    VKBASALT_MANIFEST_FILENAME_64,
    VKBASALT_LAYER_NAME_32,
    VKBASALT_MANIFEST_FILENAME_32,
    VKBASALT_LIB_FILENAME,
    VKBASALT_SHADER_ASSET_FILENAMES,
    VKBASALT_LAYER_DISABLE_ENV,
    VKBASALT_LAYER_ENABLE_ENV,
    JSON32_FILENAME,
    JSON_FILENAME,
    LIB_FILENAME,
    VRR_LEASE_FILENAME,
)
from py_modules.mako_plugin.config_schema import (  # noqa: E402
    ConfigurationManager,
    DEFAULT_PROFILE_NAME,
)
from py_modules.mako_plugin.installation import InstallationService  # noqa: E402
from py_modules.mako_plugin import base_service as base_service_module
from py_modules.mako_plugin import installation as installation_module  # noqa: E402
from py_modules.mako_plugin import managed_files as managed_files_module  # noqa: E402
from py_modules.mako_plugin import host_environment as host_environment_module  # noqa: E402
from py_modules.mako_plugin.development_renderer import (  # noqa: E402
    RECEIPT_PATH, record_development_files,
)
from py_modules.mako_plugin.remote_play_core import RemotePlayOverride  # noqa: E402
from py_modules.mako_plugin.remote_play_launch import SDR_HELPER_MARKER  # noqa: E402


class DualArchInstallationTests(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.root = Path(self.temp_dir.name)
        self.service = InstallationService(logger=_Logger())
        self.service.lib_file = self.root / "lib" / LIB_FILENAME
        self.service.lib32_file = self.root / "lib32" / LIB_FILENAME
        self.service.spatial_scaling_lib_file = (
            self.root / "lib" / SPATIAL_SCALING_LIB_FILENAME
        )
        self.service.spatial_scaling_lib32_file = (
            self.root / "lib32" / SPATIAL_SCALING_LIB_FILENAME
        )
        self.service.local_lib_dir = self.service.lib_file.parent
        self.service.local_lib32_dir = self.service.lib32_file.parent
        manifest_dir = self.root / "share/vulkan/implicit_layer.d"
        self.service.local_share_dir = manifest_dir
        self.service.json_file = manifest_dir / JSON_FILENAME
        self.service.json32_file = manifest_dir / JSON32_FILENAME
        scaling_manifest_dir = self.root / "share/vulkan/spatial_scaling.d"
        self.service.spatial_scaling_layer_dir = scaling_manifest_dir
        self.service.spatial_scaling_json_file = (
            scaling_manifest_dir / SPATIAL_SCALING_JSON_FILENAME
        )
        self.service.spatial_scaling_json32_file = (
            scaling_manifest_dir / SPATIAL_SCALING_JSON32_FILENAME
        )
        self.service.gamescope_wsi_compatibility_dir = (
            self.root / "share/vulkan/gamescope_wsi_compatibility.d"
        )
        self.service.gamescope_wsi_compatibility_manifest = (
            self.service.gamescope_wsi_compatibility_dir /
            GAMESCOPE_WSI_MANIFEST_FILENAME_64
        )
        self.service.gamescope_wsi_compatibility_library = (
            self.service.gamescope_wsi_compatibility_dir /
            "libVkLayer_FROG_gamescope_wsi_x86_64.so"
        )
        self.service.mangohud_layer_dir = (
            self.root / "share/vulkan/mangohud.d"
        )
        self.service.vkbasalt_layer_dir = (
            self.root / "share/vulkan/vkbasalt.d"
        )
        self.service.mangohud_manifest = (
            self.service.mangohud_layer_dir /
            MANGOHUD_MANIFEST_FILENAME_64
        )
        self.service.mangohud_manifest32 = (
            self.service.mangohud_layer_dir /
            MANGOHUD_MANIFEST_FILENAME_32
        )
        self.service.vkbasalt_manifest = (
            self.service.vkbasalt_layer_dir /
            VKBASALT_MANIFEST_FILENAME_64
        )
        self.service.vkbasalt_manifest32 = (
            self.service.vkbasalt_layer_dir /
            VKBASALT_MANIFEST_FILENAME_32
        )
        self.service.vkbasalt_lib_file = (
            self.root / "lib/vkbasalt" / VKBASALT_LIB_FILENAME
        )
        self.service.vkbasalt_lib32_file = (
            self.root / "lib32/vkbasalt" / VKBASALT_LIB_FILENAME
        )
        self.service.vkbasalt_lib_dir = self.service.vkbasalt_lib_file.parent
        self.service.vkbasalt_lib32_dir = (
            self.service.vkbasalt_lib32_file.parent
        )
        self.service.renderer_vkbasalt_shader_dir = (
            self.root / "share/mako-render/vkbasalt-shaders"
        )
        registered_dir = self.root / "registered/vulkan/implicit_layer.d"
        self.service.user_vulkan_layer_dir = registered_dir
        self.service.registered_json_file = registered_dir / JSON_FILENAME
        self.service.registered_json32_file = registered_dir / JSON32_FILENAME
        self.service.registered_spatial_scaling_json_file = (
            registered_dir / SPATIAL_SCALING_JSON_FILENAME
        )
        self.service.registered_spatial_scaling_json32_file = (
            registered_dir / SPATIAL_SCALING_JSON32_FILENAME
        )
        self.service.cli_file = self.root / "bin/mako-cli"
        self.service.vrr_lease_file = self.root / "bin/mako-vrr-lease"
        self.service.remote_play_sdr_file = self.root / 'share/mako-render/mako_remote_play/libmako-remote-play-sdr.so'
        self.service.mako_launch_script_path = self.root / "bin/mako-run"
        self.service.diagnostics_script_path = self.root / "bin/mako-diagnostics"
        self.service.engine_state_file = self.root / "installed-engine.json"
        self.service.active_renderer_state_file = (
            self.root / "active-renderer.json"
        )
        self.service.standalone_install_prefix = self.root / "standalone"
        self.service.standalone_vrr_lease_file = (
            self.service.standalone_install_prefix / "bin" / VRR_LEASE_FILENAME
        )
        self.service.standalone_lib_file = (
            self.service.standalone_install_prefix / "lib" / LIB_FILENAME
        )
        self.service.standalone_lib32_file = (
            self.service.standalone_install_prefix / "lib32" / LIB_FILENAME
        )
        self.service.standalone_spatial_scaling_lib_file = (
            self.service.standalone_install_prefix
            / "lib"
            / SPATIAL_SCALING_LIB_FILENAME
        )
        self.service.standalone_spatial_scaling_lib32_file = (
            self.service.standalone_install_prefix
            / "lib32"
            / SPATIAL_SCALING_LIB_FILENAME
        )
        self.service.standalone_vkbasalt_lib_file = (
            self.service.standalone_install_prefix / "lib/vkbasalt" /
            VKBASALT_LIB_FILENAME
        )
        self.service.standalone_vkbasalt_lib32_file = (
            self.service.standalone_install_prefix / "lib32/vkbasalt" /
            VKBASALT_LIB_FILENAME
        )
        self.service.standalone_installer_state_file = (
            self.service.standalone_install_prefix
            / "share/mako-render/installer/installed-files.sha256"
        )
        self.service.config_dir = self.root / "config"
        self.service.config_file_path = self.service.config_dir / "conf.toml"
        self.service.wrapper_profile_settings_path = self.service.config_dir / "wrapper-profiles.json"
        self.service.profile_metadata_path = self.service.config_dir / "profile-metadata.json"

    def tearDown(self):
        self.temp_dir.cleanup()

    def test_native_cleanup_lists_match_across_installers(self):
        service = InstallationService(logger=_Logger())
        inventory = service._renderer_file_inventory()
        raw_paths = [
            *inventory.required_archive.values(),
            *inventory.optional_32bit_archive.values(),
            *inventory.optional_archive.values(),
            *inventory.generated,
        ]
        self.assertEqual(len(raw_paths), len(set(raw_paths)))
        managed = [
            str(path.relative_to(service.user_home))
            for path in inventory.managed_paths()
        ]
        script = (
            Path(__file__).resolve().parents[2]
            / "engine/scripts/mako-installer"
        ).read_text(encoding="utf-8")
        match = re.search(
            r"decky_renderer_relative_paths=\(\n(.*?)\n\)", script, re.S,
        )
        self.assertIsNotNone(match)
        standalone = re.findall(r'^\s*"([^"]+)"', match.group(1), re.M)
        self.assertEqual(len(standalone), len(set(standalone)))
        self.assertEqual(set(managed), set(standalone))

    @staticmethod
    def _manifest(arch: str, *, spatial_scaling: bool = False) -> bytes:
        return json.dumps({
            "file_format_version": "1.2.1",
            "layer": {
                "name": (
                    SPATIAL_SCALING_LAYER_NAME if spatial_scaling
                    else "VK_LAYER_MAKO_frame_generation"
                ),
                "library_path": f"original-{arch}",
                "library_arch": arch,
            },
        }).encode("utf-8")

    def _archive(self, include_32bit: bool = True, include_mako_fg: bool = False, include_sdr_helper: bool = False, include_shader_tool: bool = False, include_uninstaller: bool = False) -> Path:
        archive_path = self.root / "engine.tar.xz"
        members = {
            "bin/mako-vrr-lease": b"#!/usr/bin/env python3\n",
            f"lib/{LIB_FILENAME}": (
                b"ELF64" + MAKO_LAYER_BUILD_MARKER + MAKO_PROFILE_FALLBACK_MARKER
            ),
            f"share/vulkan/implicit_layer.d/{JSON_FILENAME}": self._manifest("64"),
            f"lib/{SPATIAL_SCALING_LIB_FILENAME}": (
                b"ELF64" + SPATIAL_SCALING_LAYER_BUILD_MARKER
                + MAKO_PROFILE_FALLBACK_MARKER
            ),
            f"share/vulkan/implicit_layer.d/{SPATIAL_SCALING_JSON_FILENAME}": (
                self._manifest("64", spatial_scaling=True)
            ),
            f"lib/vkbasalt/{VKBASALT_LIB_FILENAME}": (
                b"ELF64 vkBasalt_GetInstanceProcAddr "
                b"vkBasalt_GetDeviceProcAddr"
            ),
            f"share/mako-render/vulkan/vkbasalt.d/{VKBASALT_MANIFEST_FILENAME_64}": (
                json.dumps({
                    "file_format_version": "1.2.1",
                    "layer": {
                        "name": VKBASALT_LAYER_NAME_64,
                        "library_path": "original-64",
                        "library_arch": "64",
                        "enable_environment": {
                            VKBASALT_LAYER_ENABLE_ENV: "1"
                        },
                        "disable_environment": {
                            VKBASALT_LAYER_DISABLE_ENV: "1"
                        },
                    },
                }).encode("utf-8")
            ),
        }
        members.update({
            f"share/mako-render/vkbasalt-shaders/{filename}": (
                f"shader:{filename}".encode("utf-8")
            )
            for filename in VKBASALT_SHADER_ASSET_FILENAMES
        })
        if include_32bit:
            members.update({
                f"lib32/{LIB_FILENAME}": (
                    b"ELF32" + MAKO_LAYER_BUILD_MARKER
                    + MAKO_PROFILE_FALLBACK_MARKER
                ),
                f"share/vulkan/implicit_layer.d/{JSON32_FILENAME}": self._manifest("32"),
                f"lib32/{SPATIAL_SCALING_LIB_FILENAME}": (
                    b"ELF32" + SPATIAL_SCALING_LAYER_BUILD_MARKER
                    + MAKO_PROFILE_FALLBACK_MARKER
                ),
                f"share/vulkan/implicit_layer.d/{SPATIAL_SCALING_JSON32_FILENAME}": (
                    self._manifest("32", spatial_scaling=True)
                ),
                f"lib32/vkbasalt/{VKBASALT_LIB_FILENAME}": (
                    b"ELF32 vkBasalt_GetInstanceProcAddr "
                    b"vkBasalt_GetDeviceProcAddr"
                ),
                f"share/mako-render/vulkan/vkbasalt.d/{VKBASALT_MANIFEST_FILENAME_32}": (
                    json.dumps({
                        "file_format_version": "1.2.1",
                        "layer": {
                            "name": VKBASALT_LAYER_NAME_32,
                            "library_path": "original-32",
                            "library_arch": "32",
                            "enable_environment": {
                                VKBASALT_LAYER_ENABLE_ENV: "1"
                            },
                            "disable_environment": {
                                VKBASALT_LAYER_DISABLE_ENV: "1"
                            },
                        },
                    }).encode("utf-8")
                ),
            })

        if include_mako_fg:
            members["lib/mako-fg/mako-fg-host"] = b"packaged MAKO FG program"
            members["lib/mako-fg/version.json"] = b"{}"
            for name in ("weights.bin", "ops.spv", "transport.spv", "mixture.spv"):
                members[f"lib/mako-fg/model/{name}"] = b"packaged " + name.encode()
        if include_shader_tool:
            members["bin/mako-shader-tool"] = b"packaged shader helper"
        if include_sdr_helper:
            members['share/mako-render/mako_remote_play/libmako-remote-play-sdr.so'] = b'packaged SDR helper'
        if include_uninstaller:
            root = Path(__file__).resolve().parents[2]
            members["bin/mako-installer"] = (root / "engine/scripts/mako-installer").read_bytes()
            members["bin/mako-remote-play"] = (root / "engine/scripts/mako-remote-play").read_bytes()
            for name in ("__init__.py", "remote_play_core.py", "remote_play_launch.py", "managed_files.py"):
                members[f"share/mako-render/mako_remote_play/{name}"] = (root / "engine/scripts/mako_remote_play" / name).read_bytes()
            members["share/applications/io.github.eugeniosegala.mako.uninstaller.desktop"] = b'[Desktop Entry]\nExec=mako-installer --uninstall\n'
        with tarfile.open(archive_path, "w:xz") as archive:
            for name, content in members.items():
                info = tarfile.TarInfo(name)
                info.size = len(content)
                archive.addfile(info, io.BytesIO(content))
        return archive_path

    def _touch_minimal_64bit_installation(self) -> None:
        for path in (
            self.service.lib_file,
            self.service.json_file,
            self.service.spatial_scaling_lib_file,
            self.service.spatial_scaling_json_file,
            self.service.registered_json_file,
            self.service.vkbasalt_lib_file,
            self.service.vkbasalt_manifest,
            self.service.vrr_lease_file,
            *(self.service.renderer_vkbasalt_shader_dir / filename
              for filename in VKBASALT_SHADER_ASSET_FILENAMES),
            self.service.mako_launch_script_path,
        ):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        self.service.json_file.write_text(
            json.dumps({
                "layer": {
                    "library_path": str(self.service.lib_file),
                },
            }),
            encoding="utf-8",
        )

    def _touch_minimal_standalone_64bit_installation(self) -> None:
        for path in (
            self.service.standalone_lib_file,
            self.service.standalone_vrr_lease_file,
            self.service.json_file,
            self.service.standalone_spatial_scaling_lib_file,
            self.service.spatial_scaling_json_file,
            self.service.registered_json_file,
            self.service.standalone_vkbasalt_lib_file,
            self.service.vkbasalt_manifest,
            *(self.service.renderer_vkbasalt_shader_dir / filename
              for filename in VKBASALT_SHADER_ASSET_FILENAMES),
            self.service.mako_launch_script_path,
        ):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        self.service.json_file.write_text(
            json.dumps({
                "layer": {
                    "library_path": str(self.service.standalone_lib_file),
                },
            }),
            encoding="utf-8",
        )

    def test_decky_payload_check_uses_required_archive_inventory(self):
        self._touch_minimal_64bit_installation()
        self.assertTrue(self.service._native_payload_exists(
            ACTIVE_RENDERER_OWNER_DECKY, False,
        ))
        self.service.vrr_lease_file.unlink()
        self.assertFalse(self.service._native_payload_exists(
            ACTIVE_RENDERER_OWNER_DECKY, False,
        ))

    def test_standalone_payload_check_requires_vrr_helper(self):
        self._touch_minimal_standalone_64bit_installation()
        self.assertTrue(self.service._native_payload_exists(
            ACTIVE_RENDERER_OWNER_STANDALONE, False,
        ))
        self.service.standalone_vrr_lease_file.unlink()
        self.assertFalse(self.service._native_payload_exists(
            ACTIVE_RENDERER_OWNER_STANDALONE, False,
        ))

    def test_shader_tool_install_downgrade_and_rollback(self):
        from py_modules.mako_plugin.managed_files import managed_install_transaction
        helper = self.service.cli_file.with_name("mako-shader-tool")
        self.service._extract_and_install_files(self._archive(include_shader_tool=True))
        self.assertEqual(helper.read_bytes(), b"packaged shader helper")
        self.assertEqual(helper.stat().st_mode & 0o777, 0o755)
        with self.assertRaisesRegex(OSError, "late failure"):
            with managed_install_transaction(self.service._decky_renderer_files(), _Logger()):
                self.service._extract_and_install_files(self._archive())
                self.assertFalse(helper.exists())
                raise OSError("late failure")
        self.assertEqual(helper.read_bytes(), b"packaged shader helper")
        self.service._extract_and_install_files(self._archive())
        self.assertFalse(helper.exists())

    def test_sdr_helper_extraction_rollback_and_cleanup(self):
        from py_modules.mako_plugin.managed_files import managed_install_transaction
        helper = self.service.remote_play_sdr_file
        self.service._extract_and_install_files(self._archive(include_sdr_helper=True))
        self.assertEqual(b'packaged SDR helper', helper.read_bytes())
        self.assertEqual(0o644, helper.stat().st_mode & 0o777)
        helper.write_bytes(b'previous helper')
        with self.assertRaisesRegex(OSError, 'late failure'):
            with managed_install_transaction(self.service._decky_renderer_files(), _Logger()):
                self.service._extract_and_install_files(self._archive(include_sdr_helper=True))
                raise OSError('late failure')
        self.assertEqual(b'previous helper', helper.read_bytes())
        result = self.service.uninstall()
        self.assertTrue(result['success'], result)
        self.assertFalse(helper.exists())

    def test_installs_and_rewrites_both_layer_architectures(self):
        self.service._extract_and_install_files(self._archive())
        self.service._register_layer_manifests()

        self.assertTrue(self.service.lib_file.read_bytes().startswith(b"ELF64"))
        self.assertTrue(self.service.lib32_file.read_bytes().startswith(b"ELF32"))
        self.assertTrue(
            self.service.spatial_scaling_lib_file.read_bytes().startswith(b"ELF64")
        )
        self.assertTrue(
            self.service.spatial_scaling_lib32_file.read_bytes().startswith(b"ELF32")
        )
        manifest64 = json.loads(self.service.json_file.read_text(encoding="utf-8"))
        manifest32 = json.loads(self.service.json32_file.read_text(encoding="utf-8"))
        self.assertEqual(manifest64["layer"]["library_arch"], "64")
        self.assertEqual(manifest64["layer"]["library_path"], "../../lib/libmako-render.so")
        self.assertEqual(manifest32["layer"]["library_arch"], "32")
        self.assertEqual(manifest32["layer"]["library_path"], "../../lib32/libmako-render.so")
        for manifest in (manifest64, manifest32):
            self.assertEqual(manifest["layer"]["name"], MAKO_LAYER_NAME)
            self.assertEqual(
                manifest["layer"]["enable_environment"],
                {MAKO_LAYER_ENABLE_ENV: "1"},
            )
            self.assertEqual(
                manifest["layer"]["disable_environment"],
                {MAKO_LAYER_DISABLE_ENV: "1"},
            )

        scaling_manifest64 = json.loads(
            self.service.spatial_scaling_json_file.read_text(encoding="utf-8")
        )
        scaling_manifest32 = json.loads(
            self.service.spatial_scaling_json32_file.read_text(encoding="utf-8")
        )
        self.assertEqual(
            scaling_manifest64["layer"]["library_path"],
            "../../lib/libmako-render-scaling.so",
        )
        self.assertEqual(
            scaling_manifest32["layer"]["library_path"],
            "../../lib32/libmako-render-scaling.so",
        )
        for manifest in (scaling_manifest64, scaling_manifest32):
            self.assertEqual(
                manifest["layer"]["name"], SPATIAL_SCALING_LAYER_NAME
            )
            self.assertEqual(
                manifest["layer"]["enable_environment"],
                {SPATIAL_SCALING_LAYER_ENABLE_ENV: "1"},
            )
            self.assertEqual(
                manifest["layer"]["disable_environment"],
                {SPATIAL_SCALING_LAYER_DISABLE_ENV: "1"},
            )

        vkbasalt_manifest64 = json.loads(
            self.service.vkbasalt_manifest.read_text(encoding="utf-8")
        )
        vkbasalt_manifest32 = json.loads(
            self.service.vkbasalt_manifest32.read_text(encoding="utf-8")
        )
        self.assertTrue(
            self.service.vkbasalt_lib_file.read_bytes().startswith(b"ELF64")
        )
        self.assertTrue(
            self.service.vkbasalt_lib32_file.read_bytes().startswith(b"ELF32")
        )
        self.assertEqual(
            vkbasalt_manifest64["layer"]["library_path"],
            "../../lib/vkbasalt/libvkbasalt.so",
        )
        self.assertEqual(
            vkbasalt_manifest32["layer"]["library_path"],
            "../../lib32/vkbasalt/libvkbasalt.so",
        )
        for manifest in (vkbasalt_manifest64, vkbasalt_manifest32):
            self.assertEqual(
                manifest["layer"]["name"], VKBASALT_LAYER_NAME_64
            )
            self.assertEqual(
                manifest["layer"]["enable_environment"],
                {VKBASALT_LAYER_ENABLE_ENV: "1"},
            )
            self.assertEqual(
                manifest["layer"]["disable_environment"],
                {VKBASALT_LAYER_DISABLE_ENV: "1"},
            )
        for filename in VKBASALT_SHADER_ASSET_FILENAMES:
            self.assertEqual(
                (self.service.renderer_vkbasalt_shader_dir / filename)
                .read_bytes(),
                f"shader:{filename}".encode("utf-8"),
            )

        registered64 = json.loads(
            self.service.registered_json_file.read_text(encoding="utf-8")
        )
        registered32 = json.loads(
            self.service.registered_json32_file.read_text(encoding="utf-8")
        )
        self.assertEqual(
            registered64["layer"]["library_path"], str(self.service.lib_file)
        )
        self.assertEqual(
            registered32["layer"]["library_path"], str(self.service.lib32_file)
        )

    def test_installs_only_a_valid_64_bit_gamescope_wsi_manifest(self):
        self.service.lib_file.parent.mkdir(parents=True)
        self.service.lib_file.write_bytes(b"installed")
        system_dir = self.root / "system-implicit"
        system_dir.mkdir()
        library = self.root / "libVkLayer_FROG_gamescope_wsi_x86_64.so"
        library.write_bytes(b"wsi")
        source = system_dir / GAMESCOPE_WSI_MANIFEST_FILENAME_64
        source.write_text(json.dumps({
            "file_format_version": "1.0.0",
            "layer": {
                "name": GAMESCOPE_WSI_LAYER_NAME_64,
                "type": "GLOBAL",
                "library_path": str(library),
                "enable_environment": {GAMESCOPE_WSI_ENABLE_ENV: "1"},
                "disable_environment": {GAMESCOPE_WSI_DISABLE_ENV: "1"},
            },
        }), encoding="utf-8")

        with patch.object(
            installation_module,
            "HOST_SYSTEM_IMPLICIT_LAYER_DIR",
            system_dir,
        ):
            self.assertTrue(
                self.service.migrate_gamescope_wsi_compatibility_manifest_if_needed()
            )
            self.assertFalse(
                self.service.migrate_gamescope_wsi_compatibility_manifest_if_needed()
            )

        installed = json.loads(
            self.service.gamescope_wsi_compatibility_manifest.read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(
            installed["layer"]["name"],
            GAMESCOPE_WSI_LAYER_NAME_64,
        )
        self.assertEqual(
            installed["layer"]["library_path"],
            str(self.service.gamescope_wsi_compatibility_library),
        )
        self.assertEqual(
            self.service.gamescope_wsi_compatibility_library.read_bytes(),
            b"wsi",
        )

    def test_invalid_gamescope_wsi_manifest_fails_closed(self):
        self.service.lib_file.parent.mkdir(parents=True)
        self.service.lib_file.write_bytes(b"installed")
        system_dir = self.root / "system-implicit"
        system_dir.mkdir()
        source = system_dir / GAMESCOPE_WSI_MANIFEST_FILENAME_64
        source.write_text('{"layer":{"name":"unexpected"}}', encoding="utf-8")
        destination = self.service.gamescope_wsi_compatibility_manifest
        destination.parent.mkdir(parents=True)
        destination.write_text("stale", encoding="utf-8")
        self.service.gamescope_wsi_compatibility_library.write_bytes(b"stale")

        with patch.object(
            installation_module,
            "HOST_SYSTEM_IMPLICIT_LAYER_DIR",
            system_dir,
        ):
            self.assertFalse(
                self.service.migrate_gamescope_wsi_compatibility_manifest_if_needed()
            )

        self.assertFalse(destination.exists())
        self.assertFalse(
            self.service.gamescope_wsi_compatibility_library.exists()
        )

    def test_gamescope_wsi_startup_migration_skips_uninstalled_renderer(self):
        system_dir = self.root / "system-implicit"
        system_dir.mkdir()
        source = system_dir / GAMESCOPE_WSI_MANIFEST_FILENAME_64
        source.write_text("{}", encoding="utf-8")

        with patch.object(
            installation_module,
            "HOST_SYSTEM_IMPLICIT_LAYER_DIR",
            system_dir,
        ):
            self.assertFalse(
                self.service.migrate_gamescope_wsi_compatibility_manifest_if_needed()
            )

        self.assertFalse(self.service.gamescope_wsi_compatibility_manifest.exists())

    def test_stages_only_mangohud_and_preserves_bundled_vkbasalt(self):
        self.service.lib_file.parent.mkdir(parents=True)
        self.service.lib_file.write_bytes(b"installed")
        system_dir = self.root / "system-postprocess"
        system_dir.mkdir()
        mangohud_library = self.root / "libMangoHud.so"
        mangohud_library.write_bytes(b"mangohud")
        mangohud_library32 = self.root / "libMangoHud32.so"
        mangohud_library32.write_bytes(b"mangohud32")
        (system_dir / MANGOHUD_MANIFEST_FILENAME_64).write_text(
            json.dumps({
                "file_format_version": "1.0.0",
                "layer": {
                    "name": MANGOHUD_LAYER_NAME_64,
                    "type": "GLOBAL",
                    "library_path": str(mangohud_library),
                    "enable_environment": {"MANGOHUD": "1"},
                    "disable_environment": {"DISABLE_MANGOHUD": "1"},
                },
            }),
            encoding="utf-8",
        )
        (system_dir / MANGOHUD_MANIFEST_FILENAME_32).write_text(
            json.dumps({
                "file_format_version": "1.0.0",
                "layer": {
                    "name": MANGOHUD_LAYER_NAME_32,
                    "type": "GLOBAL",
                    "library_path": str(mangohud_library32),
                    "enable_environment": {"MANGOHUD": "1"},
                    "disable_environment": {"DISABLE_MANGOHUD": "1"},
                },
            }),
            encoding="utf-8",
        )
        host_vkbasalt_manifest = system_dir / VKBASALT_MANIFEST_FILENAME_64
        host_vkbasalt_manifest.write_text(
            json.dumps({
                "file_format_version": "1.0.0",
                "layer": {
                    "name": VKBASALT_LAYER_NAME_64,
                    "type": "GLOBAL",
                    "library_path": "libvkbasalt.so",
                    "enable_environment": {"ENABLE_VKBASALT": "1"},
                    "disable_environment": {"DISABLE_VKBASALT": "1"},
                },
            }),
            encoding="utf-8",
        )
        (system_dir / VKBASALT_MANIFEST_FILENAME_32).write_text(
            json.dumps({
                "file_format_version": "1.0.0",
                "layer": {
                    "name": VKBASALT_LAYER_NAME_32,
                    "type": "GLOBAL",
                    "library_path": "libvkbasalt32.so",
                    "library_arch": "32",
                    "enable_environment": {"ENABLE_VKBASALT": "1"},
                    "disable_environment": {"DISABLE_VKBASALT": "1"},
                },
            }),
            encoding="utf-8",
        )
        (system_dir / "unrelated-capture.json").write_text(
            '{"layer":{"name":"VK_LAYER_unrelated"}}',
            encoding="utf-8",
        )
        self.service.vkbasalt_lib_file.parent.mkdir(parents=True)
        self.service.vkbasalt_lib_file.write_bytes(b"bundled")
        self.service.vkbasalt_lib32_file.parent.mkdir(parents=True)
        self.service.vkbasalt_lib32_file.write_bytes(b"bundled32")
        self.service.vkbasalt_manifest.parent.mkdir(parents=True)
        bundled_vkbasalt = '{"layer":{"name":"bundled"}}\n'
        self.service.vkbasalt_manifest.write_text(
            bundled_vkbasalt, encoding="utf-8"
        )
        self.service.vkbasalt_manifest32.write_text(
            bundled_vkbasalt, encoding="utf-8"
        )

        with patch.object(
            installation_module,
            "HOST_SYSTEM_IMPLICIT_LAYER_DIR",
            system_dir,
        ):
            self.assertTrue(
                self.service.refresh_guarded_postprocess_manifests_if_needed()
            )
            self.assertFalse(
                self.service.refresh_guarded_postprocess_manifests_if_needed()
            )

        mangohud64 = json.loads(self.service.mangohud_manifest.read_text(
            encoding="utf-8"
        ))["layer"]
        self.assertEqual(mangohud64["name"], MANGOHUD_LAYER_NAME_64)
        self.assertEqual(mangohud64["library_arch"], "64")
        self.assertEqual(
            self.service.vkbasalt_manifest.read_text(encoding="utf-8"),
            bundled_vkbasalt,
        )
        self.assertEqual(
            json.loads(self.service.mangohud_manifest32.read_text(
                encoding="utf-8"
            ))["layer"]["name"],
            MANGOHUD_LAYER_NAME_32,
        )
        self.assertEqual(
            self.service.vkbasalt_manifest32.read_text(encoding="utf-8"),
            bundled_vkbasalt,
        )
        self.assertEqual(
            set(self.service.mangohud_layer_dir.iterdir()),
            {
                self.service.mangohud_manifest,
                self.service.mangohud_manifest32,
            },
        )
        self.assertEqual(
            set(self.service.vkbasalt_layer_dir.iterdir()),
            {
                self.service.vkbasalt_manifest,
                self.service.vkbasalt_manifest32,
            },
        )
        self.assertTrue(host_vkbasalt_manifest.exists())

    def test_invalid_postprocess_manifest_removes_stale_staged_copy(self):
        self.service.lib_file.parent.mkdir(parents=True)
        self.service.lib_file.write_bytes(b"installed")
        system_dir = self.root / "invalid-postprocess"
        system_dir.mkdir()
        (system_dir / MANGOHUD_MANIFEST_FILENAME_64).write_text(
            '{"layer":{"name":"VK_LAYER_unrelated"}}',
            encoding="utf-8",
        )
        self.service.mangohud_manifest.parent.mkdir(parents=True)
        self.service.mangohud_manifest.write_text("stale", encoding="utf-8")

        with patch.object(
            installation_module,
            "HOST_SYSTEM_IMPLICIT_LAYER_DIR",
            system_dir,
        ):
            self.assertTrue(
                self.service.refresh_guarded_postprocess_manifests_if_needed()
            )

        self.assertFalse(self.service.mangohud_manifest.exists())

    def test_refresh_uses_standalone_vkbasalt_libraries_for_both_architectures(self):
        self._touch_minimal_standalone_64bit_installation()
        service = self.service
        service.standalone_vkbasalt_lib32_file.parent.mkdir(parents=True, exist_ok=True)
        service.standalone_vkbasalt_lib32_file.touch()
        service.vkbasalt_manifest32.touch()

        with patch.object(service, "_stage_guarded_host_manifest", return_value=False):
            self.assertFalse(service.refresh_guarded_postprocess_manifests_if_needed())
            self.assertTrue(service.vkbasalt_manifest.is_file())
            self.assertTrue(service.vkbasalt_manifest32.is_file())

            service.standalone_vkbasalt_lib32_file.unlink()
            service.vkbasalt_lib32_file.parent.mkdir(parents=True, exist_ok=True)
            service.vkbasalt_lib32_file.touch()
            self.assertTrue(service.refresh_guarded_postprocess_manifests_if_needed())
            self.assertTrue(service.vkbasalt_manifest.is_file())
            self.assertFalse(service.vkbasalt_manifest32.exists())
            self.assertFalse(service.refresh_guarded_postprocess_manifests_if_needed())

    def test_unresolved_owner_preserves_possible_standalone_manifest(self):
        self._touch_minimal_standalone_64bit_installation()
        service = self.service
        service.lib_file.parent.mkdir(parents=True, exist_ok=True)
        service.lib_file.touch()
        service.json_file.write_text("{", encoding="utf-8")
        with patch.object(service, "_stage_guarded_host_manifest", return_value=False):
            self.assertFalse(service.refresh_guarded_postprocess_manifests_if_needed())
        self.assertTrue(service.vkbasalt_manifest.is_file())

    def test_bundled_vkbasalt_manifest_without_library_is_removed(self):
        self.service.lib_file.parent.mkdir(parents=True)
        self.service.lib_file.write_bytes(b"installed")
        self.service.vkbasalt_manifest.parent.mkdir(parents=True)
        self.service.vkbasalt_manifest.write_text("stale", encoding="utf-8")

        self.assertTrue(
            self.service.refresh_guarded_postprocess_manifests_if_needed()
        )
        self.assertFalse(self.service.vkbasalt_manifest.exists())

    def test_installs_one_runnable_mako_fg_program_beside_the_64bit_renderer(self):
        self.service._extract_and_install_files(self._archive(include_mako_fg=True))
        program = self.service.lib_file.parent / "mako-fg/mako-fg-host"
        self.assertEqual(program.read_bytes(), b"packaged MAKO FG program")
        self.assertEqual(program.stat().st_mode & 0o777, 0o755)
        self.assertEqual((program.parent / "model/ops.spv").read_bytes(), b"packaged ops.spv")
        self.assertFalse((self.service.lib32_file.parent / "mako-fg").exists())

    def test_renderer_archives_install_without_mako_fg(self):
        self.service._extract_and_install_files(self._archive())
        self.assertTrue(self.service.lib_file.exists())
        self.assertFalse((self.service.lib_file.parent / "mako-fg").exists())

    def test_installs_64bit_only_archive_and_removes_stale_32bit_files(self):
        self.service.lib32_file.parent.mkdir(parents=True, exist_ok=True)
        self.service.lib32_file.write_bytes(b"stale")
        self.service.json32_file.parent.mkdir(parents=True, exist_ok=True)
        self.service.json32_file.write_text("stale", encoding="utf-8")
        self.service.registered_json32_file.parent.mkdir(parents=True, exist_ok=True)
        self.service.registered_json32_file.write_text("stale", encoding="utf-8")
        self.service.spatial_scaling_lib32_file.write_bytes(b"stale")
        self.service.spatial_scaling_json32_file.parent.mkdir(
            parents=True, exist_ok=True
        )
        self.service.spatial_scaling_json32_file.write_text(
            "stale", encoding="utf-8"
        )
        self.service.vkbasalt_lib32_file.parent.mkdir(
            parents=True, exist_ok=True
        )
        self.service.vkbasalt_lib32_file.write_bytes(b"stale")
        self.service.vkbasalt_manifest32.parent.mkdir(
            parents=True, exist_ok=True
        )
        self.service.vkbasalt_manifest32.write_text(
            "stale", encoding="utf-8"
        )

        self.service._extract_and_install_files(self._archive(include_32bit=False))
        self.service._register_layer_manifests()

        self.assertTrue(self.service.lib_file.read_bytes().startswith(b"ELF64"))
        self.assertTrue(self.service.json_file.exists())
        self.assertTrue(self.service.registered_json_file.exists())
        self.assertFalse(self.service.lib32_file.exists())
        self.assertFalse(self.service.json32_file.exists())
        self.assertFalse(self.service.registered_json32_file.exists())
        self.assertFalse(self.service.spatial_scaling_lib32_file.exists())
        self.assertFalse(self.service.spatial_scaling_json32_file.exists())
        self.assertFalse(self.service.vkbasalt_lib32_file.exists())
        self.assertFalse(self.service.vkbasalt_manifest32.exists())

    def test_decky_selection_retires_standalone_public_scaling_registration(self):
        standalone_registrations = (
            self.service.registered_spatial_scaling_json_file,
            self.service.registered_spatial_scaling_json32_file,
        )
        for registration in standalone_registrations:
            registration.parent.mkdir(parents=True, exist_ok=True)
            registration.write_text("standalone", encoding="utf-8")
        managed = self.service._decky_renderer_files()
        for registration in standalone_registrations:
            self.assertIn(registration, managed)

        archive = self._archive()
        with self.assertRaisesRegex(OSError, "late failure"):
            with managed_files_module.managed_install_transaction(
                managed, self.service.log,
            ):
                self.service._extract_and_install_files(archive)
                self.service._register_layer_manifests()
                raise OSError("late failure")
        for registration in standalone_registrations:
            self.assertEqual(registration.read_text(), "standalone")

        self.service._extract_and_install_files(archive)
        self.service._register_layer_manifests()
        self.assertTrue(self.service.registered_json_file.exists())
        for registration in standalone_registrations:
            self.assertFalse(registration.exists())

    def test_rejects_payload_without_build_marker(self):
        archive_path = self._archive()
        replacement = self.root / "unidentified.tar.xz"
        with tarfile.open(archive_path, "r:xz") as source, tarfile.open(
            replacement, "w:xz"
        ) as output:
            for member in source.getmembers():
                content = source.extractfile(member).read()
                if member.name.endswith(LIB_FILENAME):
                    content = b"ELF-without-marker"
                copied = tarfile.TarInfo(member.name)
                copied.size = len(content)
                output.addfile(copied, io.BytesIO(content))

        with self.assertRaisesRegex(OSError, "build marker is missing"):
            self.service._extract_and_install_files(replacement)

        self.assertFalse(self.service.lib_file.exists())
        self.assertFalse(self.service.lib32_file.exists())

    def test_rejects_payload_without_profile_fallback_protocol(self):
        archive_path = self._archive()
        replacement = self.root / "old-wrapper-protocol.tar.xz"
        with tarfile.open(archive_path, "r:xz") as source, tarfile.open(
            replacement, "w:xz"
        ) as output:
            for member in source.getmembers():
                content = source.extractfile(member).read()
                if member.name.endswith(LIB_FILENAME):
                    content = content.replace(MAKO_PROFILE_FALLBACK_MARKER, b"")
                copied = tarfile.TarInfo(member.name)
                copied.size = len(content)
                output.addfile(copied, io.BytesIO(content))

        with self.assertRaisesRegex(OSError, "profile-fallback wrapper protocol"):
            self.service._extract_and_install_files(replacement)

        self.assertFalse(self.service.lib_file.exists())
        self.assertFalse(self.service.lib32_file.exists())

    def test_rejects_payload_without_vkbasalt_entry_points(self):
        archive_path = self._archive()
        replacement = self.root / "invalid-vkbasalt.tar.xz"
        with tarfile.open(archive_path, "r:xz") as source, tarfile.open(
            replacement, "w:xz"
        ) as output:
            for member in source.getmembers():
                content = source.extractfile(member).read()
                if member.name.endswith(f"/{VKBASALT_LIB_FILENAME}"):
                    content = b"ELF-without-vkbasalt-entry-points"
                copied = tarfile.TarInfo(member.name)
                copied.size = len(content)
                output.addfile(copied, io.BytesIO(content))

        with self.assertRaisesRegex(OSError, "vkBasalt layer entrypoints"):
            self.service._extract_and_install_files(replacement)

        self.assertFalse(self.service.vkbasalt_lib_file.exists())
        self.assertFalse(self.service.vkbasalt_lib32_file.exists())

    def test_bundled_archive_checksum_is_verified_before_installation(self):
        archive_path = self._archive()
        expected = hashlib.sha256(archive_path.read_bytes()).hexdigest()

        self.service._validate_archive_checksum(archive_path, expected)
        with self.assertRaisesRegex(OSError, "checksum mismatch"):
            self.service._validate_archive_checksum(archive_path, "0" * 64)

    def test_reads_legacy_release_remote_binary_metadata_for_2_0_upgrade(self):
        package_manifest = {
            "version": "2.0.0",
            "remote_binary": [{
                "name": "MAKO-Renderer-v2.0.0-linux.tar.xz",
                "version": "2.0.0",
                "sha256hash": "a" * 64,
                "host_architectures": ["x86_64"],
            }],
        }
        (self.root / "package.json").write_text(
            json.dumps(package_manifest), encoding="utf-8"
        )

        metadata = self.service._bundled_archive_metadata(self.root)

        self.assertEqual(metadata["name"], "MAKO-Renderer-v2.0.0-linux.tar.xz")
        self.assertEqual(metadata["version"], "2.0.0")
        self.assertEqual(metadata["architectures"], ["64", "32"])
        self.assertEqual(metadata["host_architectures"], ["x86_64"])

    def test_reads_self_contained_local_renderer_metadata(self):
        package_manifest = {
            "version": "2.1.0.local.test",
            "bundled_renderer": {
                "name": "MAKO-Renderer-v2.0.0-local.test-linux.tar.xz",
                "version": "2.0.0-local.test",
                "sha256hash": "b" * 64,
                "architectures": ["64"],
                "host_architectures": ["x86_64"],
            },
        }
        (self.root / "package.json").write_text(
            json.dumps(package_manifest), encoding="utf-8"
        )

        metadata = self.service._bundled_archive_metadata(self.root)

        self.assertEqual(
            metadata["name"], "MAKO-Renderer-v2.0.0-local.test-linux.tar.xz"
        )
        self.assertEqual(metadata["version"], "2.0.0-local.test")
        self.assertEqual(metadata["architectures"], ["64"])

    def test_rejects_ambiguous_remote_and_bundled_renderer_metadata(self):
        package_manifest = {
            "bundled_renderer": {},
            "remote_binary": [{}],
        }
        (self.root / "package.json").write_text(
            json.dumps(package_manifest), encoding="utf-8"
        )

        with self.assertRaisesRegex(
            OSError, "must not define both bundled_renderer and remote_binary"
        ):
            self.service._bundled_archive_metadata(self.root)

    def test_armada_host_is_detected_when_decky_runs_through_fex(self):
        armada_marker = self.root / "usr/libexec/armada/device-env"
        armada_marker.parent.mkdir(parents=True)
        armada_marker.write_text("", encoding="utf-8")

        with (
            patch.object(installation_module, "ARMADA_DEVICE_ENV", armada_marker),
            patch.object(
                host_environment_module.platform,
                "machine",
                return_value="x86_64",
            ),
        ):
            self.assertEqual(
                self.service._detect_native_host_architecture(),
                "aarch64",
            )

    def test_pid_one_elf_identifies_translated_aarch64_host(self):
        native_process = self.root / "native-init"
        elf_header = bytearray(20)
        elf_header[:4] = b"\x7fELF"
        elf_header[5] = 1
        elf_header[18:20] = (183).to_bytes(2, "little")
        native_process.write_bytes(elf_header)

        environment = host_environment_module.detect_host_environment(
            process_machine="x86_64",
            armada_marker=self.root / "missing-device-env",
            native_process=native_process,
        )

        self.assertEqual(environment.process_architecture, "x86_64")
        self.assertEqual(environment.native_architecture, "aarch64")
        self.assertTrue(environment.translated)
        self.assertFalse(environment.armada)

    def test_armada_host_rejects_x86_only_renderer_before_installation(self):
        with patch.object(
            self.service,
            "_detect_native_host_architecture",
            return_value="aarch64",
        ):
            with self.assertRaisesRegex(
                OSError,
                "does not include a validated native Armada/AArch64 Renderer",
            ):
                self.service._validate_host_architecture({
                    "host_architectures": ["x86_64"],
                })

    def test_existing_x86_files_are_not_reported_installed_on_armada(self):
        for path in (
            self.service.lib_file,
            self.service.lib32_file,
            self.service.json_file,
            self.service.json32_file,
            self.service.spatial_scaling_lib_file,
            self.service.spatial_scaling_lib32_file,
            self.service.spatial_scaling_json_file,
            self.service.spatial_scaling_json32_file,
            self.service.registered_json_file,
            self.service.registered_json32_file,
            self.service.mako_launch_script_path,
        ):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        self.service.engine_state_file.write_text(
            json.dumps({
                "archive": "renderer.tar.xz",
                "version": "2.0.0",
                "sha256hash": "a" * 64,
            }),
            encoding="utf-8",
        )
        metadata = {
            "name": "renderer.tar.xz",
            "version": "2.0.0",
            "sha256hash": "a" * 64,
            "architectures": ["64", "32"],
            "host_architectures": ["x86_64"],
        }

        with (
            patch.object(
                self.service,
                "_bundled_archive_metadata",
                return_value=metadata,
            ),
            patch.object(
                self.service,
                "_detect_native_host_architecture",
                return_value="aarch64",
            ),
        ):
            status = self.service.check_installation()

        self.assertFalse(status["installed"])
        self.assertTrue(status["lib_exists"])
        self.assertEqual(status["host_architecture"], "aarch64")
        self.assertFalse(status["host_architecture_supported"])
        self.assertIn("Games remain on their normal Armada launch path", status["error"])

    def test_standalone_active_version_drives_decky_update_status(self):
        self._touch_minimal_standalone_64bit_installation()
        metadata = {
            "name": "renderer.tar.xz",
            "version": "3.0.0",
            "sha256hash": "a" * 64,
            "architectures": ["64"],
            "host_architectures": ["x86_64"],
        }
        self.service.standalone_installer_state_file.parent.mkdir(
            parents=True, exist_ok=True
        )
        self.service.standalone_installer_state_file.write_text(
            f"{'0' * 64}  bin/mako-ui\n",
            encoding="utf-8",
        )

        for active_version, expected_update in (
            ("3.0.0", False),
            ("3.1.0", True),
        ):
            with self.subTest(active_version=active_version):
                self.service.active_renderer_state_file.write_text(
                    json.dumps({
                        "schema_version": ACTIVE_RENDERER_STATE_SCHEMA_VERSION,
                        "owner": ACTIVE_RENDERER_OWNER_STANDALONE,
                        "version": active_version,
                    }),
                    encoding="utf-8",
                )
                with (
                    patch.object(
                        self.service,
                        "_bundled_archive_metadata",
                        return_value=metadata,
                    ),
                    patch.object(
                        self.service,
                        "_host_compatibility",
                        return_value=("x86_64", True, None),
                    ),
                ):
                    status = self.service.check_installation()

                self.assertTrue(status["installed"])
                self.assertEqual(
                    status["installed_engine_version"], active_version
                )
                self.assertEqual(
                    status["engine_update_required"], expected_update
                )

    def test_standalone_payload_identity_detects_same_version_rebuilds(self):
        self._touch_minimal_standalone_64bit_installation()
        self.service.standalone_installer_state_file.parent.mkdir(parents=True, exist_ok=True)
        self.service.standalone_installer_state_file.touch()
        metadata = dict(name="renderer.tar.xz", version="3.0.0-local.test",
                        sha256hash="a" * 64, payload_sha256hash="b" * 64,
                        architectures=["64"], host_architectures=["x86_64"])
        for fingerprint, expected_update in ((None, True), ("a" * 64, True), ("b" * 64, False)):
            with self.subTest(fingerprint=fingerprint):
                state = dict(schema_version=1, owner="standalone", version="3.0.0")
                if fingerprint is not None:
                    state["payload_sha256hash"] = fingerprint
                self.service.active_renderer_state_file.write_text(json.dumps(state))
                with (patch.object(self.service, "_bundled_archive_metadata", return_value=metadata),
                      patch.object(self.service, "_host_compatibility", return_value=("x86_64", True, None))):
                    status = self.service.check_installation()
                self.assertTrue(status["installed"])
                self.assertEqual(status["engine_update_required"], expected_update)

    def _install_checksummed_bundle(self):
        source = self._archive(include_mako_fg=True)
        with tarfile.open(source, "r:xz") as archive:
            members = {entry.name: archive.extractfile(entry).read()
                       for entry in archive.getmembers() if entry.isfile()}
        manifest = "".join(f"{hashlib.sha256(content).hexdigest()}  {name}\n"
                           for name, content in sorted(members.items())).encode()
        package = self.root / "package"
        (package / "bin").mkdir(parents=True)
        bundled = package / "bin" / "engine.tar.xz"
        with tarfile.open(bundled, "w:xz") as archive:
            for name, content in {**members, "./MAKO-Renderer-install-manifest.txt": manifest}.items():
                info = tarfile.TarInfo(name)
                info.size = len(content)
                archive.addfile(info, io.BytesIO(content))
        metadata = dict(name=bundled.name, version="test", sha256hash="a" * 64,
                        payload_sha256hash=hashlib.sha256(manifest).hexdigest(),
                        architectures=["64", "32"], host_architectures=["x86_64"])
        self.service._extract_and_install_files(bundled)
        self.service._register_layer_manifests()
        # This fixture's directories do not share the installed relative
        # layout, so select the Decky library explicitly.
        self.service.json_file.write_text(json.dumps(
            {"layer": {"library_path": str(self.service.lib_file)}}), encoding="utf-8")
        self.service.mako_script_path.parent.mkdir(parents=True, exist_ok=True)
        self.service.mako_script_path.touch()
        self.service._write_active_renderer_state(metadata)
        (package / "package.json").write_text(json.dumps({"bundled_renderer": metadata}))
        return package, metadata, bundled

    def test_decky_check_compares_installed_files_with_the_bundled_payload(self):
        # Decky's record alone cannot see a file replaced outside Decky or a
        # partly applied install; the payload manifest checksums each file.
        package, metadata, bundled = self._install_checksummed_bundle()
        weights = self.service.lib_file.parent / "mako-fg/model/weights.bin"

        def update_required() -> bool:
            with (patch.object(installation_module, "PLUGIN_ROOT", package),
                  patch.object(self.service, "_bundled_archive_metadata", return_value=metadata),
                  patch.object(self.service, "_host_compatibility", return_value=("x86_64", True, None))):
                status = self.service.check_installation()
            self.assertTrue(status["installed"])
            return status["engine_update_required"]

        self.assertFalse(update_required())
        original = self.service.lib32_file.read_bytes()
        self.service.lib32_file.write_bytes(original + b" rebuilt elsewhere")
        self.assertTrue(update_required())
        self.service.lib32_file.write_bytes(original)
        self.assertFalse(update_required())
        model = weights.read_bytes()
        weights.unlink()
        self.assertTrue(update_required())
        weights.write_bytes(model)
        self.assertFalse(update_required())
        # A package whose manifest no longer matches its fingerprint, or whose
        # archive is gone, offers nothing to compare: the record decides.
        self.service.lib32_file.write_bytes(original + b" rebuilt elsewhere")
        with patch.dict(metadata, payload_sha256hash="c" * 64):
            self.service._write_active_renderer_state(metadata)
            self.assertFalse(update_required())
        self.service._write_active_renderer_state(metadata)
        bundled.unlink()
        self.assertFalse(update_required())

    def test_verified_development_files_do_not_offer_a_bundled_update(self):
        package, metadata, _bundled = self._install_checksummed_bundle()
        weights = self.service.lib_file.parent / "mako-fg/model/weights.bin"
        updated = [self.service.lib_file, self.service.spatial_scaling_lib_file,
                   self.service.vkbasalt_lib_file, weights]
        bundled_contents = {path: path.read_bytes() for path in updated}
        copies = []
        for index, path in enumerate(updated):
            source = self.root / f"development-{index}"
            source.write_bytes(path.read_bytes() + b" local rebuild")
            path.write_bytes(source.read_bytes())
            copies.append((source, path))
        record_development_files(package, self.service.active_renderer_state_file, copies)
        receipt_path = package / RECEIPT_PATH
        original_receipt = receipt_path.read_bytes()

        def check(expected):
            status = self.service.check_installation()
            self.assertTrue(status["installed"])
            self.assertEqual(status["engine_update_required"], expected)

        with (patch.object(installation_module, "PLUGIN_ROOT", package),
              patch.object(installation_module, "LOCAL_DEVELOPMENT_BUILD", True),
              patch.object(self.service, "_bundled_archive_metadata", return_value=metadata),
              patch.object(self.service, "_host_compatibility", return_value=("x86_64", True, None))):
            check(False)
            for source, path in copies:
                with self.subTest(damaged=path):
                    path.write_bytes(b"damaged")
                    check(True)
                    path.write_bytes(source.read_bytes())
                    check(False)
            weights.unlink()
            check(True)
            weights.write_bytes(copies[-1][0].read_bytes())
            # A 64-bit overlay never accepts unrelated changes to 32-bit files.
            original32 = self.service.lib32_file.read_bytes()
            self.service.lib32_file.write_bytes(original32 + b" unrelated")
            check(True)
            self.service.lib32_file.write_bytes(original32)
            check(False)
            with patch.object(installation_module, "LOCAL_DEVELOPMENT_BUILD", False):
                check(True)
            for bad_receipt in (b"invalid", b"[]", b"{}",
                                original_receipt.replace(b'"schema_version": 1', b'"schema_version": 2')):
                receipt_path.write_bytes(bad_receipt)
                check(True)
            receipt_path.write_bytes(original_receipt)
            package_file = package / "package.json"
            original_package = package_file.read_bytes()
            package_file.write_bytes(original_package + b"\n")
            check(True)
            package_file.write_bytes(original_package)
            # A different native baseline also invalidates the receipt.
            state = self.service.active_renderer_state_file
            original_state = state.read_bytes()
            state.write_bytes(original_state + b"\n")
            check(True)
            state.write_bytes(original_state)
            check(False)
            # Restoring the package remains healthy even with an old receipt.
            for path, content in bundled_contents.items():
                path.write_bytes(content)
            check(False)

    def test_failed_development_copy_cannot_replace_a_verified_receipt(self):
        package, _metadata, _bundled = self._install_checksummed_bundle()
        source = self.root / "development-layer"
        source.write_bytes(self.service.lib_file.read_bytes())
        copies = [(source, self.service.lib_file)]
        record_development_files(package, self.service.active_renderer_state_file, copies)
        previous = (package / RECEIPT_PATH).read_bytes()
        source.write_bytes(b"copy was not installed")
        with self.assertRaisesRegex(ValueError, "differs from its source"):
            record_development_files(package, self.service.active_renderer_state_file, copies)
        self.assertEqual((package / RECEIPT_PATH).read_bytes(), previous)

    def test_system_package_notice_does_not_block_explicit_local_setup(self):
        system_record = self.root / "system-renderer-version.txt"
        system_record.write_text("4.6.0")
        metadata = dict(name="missing-renderer.tar.xz", version="4.6.0",
                        sha256hash="a" * 64, architectures=["64"], host_architectures=["x86_64"])
        with (patch.object(installation_module, "SYSTEM_RENDERER_VERSION_FILE", system_record),
              patch.object(installation_module, "PLUGIN_ROOT", self.root),
              patch.object(self.service, "_bundled_archive_metadata", return_value=metadata),
              patch.object(self.service, "_host_compatibility", return_value=("x86_64", True, None))):
            status = self.service.check_installation()
            self.assertFalse(status["installed"])
            self.assertIsNone(status["error"])
            self.assertIn("separate user-local", status["system_renderer_notice"])
            # Setup proceeds to the selected payload instead of requiring
            # removal of the independent system package.
            result = self.service.install()
            self.assertFalse(result["success"])
            self.assertIn("archive not found", result["error"])
            self.assertNotIn("pacman", result["error"])
            self._touch_minimal_64bit_installation()
            self.assertIsNone(self.service._system_renderer_notice())
            self.assertTrue(self.service.uninstall()["success"])
            self.assertEqual(system_record.read_text(), "4.6.0")

    def test_decky_supplies_independent_uninstaller_and_remote_play_command(self):
        self.service._extract_and_install_files(self._archive(include_32bit=False, include_uninstaller=True))
        prefix = self.service.standalone_install_prefix
        self.assertTrue((prefix / "bin/mako-installer").stat().st_mode & 0o100)
        self.assertTrue((prefix / "bin/mako-remote-play").stat().st_mode & 0o100)
        desktop = prefix / "share/applications/io.github.eugeniosegala.mako.uninstaller.desktop"
        self.assertIn(f'Exec="{prefix}/bin/mako-installer" --uninstall', desktop.read_text())
        for name in ("__init__.py", "remote_play_core.py", "remote_play_launch.py", "managed_files.py"):
            self.assertTrue((prefix / "share/mako-render/mako_remote_play" / name).is_file())
        self.service.cleanup_on_uninstall()
        self.assertTrue(desktop.is_file())

    def test_installed_uninstaller_works_after_decky_removal_without_standalone_ledger(self):
        home = self.root / "independent-home"
        home.mkdir()
        with patch.object(base_service_module, "resolve_user_home", return_value=home):
            service = InstallationService(logger=_Logger())
        service._extract_and_install_files(self._archive(include_32bit=False, include_uninstaller=True))
        service._write_active_renderer_state(dict(name="test.tar.xz", version="test", sha256hash="a" * 64,
                                                 architectures=["64"], host_architectures=["x86_64"]))
        service.config_file_path.parent.mkdir(parents=True)
        service.config_file_path.write_text('version=2\ncurrent_profile="mako"\n[[profile]]\nname="mako"\n')
        service.mako_script_path.write_text("#!/bin/sh\n# MAKO_LAUNCH_RENDERER_REQUIRED\n")
        service.mako_script_path.chmod(0o755)
        original_client = b"\x7fELF\x02\x01" + b"\0" * 12 + b"\x3e\0" + b"synthetic client"
        service.remote_play_sdr_file.write_bytes(original_client[:16] + b"\x03\0\x3e\0" + SDR_HELPER_MARKER)
        remote = RemotePlayOverride(home, service.mako_script_path, config_file=service.config_file_path)
        remote.proc_root = home / "proc"
        remote.proc_root.mkdir()
        remote.client.parent.mkdir(parents=True)
        remote.client.write_bytes(original_client)
        remote.client.chmod(0o750)
        remote.install()
        wrapper = remote.client.read_bytes()
        service.cleanup_on_uninstall()
        self.assertEqual(remote.client.read_bytes(), wrapper)
        self.assertFalse(service.standalone_installer_state_file.exists())
        result = subprocess.run(
            [str(home / ".local/bin/mako-installer"), "--uninstall"],
            env={**os.environ, "HOME": str(home), "XDG_CONFIG_HOME": str(home / ".config"),
                 "MAKO_INSTALLER_ASSUME_YES": "1", "MAKO_INSTALL_PREFIX": str(home / ".local")},
            capture_output=True, text=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(remote.client.read_bytes(), original_client)
        self.assertFalse(remote.state.exists())
        for path in service._decky_renderer_files():
            self.assertFalse(path.exists(), str(path))
        self.assertTrue(service.config_file_path.exists())
        self.assertFalse((home / ".local/share/mako-render").exists())

    def test_legacy_decky_install_gets_removal_tools_without_a_native_update(self):
        self._touch_minimal_64bit_installation()
        original = self.service.lib_file.read_bytes()
        metadata = dict(name="engine.tar.xz", version="test", architectures=["64"], host_architectures=["x86_64"])
        archive = self._archive(include_32bit=False, include_uninstaller=True)
        metadata["sha256hash"] = hashlib.sha256(archive.read_bytes()).hexdigest()
        package = self.root / "package"
        (package / "bin").mkdir(parents=True)
        (package / "bin/engine.tar.xz").write_bytes(archive.read_bytes())
        with (patch.object(installation_module, "PLUGIN_ROOT", package),
              patch.object(self.service, "_bundled_archive_metadata", return_value=metadata)):
            install_file = self.service._install_archive_file
            def fail_late(source, destination, filename):
                if filename == "remote_play_launch.py":
                    raise OSError("late management-tool failure")
                install_file(source, destination, filename)
            with patch.object(self.service, "_install_archive_file", side_effect=fail_late):
                with self.assertRaisesRegex(OSError, "late management-tool failure"):
                    self.service.ensure_native_uninstaller_if_needed()
            self.assertFalse((self.service.standalone_install_prefix / "bin/mako-installer").exists())
            self.assertEqual(self.service.lib_file.read_bytes(), original)
            self.assertTrue(self.service.ensure_native_uninstaller_if_needed())
            self.assertFalse(self.service.ensure_native_uninstaller_if_needed())
        self.assertEqual(self.service.lib_file.read_bytes(), original)
        self.assertFalse(self.service.active_renderer_state_file.exists())
        self.assertTrue((self.service.standalone_install_prefix / "bin/mako-installer").is_file())

    def test_plugin_management_bundle_repairs_old_installer_without_replacing_renderer(self):
        self._touch_minimal_64bit_installation()
        original = self.service.lib_file.read_bytes()
        package = self.root / "management-package"
        management = self.service._management_destinations()
        source_archive = self._archive(include_32bit=False, include_uninstaller=True)
        with tarfile.open(source_archive, "r:xz") as archive:
            for name in management:
                member = archive.extractfile(name)
                target = package / "bin/renderer-management" / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(member.read())
        installed = self.service.standalone_install_prefix / "bin/mako-installer"
        installed.parent.mkdir(parents=True, exist_ok=True)
        installed.write_text("old installer")
        with patch.object(installation_module, "PLUGIN_ROOT", package):
            self.assertTrue(self.service.ensure_native_uninstaller_if_needed())
            identity = installed.stat().st_ino
            with patch.object(installation_module, "managed_install_transaction") as backups:
                self.assertFalse(self.service.ensure_native_uninstaller_if_needed())
                backups.assert_not_called()
            self.assertEqual(installed.stat().st_ino, identity)
        self.assertEqual(installed.read_bytes(), (package / "bin/renderer-management/bin/mako-installer").read_bytes())
        self.assertEqual(self.service.lib_file.read_bytes(), original)
        self.assertFalse(self.service.active_renderer_state_file.exists())

    def test_payload_metadata_requires_a_valid_present_fingerprint(self):
        package = self.root / "metadata"
        package.mkdir()
        binary = dict(name="engine.tar.xz", version="test", sha256hash="a" * 64)
        for fingerprint, valid in (("B" * 64, True), (None, False), ("broken", False), (7, False)):
            with self.subTest(fingerprint=fingerprint):
                (package / "package.json").write_text(json.dumps({"bundled_renderer": {
                    **binary, "payload_sha256hash": fingerprint,
                }}))
                if valid:
                    self.assertEqual(self.service._bundled_archive_metadata(package)["payload_sha256hash"], "b" * 64)
                else:
                    with self.assertRaises(OSError):
                        self.service._bundled_archive_metadata(package)

    def test_legacy_decky_engine_state_remains_readable(self):
        self._touch_minimal_64bit_installation()
        metadata = {
            "name": "renderer.tar.xz",
            "version": "3.0.0",
            "sha256hash": "a" * 64,
            "architectures": ["64"],
            "host_architectures": ["x86_64"],
        }
        self.service.engine_state_file.write_text(
            json.dumps({
                "archive": metadata["name"],
                "version": metadata["version"],
                "sha256hash": metadata["sha256hash"],
            }),
            encoding="utf-8",
        )

        with (
            patch.object(
                self.service,
                "_bundled_archive_metadata",
                return_value=metadata,
            ),
            patch.object(
                self.service,
                "_host_compatibility",
                return_value=("x86_64", True, None),
            ),
        ):
            status = self.service.check_installation()

        self.assertTrue(status["installed"])
        self.assertEqual(status["installed_engine_version"], "3.0.0")
        self.assertFalse(status["engine_update_required"])

    def test_legacy_standalone_override_invalidates_stale_decky_state(self):
        self._touch_minimal_64bit_installation()
        metadata = {
            "name": "renderer.tar.xz",
            "version": "3.0.0",
            "sha256hash": "a" * 64,
            "architectures": ["64"],
            "host_architectures": ["x86_64"],
        }
        self.service.engine_state_file.write_text(
            json.dumps({
                "archive": metadata["name"],
                "version": metadata["version"],
                "sha256hash": metadata["sha256hash"],
            }),
            encoding="utf-8",
        )
        self.service._write_active_renderer_state(metadata)
        standalone_library = (
            self.service.standalone_install_prefix
            / "lib/libmako-render.so"
        )
        for path in (
            standalone_library,
            self.service.standalone_vrr_lease_file,
            self.service.standalone_spatial_scaling_lib_file,
            self.service.standalone_vkbasalt_lib_file,
        ):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        self.service.json_file.write_text(
            json.dumps({
                "layer": {
                    "library_path": str(standalone_library),
                },
            }),
            encoding="utf-8",
        )

        with (
            patch.object(
                self.service,
                "_bundled_archive_metadata",
                return_value=metadata,
            ),
            patch.object(
                self.service,
                "_host_compatibility",
                return_value=("x86_64", True, None),
            ),
        ):
            status = self.service.check_installation()

        self.assertTrue(status["installed"])
        self.assertFalse(status["engine_version_known"])
        self.assertIsNone(status["installed_engine_version"])
        self.assertTrue(status["engine_update_required"])

    def test_uninstall_removes_decky_and_standalone_renderer_files(self):
        decky_file = self.service.lib_file
        decky_file.parent.mkdir(parents=True, exist_ok=True)
        decky_file.write_bytes(b"decky-renderer")
        self.service.vrr_lease_file.parent.mkdir(parents=True, exist_ok=True)
        self.service.vrr_lease_file.write_bytes(b"decky-vrr-lease")
        self.service.active_renderer_state_file.write_text(
            json.dumps({
                "schema_version": ACTIVE_RENDERER_STATE_SCHEMA_VERSION,
                "owner": ACTIVE_RENDERER_OWNER_STANDALONE,
                "version": "3.1.0",
            }),
            encoding="utf-8",
        )

        standalone_file = self.service.standalone_install_prefix / "bin/mako-ui"
        modified_file = (
            self.service.standalone_install_prefix
            / "share/applications/io.github.eugeniosegala.mako.desktop"
        )
        standalone_file.parent.mkdir(parents=True, exist_ok=True)
        modified_file.parent.mkdir(parents=True, exist_ok=True)
        standalone_file.write_bytes(b"standalone-ui")
        modified_file.write_bytes(b"user-modified")
        self.service.standalone_installer_state_file.parent.mkdir(
            parents=True, exist_ok=True
        )
        self.service.standalone_installer_state_file.write_text(
            "\n".join((
                f"{hashlib.sha256(standalone_file.read_bytes()).hexdigest()}  bin/mako-ui",
                f"{'0' * 64}  share/applications/io.github.eugeniosegala.mako.desktop",
            )) + "\n",
            encoding="utf-8",
        )
        self.service.config_file_path.parent.mkdir(parents=True, exist_ok=True)
        self.service.config_file_path.write_text("version = 2\n", encoding="utf-8")
        diagnostics_log = self.service.config_dir / "present-diagnostics.log"
        diagnostics_log.write_text("keep session\n", encoding="utf-8")

        result = self.service.uninstall()

        self.assertTrue(result["success"], result.get("error"))
        self.assertFalse(decky_file.exists())
        self.assertFalse(self.service.vrr_lease_file.exists())
        self.assertFalse(self.service.active_renderer_state_file.exists())
        self.assertFalse(standalone_file.exists())
        self.assertTrue(modified_file.exists())
        self.assertFalse(self.service.standalone_installer_state_file.exists())
        self.assertTrue(self.service.config_file_path.exists())
        self.assertEqual(diagnostics_log.read_text(encoding="utf-8"), "keep session\n")

    def test_installed_files_use_deterministic_permissions(self):
        self.service._extract_and_install_files(self._archive())

        self.assertEqual(self.service.lib_file.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.service.lib32_file.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.service.json_file.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.service.json32_file.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.service.vrr_lease_file.stat().st_mode & 0o777, 0o755)

    def test_install_atomically_replaces_read_only_managed_files(self):
        for path in (self.service.lib_file, self.service.lib32_file):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"stale")
            path.chmod(0o444)

        self.service._extract_and_install_files(self._archive())

        self.assertTrue(self.service.lib_file.read_bytes().startswith(b"ELF64"))
        self.assertTrue(self.service.lib32_file.read_bytes().startswith(b"ELF32"))
        self.assertEqual(self.service.lib_file.stat().st_mode & 0o777, 0o644)
        self.assertEqual(self.service.lib32_file.stat().st_mode & 0o777, 0o644)

    def test_install_replaces_managed_symlink_without_following_it(self):
        unrelated_file = self.root / "unrelated-library.so"
        unrelated_file.write_bytes(b"leave-this-alone")
        self.service.lib_file.parent.mkdir(parents=True, exist_ok=True)
        self.service.lib_file.symlink_to(unrelated_file)

        self.service._extract_and_install_files(self._archive())

        self.assertFalse(self.service.lib_file.is_symlink())
        self.assertTrue(self.service.lib_file.read_bytes().startswith(b"ELF64"))
        self.assertEqual(unrelated_file.read_bytes(), b"leave-this-alone")

    def test_fresh_install_does_not_require_chmod(self):
        with patch.object(
            managed_files_module.os,
            "fchmod",
            side_effect=PermissionError(1, "Operation not permitted"),
        ) as chmod:
            self.service._extract_and_install_files(self._archive())
            self.service._register_layer_manifests()

        chmod.assert_not_called()
        self.assertTrue(self.service.lib_file.read_bytes().startswith(b"ELF64"))
        self.assertTrue(self.service.registered_json_file.exists())

    def test_atomic_copy_failure_preserves_existing_file(self):
        source = self.root / "replacement"
        destination = self.root / "managed-file"
        source.write_bytes(b"replacement")
        destination.write_bytes(b"existing")

        with patch.object(
            managed_files_module.os,
            "fsync",
            side_effect=OSError("simulated write failure"),
        ):
            with self.assertRaisesRegex(OSError, "atomically replace"):
                managed_files_module.copy_managed_file_atomically(
                    source,
                    destination,
                    0o644,
                    self.service.log,
                )

        self.assertEqual(destination.read_bytes(), b"existing")
        self.assertEqual(list(self.root.glob(".managed-file.*")), [])

    def test_atomic_text_owner_failure_never_publishes_unreadable_replacement(self):
        destination = self.root / 'owned-text'
        destination.write_text('existing')
        with patch.object(managed_files_module.os, 'fchown', side_effect=OSError('owner failure')):
            with self.assertRaisesRegex(OSError, 'owner failure'):
                managed_files_module.write_managed_text_atomically(
                    destination, 'replacement', 0o600, self.service.log,
                    owner=(os.getuid(), os.getgid()),
                )
        self.assertEqual('existing', destination.read_text())
        self.assertEqual([], list(self.root.glob('.owned-text.*')))

    def test_atomic_text_guard_preserves_external_replacement(self):
        destination = self.root / 'guarded-text'
        destination.write_text('existing')
        def changed():
            external = self.root / 'external'
            external.write_text('updated externally')
            external.replace(destination)
            return False
        with self.assertRaisesRegex(OSError, 'changed before replacement'):
            managed_files_module.write_managed_text_atomically(
                destination, 'replacement', 0o600, self.service.log, replace_guard=changed,
            )
        self.assertEqual('updated externally', destination.read_text())
        self.assertEqual([], list(self.root.glob('.guarded-text.*')))

    def test_install_preserves_unmanaged_neighbouring_files(self):
        unmanaged_file = self.service.local_lib_dir.parent / "user-note.txt"
        unmanaged_file.parent.mkdir(parents=True, exist_ok=True)
        unmanaged_file.write_text("keep", encoding="utf-8")

        self.service._extract_and_install_files(self._archive())

        self.assertEqual(unmanaged_file.read_text(encoding="utf-8"), "keep")

    def test_install_transaction_restores_symlinks_deleted_and_new_files(self):
        target = self.root / "unrelated"
        target.write_text("keep")
        managed_link = self.root / "managed-link"
        managed_link.symlink_to(target)
        deleted = self.root / "deleted-file"
        deleted.write_text("previous")
        created = self.root / "new-file"
        with self.assertRaisesRegex(OSError, "late failure"):
            with managed_files_module.managed_install_transaction(
                [managed_link, deleted, created], self.service.log,
            ):
                managed_files_module.write_managed_text_atomically(
                    managed_link, "new", 0o644, self.service.log,
                )
                deleted.unlink()
                created.write_text("new")
                raise OSError("late failure")
        self.assertTrue(managed_link.is_symlink())
        self.assertEqual(managed_link.readlink(), target)
        self.assertEqual(target.read_text(), "keep")
        self.assertEqual(deleted.read_text(), "previous")
        self.assertFalse(created.exists())
        self.assertEqual(list(self.root.glob(".mako-rollback-*")), [])

    def test_failed_install_restoration_keeps_a_readable_recovery_backup(self):
        destination = self.root / "managed"
        destination.write_text("previous")
        with self.assertRaisesRegex(OSError, "Recovery backups retained at") as raised:
            with managed_files_module.managed_install_transaction([destination], self.service.log):
                managed_files_module.write_managed_text_atomically(
                    destination, "new", 0o644, self.service.log,
                )
                # A conflicting directory prevents restoration without deleting it.
                destination.unlink()
                destination.mkdir()
                raise OSError("late failure")
        backups = list(self.root.glob(".mako-rollback-*/managed"))
        self.assertEqual(len(backups), 1)
        self.assertEqual(backups[0].read_text(), "previous")
        self.assertIn(str(backups[0].parent), str(raised.exception))

    def test_uninstall_removes_broken_managed_symlinks_only(self):
        self.service.lib_file.parent.mkdir(parents=True)
        missing_target = self.root / "missing-target"
        self.service.lib_file.symlink_to(missing_target)
        self.service.config_dir.mkdir()
        self.service.config_file_path.write_text("preserve configuration")
        result = self.service.uninstall()
        self.assertTrue(result["success"], result)
        self.assertIn(str(self.service.lib_file), result["removed_files"])
        self.assertFalse(self.service.lib_file.is_symlink())
        self.assertFalse(missing_target.exists())
        self.assertEqual(self.service.config_file_path.read_text(), "preserve configuration")

    def test_install_reports_read_only_user_configuration(self):
        self.service.config_dir = self.root / "config"
        self.service.config_file_path = self.service.config_dir / "conf.toml"
        self.service.config_dir.mkdir(parents=True)
        self.service.config_file_path.write_text("version = 2\n", encoding="utf-8")
        self.service.config_file_path.chmod(0o444)

        with self.assertRaisesRegex(
            OSError,
            "configuration is read-only.*Restore owner write permission",
        ):
            self.service._create_config_file()

        self.assertEqual(
            self.service.config_file_path.read_text(encoding="utf-8"),
            "version = 2\n",
        )

    def test_install_replaces_unusable_configuration_with_defaults(self):
        self.service.config_dir.mkdir(parents=True)
        defaults = ConfigurationManager.get_defaults()
        for content in (
            'version = [broken\n',
            'version = 999\n# user profiles\n',
            'version = 2\n[[profile]]\nname = "Good"\nmultiplier = 3\n'
            '[[profile]]\nname = "Bad"\nmultiplier = 0\n',
        ):
            with self.subTest(content=content):
                self.service.config_file_path.write_text(content, encoding="utf-8")
                with patch.object(
                    ConfigurationManager, "get_defaults_with_dll_detection",
                    return_value=defaults,
                ):
                    self.service._create_config_file()
                restored = ConfigurationManager.parse_toml_content_multi_profile(
                    self.service.config_file_path.read_text(),
                )
                self.assertEqual(list(restored["profiles"]), [DEFAULT_PROFILE_NAME])
                self.assertEqual(restored["profiles"][DEFAULT_PROFILE_NAME], defaults)

    def test_install_keeps_valid_profiles_with_unknown_options(self):
        self.service.config_dir.mkdir(parents=True)
        self.service.config_file_path.write_text(
            'version = 2\n[[profile]]\nname = "Good"\nmultiplier = 3\n'
            'unknown_option = "ignored"\n',
        )
        self.service._create_config_file()
        content = self.service.config_file_path.read_text()
        restored = ConfigurationManager.parse_toml_content_multi_profile(content)
        self.assertIn("Good", restored["profiles"])
        self.assertEqual(restored["profiles"]["Good"]["multiplier"], 3)
        self.assertNotIn("unknown_option", content)

    def test_failed_install_restores_configuration_after_default_fallback(self):
        self.service.config_dir.mkdir(parents=True)
        original = 'version = [broken\n'
        self.service.config_file_path.write_text(original)
        with self.assertRaisesRegex(OSError, "later install step failed"):
            with managed_files_module.managed_install_transaction(
                [self.service.config_file_path], self.service.log,
            ):
                self.service._create_config_file()
                ConfigurationManager.parse_toml_content_multi_profile(
                    self.service.config_file_path.read_text(),
                )
                raise OSError("later install step failed")
        self.assertEqual(self.service.config_file_path.read_text(), original)

    def test_generated_files_remain_current_under_private_umask(self):
        destination = self.root / "private-wrapper"
        previous_umask = os.umask(0o077)
        try:
            self.assertTrue(managed_files_module.write_managed_text_atomically(
                destination, "#!/bin/sh\n", 0o755, self.service.log,
            ))
            inode = destination.stat().st_ino
            with patch.object(managed_files_module.os, "fsync") as fsync:
                self.assertFalse(managed_files_module.write_managed_text_atomically(
                    destination, "#!/bin/sh\n", 0o755, self.service.log,
                ))
            fsync.assert_not_called()
            self.assertEqual(destination.stat().st_ino, inode)
            self.assertEqual(destination.stat().st_mode & 0o777, 0o700)
        finally:
            os.umask(previous_umask)

    def test_failed_update_restores_shared_renderer_and_configuration(self):
        archive = self._archive()
        self.service._extract_and_install_files(archive)
        self.service._register_layer_manifests()
        self.service.config_dir.mkdir(parents=True)
        self.service.config_file_path.write_text(
            ConfigurationManager.generate_toml_content(ConfigurationManager.get_defaults()),
            encoding="utf-8",
        )
        self.service.active_renderer_state_file.write_text('{"owner":"standalone"}\n')
        # Preserve the exact selected manifests and old binary, including its mode.
        self.service.lib_file.write_bytes(b"previous-renderer")
        self.service.lib_file.chmod(0o444)
        self.service.vrr_lease_file.write_bytes(b"previous-vrr-lease")
        existing = [path for path in self.root.rglob("*") if path.is_file() and path != archive]
        before = {path: (path.read_bytes(), path.stat().st_mode & 0o777) for path in existing}
        metadata = {"name": archive.name, "version": "test", "sha256hash": "0" * 64}
        extract = self.service._extract_and_install_files
        with (
            patch.object(installation_module, "PLUGIN_ROOT", self.root),
            patch.object(self.service, "_bundled_archive_metadata", return_value=metadata),
            patch.object(self.service, "_validate_host_architecture"),
            patch.object(self.service, "_validate_archive_checksum"),
            patch.object(self.service, "_extract_and_install_files", side_effect=lambda _: extract(archive)),
            patch.object(self.service, "migrate_gamescope_wsi_compatibility_manifest_if_needed"),
            patch.object(self.service, "refresh_guarded_postprocess_manifests_if_needed"),
            patch.object(self.service, "_install_diagnostics_helper", side_effect=PermissionError("diagnostics destination denied")),
        ):
            # The production install expects its archive under bin/.
            (self.root / "bin").mkdir(exist_ok=True)
            (self.root / "bin" / archive.name).symlink_to(archive)
            result = self.service.install()

        self.assertFalse(result["success"])
        self.assertIn("diagnostics destination denied", result["error"])
        for path, (content, mode) in before.items():
            self.assertEqual(path.read_bytes(), content, str(path))
            self.assertEqual(path.stat().st_mode & 0o777, mode, str(path))
        self.assertFalse(self.service.mako_script_path.exists())
        self.assertFalse(self.service.engine_state_file.exists())
        self.assertEqual(list(self.root.rglob(".mako-rollback-*")), [])


if __name__ == "__main__":
    unittest.main()

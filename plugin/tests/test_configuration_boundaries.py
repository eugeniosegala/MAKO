"""Characterization tests for Decky profile storage and wrapper generation."""

import hashlib
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch


class _Logger:
    def __getattr__(self, _name):
        return lambda *_args, **_kwargs: None


sys.modules.setdefault("decky", SimpleNamespace(logger=_Logger()))

from shared_config import (  # noqa: E402
    DEFAULT_PROFILE_NAME as SHARED_DEFAULT_PROFILE_NAME,
)
from py_modules.mako_plugin.config_schema import (  # noqa: E402
    ConfigurationManager,
    DEFAULT_PROFILE_NAME,
    ProfileData,
)
from py_modules.mako_plugin.configuration import ConfigurationService  # noqa: E402
from py_modules.mako_plugin import profile_storage, wrapper_generation  # noqa: E402


def _sha256(content: str) -> str:
    return hashlib.sha256(content.encode("utf-8")).hexdigest()


class ConfigurationBoundaryTests(unittest.TestCase):
    def setUp(self):
        with patch(
            "py_modules.mako_plugin.base_service.resolve_user_home",
            return_value=Path("/home/deck"),
        ):
            self.service = ConfigurationService(
                logger=_Logger(),
                development_build=False,
            )
        self.service.config_dir = Path("/home/deck/.config/mako-render")
        self.service.config_file_path = self.service.config_dir / "conf.toml"
        self.service.mako_script_path = Path("/home/deck/.local/bin/mako-run")
        self.service.local_share_dir = Path(
            "/home/deck/.local/share/vulkan/implicit_layer.d"
        )
        self.service.spatial_scaling_layer_dir = Path(
            "/home/deck/.local/share/mako-render/vulkan/spatial_scaling.d"
        )
        self.service.gamescope_wsi_compatibility_dir = Path(
            "/home/deck/.local/share/mako/gamescope_wsi_compatibility.d"
        )
        self.service.mangohud_layer_dir = Path(
            "/home/deck/.local/share/mako/mangohud.d"
        )
        self.service.vkbasalt_layer_dir = Path(
            "/home/deck/.local/share/mako/vkbasalt.d"
        )
        # Characterized bytes must not depend on a Renderer installed on the
        # test host; these fixed paths can name a real SteamOS home.
        owner_patch = patch(
            "py_modules.mako_plugin.base_service.manifest_owner",
            return_value=None,
        )
        owner_patch.start()
        self.addCleanup(owner_patch.stop)

    def test_frame_generation_model_selection(self):
        self.assertEqual(ConfigurationManager.validate_config({})["frame_generation_model"], "mako-fg")
        for model in ("lossless-scaling", "mako-fg"):
            value = ConfigurationManager.validate_config({"frame_generation_model": model, "flow_scale": .6})
            self.assertEqual(value["frame_generation_model"], model)
            self.assertEqual(value["flow_scale"], .6)
        for invalid in ("", "unknown", 7, True):
            with self.subTest(invalid=invalid), self.assertRaises((ValueError, TypeError)):
                ConfigurationManager.validate_config({"frame_generation_model": invalid})

    def test_lsfg_model_selection(self):
        self.assertEqual(ConfigurationManager.validate_config({})["lsfg_model"], "lsfg-3.1")
        for model in ("lsfg-3.1", "lsfg-4.0"):
            self.assertEqual(ConfigurationManager.validate_config({"lsfg_model": model})["lsfg_model"], model)
        # Tester builds before the 5.9.0 release saved "lsfg-4"; it reads as LSFG 4.0.
        self.assertEqual(
            ConfigurationManager.validate_config({"lsfg_model": "lsfg-4"})["lsfg_model"], "lsfg-4.0"
        )
        for invalid in ("", "lsfg-5", "LSFG 3.1", "lsfg 3.1", 3.1, True):
            with self.subTest(invalid=invalid), self.assertRaises((ValueError, TypeError)):
                ConfigurationManager.validate_config({"lsfg_model": invalid})

    def test_mako_fg_mode_selection(self):
        self.assertEqual(ConfigurationManager.validate_config({})["mako_fg_mode"], "balanced")
        for mode in ("quality", "balanced", "performance", "extra-performance"):
            self.assertEqual(ConfigurationManager.validate_config({"mako_fg_mode": mode})["mako_fg_mode"], mode)
        for invalid in ("", "fast", 7, True):
            with self.subTest(invalid=invalid), self.assertRaises((ValueError, TypeError)):
                ConfigurationManager.validate_config({"mako_fg_mode": invalid})

    def test_overlay_is_off_by_default_and_saves_its_corner(self):
        defaults = ConfigurationManager.validate_config({})
        self.assertIs(defaults["overlay"], False)
        self.assertEqual(defaults["overlay_style"], "rectangle")
        self.assertEqual(defaults["overlay_bar_position"], "top")
        for key, invalid in (("overlay_style", "wide"), ("overlay_bar_position", "center")):
            with self.assertRaises(ValueError):
                ConfigurationManager.validate_config({key: invalid})
        self.assertEqual(defaults["overlay_position"], "top-left")
        self.assertEqual(defaults["overlay_size"], "medium")
        for size in ("small", "medium", "large"):
            self.assertEqual(ConfigurationManager.validate_config({"overlay_size": size})["overlay_size"], size)
        self.assertEqual(ConfigurationManager.validate_config({"overlay_size": " Medium "})["overlay_size"], "medium")
        for invalid in ("", "huge", 2, True):
            with self.subTest(invalid_size=invalid), self.assertRaises((ValueError, TypeError)):
                ConfigurationManager.validate_config({"overlay_size": invalid})
        for position in (
            "top-left", "top-center", "top-right", "center", "bottom-left", "bottom-center", "bottom-right",
        ):
            value = ConfigurationManager.validate_config({"overlay": True, "overlay_position": position})
            self.assertIs(value["overlay"], True)
            self.assertEqual(value["overlay_position"], position)
        self.assertEqual(
            ConfigurationManager.validate_config({"overlay_position": " Bottom-Right "})["overlay_position"],
            "bottom-right",
        )
        for invalid in ("", "centre", "middle", "bottom", 3, True):
            with self.subTest(invalid=invalid), self.assertRaises((ValueError, TypeError)):
                ConfigurationManager.validate_config({"overlay_position": invalid})
        data = ConfigurationManager.parse_toml_content_multi_profile(
            'version = 2\n[[profile]]\nname = "older"\nmultiplier = 2\n'
        )
        self.assertIs(data["profiles"]["older"]["overlay"], False)
        self.assertEqual(data["profiles"]["older"]["overlay_position"], "top-left")
        self.assertEqual(data["profiles"]["older"]["overlay_size"], "medium")
        self.assertEqual(data["profiles"]["older"]["overlay_opacity"], 100)
        self.assertEqual(data["profiles"]["older"]["overlay_style"], "rectangle")
        counter = ConfigurationManager.validate_config({"overlay_style": " FPS-Only ", "overlay_position": "top-right"})
        self.assertEqual(counter["overlay_style"], "fps-only")
        self.assertEqual(counter["overlay_position"], "top-right")
        data["profiles"]["older"]["overlay_style"] = "bar"
        data["profiles"]["older"]["overlay_bar_position"] = "bottom"
        data["profiles"]["older"]["overlay"] = True
        data["profiles"]["older"]["overlay_position"] = "top-center"
        data["profiles"]["older"]["overlay_size"] = "small"
        data["profiles"]["older"]["overlay_opacity"] = 45
        saved = ConfigurationManager.generate_toml_content_multi_profile(data)
        self.assertIn("overlay = true", saved)
        self.assertIn('overlay_style = "bar"', saved)
        self.assertIn('overlay_bar_position = "bottom"', saved)
        self.assertIn('overlay_position = "top-center"', saved)
        self.assertIn('overlay_size = "small"', saved)
        self.assertIn("overlay_opacity = 45", saved)
        self.assertEqual(ConfigurationManager.parse_toml_content_multi_profile(saved), data)

    def test_overlay_opacity_accepts_ten_to_one_hundred_percent(self):
        self.assertEqual(ConfigurationManager.validate_config({})["overlay_opacity"], 100)
        for opacity in (10, 55, 100, "70", 80.0):
            self.assertEqual(
                ConfigurationManager.validate_config({"overlay_opacity": opacity})["overlay_opacity"],
                int(opacity),
            )
        # The Renderer rejects fractions, so Decky must not truncate them.
        for invalid in (0, 9, 101, -5, "", "opaque", 57.5, True):
            with self.subTest(invalid=invalid), self.assertRaises((ValueError, TypeError)):
                ConfigurationManager.validate_config({"overlay_opacity": invalid})

    def test_profiles_before_the_model_selector_use_current_default_without_migration(self):
        data = ConfigurationManager.parse_toml_content_multi_profile(
            'version = 2\n[[profile]]\nname = "older"\nultra_performance = true\n'
            '[profile.handheld]\nperformance_mode = true\n[profile.docked]\nflow_scale = 0.5\n'
        )
        self.assertEqual(data["profiles"]["older"]["frame_generation_model"], "mako-fg")
        self.assertEqual(data["profiles"]["older"]["lsfg_model"], "lsfg-3.1")
        for variant in data.get("power_profiles", {}).get("older", {}).values():
            self.assertEqual(variant["frame_generation_model"], "mako-fg")
            self.assertEqual(variant["lsfg_model"], "lsfg-3.1")
        saved = ConfigurationManager.generate_toml_content_multi_profile(data)
        self.assertEqual(ConfigurationManager.parse_toml_content_multi_profile(saved), data)

    def test_pre_public_config_format_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "unsupported MAKO Renderer configuration version"):
            ConfigurationManager.parse_toml_content_multi_profile(
                'version = 1\n[global]\n[[game]]\nexe = "older"\n'
            )

    def test_saved_model_choices_are_not_confused_with_missing_defaults(self):
        data = ConfigurationManager.parse_toml_content_multi_profile('''version = 2
[[profile]]
name = "saved"
frame_generation_model = "lossless-scaling"
lsfg_model = "lsfg-4.0"
[profile.handheld]
frame_generation_model = "mako-fg"
[profile.docked]
performance_mode = true
lsfg_model = "lsfg-3.1"
''')
        self.assertEqual(data["profiles"]["saved"]["frame_generation_model"], "lossless-scaling")
        self.assertEqual(data["profiles"]["saved"]["lsfg_model"], "lsfg-4.0")
        self.assertEqual(data["power_profiles"]["saved"]["handheld"]["frame_generation_model"], "mako-fg")
        self.assertEqual(data["power_profiles"]["saved"]["handheld"]["lsfg_model"], "lsfg-4.0")
        self.assertEqual(data["power_profiles"]["saved"]["docked"]["frame_generation_model"], "lossless-scaling")
        self.assertEqual(data["power_profiles"]["saved"]["docked"]["lsfg_model"], "lsfg-3.1")
        saved = ConfigurationManager.generate_toml_content_multi_profile(data)
        self.assertEqual(ConfigurationManager.parse_toml_content_multi_profile(saved), data)

    def test_gpu_headroom_presets_and_recovery_exclusion(self):
        for reserve in (0, 5, 10, 15, 20):
            value = ConfigurationManager.validate_config({"gpu_headroom_percent": reserve})
            self.assertEqual(value["gpu_headroom_percent"], reserve)
        for invalid in (-5, 7, 21, 5.5, True, "ten"):
            with self.subTest(invalid=invalid), self.assertRaises((ValueError, TypeError)):
                ConfigurationManager.validate_config({"gpu_headroom_percent": invalid})
        value = ConfigurationManager.validate_config({"gpu_headroom_percent": 15, "dynamic_cadence_recovery": True})
        self.assertEqual(value["gpu_headroom_percent"], 0)
        self.assertEqual(ConfigurationManager.validate_config({})["gpu_headroom_percent"], 0)

    def test_partitioned_real_fps_accepts_high_refresh_splits(self):
        # Decky's slider and the configuration app offer Real FPS up to just
        # below a 1000 Hz refresh, so a profile they save must stay readable.
        for real_fps in (0, 240, 245, 495, 1000):
            with self.subTest(real_fps=real_fps):
                self.assertEqual(
                    ConfigurationManager.validate_config(
                        {"partitioned_real_fps": real_fps}
                    )["partitioned_real_fps"],
                    real_fps,
                )
        for invalid in (-1, 1001):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                ConfigurationManager.validate_config({"partitioned_real_fps": invalid})
        data = ConfigurationManager.parse_toml_content_multi_profile(
            'version = 2\n[[profile]]\nname = "fast"\npartitioned_real_fps = 360\nmultiplier = 2\n'
        )
        self.assertEqual(data["profiles"]["fast"]["partitioned_real_fps"], 360)
        saved = ConfigurationManager.generate_toml_content_multi_profile(data)
        self.assertIn("partitioned_real_fps = 360", saved)

    def test_default_profile_name_comes_from_the_shared_contract(self):
        self.assertEqual(DEFAULT_PROFILE_NAME, SHARED_DEFAULT_PROFILE_NAME)
        self.assertEqual(DEFAULT_PROFILE_NAME, "mako")

    def test_overlay_setting_preserves_saved_opt_out_and_defaults_existing_profiles(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "profile-wrapper-settings.json"
            path.write_text(json.dumps({"version": 1, "profiles": {
                "existing": {"force_alsa_audio": True},
                "opt-out": {"disable_steam_overlay": False},
            }}), encoding="utf-8")
            settings = profile_storage.read_wrapper_profile_settings(path, 1, _Logger())
            self.assertTrue(settings["existing"]["disable_steam_overlay"])
            self.assertTrue(settings["existing"]["force_alsa_audio"])
            self.assertFalse(settings["opt-out"]["disable_steam_overlay"])
            profile_storage.write_wrapper_profile_settings(
                path.parent, path, 1, settings,
                lambda destination, content, _mode: destination.write_text(content, encoding="utf-8"),
            )
            restored = profile_storage.read_wrapper_profile_settings(path, 1, _Logger())
            self.assertEqual(restored, settings)
            self.assertTrue(profile_storage.wrapper_settings_for_profile("new", restored)["disable_steam_overlay"])

    def test_profile_metadata_owner_preserves_the_persisted_shape(self):
        captured_processes = ["Game.exe"]
        metadata = {
            "old-name": profile_storage.profile_metadata_entry(
                "Old Name", "game", "12345", captured_processes
            )
        }
        captured_processes.append("LateMutation.exe")

        profile_storage.rename_profile_metadata(
            metadata, "old-name", "new-name", "New Name"
        )
        profile_storage.replace_captured_processes(
            metadata["new-name"], ["Game.exe", "Helper.exe"]
        )

        self.assertEqual(metadata, {
            "new-name": {
                "display_name": "New Name",
                "kind": "game",
                "steam_app_id": "12345",
                "captured_processes": ["Game.exe", "Helper.exe"],
            },
        })
        self.assertEqual(
            profile_storage.metadata_steam_app_id(metadata, "new-name"),
            "12345",
        )
        self.assertEqual(
            profile_storage.metadata_captured_processes(metadata, "new-name"),
            ["Game.exe", "Helper.exe"],
        )
        returned_processes = profile_storage.metadata_captured_processes(
            metadata, "new-name"
        )
        returned_processes.append("CallerMutation.exe")
        self.assertEqual(
            metadata["new-name"]["captured_processes"],
            ["Game.exe", "Helper.exe"],
        )

    def test_profile_transforms_do_not_alias_mutable_input_dictionaries(self):
        defaults = ConfigurationManager.get_defaults()
        game = {**defaults, "multiplier": 3}
        profile_data = ProfileData(
            current_profile="mako",
            profiles={"mako": defaults, "game": game},
            global_config={
                "dll": defaults["dll"],
                "allow_fp16": defaults["allow_fp16"],
            },
        )

        transformed = (
            ConfigurationManager.create_profile(profile_data, "Copy", "game"),
            ConfigurationManager.delete_profile(profile_data, "game"),
            ConfigurationManager.rename_profile(profile_data, "game", "Renamed"),
            ConfigurationManager.set_current_profile(profile_data, "game"),
        )
        for result in transformed:
            result["profiles"]["mako"]["multiplier"] = 4
            result["global_config"]["allow_fp16"] = False

        self.assertEqual(profile_data["profiles"]["mako"]["multiplier"], 2)
        self.assertTrue(profile_data["global_config"]["allow_fp16"])

    def test_default_wrapper_bytes_are_characterized(self):
        defaults = ConfigurationManager.get_defaults()
        content = self.service._generate_script_content(defaults)

        self.assertEqual(len(content.encode("utf-8")), 27721)
        self.assertEqual(
            _sha256(content),
            "bcbeac5ec1b6404b4f54cbc3993fa7db7f47a00a6d60f82b7f796c7961555288",
        )
        self.assertEqual(
            wrapper_generation.generate_script_content(
                defaults,
                self.service._wrapper_generation_context(),
            ),
            content,
        )

    def test_multi_profile_wrapper_bytes_are_characterized(self):
        defaults = ConfigurationManager.get_defaults()
        game_config = {
            **defaults,
            "active_in": "CoolGame.exe, launcher-safe",
            "multiplier": 3,
        }
        profile_data = ProfileData(
            current_profile="cool-game",
            profiles={
                "mako": defaults,
                "cool-game": game_config,
            },
            global_config={
                "dll": defaults["dll"],
                "allow_fp16": defaults["allow_fp16"],
            },
        )
        wrapper_settings = {
            "mako": self.service._wrapper_settings_defaults(),
            "cool-game": {
                **self.service._wrapper_settings_defaults(),
                "force_alsa_audio": True,
                "external_vulkan_layer": "mangohud",
            },
        }
        metadata = {
            "mako": {
                "display_name": "Default",
                "kind": "default",
                "steam_app_id": None,
                "captured_processes": [],
            },
            "cool-game": {
                "display_name": "Cool Game",
                "kind": "game",
                "steam_app_id": "12345",
                "captured_processes": ["CoolGame.exe"],
            },
        }

        with (
            patch.object(
                self.service,
                "_read_wrapper_profile_settings",
                return_value=wrapper_settings,
            ),
            patch.object(
                self.service,
                "_read_profile_metadata",
                return_value=metadata,
            ),
        ):
            content = self.service._generate_script_content_for_profile(
                profile_data
            )

        self.assertEqual(len(content.encode("utf-8")), 30760)
        self.assertEqual(
            _sha256(content),
            "581172d3d3b7c3a65c5b3810a2676bb78f7d6de56b0087a9843db92004532b24",
        )
        self.assertEqual(
            wrapper_generation.generate_profile_script_content(
                profile_data,
                wrapper_settings,
                metadata,
                self.service._wrapper_generation_context(),
            ),
            content,
        )

    def test_configuration_facade_preserves_wrapper_generation_seams(self):
        with (
            patch.object(
                self.service,
                "_generate_host_compatibility_guard_lines",
                return_value=["host guard"],
            ),
            patch.object(
                self.service,
                "_script_configuration_lines",
                return_value=["configuration"],
            ),
            patch.object(
                self.service,
                "_generate_layer_environment_lines",
                return_value=["layers"],
            ),
            patch.object(
                self.service,
                "_profile_selection_lines",
                return_value=["profile"],
            ),
        ):
            content = self.service._generate_script_content({})

        self.assertIn(
            "host guard\nconfiguration\nmako_vkbasalt_config=''\nlayers\nprofile\n",
            content,
        )

    def test_renderer_profile_settings_remain_toml_only(self):
        scaling = {
            **ConfigurationManager.get_defaults(),
            "frame_generation_provisioned": False,
            "scaling_enabled": True,
            "scaling_factor": 1.8,
            "scaling_supersampling": True,
            "scaling_sharpness": 0.7,
            "swapchain_image_count_compatibility": True,
            "extra_swapchain_image": True,
            "mailbox_presentation_compatibility": True,
        }

        toml_content = ConfigurationManager.generate_toml_content(scaling)
        wrapper_content = self.service._generate_script_content(scaling)
        wrapper_settings = self.service._wrapper_settings_defaults()

        self.assertIn("frame_generation_provisioned = false", toml_content)
        self.assertIn("scaling_enabled = true", toml_content)
        self.assertIn("scaling_factor = 1.8", toml_content)
        self.assertIn("scaling_supersampling = true", toml_content)
        self.assertIn("scaling_sharpness = 0.7", toml_content)
        self.assertIn(
            "swapchain_image_count_compatibility = true", toml_content
        )
        self.assertIn("extra_swapchain_image = true", toml_content)
        self.assertIn(
            "mailbox_presentation_compatibility = true", toml_content
        )
        for field in (
            "frame_generation_provisioned",
            "scaling_enabled",
            "scaling_factor",
            "scaling_supersampling",
            "scaling_sharpness",
            "swapchain_image_count_compatibility",
            "extra_swapchain_image",
            "mailbox_presentation_compatibility",
        ):
            with self.subTest(field=field):
                self.assertNotIn(field, wrapper_settings)
                self.assertNotIn(field, wrapper_content.lower())
        self.assertNotIn("MAKO_SCALING", wrapper_content)

    def test_unsupported_host_passthrough_bytes_are_characterized(self):
        lines = [
            "#!/bin/bash",
            self.service._WRAPPER_FORMAT_MARKER,
            self.service._HOST_COMPATIBILITY_MARKER,
            "# MAKO Renderer is unavailable for this native host in this release.",
            *self.service._generate_unsupported_host_passthrough_lines(),
        ]
        content = "\n".join(lines) + "\n"

        self.assertEqual(len(content.encode("utf-8")), 515)
        self.assertEqual(
            _sha256(content),
            "70ec9d84523dffc7306dd2bb436db198ed3994b64302c78679dc112b078fa5b0",
        )

    def test_profile_sidecar_bytes_are_characterized(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            self.service.config_dir = Path(temp_dir)
            # setUp names /home/deck; keep a real configuration there out of the test.
            self.service.config_file_path = self.service.config_dir / "conf.toml"
            self.service.wrapper_profile_settings_path = (
                self.service.config_dir / "profile-wrapper-settings.json"
            )
            self.service.profile_metadata_path = (
                self.service.config_dir / "profile-metadata.json"
            )
            self.service._write_wrapper_profile_settings({
                "cool-game": {
                    "force_alsa_audio": True,
                    "external_vulkan_layer": "mangohud",
                    "retired_option": "discarded",
                },
            })
            self.service._write_profile_metadata({
                "cool-game": {
                    "display_name": "Cool Game",
                    "kind": "game",
                    "steam_app_id": "12345",
                    "captured_processes": ["CoolGame.exe"],
                },
            })
            wrapper_content = self.service.wrapper_profile_settings_path.read_text(
                encoding="utf-8"
            )
            metadata_content = self.service.profile_metadata_path.read_text(
                encoding="utf-8"
            )

        stored_wrapper_settings = json.loads(wrapper_content)["profiles"][
            "cool-game"
        ]
        self.assertNotIn("retired_option", stored_wrapper_settings)
        self.assertFalse(stored_wrapper_settings["vkbasalt_manage_custom_shaders"])
        self.assertFalse(stored_wrapper_settings["mangohud_count_real_frames"])
        self.assertTrue(stored_wrapper_settings["zink_gamescope_composition"])
        self.assertEqual(
            _sha256(wrapper_content),
            "10adac0e4424db51e137608dd45f2d409d501a67f2250bcfdfde7a0bdd0eb64b",
        )
        self.assertEqual(
            _sha256(metadata_content),
            "11e17020c31dbb6c868fd268eb26715dfcd7cefe8bbaff3e47c709a4df573147",
        )


if __name__ == "__main__":
    unittest.main()

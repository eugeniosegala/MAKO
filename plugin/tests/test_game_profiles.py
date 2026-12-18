"""Regression tests for persistent game/process profiles and isolation."""

import json
import os
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch


class _Logger:
    def __getattr__(self, _name):
        return lambda *_args, **_kwargs: None


sys.modules.setdefault("decky", SimpleNamespace(logger=_Logger()))

from py_modules.mako_plugin import configuration as configuration_module  # noqa: E402
from py_modules.mako_plugin import managed_files as managed_files_module  # noqa: E402
from py_modules.mako_plugin.config_schema import (  # noqa: E402
    ConfigurationManager,
    ProfileData,
)
from py_modules.mako_plugin.configuration import ConfigurationService  # noqa: E402
from py_modules.mako_plugin.process_detection import (  # noqa: E402
    detect_processes_for_steam_app,
    is_matchable_process_name,
    process_belongs_to_steam_app,
)
from py_modules.mako_plugin.launcher_exclusions_generated import (  # noqa: E402
    EXCLUDED_WINDOWS_LAUNCHERS,
)


class GameProfileTests(unittest.TestCase):
    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp_dir.cleanup)
        root = Path(self.temp_dir.name)
        self.service = ConfigurationService(logger=_Logger(), development_build=False)
        self.service.config_dir = root / "config"
        self.service.config_file_path = self.service.config_dir / "conf.toml"
        self.service.wrapper_profile_settings_path = (
            self.service.config_dir / "profile-wrapper-settings.json"
        )
        self.service.profile_metadata_path = (
            self.service.config_dir / "profile-metadata.json"
        )
        self.service.mako_script_path = root / "bin" / "mako-run"
        self.test_bin_dir = root / "test-bin"
        self.test_bin_dir.mkdir()
        test_uname = self.test_bin_dir / "uname"
        test_uname.write_text("#!/bin/sh\nprintf 'x86_64\\n'\n", encoding="utf-8")
        test_uname.chmod(0o755)
        self.service.local_share_dir = root / "implicit_layer.d"
        self.service.mako_script_path.parent.mkdir(parents=True)
        # Keep the wrapper's Renderer tools away from this machine's install.
        self.service.user_home = root / "home"
        self.service.standalone_install_prefix = root / "standalone"

        defaults = ConfigurationManager.get_defaults()
        self.profile_data = ProfileData(
            current_profile="mako",
            profiles={"mako": defaults},
            global_config={
                "dll": defaults["dll"],
                "allow_fp16": defaults["allow_fp16"],
            },
        )
        self.service._save_profile_data(self.profile_data)

    def test_refresh_reloads_shader_files_without_changing_profile_or_selection(self):
        from py_modules.mako_plugin import profile_storage
        path = self.service._vkbasalt_config_path("mako")
        path.parent.mkdir(parents=True, exist_ok=True)
        content = 'effects = Tone:cas\nTone = /tmp/tone.fx\n# includes\nreshadeIncludePath = /tmp/include\n'
        path.write_text(content)
        before = self.service.config_file_path.read_bytes()
        result = self.service.reload_profile_shaders("mako")
        self.assertTrue(result["success"], result)
        self.assertIn("makoReloadGeneration = 1\n", path.read_text())
        self.assertIn("Tone = /tmp/tone.fx\n", path.read_text())
        self.assertIn("# includes\nreshadeIncludePath = /tmp/include\n", path.read_text())
        self.assertEqual(result["config"]["vkbasalt_shader"], "custom/Tone")
        self.assertTrue(self.service.reload_profile_shaders("mako")["success"])
        self.assertIn("makoReloadGeneration = 2\n", path.read_text())
        self.assertEqual(self.service.config_file_path.read_bytes(), before)
        self.assertFalse(self.service.reload_profile_shaders("missing")["success"])
        for raw, expected in [("4\nmakoReloadGeneration = 9", "10"),
                              ("18446744073709551615", "0"),
                              ("18446744073709551616", "1"), ("invalid", "1")]:
            self.assertEqual(profile_storage.reload_vkbasalt_content(f"makoReloadGeneration = {raw}\n"),
                             f"makoReloadGeneration = {expected}\n")
        self.assertEqual(profile_storage.custom_shader_effects('makoReloadGeneration = /tmp/evil.fx\n'), [])
        with patch.object(configuration_module, "write_managed_text_atomically", side_effect=OSError("write failed")):
            self.assertFalse(self.service.reload_profile_shaders("mako")["success"])
        original = path.read_bytes()
        with patch.object(self.service, "_update_profile_config_fields", return_value={"success": False, "error": "sidecar failed"}):
            self.assertFalse(self.service.reload_profile_shaders("mako")["success"])
        self.assertEqual(path.read_bytes(), original)

    def test_reset_restores_defaults_and_keeps_identity_and_advanced_shaders(self):
        source = Path(self.temp_dir.name) / "tone.fx"
        source.write_text("// user source", encoding="utf-8")
        self.assertTrue(self.service.update_profile_config_fields("mako", {"allow_fp16": False})["success"])
        name = self.service.create_profile("Racing Game", "mako")["profile_name"]
        self.assertTrue(self.service.update_profile_config_fields(name, {
            "active_in": "Racer.exe", "target_fps": 60, "multiplier": 4, "gpu": "GPU A",
            "external_vulkan_layer": "vkbasalt", "disable_steam_overlay": False,
            "vkbasalt_sharpening": "dls", "vkbasalt_sharpness": 0.9, "vkbasalt_antialiasing": "smaa",
        })["success"])
        custom = self.service.add_profile_shader(name, str(source))["custom_shader_effects"][0]["id"]
        self.assertTrue(self.service.update_profile_config_fields(name, {"vkbasalt_shader": f"vibrance:{custom}"})["success"])
        shader_path = self.service._vkbasalt_config_path(name)
        advanced = "makoShader_00_00_0 = 0.25\n# advanced\nreshadeIncludePath = /tmp/includes\n"
        shader_path.write_text(shader_path.read_text() + advanced, encoding="utf-8")
        self.assertTrue(self.service.set_profile_power_modes(name, True)["success"])
        self.assertTrue(self.service.update_profile_config_fields(name, {"target_fps": 144}, "docked")["success"])
        metadata = json.loads(self.service.profile_metadata_path.read_text())["profiles"][name]
        default_profile = self.service.get_profile_config("mako")["config"]

        toml = self.service.config_file_path.read_bytes()
        with patch.object(self.service, "_write_wrapper_profile_settings", side_effect=OSError("sidecar failed")):
            self.assertFalse(self.service.reset_profile_config(name)["success"])
        self.assertEqual(toml, self.service.config_file_path.read_bytes())

        result = self.service.reset_profile_config(name)
        self.assertTrue(result["success"], result)
        self.assertFalse(result["separate_power_modes"])
        expected = {
            **ConfigurationManager.get_defaults(),
            "active_in": "Racer.exe",
            "allow_fp16": False,
            "vkbasalt_manage_custom_shaders": True,
        }
        for mode in ("", "shared", "handheld", "docked"):
            self.assertEqual(expected, self.service.get_profile_config(name, mode)["config"])
        self.assertNotIn(name, self.service._get_profile_data().get("power_profiles", {}))
        self.assertEqual(metadata, json.loads(self.service.profile_metadata_path.read_text())["profiles"][name])
        self.assertEqual(default_profile, self.service.get_profile_config("mako")["config"])
        # Basic controls reset and every effect is unticked; custom shaders and
        # advanced lines, shader parameters included, stay in the file.
        content = shader_path.read_text()
        effects = next(line for line in content.splitlines() if line.startswith("effects"))
        self.assertNotIn("makoVibrance", effects)
        self.assertNotIn(custom.removeprefix("custom/"), effects)
        self.assertNotIn("smaa", effects)
        self.assertIn(advanced, content)
        self.assertEqual([custom], [effect["id"] for effect in result["custom_shader_effects"]])
        self.assertEqual("// user source", source.read_text())
        self.assertFalse(self.service.reset_profile_config("missing")["success"])

        # Default keeps its shaders in vkBasalt's global file, under the same rules.
        self.assertTrue(self.service.update_profile_config_fields("mako", {
            "external_vulkan_layer": "vkbasalt", "vkbasalt_shader": "vibrance", "target_fps": 60,
        })["success"])
        global_path = self.service.vkbasalt_global_config_path
        global_path.write_text(global_path.read_text() + advanced, encoding="utf-8")
        result = self.service.reset_profile_config("mako")
        self.assertTrue(result["success"], result)
        self.assertEqual({**expected, "active_in": ""}, result["config"])
        content = global_path.read_text()
        effects = next(line for line in content.splitlines() if line.startswith("effects"))
        self.assertNotIn("makoVibrance", effects)
        self.assertIn(advanced, content)

        # MangoHud shares the external layer setting and resets with it.
        self.assertTrue(self.service.update_profile_config_fields("mako", {
            "external_vulkan_layer": "mangohud", "mangohud_count_real_frames": True,
        })["success"])
        config = self.service.reset_profile_config("mako")["config"]
        self.assertEqual(("", False), (config["external_vulkan_layer"], config["mangohud_count_real_frames"]))
        self.assertEqual(["mako", name], list(self.service._get_profile_data()["profiles"]))

    def test_delete_selected_custom_shaders_preserves_sources_and_other_profiles(self):
        source = Path(self.temp_dir.name) / "tone.fx"
        source.write_text("// user source", encoding="utf-8")
        path = self.service._vkbasalt_config_path("mako")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(
            'effects = "Tone:makoVibrance:Other:cas" # chain\n'
            'Tone = /tmp/old.fx\n' + f'Tone = "{source}" # duplicate\n'
            'Other = /tmp/other.fx\n'
            '# advanced\nreshadeIncludePath = /tmp/includes\ncustomOption = keep\n',
            encoding="utf-8",
        )
        self.assertTrue(self.service.create_profile("clone", "mako")["success"])
        clone_path = self.service._vkbasalt_config_path("clone")
        clone_content = clone_path.read_text()
        self.assertTrue(self.service.set_profile_power_modes("mako", True)["success"])
        self.assertTrue(self.service.update_profile_config_fields("mako", {"target_fps": 60}, "handheld")["success"])
        self.assertTrue(self.service.update_profile_config_fields("mako", {"target_fps": 144}, "docked")["success"])
        result = self.service.delete_profile_shaders("mako", ["custom/Tone"])
        self.assertTrue(result["success"], result)
        self.assertEqual(result["config"]["vkbasalt_shader"], "vibrance:custom/Other")
        self.assertEqual([effect["id"] for effect in result["custom_shader_effects"]], ["custom/Other"])
        content = path.read_text()
        self.assertNotIn("Tone", content)
        self.assertIn("makoVibrance", content)
        self.assertIn("# chain", content)
        self.assertIn("# advanced\nreshadeIncludePath = /tmp/includes\ncustomOption = keep", content)
        self.assertEqual(source.read_text(), "// user source")
        self.assertEqual(clone_path.read_text(), clone_content)
        for mode, target in [("handheld", 60), ("docked", 144)]:
            config = self.service.get_profile_config("mako", mode)["config"]
            self.assertEqual(config["target_fps"], target)
            self.assertEqual(config["vkbasalt_shader"], "vibrance:custom/Other")
        # Selected IDs whose definitions went missing can be cleaned up too.
        self.service.update_profile_config_fields("mako", {"vkbasalt_shader": "custom/Missing:vibrance:custom/Other"})
        result = self.service.delete_profile_shaders("mako", ["custom/Missing", "custom/Other"])
        self.assertEqual(result["config"]["vkbasalt_shader"], "vibrance")
        self.assertEqual(result["custom_shader_effects"], [])
        # A missing FX definition must not turn an unrelated option into a file reference.
        path.write_text(path.read_text() + 'FormerShader = disabled\n')
        self.service.update_profile_config_fields("mako", {"vkbasalt_shader": "custom/FormerShader"})
        result = self.service.delete_profile_shaders("mako", ["custom/FormerShader"])
        self.assertEqual(result["config"]["vkbasalt_shader"], "none")
        self.assertIn("FormerShader = disabled", path.read_text())

    def test_shader_deletion_rejects_reserved_ids_and_ignores_unselected_entries(self):
        path = self.service._vkbasalt_config_path("mako")
        path.parent.mkdir(parents=True, exist_ok=True)
        content = 'Other = /tmp/other.fx\ncustomOption = keep\n'
        path.write_text(content)
        for ids in (["vibrance"], ["custom/makoVibrance"], ["custom/cas"],
                    ["custom/reshadeIncludePath"], ["custom/customOption\n"], "custom/Other", [None]):
            result = self.service.delete_profile_shaders("mako", ids)
            self.assertFalse(result["success"], ids)
            self.assertEqual(path.read_text(), content)
        self.assertFalse(self.service.delete_profile_shaders("missing", ["custom/Other"])["success"])
        for ids in ([], ["custom/Other"]):
            self.assertTrue(self.service.delete_profile_shaders("mako", ids)["success"])
            self.assertEqual(path.read_text(), content)

    def test_shader_deletion_rolls_back_file_and_selection_after_sidecar_failure(self):
        path = self.service._vkbasalt_config_path("mako")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('effects = Tone:cas\nTone = /tmp/tone.fx\n')
        self.service.update_profile_config_fields("mako", {"vkbasalt_shader": "custom/Tone"})
        paths = [path, self.service.config_file_path,
                 self.service.wrapper_profile_settings_path, self.service.mako_script_path]
        original = {file: file.read_bytes() for file in paths}
        real_write = self.service._write_file
        def fail_sidecar(file, *args, **kwargs):
            if file == self.service.wrapper_profile_settings_path:
                raise OSError("injected sidecar failure")
            return real_write(file, *args, **kwargs)
        with patch.object(self.service, "_write_file", side_effect=fail_sidecar):
            result = self.service.delete_profile_shaders("mako", ["custom/Tone"])
        self.assertFalse(result["success"])
        self.assertIn("injected sidecar failure", result["error"])
        for file, content in original.items():
            self.assertEqual(file.read_bytes(), content)
        self.assertEqual(self.service.get_profile_config("mako")["config"]["vkbasalt_shader"], "custom/Tone")

    def test_custom_shaders_are_discovered_managed_and_copied_per_profile(self):
        content = ('# preserve\neffects = "Tone_A:makoVibrance:ToneB:cas" # selected\n'
                   'Tone_A = "/tmp/a # colour.fx" # source\nToneB = /tmp/b.FX\n'
                   'makoVibrance = /tmp/bundled.fx\nignored = /tmp/not.fx\n'
                   'reshadeIncludePath = /tmp/includes.fx\nreshadeTexturePath = /tmp/textures.fx\n'
                   'ignored = disabled\n# disabled = /tmp/disabled.fx\ncustomOption = keep\n')
        self.assertEqual(configuration_module.profile_storage.custom_shader_effects('Backslash = "/tmp/a\\n.fx"\n')[0]["path"], '/tmp/a\\n.fx')
        path = self.service._vkbasalt_config_path("mako")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        self.assertEqual(self.service.get_profile_config("mako")["config"]["vkbasalt_shader"], "custom/Tone_A:vibrance:custom/ToneB")
        self.assertTrue(self.service.update_profile_config_fields("mako", {
            "external_vulkan_layer": "vkbasalt", "vkbasalt_sharpness": 0.6,
        })["success"])
        read = self.service.get_profile_config("mako")
        self.assertEqual(read["config"]["vkbasalt_shader"], "custom/Tone_A:vibrance:custom/ToneB")
        self.assertFalse(read["config"]["vkbasalt_manage_custom_shaders"])
        unrelated = self.service.update_profile_config_fields("mako", {"vkbasalt_sharpness": 0.7})
        self.assertEqual(unrelated["config"]["vkbasalt_shader"], read["config"]["vkbasalt_shader"])
        self.assertEqual(unrelated["custom_shader_effects"], read["custom_shader_effects"])
        self.assertEqual(read["custom_shader_effects"], [
            {"id": "custom/ToneB", "name": "ToneB", "path": "/tmp/b.FX"},
            {"id": "custom/Tone_A", "name": "Tone_A", "path": "/tmp/a # colour.fx"},
        ])
        self.assertTrue(self.service.set_profile_power_modes("mako", True)["success"])
        mode_result = self.service.update_profile_config_fields("mako", {"target_fps": 60}, "handheld")
        self.assertEqual(mode_result["config"]["vkbasalt_shader"], read["config"]["vkbasalt_shader"])
        self.assertEqual(mode_result["config"]["target_fps"], 60)
        result = self.service.update_profile_config_fields("mako", {
            "vkbasalt_shader": "custom/ToneB:vibrance:custom/Tone_A",
        })
        self.assertTrue(result["success"], result)
        self.assertTrue(result["config"]["vkbasalt_manage_custom_shaders"])
        self.assertIn("effects = ToneB:makoVibrance:Tone_A:cas # selected", path.read_text())
        clone = self.service.create_profile("Shader Copy", "mako")
        self.assertTrue(clone["success"], clone)
        copied = self.service.get_profile_config(clone["profile_name"])
        self.assertEqual(copied["custom_shader_effects"], read["custom_shader_effects"])
        self.assertEqual(copied["config"]["vkbasalt_shader"], "custom/ToneB:vibrance:custom/Tone_A")
        path.write_text(path.read_text().replace("ToneB = /tmp/b.FX\n", ""), encoding="utf-8")
        self.assertTrue(self.service.update_profile_config_fields("mako", {"vkbasalt_shader": "none"})["success"])
        self.assertIn("effects = cas # selected", path.read_text())
        self.assertIn('Tone_A = "/tmp/a # colour.fx" # source', path.read_text())
        self.assertIn("customOption = keep", path.read_text())
        self.assertEqual(self.service.get_profile_config(clone["profile_name"])["config"]["vkbasalt_shader"], copied["config"]["vkbasalt_shader"])
        with patch.object(configuration_module, "detect_processes_for_steam_app", return_value=["ShaderGame.exe"]):
            captured = self.service.capture_game_profile("12345", "Shader Game", clone["profile_name"])
        self.assertTrue(captured["success"], captured)
        captured_read = self.service.get_profile_config(captured["profile_name"])
        self.assertEqual(captured_read["custom_shader_effects"], copied["custom_shader_effects"])
        self.assertEqual(captured_read["config"]["vkbasalt_shader"], copied["config"]["vkbasalt_shader"])


    def test_add_custom_shader_references_file_without_enabling_it(self):
        shader = Path(self.temp_dir.name) / "Tone # local.fx"
        shader.write_text("// synthetic shader fixture\n", encoding="utf-8")
        path = self.service._vkbasalt_config_path("mako")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("CustomTonelocal = reserved\n# retain\n", encoding="utf-8")
        result = self.service.add_profile_shader("mako", str(shader))
        self.assertTrue(result["success"], result)
        self.assertEqual(result["custom_shader_effects"], [{
            "id": "custom/CustomTonelocal2", "name": "CustomTonelocal2", "path": str(shader),
        }])
        self.assertEqual(result["config"]["vkbasalt_shader"], "none")
        original = path.read_text()
        self.assertTrue(self.service.add_profile_shader("mako", str(shader))["success"])
        self.assertEqual(path.read_text(), original)
        for profile, file in (("missing", str(shader)), ("mako", str(shader) + ".missing"), ("mako", str(path))):
            self.assertFalse(self.service.add_profile_shader(profile, file)["success"])
        self.assertEqual(path.read_text(), original)

    def test_vkbasalt_effect_stack_validation(self):
        defaults = ConfigurationManager.get_defaults()
        valid = ConfigurationManager.validate_config({
            **defaults,
            "vkbasalt_shader": "HDR_LOOK:clarity:vibrance:levels_plus",
        })
        self.assertEqual(
            valid["vkbasalt_shader"],
            "hdr_look:clarity:vibrance:levels_plus",
        )
        self.assertEqual(ConfigurationManager.validate_config({**defaults, "vkbasalt_shader": "VIBRANCE:custom/Tone_A"})["vkbasalt_shader"], "vibrance:custom/Tone_A")
        for value in ("custom/Tone_A:custom/Tone_A", "custom/../unsafe", "hdr_look:hdr_look", "none:vibrance", "clarity:", "unknown"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                ConfigurationManager.validate_config({
                    **defaults,
                    "vkbasalt_shader": value,
                })

    def test_qt_effect_stack_sidecar_round_trips_through_decky(self):
        self.service.wrapper_profile_settings_path.write_text(
            json.dumps({
                "version": 1,
                "profiles": {
                    "mako": {
                        "external_vulkan_layer": "vkbasalt",
                        "vkbasalt_sharpening": "cas",
                        "vkbasalt_antialiasing": "fxaa",
                        "vkbasalt_shader": "technicolor2:clarity",
                    },
                },
            }),
            encoding="utf-8",
        )

        loaded = self.service.get_profile_config("mako")["config"]
        self.assertEqual(loaded["vkbasalt_shader"], "technicolor2:clarity")
        self.assertTrue(self.service.update_profile_config_fields(
            "mako", {"vkbasalt_shader": "clarity:levels_plus"}
        )["success"])
        stored = json.loads(
            self.service.wrapper_profile_settings_path.read_text(
                encoding="utf-8"
            )
        )
        self.assertEqual(
            stored["profiles"]["mako"]["vkbasalt_shader"],
            "clarity:levels_plus",
        )
        self.assertIn(
            "effects = fxaa:makoClarity:makoLevelsPlus:cas",
            self.service.vkbasalt_global_config_path.read_text(
                encoding="utf-8"
            ),
        )

    def test_profile_save_failure_preserves_existing_renderer_config(self):
        original = self.service.config_file_path.read_text(encoding="utf-8")
        updated = ProfileData(
            current_profile="mako",
            profiles={
                "mako": {
                    **self.profile_data["profiles"]["mako"],
                    "multiplier": 3,
                },
            },
            global_config=dict(self.profile_data["global_config"]),
        )

        with patch.object(
                managed_files_module.os,
                "fsync",
                side_effect=OSError("simulated write failure"),
        ):
            with self.assertRaisesRegex(OSError, "atomically replace"):
                self.service._save_profile_data(updated)

        self.assertEqual(
            self.service.config_file_path.read_text(encoding="utf-8"),
            original,
        )
        self.assertEqual(
            list(self.service.config_dir.glob(".conf.toml.*")),
            [],
        )

    def test_initial_metadata_migration_is_idempotent_and_keeps_renderer_config(self):
        original = self.service.config_file_path.read_text(encoding="utf-8")

        self.assertTrue(self.service.migrate_profile_metadata_if_needed())
        self.assertFalse(self.service.migrate_profile_metadata_if_needed())

        payload = json.loads(self.service.profile_metadata_path.read_text(encoding="utf-8"))
        self.assertEqual(payload["version"], 1)
        self.assertEqual(payload["profiles"]["mako"]["kind"], "default")
        self.assertEqual(
            self.service.config_file_path.read_text(encoding="utf-8"), original
        )

    def test_unknown_profile_options_are_inert_then_removed_on_canonical_save(self):
        content = "\n".join([
            "version = 2",
            '# decky-current-profile = "mako"',
            "[global]",
            "allow_fp16 = true",
            'removed_global_option = "inert"',
            "[[profile]]",
            'name = "mako"',
            "multiplier = 3",
            "removed_profile_option = true",
            "",
        ])

        profile_data = ConfigurationManager.parse_toml_content_multi_profile(content)

        self.assertEqual(profile_data["profiles"]["mako"]["multiplier"], 3)
        self.assertNotIn("removed_profile_option", profile_data["profiles"]["mako"])
        self.assertNotIn("removed_global_option", profile_data["global_config"])

        rewritten = ConfigurationManager.generate_toml_content_multi_profile(
            profile_data
        )
        self.assertNotIn("removed_profile_option", rewritten)
        self.assertNotIn("removed_global_option", rewritten)

    def test_motion_boost_level_one_migrates_and_all_slider_stops_round_trip(self):
        for saved, expected in (("mild", "medium"), ("off", "off"), ("medium", "medium"),
                                ("strong", "strong"), ("extreme", "extreme")):
            with self.subTest(saved=saved):
                config = ConfigurationManager.parse_toml_content_multi_profile(
                    f'version = 2\n[[profile]]\nname = "mako"\nfg_motion_boost = "{saved}"\n'
                )
                self.assertEqual(config["profiles"]["mako"]["fg_motion_boost"], expected)
                rewritten = ConfigurationManager.generate_toml_content_multi_profile(config)
                self.assertIn(f'fg_motion_boost = "{expected}"', rewritten)

    def test_retired_mako_fg_camera_view_key_is_inert(self):
        # The Camera View setting was removed. Profiles saved with it, power
        # profiles and values the old parser would reject included, keep
        # loading with their mapped controls.
        content = "\n".join([
            "version = 2",
            "[global]",
            "allow_fp16 = true",
            "[[profile]]",
            'name = "mako"',
            "multiplier = 3",
            'fg_camera_input = "mouse"',
            'fg_movement_input = "wasd"',
            'fg_motion_boost = "extreme"',
            'fg_camera_view = "first-person"',
            "[profile.handheld]",
            "multiplier = 2",
            'fg_camera_view = "top-down"',
            "[profile.docked]",
            "multiplier = 4",
            "fg_camera_view = 3",
            "",
        ])

        profile_data = ConfigurationManager.parse_toml_content_multi_profile(content)

        profile = profile_data["profiles"]["mako"]
        self.assertEqual(profile["multiplier"], 3)
        self.assertEqual(profile["fg_camera_input"], "mouse")
        self.assertEqual(profile["fg_movement_input"], "wasd")
        self.assertEqual(profile["fg_motion_boost"], "extreme")
        power = profile_data["power_profiles"]["mako"]
        self.assertEqual(power["handheld"]["multiplier"], 2)
        self.assertEqual(power["docked"]["multiplier"], 4)
        self.assertNotIn("fg_camera_view", profile)
        self.assertNotIn("fg_camera_view", power["handheld"])
        self.assertNotIn("fg_camera_view", power["docked"])

        rewritten = ConfigurationManager.generate_toml_content_multi_profile(
            profile_data
        )
        self.assertNotIn("fg_camera_view", rewritten)
        self.assertIn('fg_camera_input = "mouse"', rewritten)
        self.assertIn('fg_movement_input = "wasd"', rewritten)
        self.assertIn('fg_motion_boost = "extreme"', rewritten)

    def test_missing_steady_cap_uses_current_default_for_existing_profiles(self):
        content = "\n".join([
            "version = 2",
            "[global]",
            "allow_fp16 = true",
            "[[profile]]",
            'name = "mako"',
            "adaptive = true",
            "",
        ])

        self.assertTrue(
            ConfigurationManager.get_defaults()["adaptive_auto_base_fps_cap"]
        )
        profile_data = ConfigurationManager.parse_toml_content_multi_profile(content)
        self.assertTrue(
            profile_data["profiles"]["mako"]["adaptive_auto_base_fps_cap"]
        )

    def test_missing_scaling_fields_are_inert_for_existing_profiles(self):
        content = "\n".join([
            "version = 2",
            "[global]",
            "allow_fp16 = true",
            "[[profile]]",
            'name = "mako"',
            "frame_generation_enabled = false",
            "",
        ])

        profile = ConfigurationManager.parse_toml_content_multi_profile(
            content
        )["profiles"]["mako"]

        self.assertFalse(profile["scaling_enabled"])
        self.assertEqual(profile["scaling_factor"], 1.5)
        self.assertEqual(profile["scaling_sharpness"], 0.8)
        self.assertTrue(profile["frame_generation_provisioned"])
        self.assertFalse(profile["frame_generation_enabled"])

    def test_explicit_fractional_choice_is_preserved_for_existing_profiles(self):
        content = "\n".join([
            "version = 2",
            "[global]",
            "allow_fp16 = true",
            "[[profile]]",
            'name = "mako"',
            "adaptive = true",
            "adaptive_auto_base_fps_cap = false",
            "",
        ])

        profile_data = ConfigurationManager.parse_toml_content_multi_profile(content)

        self.assertFalse(
            profile_data["profiles"]["mako"]["adaptive_auto_base_fps_cap"]
        )
        self.assertEqual(
            profile_data["profiles"]["mako"][
                "adaptive_fractional_real_frame_priority"
            ],
            "auto",
        )

    def test_fractional_real_frame_priority_is_validated_and_persisted(self):
        defaults = ConfigurationManager.get_defaults()
        self.assertEqual(
            defaults["adaptive_fractional_real_frame_priority"], "auto"
        )

        configured = ConfigurationManager.validate_config({
            **defaults,
            "adaptive_fractional_real_frame_priority": "VERY-HIGH",
        })
        self.assertEqual(
            configured["adaptive_fractional_real_frame_priority"], "very-high"
        )
        content = ConfigurationManager.generate_toml_content(configured)
        self.assertIn(
            'adaptive_fractional_real_frame_priority = "very-high"', content
        )
        self.assertEqual(
            ConfigurationManager.parse_toml_content(content)[
                "adaptive_fractional_real_frame_priority"
            ],
            "very-high",
        )

        with self.assertRaisesRegex(ValueError, "must be one of"):
            ConfigurationManager.validate_config({
                **defaults,
                "adaptive_fractional_real_frame_priority": "maximum",
            })

    def test_rpc_validation_discards_unknown_profile_options(self):
        validated = ConfigurationManager.validate_config({
            **ConfigurationManager.get_defaults(),
            "removed_profile_option": True,
        })

        self.assertNotIn("removed_profile_option", validated)

    def test_dynamic_cadence_recovery_disables_both_base_caps(self):
        validated = ConfigurationManager.validate_config({
            **ConfigurationManager.get_defaults(),
            "adaptive": True,
            "adaptive_auto_base_fps_cap": True,
            "adaptive_fractional_real_frame_priority": "high",
            "base_fps_cap": 30,
            "dynamic_cadence_recovery": True,
        })

        self.assertFalse(validated["adaptive_auto_base_fps_cap"])
        self.assertEqual(
            validated["adaptive_fractional_real_frame_priority"], "auto"
        )
        self.assertEqual(validated["base_fps_cap"], 0)

        fixed = ConfigurationManager.validate_config({
            **validated,
            "adaptive": False,
            "adaptive_auto_base_fps_cap": True,
            "base_fps_cap": 30,
        })
        self.assertFalse(fixed["adaptive_auto_base_fps_cap"])
        self.assertEqual(fixed["base_fps_cap"], 0)

    def test_dynamic_cadence_probe_interval_is_validated_and_persisted(self):
        defaults = ConfigurationManager.get_defaults()
        self.assertEqual(defaults["dynamic_cadence_probe_interval_seconds"], 2.0)

        for interval in (0.1, 0.2, 0.25, 0.5):
            with self.subTest(interval=interval):
                configured = ConfigurationManager.validate_config({
                    **defaults,
                    "dynamic_cadence_probe_interval_seconds": interval,
                })
                content = ConfigurationManager.generate_toml_content(configured)
                self.assertIn(
                    f"dynamic_cadence_probe_interval_seconds = {interval}",
                    content,
                )
                self.assertEqual(
                    ConfigurationManager.parse_toml_content(content)[
                        "dynamic_cadence_probe_interval_seconds"
                    ],
                    interval,
                )

        for invalid in (0.09, 4):
            with self.subTest(invalid=invalid), self.assertRaisesRegex(
                ValueError,
                "dynamic_cadence_probe_interval_seconds must be between 0.1 and 3",
            ):
                ConfigurationManager.validate_config({
                    **defaults,
                    "dynamic_cadence_probe_interval_seconds": invalid,
                })

    def test_frame_generation_refresh_threshold_is_validated(self):
        defaults = ConfigurationManager.get_defaults()
        configured = ConfigurationManager.validate_config({
            **defaults,
            "frame_generation_refresh_threshold": 130,
        })
        self.assertEqual(configured["frame_generation_refresh_threshold"], 130)
        content = ConfigurationManager.generate_toml_content(configured)
        self.assertIn("frame_generation_refresh_threshold = 130", content)
        self.assertEqual(
            ConfigurationManager.parse_toml_content(content)[
                "frame_generation_refresh_threshold"
            ],
            130,
        )

        with self.assertRaisesRegex(
            ValueError, "frame_generation_refresh_threshold must be 0 or between"
        ):
            ConfigurationManager.validate_config({
                **defaults,
                "frame_generation_refresh_threshold": 29,
            })

    def test_scaling_values_are_validated_and_persisted(self):
        defaults = ConfigurationManager.get_defaults()
        configured = ConfigurationManager.validate_config({
            **defaults,
            "scaling_enabled": True,
            "scaling_factor": 1.7,
            "scaling_sharpness": 0.75,
        })

        content = ConfigurationManager.generate_toml_content(configured)
        self.assertIn("scaling_enabled = true", content)
        self.assertIn("scaling_factor = 1.7", content)
        self.assertIn("scaling_sharpness = 0.75", content)
        parsed = ConfigurationManager.parse_toml_content(content)
        self.assertTrue(parsed["scaling_enabled"])
        self.assertEqual(parsed["scaling_factor"], 1.7)
        self.assertEqual(parsed["scaling_sharpness"], 0.75)

        for field, invalid, message in (
            (
                "scaling_factor",
                0.9,
                "scaling_factor must be between 1.0 and 2.0",
            ),
            (
                "scaling_factor",
                2.1,
                "scaling_factor must be between 1.0 and 2.0",
            ),
            (
                "scaling_sharpness",
                -0.01,
                "scaling_sharpness must be between 0.0 and 1.0",
            ),
            (
                "scaling_sharpness",
                1.01,
                "scaling_sharpness must be between 0.0 and 1.0",
            ),
        ):
            with (
                self.subTest(field=field, invalid=invalid),
                self.assertRaisesRegex(ValueError, message),
            ):
                ConfigurationManager.validate_config({
                    **defaults,
                    field: invalid,
                })

    def test_scaling_and_frame_generation_patches_are_independent(self):
        existing = {
            **ConfigurationManager.get_defaults(),
            "frame_generation_enabled": False,
            "adaptive": True,
            "target_fps": 120,
        }
        self.assertTrue(
            self.service.update_profile_config("mako", existing)["success"]
        )

        scaling_result = self.service.update_profile_config_fields(
            "mako",
            {
                "scaling_enabled": True,
                "scaling_factor": 1.8,
                "scaling_sharpness": 0.7,
            },
        )
        self.assertTrue(scaling_result["success"])
        scaled = self.service.get_profile_config("mako")["config"]
        self.assertFalse(scaled["frame_generation_enabled"])
        self.assertTrue(scaled["adaptive"])
        self.assertEqual(scaled["target_fps"], 120)

        frame_generation_result = self.service.update_profile_config_fields(
            "mako", {"frame_generation_enabled": True, "adaptive": False}
        )
        self.assertTrue(frame_generation_result["success"])
        saved = self.service.get_profile_config("mako")["config"]
        self.assertTrue(saved["scaling_enabled"])
        self.assertEqual(saved["scaling_factor"], 1.8)
        self.assertEqual(saved["scaling_sharpness"], 0.7)

    def test_scaling_factor_patch_preserves_persisted_supersampling(self):
        supersampling_result = self.service.update_profile_config_fields(
            "mako", {"scaling_supersampling": True}
        )
        self.assertTrue(supersampling_result["success"])
        self.assertIn(
            "scaling_supersampling = true",
            self.service.config_file_path.read_text(encoding="utf-8"),
        )

        factor_result = self.service.update_profile_config_fields(
            "mako", {"scaling_factor": 1.6}
        )

        self.assertTrue(factor_result["success"])
        saved = self.service.get_profile_config("mako")["config"]
        self.assertTrue(saved["scaling_supersampling"])
        self.assertEqual(saved["scaling_factor"], 1.6)
        self.assertIn(
            "scaling_supersampling = true",
            self.service.config_file_path.read_text(encoding="utf-8"),
        )

    def test_field_update_merges_with_latest_canonical_profile(self):
        existing = dict(ConfigurationManager.get_defaults())
        existing["performance_mode"] = True
        self.assertTrue(
            self.service.update_profile_config("mako", existing)["success"]
        )

        result = self.service.update_profile_config_fields(
            "mako", {"target_fps": 120}
        )

        self.assertTrue(result["success"])
        saved = self.service.get_profile_config("mako")["config"]
        self.assertEqual(saved["target_fps"], 120)
        self.assertTrue(saved["performance_mode"])

    def test_lsfg_next_choice_keeps_the_saved_lsfg_3_1_variant(self):
        existing = dict(ConfigurationManager.get_defaults())
        existing["performance_mode"] = True
        self.assertTrue(
            self.service.update_profile_config("mako", existing)["success"]
        )

        self.assertTrue(self.service.update_profile_config_fields(
            "mako",
            {"frame_generation_model": "lossless-scaling", "lsfg_model": "lsfg-next"},
        )["success"])
        saved = self.service.get_profile_config("mako")["config"]
        self.assertEqual(saved["lsfg_model"], "lsfg-next")
        self.assertTrue(saved["performance_mode"])
        self.assertIn(
            'lsfg_model = "lsfg-next"',
            self.service.config_file_path.read_text(encoding="utf-8"),
        )

        # MAKO FG keeps the saved LSFG model for a later LSFG choice.
        self.assertTrue(self.service.update_profile_config_fields(
            "mako", {"frame_generation_model": "mako-fg"},
        )["success"])
        saved = self.service.get_profile_config("mako")["config"]
        self.assertEqual(saved["frame_generation_model"], "mako-fg")
        self.assertEqual(saved["lsfg_model"], "lsfg-next")
        self.assertFalse(self.service.update_profile_config_fields(
            "mako", {"lsfg_model": "lsfg-4"},
        )["success"])

    def test_profile_updates_do_not_replace_unchanged_managed_artifacts(self):
        defaults = ConfigurationManager.get_defaults()
        self.assertTrue(
            self.service.update_profile_config("mako", defaults)["success"]
        )
        managed_results = []
        sidecar_results = []
        original_managed_write = (
            configuration_module.write_managed_text_atomically
        )
        original_sidecar_write = self.service._write_file

        def observe_managed_write(destination, content, mode, logger):
            changed = original_managed_write(
                destination, content, mode, logger
            )
            managed_results.append((destination, changed))
            return changed

        def observe_sidecar_write(path, content, mode=0o644):
            changed = original_sidecar_write(path, content, mode)
            sidecar_results.append((path, changed))
            return changed

        with (
            patch.object(
                configuration_module,
                "write_managed_text_atomically",
                side_effect=observe_managed_write,
            ),
            patch.object(
                self.service,
                "_write_file",
                side_effect=observe_sidecar_write,
            ),
        ):
            renderer_result = self.service.update_profile_config_fields(
                "mako", {"scaling_sharpness": 0.73}
            )

        self.assertTrue(renderer_result["success"])
        self.assertEqual(
            managed_results,
            [
                (self.service.config_file_path, True),
                (self.service.selected_shader_config_path, False),
                (self.service.mako_script_path, False),
            ],
        )
        self.assertEqual(
            sidecar_results,
            [(self.service.wrapper_profile_settings_path, False)],
        )

        self.service.config_file_path.chmod(0o666)
        managed_results.clear()
        sidecar_results.clear()
        with (
            patch.object(
                configuration_module,
                "write_managed_text_atomically",
                side_effect=observe_managed_write,
            ),
            patch.object(
                self.service,
                "_write_file",
                side_effect=observe_sidecar_write,
            ),
        ):
            permission_result = self.service.update_profile_config_fields(
                "mako", {"scaling_sharpness": 0.73}
            )

        self.assertTrue(permission_result["success"])
        self.assertEqual(
            managed_results,
            [
                (self.service.config_file_path, True),
                (self.service.selected_shader_config_path, False),
                (self.service.mako_script_path, False),
            ],
        )
        self.assertEqual(
            self.service.config_file_path.stat().st_mode & 0o777,
            0o644,
        )
        self.assertEqual(
            sidecar_results,
            [(self.service.wrapper_profile_settings_path, False)],
        )

        managed_results.clear()
        sidecar_results.clear()
        with (
            patch.object(
                configuration_module,
                "write_managed_text_atomically",
                side_effect=observe_managed_write,
            ),
            patch.object(
                self.service,
                "_write_file",
                side_effect=observe_sidecar_write,
            ),
        ):
            script_result = self.service.update_profile_config_fields(
                "mako", {"enable_zink": True}
            )

        self.assertTrue(script_result["success"])
        self.assertEqual(
            managed_results,
            [
                (self.service.config_file_path, False),
                (self.service.selected_shader_config_path, False),
                (self.service.mako_script_path, True),
            ],
        )
        self.assertEqual(
            sidecar_results,
            [(self.service.wrapper_profile_settings_path, True)],
        )

    def test_field_update_rejects_unknown_options_without_rewriting_profile(self):
        original = self.service.config_file_path.read_text(encoding="utf-8")

        result = self.service.update_profile_config_fields(
            "mako", {"removed_profile_option": True}
        )

        self.assertFalse(result["success"])
        self.assertIn("removed_profile_option", result["error"])
        self.assertEqual(
            self.service.config_file_path.read_text(encoding="utf-8"),
            original,
        )

    def test_field_updates_are_serialized_at_the_service_boundary(self):
        active_calls = 0
        maximum_active_calls = 0

        def observe_serialization(_profile_name, _changes):
            nonlocal active_calls, maximum_active_calls
            active_calls += 1
            maximum_active_calls = max(maximum_active_calls, active_calls)
            time.sleep(0.02)
            active_calls -= 1
            return {
                "success": True,
                "message": "updated",
                "error": None,
                "config": ConfigurationManager.get_defaults(),
            }

        self.service._update_profile_config_fields = observe_serialization
        with ThreadPoolExecutor(max_workers=2) as executor:
            results = list(executor.map(
                lambda value: self.service.update_profile_config_fields(
                    "mako", {"target_fps": value}
                ),
                (90, 120),
            ))

        self.assertTrue(all(result["success"] for result in results))
        self.assertEqual(maximum_active_calls, 1)

    def test_capture_waits_for_witcher_instead_of_heroic_helpers(self):
        proc_root = Path(self.temp_dir.name) / "proc"
        proc_root.mkdir()

        def add_process(pid, executable, app_id="12345"):
            process = proc_root / str(pid)
            process.mkdir()
            (process / "environ").write_bytes(f"SteamAppId={app_id}\0".encode())
            windows = executable.lower().endswith(".exe")
            (process / "exe").symlink_to(
                "/proton/wine64-preloader" if windows else f"/usr/bin/{executable}"
            )
            (process / "comm").write_text(executable[:15] + "\n")
            (process / "cmdline").write_bytes((executable + "\0").encode())
            (process / "maps").write_text(f"/games/{executable}\n" if windows else "")

        for pid, executable in enumerate((
                "comet", "gamemoderun", "heroic-run", "xdg-dbus-proxy",
                "REDprelauncher.exe", "REDlauncher.exe",
        ), 101):
            add_process(pid, executable)
        add_process(201, "OtherGame.exe", "67890")

        with patch.object(configuration_module, "detect_processes_for_steam_app",
                          side_effect=lambda app_id: detect_processes_for_steam_app(app_id, proc_root)):
            before = self.service.config_file_path.read_bytes()
            early = self.service.capture_game_profile("12345", "The Witcher 3")
            self.assertFalse(early["success"])
            self.assertIn("Wait until gameplay has loaded", early["error"])
            self.assertEqual(self.service.config_file_path.read_bytes(), before)
            self.assertFalse(self.service.mako_script_path.exists())

            add_process(202, "witcher3.exe")
            captured = self.service.capture_game_profile("12345", "The Witcher 3")

        self.assertTrue(captured["success"], captured)
        self.assertEqual(captured["profile"]["processes"], ["witcher3.exe"])
        self.assertEqual(captured["profile"]["steam_app_id"], "12345")
        launched = self._run_wrapper("12345")
        self.assertEqual(launched["PROFILE"], captured["profile_name"])

    def test_recapture_replaces_old_launcher_only_aliases(self):
        profile_name = self.service.create_profile("The Witcher 3")["profile_name"]
        helpers = ["comet", "gamemoderun", "heroic-run", "REDprelauncher.exe", "xdg-dbus-proxy"]
        data = self.service._get_profile_data()
        data["profiles"][profile_name]["active_in"] = ", ".join(helpers + ["ManualAlias.exe"])
        self.service._save_profile_data(data)
        self.service._write_profile_metadata({
            profile_name: {
                "display_name": "The Witcher 3", "kind": "game",
                "steam_app_id": "12345", "captured_processes": helpers,
            },
        })
        with patch.object(configuration_module, "detect_processes_for_steam_app",
                          return_value=helpers + ["REDlauncher.exe", "witcher3.exe"]):
            captured = self.service.capture_game_profile("12345", "The Witcher 3")

        self.assertTrue(captured["success"], captured)
        self.assertEqual(captured["profile_name"], profile_name)
        self.assertEqual(captured["profile"]["processes"], ["ManualAlias.exe", "witcher3.exe"])
        metadata = self.service._read_profile_metadata(self.service._get_profile_data())
        self.assertEqual(metadata[profile_name]["captured_processes"], ["witcher3.exe"])

    def test_capture_and_sync_follow_umu_preserved_steam_shortcut(self):
        app_id = "2874687018"
        proc_root = Path(self.temp_dir.name) / "proc"
        process = proc_root / "101"
        process.mkdir(parents=True)
        (process / "environ").write_bytes(
            b"SteamAppId=0\0SteamGameId=0\0"
            b"STEAM_COMPAT_APP_ID=b0b6d450904254ae01899f959af6abf0\0"
            b"UMU_STEAM_GAME_ID=12346686728579317760\0"
        )
        (process / "exe").symlink_to("/proton/wine64-preloader")
        (process / "comm").write_text("MainThread\n")
        (process / "maps").write_text("/games/witcher3.exe\n")
        (process / "cmdline").write_bytes(b"witcher3.exe\0")
        with patch.object(configuration_module, "detect_processes_for_steam_app",
                          side_effect=lambda app: detect_processes_for_steam_app(app, proc_root)):
            captured = self.service.capture_game_profile(app_id, "The Witcher 3")
            self.assertTrue(captured["success"], captured)
            self.assertIn("witcher3.exe", captured["profile"]["processes"])
            self.assertEqual(captured["profile"]["steam_app_id"], app_id)
            synced = self.service.sync_current_profile(app_id)
            self.assertTrue(synced["game_running"], synced)
            self.assertEqual(synced["profile_name"], captured["profile_name"])
            (process / "environ").unlink()
            # Past the grace that bridges one missed sighting.
            self.service._clock = lambda: (
                time.monotonic() + self.service.GAME_SIGHTING_GRACE_SECONDS
            )
            exited = self.service.sync_current_profile(app_id)
            self.assertFalse(exited["game_running"], exited)
            self.assertEqual(exited["profile_name"], "mako")

    def test_capture_creates_then_updates_one_profile_for_the_same_app(self):
        previous = configuration_module.detect_processes_for_steam_app
        detected_processes = ["CoolGame.exe"]
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: list(detected_processes)
        )
        try:
            created = self.service.capture_game_profile("12345", "Cool Game")
            captured_config = self.service._get_profile_data()["profiles"]["Cool-Game"]
            captured_config["active_in"] = "CoolGame.exe, UserAlias.exe"
            self.service.update_profile_config("Cool-Game", captured_config)
            detected_processes[:] = ["CoolGame2.exe"]
            updated = self.service.capture_game_profile("12345", "Cool Game")
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        self.assertTrue(created["success"])
        self.assertTrue(updated["success"])
        self.assertEqual(created["profile_name"], updated["profile_name"])
        profiles = self.service.get_profiles()
        self.assertEqual(profiles["profiles"], ["mako", "Cool-Game"])
        detail = profiles["profile_details"][1]
        self.assertEqual(detail["steam_app_id"], "12345")
        self.assertEqual(detail["processes"], ["UserAlias.exe", "CoolGame2.exe"])

    def test_capture_keeps_saved_games_with_the_same_process_name_separate(self):
        previous = configuration_module.detect_processes_for_steam_app
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: ["Game.exe"]
        )
        try:
            first = self.service.capture_game_profile("12345", "First Game")
            second = self.service.capture_game_profile("67890", "Second Game")
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        self.assertTrue(first["success"])
        self.assertTrue(second["success"])
        self.assertNotEqual(first["profile_name"], second["profile_name"])
        profiles = self.service.get_profiles()
        self.assertEqual(
            profiles["profiles"],
            ["mako", first["profile_name"], second["profile_name"]],
        )
        app_ids = {
            detail["profile_name"]: detail["steam_app_id"]
            for detail in profiles["profile_details"]
        }
        self.assertEqual(app_ids[first["profile_name"]], "12345")
        self.assertEqual(app_ids[second["profile_name"]], "67890")

    def test_capture_can_still_adopt_a_matching_manual_profile(self):
        manual = self.service.create_profile("Manual Game")
        profile_name = manual["profile_name"]
        config = self.service._get_profile_data()["profiles"][profile_name]
        config["active_in"] = "Game.exe"
        self.assertTrue(
            self.service.update_profile_config(profile_name, config)["success"]
        )
        vkbasalt_config = self.service.get_profile_config(profile_name)["config"]
        vkbasalt_config["external_vulkan_layer"] = "vkbasalt"
        self.assertTrue(
            self.service.update_profile_config(
                profile_name,
                vkbasalt_config,
            )["success"]
        )
        fallback_path = self.service._vkbasalt_config_path(profile_name)
        fallback_path.write_text(
            fallback_path.read_text(encoding="utf-8") +
            "lutFile = adopted.cube\n",
            encoding="utf-8",
        )
        # A launch before capture can already have reserved the Steam path.
        self.service.vkbasalt_global_config_path.parent.mkdir(parents=True, exist_ok=True)
        self.service.vkbasalt_global_config_path.write_text("effects = none\n")
        (self.service.vkbasalt_profile_config_dir / "steam-12345.conf").symlink_to(
            self.service.vkbasalt_global_config_path
        )

        previous = configuration_module.detect_processes_for_steam_app
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: ["Game.exe"]
        )
        try:
            captured = self.service.capture_game_profile("12345", "Steam Game")
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        self.assertTrue(captured["success"])
        self.assertEqual(captured["profile_name"], profile_name)
        self.assertEqual(
            self.service.get_profiles()["profiles"], ["mako", profile_name]
        )
        details = self.service.get_profiles()["profile_details"]
        self.assertEqual(details[1]["steam_app_id"], "12345")
        steam_path = self.service.vkbasalt_profile_config_dir / (
            "steam-12345.conf"
        )
        self.assertFalse(fallback_path.exists())
        self.assertIn(
            "lutFile = adopted.cube",
            steam_path.read_text(encoding="utf-8"),
        )

    def test_profile_storage_is_not_limited_to_ten_entries(self):
        for index in range(1, 13):
            result = self.service.create_profile(f"Game {index}")
            self.assertTrue(result["success"])

        expected = ["mako", *(f"Game-{index}" for index in range(1, 13))]
        self.assertEqual(self.service.get_profiles()["profiles"], expected)
        self.assertEqual(
            list(self.service._get_profile_data()["profiles"]), expected
        )

    def test_named_profile_can_be_loaded_without_activating_it(self):
        created = self.service.create_profile("Offline Editor")
        self.assertTrue(created["success"])
        profile_name = created["profile_name"]
        profile = self.service._get_profile_data()["profiles"][profile_name]
        profile["multiplier"] = 4
        self.assertTrue(
            self.service.update_profile_config(profile_name, profile)["success"]
        )
        self.assertTrue(self.service.mako_script_path.exists())

        loaded = self.service.get_profile_config(profile_name)

        self.assertTrue(loaded["success"])
        self.assertEqual(loaded["config"]["multiplier"], 4)
        self.assertEqual(
            loaded["vkbasalt_config_path"],
            str(self.service._vkbasalt_config_path(profile_name)),
        )
        self.assertEqual(
            self.service._get_profile_data()["current_profile"], "mako"
        )

    def test_unknown_named_profile_does_not_change_runtime_selection(self):
        loaded = self.service.get_profile_config("missing-profile")

        self.assertFalse(loaded["success"])
        self.assertEqual(
            self.service._get_profile_data()["current_profile"], "mako"
        )

    def test_profile_sync_reselects_saved_game_then_restores_default(self):
        previous = configuration_module.detect_processes_for_steam_app
        detected_processes = ["CoolGame.exe"]
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: list(detected_processes)
        )
        try:
            created = self.service.capture_game_profile("12345", "Cool Game")
            stopped = self.service.sync_current_profile("")
            resumed = self.service.sync_current_profile("12345")
            unchanged = self.service.sync_current_profile("12345")
            detected_processes.clear()
            self.service._clock = lambda: (
                time.monotonic() + self.service.GAME_SIGHTING_GRACE_SECONDS
            )
            exited = self.service.sync_current_profile("12345")
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        self.assertTrue(created["success"])
        self.assertEqual(stopped["profile_name"], "mako")
        self.assertTrue(stopped["changed"])
        self.assertFalse(stopped["game_running"])
        self.assertEqual(resumed["profile_name"], created["profile_name"])
        self.assertTrue(resumed["changed"])
        self.assertTrue(resumed["game_running"])
        self.assertFalse(unchanged["changed"])
        self.assertTrue(unchanged["game_running"])
        self.assertEqual(exited["profile_name"], "mako")
        self.assertTrue(exited["changed"])
        self.assertFalse(exited["game_running"])
        self.assertEqual(
            self.service._get_profile_data()["current_profile"], "mako"
        )

    def test_profile_sync_bridges_one_missed_game_sighting(self):
        now = [100.0]
        self.service._clock = lambda: now[0]
        previous = configuration_module.detect_processes_for_steam_app
        detected_processes = ["CoolGame.exe"]
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: list(detected_processes)
        )

        def sync(app_id: str, advance: float, live: bool):
            now[0] += advance
            detected_processes[:] = ["CoolGame.exe"] if live else []
            return self.service.sync_current_profile(app_id)

        try:
            created = self.service.capture_game_profile("12345", "Cool Game")
            game = created["profile_name"]
            running = sync("12345", 0, True)
            starting = sync("12345", 2, False)
            steam_blank = sync("", 2, False)
            resumed = sync("12345", 2, True)
            other_app = sync("67890", 1, False)
            after_other = sync("12345", 1, False)
            sync("12345", 1, True)
            exited = sync("12345", self.service.GAME_SIGHTING_GRACE_SECONDS, False)
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        for result in (running, starting, steam_blank, resumed):
            self.assertEqual(result["profile_name"], game)
            self.assertTrue(result["game_running"])
        # Neither the starting gap nor Steam's blank report rewrote the selection.
        self.assertFalse(starting["changed"])
        self.assertFalse(steam_blank["changed"])
        self.assertFalse(resumed["changed"])
        # Another app, or the grace running out, restores Default at once.
        for result in (other_app, exited):
            self.assertEqual(result["profile_name"], "mako")
            self.assertFalse(result["game_running"])
        self.assertEqual(after_other["profile_name"], "mako")
        self.assertEqual(
            self.service._get_profile_data()["current_profile"], "mako"
        )

    def test_startup_removes_stale_automatic_process_matches(self):
        previous = configuration_module.detect_processes_for_steam_app
        captures = {
            "302510": ("Ryse", ["Main", "Ryse.exe"]),
            "2050650": ("Native recomp", ["foxhollow", "Main thread"]),
            "33230": ("AC2", ["AssassinsCreedI", "AssassinsCreedIIGame.exe"]),
            "367520": ("Hollow Knight", ["Hollow Knight.e", "Knight.exe"]),
        }
        configuration_module.detect_processes_for_steam_app = (
            lambda app_id: list(captures[app_id][1])
        )
        try:
            # Each unsaved game is captured from Default, as the panel does.
            names = {
                app_id: self.service.capture_game_profile(
                    app_id, title, "mako"
                )["profile_name"]
                for app_id, (title, _processes) in captures.items()
            }
        finally:
            configuration_module.detect_processes_for_steam_app = previous
        ryse, native, ac2 = names["302510"], names["2050650"], names["33230"]
        # Older captures also saved MAKO FG's host; the user added one alias.
        profile_data = self.service._get_profile_data()
        metadata = self.service._read_profile_metadata(profile_data)
        profile_data["profiles"][ryse]["active_in"] = (
            "Main, mako-fg-host, Ryse.exe, ManualAlias"
        )
        metadata[ryse]["captured_processes"] = ["Main", "mako-fg-host", "Ryse.exe"]
        profile_data["profiles"][native]["active_in"] = (
            "foxhollow, Main thread, mako-fg-host"
        )
        metadata[native]["captured_processes"] = [
            "foxhollow", "Main thread", "mako-fg-host",
        ]
        self.service._save_profile_data(profile_data)
        self.service._write_profile_metadata(metadata)
        self.service.update_mako_script_from_profile_data(profile_data)
        self.assertIn("*Main*", self.service.mako_script_path.read_text())

        self.assertTrue(self.service.migrate_captured_aliases_if_needed())
        self.assertFalse(self.service.migrate_captured_aliases_if_needed())

        profile_data = self.service._get_profile_data()
        metadata = self.service._read_profile_metadata(profile_data)

        def processes(name):
            return self.service._processes_for_config(profile_data["profiles"][name])

        self.assertEqual(processes(ryse), ["Ryse.exe", "ManualAlias"])
        self.assertEqual(metadata[ryse]["captured_processes"], ["Ryse.exe"])
        # A native game keeps its thread-like name; only the host goes.
        self.assertEqual(processes(native), ["foxhollow", "Main thread"])
        self.assertEqual(
            metadata[native]["captured_processes"], ["foxhollow", "Main thread"]
        )
        # Wine's shortened executable name is a real identity, also where an
        # older capture cut the executable at a space.
        self.assertEqual(
            processes(ac2), ["AssassinsCreedI", "AssassinsCreedIIGame.exe"]
        )
        self.assertEqual(
            processes(names["367520"]), ["Hollow Knight.e", "Knight.exe"]
        )
        self.assertNotIn("*Main*", self.service.mako_script_path.read_text())

    def test_stale_process_cleanup_rolls_back_when_the_launcher_fails(self):
        previous = configuration_module.detect_processes_for_steam_app
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: ["Main", "Ryse.exe"]
        )
        try:
            ryse = self.service.capture_game_profile(
                "302510", "Ryse", "mako"
            )["profile_name"]
        finally:
            configuration_module.detect_processes_for_steam_app = previous
        tracked = [
            self.service.config_file_path,
            self.service.profile_metadata_path,
            self.service.mako_script_path,
        ]
        before = [path.read_bytes() for path in tracked]

        with patch.object(
                self.service, "update_mako_script_from_profile_data",
                return_value={"success": False, "error": "disk full"}):
            with self.assertRaises(OSError):
                self.service.migrate_captured_aliases_if_needed()

        self.assertEqual([path.read_bytes() for path in tracked], before)
        self.assertTrue(self.service.migrate_captured_aliases_if_needed())
        self.assertEqual(
            self.service._processes_for_config(
                self.service._get_profile_data()["profiles"][ryse]
            ),
            ["Ryse.exe"],
        )
        self.assertNotIn("*Main*", self.service.mako_script_path.read_text())

    def test_profile_sync_keeps_default_for_unsaved_running_game(self):
        previous = configuration_module.detect_processes_for_steam_app
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: ["UnknownGame.exe"]
        )
        try:
            result = self.service.sync_current_profile("67890")
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        self.assertTrue(result["success"])
        self.assertEqual(result["profile_name"], "mako")
        self.assertFalse(result["changed"])
        self.assertEqual(self.service.get_profiles()["profiles"], ["mako"])

    def test_unsaved_game_cannot_match_different_saved_game_helpers(self):
        quake = dict(ConfigurationManager.get_defaults())
        quake["active_in"] = "Quake4.exe, steam.exe, python3.9"
        profile_data = ProfileData(
            current_profile="Quake-4",
            profiles={"mako": ConfigurationManager.get_defaults(), "Quake-4": quake},
            global_config=self.profile_data["global_config"],
        )
        self.service._save_profile_data(profile_data)
        self.service._write_profile_metadata({
            "mako": {
                "display_name": "Default",
                "kind": "default",
                "steam_app_id": None,
                "captured_processes": [],
            },
            "Quake-4": {
                "display_name": "Quake 4",
                "kind": "game",
                "steam_app_id": "12345",
                "captured_processes": ["Quake4.exe", "steam.exe", "python3.9"],
            },
        })

        previous = configuration_module.detect_processes_for_steam_app
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: ["ResidentEvil4.exe", "steam.exe", "python3.9"]
        )
        try:
            result = self.service.sync_current_profile("67890")
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        self.assertTrue(result["success"])
        self.assertEqual(result["profile_name"], "mako")
        self.assertTrue(result["changed"])

    def test_profile_sync_can_reselect_existing_process_only_profile(self):
        created = self.service.create_profile("Manual Game")
        profile_name = created["profile_name"]
        profile = self.service._get_profile_data()["profiles"][profile_name]
        profile["active_in"] = "ManualGame.exe"
        self.service.update_profile_config(profile_name, profile)
        self.service.set_current_profile("mako")

        previous = configuration_module.detect_processes_for_steam_app
        configuration_module.detect_processes_for_steam_app = (
            lambda _app_id: ["manualgame.EXE"]
        )
        try:
            result = self.service.sync_current_profile("67890")
        finally:
            configuration_module.detect_processes_for_steam_app = previous

        self.assertTrue(result["success"])
        self.assertEqual(result["profile_name"], profile_name)
        self.assertTrue(result["changed"])

    def test_wrapper_ignores_old_launcher_aliases_without_hiding_game_matches(self):
        legacy = self.service.create_profile("Legacy launcher profile")["profile_name"]
        game = self.service.create_profile("Witcher profile")["profile_name"]
        data = self.service._get_profile_data()
        excluded = ["comet", "gamemoderun", "heroic-run", "xdg-dbus-proxy",
                    "CrBrowserMain", "CrGpuMain", "CrRendererMain", "audio.CrUtility",
                    "network.CrUtili", "storage.CrUtili", "video_capture.C",
                    *sorted(EXCLUDED_WINDOWS_LAUNCHERS)]
        data["profiles"][legacy]["active_in"] = ", ".join(excluded)
        data["profiles"][game]["active_in"] = "REDlauncher.exe, witcher3.exe"
        data["current_profile"] = "mako"
        self.service._save_profile_data(data)
        self.assertTrue(self.service.update_mako_script_from_profile_data(data)["success"])

        for executable in excluded:
            with self.subTest(executable=executable):
                launched = self._run_wrapper("", command_arguments=[executable])
                self.assertEqual(launched["PROFILE"], "")
                self.assertEqual(launched["FALLBACK"], "mako")
        launched = self._run_wrapper("", command_arguments=["heroic-run", "witcher3.exe"])
        self.assertEqual(launched["PROFILE"], game)

    def _run_wrapper(self, app_id: str, extra_environment=None, command_arguments=()):
        result = subprocess.run(
            [
                str(self.service.mako_script_path),
                "/bin/bash",
                "-c",
                'printf "PROFILE=%s\\nFALLBACK=%s\\nSDL=%s\\nDLLS=%s\\nMANGOHUD=%s\\nVKBASALT=%s\\nVKBASALT_CONFIG=%s\\nVKBASALT_RELOAD=%s\\nIMPLICIT=%s\\nINSTANCE=%s\\nZINK=%s\\nRADV=%s\\nCOMPOSITE=%s\\nDXVK=%s\\nVKD3D=%s\\nANTILAG=%s\\n" "${MAKO_PROFILE:-}" "${MAKO_PROFILE_FALLBACK:-}" "${SDL_AUDIODRIVER:-}" "${WINEDLLOVERRIDES:-}" "${MANGOHUD:-}" "${ENABLE_VKBASALT:-}" "${VKBASALT_CONFIG_FILE:-}" "${VKBASALT_CONFIG_RELOAD:-}" "${VK_IMPLICIT_LAYER_PATH:-}" "${VK_INSTANCE_LAYERS:-}" "${GALLIUM_DRIVER:-}" "${RADV_DEBUG:-}" "${MAKO_GAMESCOPE_COMPOSITE_FORCE:-}" "${DXVK_CONFIG:-}" "${VKD3D_SWAPCHAIN_LATENCY_FRAMES:-}" "${MAKO_ANTI_LAG:-}"',
                *command_arguments,
            ],
            check=True,
            capture_output=True,
            text=True,
            env={
                "PATH": f"{self.test_bin_dir}:{os.environ.get('PATH', '')}",
                "SteamAppId": app_id,
                **(extra_environment or {}),
            },
        )
        return dict(line.split("=", 1) for line in result.stdout.splitlines())

    def test_wrapper_disables_radv_display_compression_only_for_zink_games(self):
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = "CoolGame.exe"
        profile_data = ProfileData(
            current_profile="cool-game",
            profiles={"mako": ConfigurationManager.get_defaults(), "cool-game": game},
            global_config=self.profile_data["global_config"],
        )
        self.service._save_profile_data(profile_data)
        self.service._write_profile_metadata({
            "mako": {"display_name": "Default", "kind": "default", "steam_app_id": None},
            "cool-game": {"display_name": "Cool Game", "kind": "game", "steam_app_id": "12345"},
        })
        self.service._write_wrapper_profile_settings({"cool-game": {"enable_zink": True}})
        result = self.service.update_mako_script_from_profile_data(profile_data)
        self.assertTrue(result["success"])

        zink = self._run_wrapper("12345")
        appended = self._run_wrapper("12345", {"RADV_DEBUG": "nohiz"})
        repeated = self._run_wrapper("12345", {"RADV_DEBUG": "nohiz,nodisplaydcc"})
        unrelated = self._run_wrapper("67890", {"RADV_DEBUG": "nohiz"})

        self.assertEqual(zink["ZINK"], "zink")
        self.assertEqual(zink["RADV"], "nodisplaydcc")
        self.assertEqual(zink["COMPOSITE"], "1")
        self.assertEqual(appended["RADV"], "nohiz,nodisplaydcc")
        self.assertEqual(repeated["RADV"], "nohiz,nodisplaydcc")
        self.assertEqual(unrelated["ZINK"], "")
        self.assertEqual(unrelated["RADV"], "nohiz")
        self.assertEqual(unrelated["COMPOSITE"], "")

    def test_wrapper_lets_zink_games_turn_off_gamescope_composition(self):
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = "CoolGame.exe"
        profile_data = ProfileData(
            current_profile="cool-game",
            profiles={"mako": ConfigurationManager.get_defaults(), "cool-game": game},
            global_config=self.profile_data["global_config"],
        )
        self.service._save_profile_data(profile_data)
        self.service._write_profile_metadata({
            "mako": {"display_name": "Default", "kind": "default", "steam_app_id": None},
            "cool-game": {"display_name": "Cool Game", "kind": "game", "steam_app_id": "12345"},
        })
        self.service._write_wrapper_profile_settings({
            "cool-game": {"enable_zink": True, "zink_gamescope_composition": False},
        })
        result = self.service.update_mako_script_from_profile_data(profile_data)
        self.assertTrue(result["success"])

        scanout = self._run_wrapper("12345", {"MAKO_GAMESCOPE_COMPOSITE_FORCE": "1"})

        # Direct scanout keeps Zink and its display-compression guard, and an
        # inherited composition request cannot override the profile.
        self.assertEqual(scanout["ZINK"], "zink")
        self.assertEqual(scanout["RADV"], "nodisplaydcc")
        self.assertEqual(scanout["COMPOSITE"], "")
        self.assertFalse(
            self.service._read_wrapper_profile_settings()["cool-game"][
                "zink_gamescope_composition"
            ]
        )

    def test_wrapper_applies_alsa_only_to_the_matching_game(self):
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = "CoolGame.exe"
        profile_data = ProfileData(
            current_profile="cool-game",
            profiles={"mako": ConfigurationManager.get_defaults(), "cool-game": game},
            global_config=self.profile_data["global_config"],
        )
        self.service._save_profile_data(profile_data)
        self.service._write_profile_metadata({
            "mako": {
                "display_name": "Default",
                "kind": "default",
                "steam_app_id": None,
            },
            "cool-game": {
                "display_name": "Cool Game",
                "kind": "game",
                "steam_app_id": "12345",
            },
        })
        self.service._write_wrapper_profile_settings({
            "cool-game": {"force_alsa_audio": True},
        })
        result = self.service.update_mako_script_from_profile_data(profile_data)
        self.assertTrue(result["success"])

        matched = self._run_wrapper("12345", {
            "SDL_AUDIODRIVER": "pulse",
            "WINEDLLOVERRIDES": "d3d11=n",
        })
        unrelated = self._run_wrapper("67890", {
            "SDL_AUDIODRIVER": "pipewire",
            "WINEDLLOVERRIDES": "dxgi=n",
        })
        already_forced = self._run_wrapper("12345", {
            "WINEDLLOVERRIDES": "d3d11=n;winepulse.drv=d",
        })
        explicit = self._run_wrapper("67890", {
            "MAKO_PROFILE": "cool-game",
            "WINEDLLOVERRIDES": "dxgi=n",
        })

        self.assertEqual(matched["PROFILE"], "cool-game")
        self.assertEqual(matched["FALLBACK"], "")
        self.assertEqual(matched["SDL"], "alsa")
        self.assertEqual(
            matched["DLLS"],
            "d3d11=n;winepulse.drv=d;winealsa.drv=b",
        )
        self.assertEqual(unrelated["PROFILE"], "")
        self.assertEqual(unrelated["FALLBACK"], "mako")
        self.assertEqual(unrelated["SDL"], "pipewire")
        self.assertEqual(unrelated["DLLS"], "dxgi=n")
        self.assertEqual(
            already_forced["DLLS"],
            "d3d11=n;winepulse.drv=d;winealsa.drv=b",
        )
        self.assertEqual(explicit["PROFILE"], "cool-game")
        self.assertEqual(explicit["SDL"], "alsa")
        self.assertEqual(
            explicit["DLLS"],
            "dxgi=n;winepulse.drv=d;winealsa.drv=b",
        )

        disabled_config = dict(game)
        disabled_config["force_alsa_audio"] = False
        disabled = self.service.update_profile_config(
            "cool-game", disabled_config
        )
        self.assertTrue(disabled["success"])
        restored = self._run_wrapper("12345", {
            "SDL_AUDIODRIVER": "pipewire",
            "WINEDLLOVERRIDES": "dxgi=n",
        })
        self.assertEqual(restored["PROFILE"], "cool-game")
        self.assertEqual(restored["SDL"], "pipewire")
        self.assertEqual(restored["DLLS"], "dxgi=n")

    def test_wrapper_applies_the_launch_profile_anti_lag(self):
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = "CoolGame.exe"
        game["anti_lag"] = True
        profile_data = ProfileData(
            current_profile="cool-game",
            profiles={"mako": ConfigurationManager.get_defaults(), "cool-game": game},
            global_config=self.profile_data["global_config"],
        )
        self.service._save_profile_data(profile_data)
        self.assertIn("anti_lag = true", self.service.config_file_path.read_text(encoding="utf-8"))
        self.assertNotIn(
            "anti_lag",
            self.service.wrapper_profile_settings_path.read_text(encoding="utf-8")
            if self.service.wrapper_profile_settings_path.exists() else "",
        )
        self.service._write_profile_metadata({
            "mako": {"display_name": "Default", "kind": "default", "steam_app_id": None},
            "cool-game": {"display_name": "Cool Game", "kind": "game", "steam_app_id": "12345"},
        })
        result = self.service.update_mako_script_from_profile_data(profile_data)
        self.assertTrue(result["success"])

        # The Renderer's launch-profile command owns matching and conf.toml
        # parsing; this stand-in records the profile environment it receives.
        cli = self.service._selected_renderer_bin_dir() / "mako-cli"
        cli.parent.mkdir(parents=True)
        cli.write_text(
            "#!/bin/bash\n"
            '[ "$1" = launch-profile ] && [ "$2" = -- ] || exit 2\n'
            'printf "%s|%s\\n" "${MAKO_PROFILE:-}" "${MAKO_PROFILE_FALLBACK:-}" > "$MAKO_TEST_CLI_LOG"\n'
            '[ -z "${MAKO_TEST_CLI_FAIL:-}" ] || { echo anti_lag=1; exit 1; }\n'
            'case "${MAKO_PROFILE:-}" in cool-game) echo anti_lag=1 ;; *) echo anti_lag=0 ;; esac\n',
            encoding="utf-8",
        )
        cli.chmod(0o755)
        log = Path(self.temp_dir.name) / "cli.log"
        environment = {"MAKO_TEST_CLI_LOG": str(log)}

        anti_lag = (
            "dxgi.maxFrameLatency = 1; d3d9.maxFrameLatency = 1; "
            "dxvk.latencySleep = True; dxvk.disableNvLowLatency2 = True; "
            "dxvk.enableNvLowLatency2 = False"
        )
        matched = self._run_wrapper("12345", environment)
        self.assertEqual(log.read_text(encoding="utf-8"), "cool-game|\n")
        # Caller DXVK options follow MAKO's, so DXVK applies them last, and a
        # caller's own VKD3D-Proton latency stays.
        caller = self._run_wrapper("12345", {
            **environment,
            "DXVK_CONFIG": "dxgi.hideAmdGpu = True; dxgi.maxFrameLatency = 2",
            "VKD3D_SWAPCHAIN_LATENCY_FRAMES": "2",
        })
        unrelated = self._run_wrapper("67890", {
            **environment,
            "DXVK_CONFIG": "dxgi.hideAmdGpu = True",
        })
        self.assertEqual(log.read_text(encoding="utf-8"), "|mako\n")
        failed = self._run_wrapper("12345", {**environment, "MAKO_TEST_CLI_FAIL": "1"})

        self.assertEqual(matched["PROFILE"], "cool-game")
        self.assertEqual(matched["DXVK"], anti_lag)
        self.assertEqual(matched["VKD3D"], "1")
        self.assertEqual(matched["ANTILAG"], "1")
        self.assertEqual(
            caller["DXVK"],
            f"{anti_lag}; dxgi.hideAmdGpu = True; dxgi.maxFrameLatency = 2",
        )
        self.assertEqual(caller["VKD3D"], "2")
        self.assertEqual(unrelated["PROFILE"], "")
        self.assertEqual(unrelated["DXVK"], "dxgi.hideAmdGpu = True")
        self.assertEqual(unrelated["VKD3D"], "")
        self.assertEqual(unrelated["ANTILAG"], "")
        self.assertEqual((failed["DXVK"], failed["VKD3D"], failed["ANTILAG"]), ("", "", ""))

        cli.unlink()
        missing = self._run_wrapper("12345", environment)
        self.assertEqual((missing["DXVK"], missing["VKD3D"], missing["ANTILAG"]), ("", "", ""))

    def test_external_tool_selection_is_applied_per_game_profile(self):
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = "CoolGame.exe"
        profile_data = ProfileData(
            current_profile="mako",
            profiles={"mako": ConfigurationManager.get_defaults(), "cool-game": game},
            global_config=self.profile_data["global_config"],
        )
        self.service._save_profile_data(profile_data)
        self.service._write_profile_metadata({
            "mako": {
                "display_name": "Default",
                "kind": "default",
                "steam_app_id": None,
            },
            "cool-game": {
                "display_name": "Cool Game",
                "kind": "game",
                "steam_app_id": "12345",
            },
        })
        self.service._write_wrapper_profile_settings({
            "mako": {"external_vulkan_layer": "vkbasalt"},
            "cool-game": {"external_vulkan_layer": "mangohud"},
        })

        with tempfile.TemporaryDirectory() as system_dir:
            self.service.mangohud_layer_dir = Path(system_dir) / "mangohud"
            self.service.vkbasalt_layer_dir = Path(system_dir) / "vkbasalt"
            self.service.mangohud_layer_dir.mkdir()
            self.service.vkbasalt_layer_dir.mkdir()
            (
                self.service.mangohud_layer_dir /
                configuration_module.MANGOHUD_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            (
                self.service.vkbasalt_layer_dir /
                configuration_module.VKBASALT_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            result = self.service.update_mako_script_from_profile_data(
                profile_data
            )
            self.assertTrue(result["success"])
            matched = self._run_wrapper("12345")
            unrelated = self._run_wrapper("67890")

        # The explicit list orders MangoHud below the Renderer; its gate stays
        # set for older loaders, and the directory order matches the list.
        self.assertEqual(matched["MANGOHUD"], "1")
        self.assertEqual(
            matched["INSTANCE"],
            "VK_LAYER_MAKO_render:VK_LAYER_MANGOHUD_overlay_x86_64",
        )
        self.assertEqual(matched["VKBASALT"], "")
        self.assertEqual(
            matched["IMPLICIT"],
            f"{self.service.local_share_dir}:{self.service.mangohud_layer_dir}",
        )
        self.assertEqual(unrelated["MANGOHUD"], "")
        self.assertEqual(unrelated["VKBASALT"], "1")
        self.assertEqual(
            unrelated["IMPLICIT"],
            f"{self.service.local_share_dir}:{self.service.vkbasalt_layer_dir}",
        )

    def test_vkbasalt_config_is_selected_automatically_and_merged_per_profile(self):
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = "CoolGame.exe"
        profile_data = ProfileData(
            current_profile="mako",
            profiles={
                "mako": ConfigurationManager.get_defaults(),
                "cool-game": game,
            },
            global_config=self.profile_data["global_config"],
        )
        self.service._save_profile_data(profile_data)
        self.service._write_profile_metadata({
            "mako": {
                "display_name": "Default",
                "kind": "default",
                "steam_app_id": None,
            },
            "cool-game": {
                "display_name": "Cool Game",
                "kind": "game",
                "steam_app_id": "12345",
            },
        })
        default_config_path = self.service.vkbasalt_global_config_path
        default_config_path.parent.mkdir(parents=True, exist_ok=True)
        default_config_path.write_text(
            "# Generated by MAKO Decky. Changes will be replaced.\n"
            "effects = cas\n"
            "lutFile = default.cube\n",
            encoding="utf-8",
        )
        self.service._write_wrapper_profile_settings({
            "mako": {
                "external_vulkan_layer": "vkbasalt",
                "vkbasalt_sharpening": "cas",
                "vkbasalt_sharpness": 0.25,
            },
            "cool-game": {
                "external_vulkan_layer": "vkbasalt",
                "vkbasalt_sharpening": "dls",
                "vkbasalt_sharpness": 0.75,
                "vkbasalt_dls_denoise": 0.4,
                "vkbasalt_antialiasing": "fxaa",
                "vkbasalt_shader": "vibrance",
            },
        })

        self.service.vkbasalt_layer_dir = (
            self.service.config_dir.parent / "vkbasalt-layer"
        )
        self.service.vkbasalt_layer_dir.mkdir(parents=True)
        (
            self.service.vkbasalt_layer_dir /
            configuration_module.VKBASALT_MANIFEST_FILENAME_64
        ).write_text("{}", encoding="utf-8")
        result = self.service.update_mako_script_from_profile_data(profile_data)
        self.assertTrue(result["success"])

        matched = self._run_wrapper("12345")
        unrelated = self._run_wrapper("67890")
        self.assertEqual(matched["VKBASALT"], "1")
        self.assertEqual(unrelated["VKBASALT"], "1")
        self.assertEqual(matched["VKBASALT_RELOAD"], "1")
        self.assertEqual(unrelated["VKBASALT_RELOAD"], "1")
        self.assertNotEqual(
            matched["VKBASALT_CONFIG"],
            unrelated["VKBASALT_CONFIG"],
        )
        self.assertEqual(
            Path(matched["VKBASALT_CONFIG"]).name,
            "steam-12345.conf",
        )
        game_content = Path(matched["VKBASALT_CONFIG"]).read_text(
            encoding="utf-8"
        )
        self.assertIn("effects = fxaa:makoVibrance:dls\n", game_content)
        self.assertIn(
            f'makoVibrance = "{self.service.vkbasalt_shader_dir / "Vibrance.fx"}"\n',
            game_content,
        )
        self.assertIn(
            f'makoCurves = "{self.service.vkbasalt_shader_dir / "Curves.fx"}"\n',
            game_content,
        )
        self.assertIn(
            f'makoTechnicolor = "{self.service.vkbasalt_shader_dir / "Technicolor.fx"}"\n',
            game_content,
        )
        self.assertIn(
            f'makoSepia = "{self.service.vkbasalt_shader_dir / "Sepia.fx"}"\n',
            game_content,
        )
        self.assertIn(
            f'makoMonochrome = "{self.service.vkbasalt_shader_dir / "Monochrome.fx"}"\n',
            game_content,
        )
        self.assertIn(
            f'makoVignette = "{self.service.vkbasalt_shader_dir / "Vignette.fx"}"\n',
            game_content,
        )
        for effect_name, shader_asset in (
            ("makoHDRLook", "FakeHDR.fx"),
            ("makoColourfulness", "Colourfulness.fx"),
            ("makoTechnicolor2", "Technicolor2.fx"),
            ("makoDPX", "DPX.fx"),
            ("makoBleachBypass", "BleachBypass.fx"),
            ("makoNoir", "Noir.fx"),
            ("makoFilmGrain", "FilmGrain.fx"),
            ("makoCartoon", "Cartoon.fx"),
            ("makoNostalgia", "Nostalgia.fx"),
            ("makoChromaticAberration", "ChromaticAberration.fx"),
            ("makoCropStretch", "CropStretch.fx"),
        ):
            self.assertIn(
                f'{effect_name} = "{self.service.vkbasalt_shader_dir / shader_asset}"\n',
                game_content,
            )
        self.assertIn("dlsSharpness = 0.75\n", game_content)
        self.assertIn("dlsDenoise = 0.40\n", game_content)
        for shader_asset in (
            "BleachBypass.fx",
            "Cartoon.fx",
            "ChromaticAberration.fx",
            "CropStretch.fx",
            "Colourfulness.fx",
            "Curves.fx",
            "DPX.fx",
            "FakeHDR.fx",
            "FilmGrain.fx",
            "LICENSE-Colourfulness",
            "LICENSE-SweetFX",
            "Monochrome.fx",
            "Noir.fx",
            "Nostalgia.fx",
            "ReShade.fxh",
            "Sepia.fx",
            "SOURCE.md",
            "Technicolor.fx",
            "Technicolor2.fx",
            "Vibrance.fx",
            "Vignette.fx",
        ):
            self.assertTrue(
                (self.service.vkbasalt_shader_dir / shader_asset).is_file()
            )
        self.assertFalse(
            (self.service.vkbasalt_shader_dir / "ReShadeUI.fxh").exists()
        )
        self.assertIn(
            "casSharpness = 0.25",
            Path(unrelated["VKBASALT_CONFIG"]).read_text(encoding="utf-8"),
        )
        self.assertEqual(
            Path(unrelated["VKBASALT_CONFIG"]).resolve(),
            self.service.vkbasalt_global_config_path,
        )
        self.assertIn(
            "lutFile = default.cube",
            self.service.vkbasalt_global_config_path.read_text(encoding="utf-8"),
        )

        game_config_path = Path(matched["VKBASALT_CONFIG"])
        game_config_path.write_text(
            "# Keep this advanced configuration.\n"
            "effects = deband:fxaa:dls # preserve order\n"
            "debandIterations = 2\n"
            "dlsSharpness = 0.10\n"
            "dlsDenoise = 0.11\n",
            encoding="utf-8",
        )
        self.service._write_wrapper_profile_settings({
            "mako": {
                "external_vulkan_layer": "vkbasalt",
                "vkbasalt_sharpening": "cas",
                "vkbasalt_sharpness": 0.25,
            },
            "cool-game": {
                "external_vulkan_layer": "vkbasalt",
                "vkbasalt_sharpening": "cas",
                "vkbasalt_sharpness": 0.6,
                "vkbasalt_antialiasing": "smaa",
                "vkbasalt_shader": "curves",
            },
        })
        merged = game_config_path.read_text(encoding="utf-8")
        self.assertIn("# Keep this advanced configuration.", merged)
        self.assertIn(
            "effects = deband:smaa:makoCurves:cas # preserve order",
            merged,
        )
        self.assertIn("debandIterations = 2", merged)
        self.assertIn("casSharpness = 0.60", merged)
        self.assertIn("dlsSharpness = 0.10", merged)
        self.assertIn("dlsDenoise = 0.11", merged)

        self.service._write_wrapper_profile_settings({
            "mako": {
                "external_vulkan_layer": "vkbasalt",
                "vkbasalt_sharpening": "cas",
                "vkbasalt_sharpness": 0.25,
            },
            "cool-game": {
                "external_vulkan_layer": "vkbasalt",
                "vkbasalt_sharpening": "dls",
                "vkbasalt_sharpness": 0.7,
                "vkbasalt_dls_denoise": 0.35,
                "vkbasalt_antialiasing": "fxaa",
                "vkbasalt_shader": "vibrance",
            },
        })
        remerged = game_config_path.read_text(encoding="utf-8")
        self.assertIn(
            "effects = deband:fxaa:makoVibrance:dls # preserve order",
            remerged,
        )
        self.assertNotIn("makoCurves", remerged.splitlines()[1])
        self.assertEqual(remerged.count("makoVibrance"), 2)

        for shader, effect in (
            ("technicolor", "makoTechnicolor"),
            ("sepia", "makoSepia"),
            ("monochrome", "makoMonochrome"),
            ("vignette", "makoVignette"),
            ("hdr_look", "makoHDRLook"),
            ("colourfulness", "makoColourfulness"),
            ("technicolor2", "makoTechnicolor2"),
            ("dpx", "makoDPX"),
            ("bleach_bypass", "makoBleachBypass"),
            ("noir", "makoNoir"),
            ("film_grain", "makoFilmGrain"),
            ("cartoon", "makoCartoon"),
            ("nostalgia", "makoNostalgia"),
            ("chromatic_aberration", "makoChromaticAberration"),
            ("crop_stretch", "makoCropStretch"),
            ("clarity", "makoClarity"),
            ("levels_plus", "makoLevelsPlus"),
        ):
            with self.subTest(shader=shader):
                self.service._write_wrapper_profile_settings({
                    "mako": {
                        "external_vulkan_layer": "vkbasalt",
                        "vkbasalt_sharpening": "cas",
                        "vkbasalt_sharpness": 0.25,
                    },
                    "cool-game": {
                        "external_vulkan_layer": "vkbasalt",
                        "vkbasalt_sharpening": "cas",
                        "vkbasalt_sharpness": 0.6,
                        "vkbasalt_antialiasing": "smaa",
                        "vkbasalt_shader": shader,
                    },
                })
                current_effects = game_config_path.read_text(
                    encoding="utf-8"
                ).splitlines()[1]
                self.assertIn(f"smaa:{effect}:cas", current_effects)
                self.assertEqual(current_effects.count("mako"), 1)

        self.service._write_wrapper_profile_settings({
            "cool-game": {
                "external_vulkan_layer": "vkbasalt",
                "vkbasalt_sharpening": "cas",
                "vkbasalt_antialiasing": "fxaa",
                "vkbasalt_shader": "hdr_look:clarity:vibrance:levels_plus",
            },
        })
        self.assertIn(
            "effects = deband:fxaa:makoHDRLook:makoClarity:makoVibrance:makoLevelsPlus:cas # preserve order",
            game_config_path.read_text(encoding="utf-8"),
        )

        game_config_path.unlink()
        missing = self._run_wrapper("12345")
        self.assertEqual(missing["VKBASALT"], "")

        stale_path = self.service.vkbasalt_profile_config_dir / (
            "0" * 24 + ".conf"
        )
        stale_path.write_text("effects = cas\n", encoding="utf-8")
        self.service._write_wrapper_profile_settings({
            "mako": {
                "external_vulkan_layer": "vkbasalt",
            },
        })
        self.assertFalse(stale_path.exists())
        self.assertTrue(self.service.vkbasalt_global_config_path.exists())

    def test_default_vkbasalt_uses_global_file_and_ignores_caller_override(self):
        self.service._write_wrapper_profile_settings({
            "mako": {
                "external_vulkan_layer": "vkbasalt",
            },
        })
        self.service.vkbasalt_layer_dir = (
            self.service.config_dir.parent / "vkbasalt-layer"
        )
        self.service.vkbasalt_layer_dir.mkdir(parents=True)
        (
            self.service.vkbasalt_layer_dir /
            configuration_module.VKBASALT_MANIFEST_FILENAME_64
        ).write_text("{}", encoding="utf-8")
        result = self.service.update_mako_script_from_profile_data(
            self.profile_data
        )
        self.assertTrue(result["success"])

        values = self._run_wrapper("", {
            "VKBASALT_CONFIG_FILE": "/tmp/user-selected-vkbasalt.conf",
        })
        self.assertEqual(
            values["VKBASALT_CONFIG"],
            str(self.service.vkbasalt_global_config_path),
        )

    def test_capture_keeps_the_running_games_shader_filename(self):
        # Exercise real generated launchers, then keep reading the filename a
        # running vkBasalt instance captured before the game profile existed.
        self.service.config_dir = Path(self.temp_dir.name) / "config with spaces"
        self.service.config_file_path = self.service.config_dir / "conf.toml"
        self.service.wrapper_profile_settings_path = self.service.config_dir / "profile-wrapper-settings.json"
        self.service.profile_metadata_path = self.service.config_dir / "profile-metadata.json"
        self.service._save_profile_data(self.profile_data)
        self.service.vkbasalt_layer_dir = Path(self.temp_dir.name) / "vkbasalt-layer"
        self.service.vkbasalt_layer_dir.mkdir()
        (self.service.vkbasalt_layer_dir / configuration_module.VKBASALT_MANIFEST_FILENAME_64).write_text("{}")
        self.assertTrue(self.service.update_profile_config_fields("mako", {
            "external_vulkan_layer": "vkbasalt", "vkbasalt_shader": "hdr_look",
        })["success"])
        default = self.service.vkbasalt_global_config_path
        default.write_text(default.read_text() + "customOption = keep\n")
        live_path = Path(self._run_wrapper("3737680422")["VKBASALT_CONFIG"])
        other_path = Path(self._run_wrapper("67890")["VKBASALT_CONFIG"])
        original_wrapper = self.service.mako_script_path.read_text()

        self.assertNotEqual(live_path, default)
        self.assertNotEqual(live_path, other_path)
        self.assertEqual(live_path.read_text(), default.read_text())
        # Default edits and unrelated profile writes must retain live aliases.
        self.assertTrue(self.service.update_profile_config_fields("mako", {"vkbasalt_shader": "clarity"})["success"])
        self.assertEqual(live_path.read_text(), default.read_text())
        self.assertIn("effects = makoClarity:cas", live_path.read_text())
        original = default.read_text()
        with patch.object(configuration_module, "detect_processes_for_steam_app", return_value=["DNZHRecompiled"]):
            captured = self.service.capture_game_profile("3737680422", "Duke Nukem: Zero Hour", "mako")
        self.assertTrue(captured["success"], captured)
        name = captured["profile_name"]
        self.assertEqual(self.service._vkbasalt_config_path(name), live_path)
        self.assertFalse(live_path.is_symlink())
        self.assertTrue(self.service.update_profile_config_fields(name, {"vkbasalt_shader": "hdr_look:vibrance"})["success"])
        self.assertIn("effects = makoHDRLook:makoVibrance:cas", live_path.read_text())
        self.assertIn("customOption = keep", live_path.read_text())
        self.assertEqual(default.read_text(), original)
        self.assertEqual(other_path.read_text(), original)
        self.assertTrue(self.service.reload_profile_shaders(name)["success"])
        self.assertIn("makoReloadGeneration = 1", live_path.read_text())
        self.assertNotIn("makoReloadGeneration", other_path.read_text())
        self.assertEqual(Path(self._run_wrapper("3737680422")["VKBASALT_CONFIG"]), live_path)
        # An already-starting launcher with the old profile table must not
        # overwrite the captured file or put a symlink inside a directory.
        captured_content = live_path.read_text()
        self.service.mako_script_path.write_text(original_wrapper)
        self.assertEqual(Path(self._run_wrapper("3737680422")["VKBASALT_CONFIG"]), live_path)
        self.assertEqual(live_path.read_text(), captured_content)
        self.assertFalse(live_path.is_symlink())

    def test_default_shader_launch_alias_is_scoped_and_does_not_clobber_files(self):
        from py_modules.mako_plugin.wrapper_generation import vkbasalt_profile_environment_lines

        default = self.service.vkbasalt_global_config_path
        default.parent.mkdir(parents=True)
        default.write_text("effects = cas\n")
        directory = self.service.vkbasalt_profile_config_dir
        config = ConfigurationManager.get_defaults()
        config["external_vulkan_layer"] = "vkbasalt"

        def launch(environment, settings=config):
            lines = vkbasalt_profile_environment_lines("mako", settings, default, directory)
            result = subprocess.run(
                ["bash", "-c", "\n".join(lines + ['printf "%s" "$mako_vkbasalt_config"'])],
                env={"PATH": os.environ["PATH"], **environment},
                check=True, capture_output=True, text=True,
            )
            return result.stdout

        for environment in ({}, {"SteamAppId": "../escape"}, {"SteamAppId": "1;touch bad"},
                            {"SteamAppId": "12345", "MAKO_PROFILE": "mako"}):
            with self.subTest(environment=environment):
                self.assertEqual(launch(environment), str(default))
                self.assertFalse(directory.exists())
        self.assertEqual(launch({"SteamAppId": "12345"}, ConfigurationManager.get_defaults()), "")
        self.assertFalse(directory.exists())

        expected = directory / "steam-12345.conf"
        with ThreadPoolExecutor(max_workers=4) as executor:
            paths = list(executor.map(launch, [{"SteamGameId": "12345"}] * 8))
        self.assertEqual(paths, [str(expected)] * 8)
        self.assertEqual(expected.read_text(), default.read_text())
        self.assertEqual(launch({"STEAM_COMPAT_APP_ID": "12345"}), str(expected))
        self.assertEqual(launch({"SteamAppId": "12345", "SteamGameId": "67890"}), str(expected))

        expected.unlink()
        expected.mkdir()
        self.assertEqual(launch({"SteamAppId": "12345"}), str(default))
        self.assertEqual(list(expected.iterdir()), [])
        expected.rmdir()
        os.mkfifo(expected)
        self.assertEqual(launch({"SteamAppId": "12345"}), str(default))
        expected.unlink()
        foreign = directory / "foreign.conf"
        foreign.write_text("unrelated\n")
        expected.symlink_to(foreign)
        self.assertEqual(launch({"SteamAppId": "12345"}), str(default))
        self.assertEqual(expected.readlink(), foreign)
        self.assertEqual(foreign.read_text(), "unrelated\n")


    def test_process_name_selects_manual_launcher_profile_without_steam_id(self):
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = "CoolGame.exe"
        profile_data = ProfileData(
            current_profile="mako",
            profiles={"mako": ConfigurationManager.get_defaults(), "manual-game": game},
            global_config=self.profile_data["global_config"],
        )
        self.service._write_wrapper_profile_settings({
            "manual-game": {"force_alsa_audio": True},
        })
        lines = self.service._wrapper_profile_configuration_lines(profile_data)
        script = "\n".join(lines + [
            'printf "PROFILE=%s\\nSDL=%s\\n" "${MAKO_PROFILE:-}" "${SDL_AUDIODRIVER:-}"',
        ])

        result = subprocess.run(
            ["bash", "-c", script, "mako-run", "/games/CoolGame.exe"],
            check=True,
            capture_output=True,
            text=True,
            env={"PATH": os.environ.get("PATH", "")},
        )
        values = dict(line.split("=", 1) for line in result.stdout.splitlines())

        self.assertEqual(values["PROFILE"], "manual-game")
        self.assertEqual(values["SDL"], "alsa")

    def test_manual_process_text_cannot_inject_wrapper_commands(self):
        marker = Path(self.temp_dir.name) / "injected"
        game = dict(ConfigurationManager.get_defaults())
        game["active_in"] = f"$(touch {marker}).exe"
        profile_data = ProfileData(
            current_profile="mako",
            profiles={"mako": ConfigurationManager.get_defaults(), "manual-game": game},
            global_config=self.profile_data["global_config"],
        )
        script = "\n".join(
            self.service._wrapper_profile_configuration_lines(profile_data)
            + [":"]
        )

        subprocess.run(
            ["bash", "-c", script, "mako-run", "/games/SafeGame.exe"],
            check=True,
            env={"PATH": os.environ.get("PATH", "")},
        )

        self.assertFalse(marker.exists())

    def test_deleting_profile_removes_identity_and_wrapper_settings(self):
        profile = self.service.create_profile("Manual Game")
        self.assertTrue(profile["success"])
        name = profile["profile_name"]
        config = self.service.get_profile_config(name)["config"]
        config["external_vulkan_layer"] = "vkbasalt"
        self.assertTrue(
            self.service.update_profile_config(name, config)["success"]
        )
        vkbasalt_path = self.service._vkbasalt_config_path(name)
        self.assertRegex(vkbasalt_path.name, r"^profile-[0-9a-f]{12}\.conf$")
        self.assertTrue(vkbasalt_path.is_file())
        self.assertTrue(self.service.set_current_profile(name)["success"])
        deleted = self.service.delete_profile(name)
        self.assertTrue(deleted["success"])
        self.assertEqual(deleted["current_profile"], "mako")

        profiles = self.service.get_profiles()
        self.assertEqual(profiles["current_profile"], "mako")
        self.assertNotIn(name, profiles["profiles"])

        metadata = json.loads(self.service.profile_metadata_path.read_text(encoding="utf-8"))
        settings = json.loads(
            self.service.wrapper_profile_settings_path.read_text(encoding="utf-8")
        )
        self.assertNotIn(name, metadata["profiles"])
        self.assertNotIn(name, settings["profiles"])
        self.assertFalse(vkbasalt_path.exists())

    def test_renaming_profile_keeps_advanced_vkbasalt_edits(self):
        created = self.service.create_profile("Manual Game")
        old_name = created["profile_name"]
        config = self.service.get_profile_config(old_name)["config"]
        config["external_vulkan_layer"] = "vkbasalt"
        self.assertTrue(
            self.service.update_profile_config(old_name, config)["success"]
        )
        old_path = self.service._vkbasalt_config_path(old_name)
        old_path.write_text(
            old_path.read_text(encoding="utf-8") + "lutFile = custom.cube\n",
            encoding="utf-8",
        )

        renamed = self.service.rename_profile(old_name, "Renamed Game")

        self.assertTrue(renamed["success"])
        new_path = self.service._vkbasalt_config_path(renamed["profile_name"])
        self.assertFalse(old_path.exists())
        self.assertIn("lutFile = custom.cube", new_path.read_text(encoding="utf-8"))


class ProcessDetectionTests(unittest.TestCase):
    def test_umu_shortcut_identity_preserves_game_and_launcher_isolation(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            proc_root = Path(temp_dir)
            for pid, executable, game_id in (
                (101, "witcher3.exe", "12346686728579317760"),
                (102, "OtherGame.exe", "15457791678651301888"),
                (103, "REDprelauncher.exe", "12346686728579317760"),
                (104, "comet", "12346686728579317760"),
            ):
                process = proc_root / str(pid)
                process.mkdir()
                (process / "environ").write_bytes(
                    ("SteamAppId=0\0SteamGameId=0\0STEAM_COMPAT_APP_ID=umu-id\0"
                     f"UMU_STEAM_GAME_ID={game_id}\0").encode()
                )
                windows = executable.endswith(".exe")
                (process / "exe").symlink_to(
                    "/proton/wine64-preloader" if windows else f"/app/{executable}"
                )
                (process / "comm").write_text(executable[:15] + "\n")
                (process / "cmdline").write_bytes((executable + "\0").encode())
                (process / "maps").write_text(f"/games/{executable}\n" if windows else "")
            self.assertEqual(detect_processes_for_steam_app("2874687018", proc_root),
                             ["witcher3.exe"])
            self.assertEqual(detect_processes_for_steam_app("3599047586", proc_root),
                             ["OtherGame.exe"])

    def test_umu_identity_rejects_malformed_or_other_game_ids(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            proc_root = Path(temp_dir)
            process = proc_root / "101"
            process.mkdir()
            (process / "comm").write_text("Game.exe\n")
            for game_id in ("", "0", "-1", "2874687018", "12346686728579317761",
                            "12346686728562540544", "18446744073709551616",
                            "not-a-game-id", "9" * 5000):
                with self.subTest(game_id=game_id[:30]):
                    (process / "environ").write_bytes(
                        f"SteamAppId=0\0UMU_STEAM_GAME_ID={game_id}\0".encode()
                    )
                    self.assertEqual(detect_processes_for_steam_app("2874687018", proc_root), [])
            (process / "environ").write_bytes(b"SteamAppId=0\0UMU_STEAM_GAME_ID=292030\0")
            self.assertEqual(detect_processes_for_steam_app("292030", proc_root), ["Game.exe"])
            for app_id in ("", "0", "-1", "4294967296", "9" * 5000):
                with self.subTest(app_id=app_id[:30]):
                    self.assertEqual(detect_processes_for_steam_app(app_id, proc_root), [])

    def test_launcher_identity_excludes_browser_threads_and_game_arguments(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            proc_root = Path(temp_dir)
            processes = [
                ("SocialClubHelper.exe", "CrBrowserMain"),
                ("RockstarService.exe", "RockstarService"),
                ("RockstarErrorHandler.exe", "UnrelatedThread"),
                ("EADesktop.exe", "LauncherThread"),
                ("EALauncher.exe", "EALauncher.exe"),
                ("EABackgroundService.exe", "EABackgroundSer"),
            ]
            for pid, (executable, thread_name) in enumerate(processes, 101):
                process = proc_root / str(pid)
                process.mkdir()
                (process / "environ").write_bytes(b"SteamAppId=12345\0")
                (process / "exe").symlink_to("/proton/wine64-preloader")
                (process / "comm").write_text(thread_name + "\n")
                # A launcher can name the future game in its arguments. Only
                # the actual game process should contribute that identity.
                (process / "cmdline").write_bytes(
                    (executable + "\0MaxPayne3.exe\0").encode()
                )
                (process / "maps").write_text(f"/games/{executable}\n")
            self.assertEqual(detect_processes_for_steam_app("12345", proc_root), [])
            game = proc_root / "202"
            game.mkdir()
            (game / "environ").write_bytes(b"SteamAppId=12345\0")
            (game / "exe").symlink_to("/proton/wine64-preloader")
            (game / "comm").write_text("CrRendererMain\n")
            (game / "cmdline").write_bytes(b"MaxPayne3.exe\0")
            (game / "maps").write_text("/games/MaxPayne3.exe\n/Rockstar/SocialClubHelper.exe\n")
            # Merely mapping a launcher file in a native process is not proof
            # that the native executable itself is an excluded launcher.
            native = proc_root / "201"
            native.mkdir()
            (native / "environ").write_bytes(b"SteamAppId=12345\0")
            (native / "exe").symlink_to("/games/NativeGame")
            (native / "comm").write_text("NativeGame\n")
            (native / "maps").write_text("/Rockstar/SocialClubHelper.exe\n")

            detected = detect_processes_for_steam_app("12345", proc_root)

        self.assertEqual(detected, ["MaxPayne3.exe", "NativeGame"])

    def test_capture_skips_renamed_wine_threads_and_the_mako_fg_host(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            proc_root = Path(temp_dir)
            processes = [
                # Wine names a process after its executable; Ryse renames
                # its main thread, and so the process, to a shared name.
                ("101", b"12345", "/proton/wine64-preloader", "Main",
                 "/games/Ryse/Bin64/Ryse.exe\n", b"Ryse.exe\0"),
                ("102", b"12345", "/proton/wine-preloader", "AssassinsCreedI",
                 "/games/AC2/AssassinsCreedIIGame.exe\n",
                 b"AssassinsCreedIIGame.exe\0"),
                # Wine's name includes the space the alias pattern stops at.
                ("104", b"12345", "/proton/wine64-preloader", "Hollow Knight.e",
                 "140000000-140001000 r-xp 0 00:00 0 "
                 "/games/Hollow Knight/Hollow Knight.exe\n",
                 b"Z:\\games\\Hollow Knight\\Hollow Knight.exe\0"),
                # MAKO FG's host inherits the game's Steam environment.
                ("103", b"12345", "/opt/mako/lib/mako-fg/mako-fg-host",
                 "mako-fg-host", "", b"/opt/mako/lib/mako-fg/mako-fg-host\0"),
                # A native process keeps its process name.
                ("201", b"67890", "/games/native/game-binary", "Main", "",
                 b"/games/native/game-binary\0"),
            ]
            for pid, app_id, executable, comm, maps, cmdline in processes:
                process = proc_root / pid
                process.mkdir()
                (process / "environ").write_bytes(b"SteamAppId=" + app_id + b"\0")
                (process / "exe").symlink_to(executable)
                (process / "comm").write_text(comm + "\n")
                (process / "maps").write_text(maps)
                (process / "cmdline").write_bytes(cmdline)

            wine_games = detect_processes_for_steam_app("12345", proc_root)
            native_game = detect_processes_for_steam_app("67890", proc_root)

        self.assertEqual(
            wine_games,
            ["AssassinsCreedI", "AssassinsCreedIIGame.exe", "Hollow Knight.e",
             "Knight.exe", "Ryse.exe"],
        )
        self.assertEqual(native_game, ["game-binary", "Main"])
        self.assertFalse(is_matchable_process_name("mako-fg-host"))

    def test_generic_launchers_and_rockstar_game_executables_remain_matchable(self):
        for executable in ("Launcher.exe", "MaxPayne3.exe", "PlayMaxPayne3.exe",
                           "GTA5.exe", "RDR2.exe", "MyRockstarService.exe"):
            with self.subTest(executable=executable):
                self.assertTrue(is_matchable_process_name(executable))

    def test_all_registered_launchers_are_excluded_from_profile_aliases(self):
        for name in EXCLUDED_WINDOWS_LAUNCHERS:
            for candidate in (name, name.upper(), name[:15], name[:15].upper(),
                              "C:\\Launcher\\" + name, "/Launcher/" + name):
                with self.subTest(candidate=candidate):
                    self.assertFalse(is_matchable_process_name(candidate))

    def test_ubisoft_launchers_are_not_captured_as_game_aliases(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            proc_root = Path(temp_dir)
            for pid, executable in enumerate((
                    "UbisoftConnect.exe", "upc.exe", "UplayWebCore.exe",
                    "UBISOFTCONNECT.EXE", "TheCrewMotorfest.exe",
                    "MyUbisoftConnect.exe",
            ), 101):
                process = proc_root / str(pid)
                process.mkdir()
                (process / "environ").write_bytes(b"SteamAppId=2698940\0")
                (process / "exe").symlink_to("/proton/wine64-preloader")
                # Linux comm truncates names to 15 bytes.
                (process / "comm").write_text(executable[:15] + "\n")
                (process / "cmdline").write_bytes(
                    ("wine\0C:\\Ubisoft\\" + executable + "\0").encode()
                )
                (process / "maps").write_text("/Ubisoft/" + executable + "\n")
            detected = detect_processes_for_steam_app("2698940", proc_root)
        self.assertEqual(detected, [
            "MyUbisoftConnec", "MyUbisoftConnect.exe",
            "TheCrewMotorfes", "TheCrewMotorfest.exe",
        ])

    def test_one_process_is_checked_against_one_steam_app(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            proc_root = Path(temp_dir)
            (proc_root / "101").mkdir()
            (proc_root / "101" / "environ").write_bytes(b"SteamAppId=302510\0")
            (proc_root / "102").mkdir()
            (proc_root / "102" / "environ").write_bytes(
                b"SteamAppId=0\0UMU_STEAM_GAME_ID=12346686728579317760\0"
            )

            self.assertTrue(process_belongs_to_steam_app(101, "302510", proc_root))
            self.assertFalse(process_belongs_to_steam_app(101, "22330", proc_root))
            self.assertTrue(process_belongs_to_steam_app(102, "2874687018", proc_root))
            self.assertFalse(process_belongs_to_steam_app(103, "302510", proc_root))
            self.assertFalse(process_belongs_to_steam_app(0, "302510", proc_root))
            self.assertFalse(process_belongs_to_steam_app(101, "not-an-app", proc_root))

    def test_scanner_only_returns_processes_with_the_requested_app_id(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            proc_root = Path(temp_dir)
            wanted = proc_root / "101"
            other = proc_root / "202"
            wanted.mkdir()
            other.mkdir()
            (wanted / "environ").write_bytes(b"SteamAppId=12345\0")
            (wanted / "comm").write_text("wine64-preloader\n", encoding="utf-8")
            (wanted / "cmdline").write_bytes(b"wine\0Z:\\Games\\CoolGame.exe\0")
            (wanted / "maps").write_text(
                "/games/CoolGame.exe\n/usr/lib/wine/services.exe\n",
                encoding="utf-8",
            )
            (other / "environ").write_bytes(b"SteamAppId=67890\0")
            (other / "comm").write_text("OtherGame\n", encoding="utf-8")
            (other / "cmdline").write_bytes(b"/games/OtherGame\0")
            (other / "maps").write_text("", encoding="utf-8")

            detected = detect_processes_for_steam_app("12345", proc_root)

        self.assertEqual(detected, ["CoolGame.exe"])


if __name__ == "__main__":
    unittest.main()

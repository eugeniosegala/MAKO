"""Deterministic tests for the generated Vulkan-layer search environment."""

from itertools import product
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch


class _Logger:
    def __getattr__(self, _name):
        return lambda *_args, **_kwargs: None


sys.modules.setdefault("decky", SimpleNamespace(logger=_Logger()))

from py_modules.mako_plugin import configuration as configuration_module  # noqa: E402
from py_modules.mako_plugin.configuration import (  # noqa: E402
    ConfigurationManager,
    ConfigurationService,
)
from py_modules.mako_plugin.config_schema import (  # noqa: E402
    CONFIG_SCHEMA,
    ProfileData,
)
from py_modules.mako_plugin.config_schema_generated import (  # noqa: E402
    ALL_FIELDS,
    get_script_generation_logic,
)
from shared_config import VKBASALT_SHADER_VALUES  # noqa: E402
from py_modules.mako_plugin.wrapper_generation import (  # noqa: E402
    generate_profile_script_content,
    mangohud_fps_limit_policy_lines,
    steam_overlay_preload_policy_lines,
)


class WrapperEnvironmentTests(unittest.TestCase):
    def setUp(self):
        self.service = ConfigurationService(
            logger=_Logger(),
            development_build=False,
        )
        self.service.local_share_dir = Path("/private/mako/implicit_layer.d")
        self.service.user_vulkan_layer_dir = Path(
            "/private/user-vulkan/implicit_layer.d"
        )
        self.service.spatial_scaling_layer_dir = Path(
            "/private/mako/spatial_scaling.d"
        )
        self.service.gamescope_wsi_compatibility_dir = Path(
            "/private/mako/gamescope_wsi_compatibility.d"
        )
        self.service.mangohud_layer_dir = Path("/private/mako/mangohud.d")
        self.service.vkbasalt_layer_dir = Path("/private/mako/vkbasalt.d")
        config_directory = tempfile.TemporaryDirectory()
        self.addCleanup(config_directory.cleanup)
        self.service.config_dir = Path(config_directory.name)
        self.service.config_file_path = self.service.config_dir / "conf.toml"
        self.system_mangohud_config = self.service.config_dir / "system MangoHud.conf"
        self.gamescope_environment = {
            "GAMESCOPE_WAYLAND_DISPLAY": "gamescope-0",
        }
        self.last_stderr = ""

    def _evaluate(self, extra_environment=None, config=None, *, arguments=(), user=None):
        lines = []
        if config is not None:
            lines.extend(self.service._script_configuration_lines(config))
        lines.extend(line.replace("/etc/MangoHud.conf", shlex.quote(str(self.system_mangohud_config)))
                     for line in self.service._generate_layer_environment_lines())
        script = "\n".join(lines + [
            'printf "ADD=%s\\n" "${VK_ADD_IMPLICIT_LAYER_PATH:-}"',
            'printf "IMPLICIT=%s\\n" "${VK_IMPLICIT_LAYER_PATH:-}"',
            'printf "ENABLE=%s\\n" "${ENABLE_MAKO:-}"',
            'printf "SPLIT=%s\\n" "${MAKO_SPLIT_LAYER_CHAIN:-}"',
            'printf "DISABLE_LSFG=%s\\n" "${DISABLE_LSFG:-}"',
            'printf "DISABLE_LSFGVK=%s\\n" "${DISABLE_LSFGVK:-}"',
            'printf "DISABLE_MAKO=%s\\n" "${DISABLE_MAKO:-}"',
            'printf "DISABLE_GAMESCOPE=%s\\n" "${DISABLE_GAMESCOPE_WSI:-}"',
            'printf "ENABLE_GAMESCOPE=%s\\n" "${ENABLE_GAMESCOPE_WSI:-}"',
            'printf "DISABLE_SCALING=%s\\n" "${DISABLE_MAKO_SPATIAL_SCALING:-}"',
            'printf "ENABLE_SCALING=%s\\n" "${ENABLE_MAKO_SPATIAL_SCALING:-}"',
            'printf "HDR_EXPOSURE_DISABLED=%s\\n" "${MAKO_DISABLE_HDR_EXPOSURE:-}"',
            'printf "DXVK_HDR=%s\\n" "${DXVK_HDR:-}"',
            'printf "INSTANCE=%s\\n" "${VK_INSTANCE_LAYERS:-}"',
            'printf "LAYER_PATH=%s\\n" "${VK_LAYER_PATH:-}"',
            'printf "ADD_LAYER_PATH=%s\\n" "${VK_ADD_LAYER_PATH:-}"',
            'printf "EXTERNAL_SELECTOR=%s\\n" "${MAKO_EXTERNAL_VULKAN_LAYER:-}"',
            'printf "MANGOHUD=%s\\n" "${MANGOHUD:-}"',
            'printf "MANGOHUD_DISABLED=%s\\n" "${DISABLE_MANGOHUD:-}"',
            'printf "MANGOHUD_CONFIG=%s\\n" "${MANGOHUD_CONFIG:-}"',
            'printf "MANGOHUD_CONFIGFILE=%s\\n" "${MANGOHUD_CONFIGFILE:-}"',
            'printf "VKBASALT=%s\\n" "${ENABLE_VKBASALT:-}"',
            'printf "VKBASALT_DISABLED=%s\\n" "${DISABLE_VKBASALT:-}"',
            'printf "VKBASALT_CONFIG=%s\\n" "${VKBASALT_CONFIG_FILE:-}"',
            'printf "VKBASALT_RELOAD=%s\\n" "${VKBASALT_CONFIG_RELOAD:-}"',
            'printf "DEVICE_SELECT_DISABLED=%s\\n" "${NODEVICE_SELECT:-}"',
            'printf "MESA_ANTI_LAG_DISABLED=%s\\n" "${DISABLE_LAYER_MESA_ANTI_LAG:-}"',
            'printf "PRELOAD=%s\\n" "${LD_PRELOAD:-}"',
            'printf "WINE_SWITCH=%s\\n" "${WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK-unset}"',
        ])
        environment = {
            "PATH": os.environ.get("PATH", ""),
            **(extra_environment or {}),
        }
        result = subprocess.run(
            ["bash", "-c", script, "mako-run", *arguments],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
            user=user,
        )
        self.last_stderr = result.stderr
        return dict(line.split("=", 1) for line in result.stdout.splitlines())

    def test_preload_policy_matches_independent_native_launcher(self):
        launcher = Path(__file__).resolve().parents[2] / "engine/scripts/mako-launch"
        policy = launcher.read_text(encoding="utf-8").split(
            "# BEGIN MAKO_STEAM_OVERLAY_PRELOAD_POLICY\n", 1
        )[1].split("# END MAKO_STEAM_OVERLAY_PRELOAD_POLICY", 1)[0]
        self.assertEqual(policy.splitlines(), steam_overlay_preload_policy_lines())

    def test_isolated_launch_removes_only_exact_steam_hook_tokens(self):
        for separator in (":", " ", "\t", "\n", "\r", "\v", "\f"):
            with self.subTest(separator=repr(separator)):
                values = self._evaluate({
                    **self.gamescope_environment,
                    "LD_PRELOAD": separator.join([
                        "/steam/ubuntu12_64/gameoverlayrenderer.so",
                        "/tool/keep.so",
                        "/steam/ubuntu12_32/gameoverlayrenderer.so",
                        "$ORIGIN/literal*.so",
                        "/tool/gameoverlayrenderer.so.backup",
                    ]),
                })
                self.assertEqual(values["PRELOAD"],
                    "/tool/keep.so:$ORIGIN/literal*.so:/tool/gameoverlayrenderer.so.backup")

    def test_preloads_are_unchanged_without_steam_hooks(self):
        for preload in ("", "/tool/a.so  :/tool/b.so", "$ORIGIN/literal*.so"):
            with self.subTest(preload=preload):
                self.assertEqual(self._evaluate({"LD_PRELOAD": preload})["PRELOAD"], preload)

    def test_orphaned_preload_is_unset_before_application_exec(self):
        lines = [
            *self.service._script_configuration_lines(ConfigurationManager.get_defaults()),
            *self.service._generate_layer_environment_lines(),
        ]
        result = subprocess.run(
            ["bash", "-euc", "\n".join(lines + ['exec /usr/bin/env']), "_", "/usr/bin/env"],
            env={"PATH": os.environ.get("PATH", ""),
                 **self.gamescope_environment,
                 "LD_PRELOAD": "/steam/ubuntu12_64/gameoverlayrenderer.so"},
            capture_output=True, text=True, check=True,
        )
        self.assertNotIn("LD_PRELOAD=", result.stdout)

    def test_paired_desktop_overlay_preserves_original_preload(self):
        with tempfile.TemporaryDirectory() as directory:
            self.service.user_vulkan_layer_dir = Path(directory)
            (Path(directory) / "steamoverlay_x86_64.json").write_text("{}", encoding="utf-8")
            preload = "/steam/gameoverlayrenderer.so : /tool/keep.so"
            values = self._evaluate({
                "ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1", "LD_PRELOAD": preload,
            }, {**ConfigurationManager.get_defaults(), "disable_steam_overlay": False})
        self.assertEqual(values["PRELOAD"], preload)

    def test_saved_overlay_setting_controls_preload_removal(self):
        preload = "/steam/gameoverlayrenderer.so : /tool/keep.so"
        for disabled in (True, False):
            with self.subTest(disabled=disabled):
                config = {**ConfigurationManager.get_defaults(), "disable_steam_overlay": disabled}
                values = self._evaluate({**self.gamescope_environment, "LD_PRELOAD": preload}, config)
                self.assertEqual(values["PRELOAD"], "/tool/keep.so" if disabled else preload)

    def test_default_removes_explicit_desktop_overlay_layers(self):
        values = self._evaluate({
            "ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1",
            "VK_INSTANCE_LAYERS": "VK_LAYER_existing:VK_LAYER_VALVE_steam_overlay_64:VK_LAYER_VALVE_steam_overlay_32",
            "LD_PRELOAD": "/steam/gameoverlayrenderer.so:/tool/keep.so",
        }, ConfigurationManager.get_defaults())
        self.assertEqual(values["INSTANCE"], "VK_LAYER_existing")
        self.assertEqual(values["PRELOAD"], "/tool/keep.so")

    def test_host_uses_deterministic_private_layer_boundary(self):
        values = self._evaluate(config=ConfigurationManager.get_defaults())
        self.assertEqual(values["ADD"], "")
        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["ENABLE"], "1")
        self.assertEqual(values["SPLIT"], "")
        self.assertEqual(values["DISABLE_LSFG"], "1")
        self.assertEqual(values["DISABLE_LSFGVK"], "1")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["DISABLE_SCALING"], "1")
        self.assertEqual(values["ENABLE_SCALING"], "")
        self.assertEqual(values["DXVK_HDR"], "")
        self.assertEqual(values["INSTANCE"], "")
        self.assertEqual(values["LAYER_PATH"], "")
        self.assertEqual(values["ADD_LAYER_PATH"], "")
        self.assertEqual(values["EXTERNAL_SELECTOR"], "")
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["VKBASALT"], "")
        self.assertEqual(values["VKBASALT_DISABLED"], "1")
        self.assertEqual(values["VKBASALT_CONFIG"], "")
        self.assertEqual(values["VKBASALT_RELOAD"], "")

    def test_desktop_steam_overlay_is_explicit_after_renderer(self):
        with tempfile.TemporaryDirectory() as steam_layer_dir:
            self.service.user_vulkan_layer_dir = Path(steam_layer_dir)
            for filename in ("steamoverlay_x86_64.json", "steamoverlay_i386.json"):
                (self.service.user_vulkan_layer_dir / filename).write_text(
                    "{}", encoding="utf-8"
                )

            values = self._evaluate(
                {
                    "ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1",
                    "VK_LAYER_PATH": "/caller/explicit",
                    "VK_ADD_LAYER_PATH": "/caller/additional-explicit",
                    "VK_INSTANCE_LAYERS":
                        "VK_LAYER_existing:VK_LAYER_VALVE_steam_overlay_64",
                },
                {**ConfigurationManager.get_defaults(), "disable_steam_overlay": False},
            )

        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_VALVE_steam_overlay_64:"
            "VK_LAYER_VALVE_steam_overlay_32:"
            "VK_LAYER_existing",
        )
        self.assertEqual(
            values["LAYER_PATH"],
            f"{steam_layer_dir}:/caller/explicit",
        )
        self.assertEqual(
            values["ADD_LAYER_PATH"], "/caller/additional-explicit"
        )
        self.assertEqual(values["ENABLE"], "")

    def test_steam_overlay_preservation_is_not_used_in_gaming_mode(self):
        with tempfile.TemporaryDirectory() as steam_layer_dir:
            self.service.user_vulkan_layer_dir = Path(steam_layer_dir)
            (self.service.user_vulkan_layer_dir / "steamoverlay_x86_64.json").write_text(
                "{}", encoding="utf-8"
            )
            values = self._evaluate(
                {
                    **self.gamescope_environment,
                    "ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1",
                },
                ConfigurationManager.get_defaults(),
            )

        self.assertEqual(values["INSTANCE"], "")
        self.assertEqual(values["LAYER_PATH"], "")
        self.assertEqual(values["ENABLE"], "1")

    def test_desktop_steam_overlay_follows_managed_shader_layer(self):
        with (
            tempfile.TemporaryDirectory() as steam_layer_dir,
            tempfile.TemporaryDirectory() as vkbasalt_layer_dir,
        ):
            self.service.user_vulkan_layer_dir = Path(steam_layer_dir)
            self.service.vkbasalt_layer_dir = Path(vkbasalt_layer_dir)
            (
                self.service.user_vulkan_layer_dir /
                "steamoverlay_x86_64.json"
            ).write_text("{}", encoding="utf-8")
            (
                self.service.vkbasalt_layer_dir /
                configuration_module.VKBASALT_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "vkbasalt"
            config["disable_steam_overlay"] = False
            values = self._evaluate(
                {"ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1"},
                config,
            )

        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_VKBASALT_post_processing:"
            "VK_LAYER_VALVE_steam_overlay_64",
        )

    def test_desktop_mangohud_counts_game_frames_above_renderer_and_overlay(self):
        with (
            tempfile.TemporaryDirectory() as steam_layer_dir,
            tempfile.TemporaryDirectory() as mangohud_layer_dir,
        ):
            self.service.user_vulkan_layer_dir = Path(steam_layer_dir)
            self.service.mangohud_layer_dir = Path(mangohud_layer_dir)
            (
                self.service.user_vulkan_layer_dir /
                "steamoverlay_x86_64.json"
            ).write_text("{}", encoding="utf-8")
            (
                self.service.mangohud_layer_dir /
                configuration_module.MANGOHUD_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            config["disable_steam_overlay"] = False
            values = self._evaluate(
                {"ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1"},
                config,
            )
            config["mangohud_count_real_frames"] = True
            real = self._evaluate(
                {"ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1"},
                config,
            )

        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_MANGOHUD_overlay_x86_64:"
            "VK_LAYER_VALVE_steam_overlay_64",
        )
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(
            real["INSTANCE"],
            "VK_LAYER_MANGOHUD_overlay_x86_64:"
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_VALVE_steam_overlay_64",
        )

    def test_desktop_steam_overlay_requires_a_readable_manifest(self):
        values = self._evaluate(
            {"ENABLE_VK_LAYER_VALVE_steam_overlay_1": "1"},
            {**ConfigurationManager.get_defaults(), "disable_steam_overlay": False},
        )

        self.assertEqual(values["INSTANCE"], "")
        self.assertEqual(values["LAYER_PATH"], "")
        self.assertEqual(values["ENABLE"], "1")

    def test_frame_generation_off_omits_renderer_and_strips_inherited_mako(self):
        config = ConfigurationManager.get_defaults()
        config["frame_generation_provisioned"] = False
        config["scaling_enabled"] = False

        values = self._evaluate({
            "ENABLE_MAKO": "1",
            "VK_INSTANCE_LAYERS":
                "VK_LAYER_existing:VK_LAYER_MAKO_render:"
                "VK_LAYER_MAKO_spatial_scaling",
        }, config)

        self.assertEqual(values["ENABLE"], "")
        self.assertEqual(values["DISABLE_MAKO"], "1")
        self.assertEqual(values["INSTANCE"], "VK_LAYER_existing")
        self.assertEqual(values["ENABLE_SCALING"], "")
        self.assertEqual(values["VKBASALT"], "")

    def test_wine_switch_is_applied_on_first_launch_without_profile(self):
        config = ConfigurationManager.get_defaults()
        for environment in ({}, {"MAKO_PROFILE": "Half-Life:-2"}, {"MAKO_PROFILE": "Other"}):
            with self.subTest(environment=environment):
                self.assertEqual(self._evaluate(environment, config)["WINE_SWITCH"], "1")

    def test_wine_switch_preserves_explicit_caller_values(self):
        config = ConfigurationManager.get_defaults()
        for value in ("0", "1", ""):
            with self.subTest(value=value):
                values = self._evaluate({
                    "WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK": value,
                }, config)
                self.assertEqual(values["WINE_SWITCH"], value)

    def test_wine_switch_follows_renderer_activation(self):
        config = ConfigurationManager.get_defaults()
        for settings, expected in (
            ({"frame_generation_enabled": False}, "1"),
            ({"frame_generation_provisioned": False, "scaling_enabled": True}, "1"),
            ({"frame_generation_provisioned": False, "scaling_enabled": False}, "unset"),
            ({"disable_mako": True}, "unset"),
        ):
            with self.subTest(settings=settings):
                self.assertEqual(self._evaluate(config=dict(config, **settings))["WINE_SWITCH"], expected)

    def test_scaling_only_keeps_combined_renderer_without_fg_provisioning(self):
        config = ConfigurationManager.get_defaults()
        config["frame_generation_provisioned"] = False
        config["scaling_enabled"] = True

        values = self._evaluate(config=config)

        self.assertEqual(values["ENABLE"], "1")
        self.assertEqual(values["DISABLE_MAKO"], "")
        self.assertEqual(values["INSTANCE"], "")

    def test_shaders_only_activates_vkbasalt_without_renderer(self):
        with tempfile.TemporaryDirectory() as private_dir:
            self.service.vkbasalt_layer_dir = Path(private_dir)
            (
                self.service.vkbasalt_layer_dir /
                configuration_module.VKBASALT_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["frame_generation_provisioned"] = False
            config["scaling_enabled"] = False
            config["external_vulkan_layer"] = "vkbasalt"

            values = self._evaluate(config=config)

        self.assertEqual(values["ENABLE"], "")
        self.assertEqual(values["DISABLE_MAKO"], "1")
        self.assertEqual(values["VKBASALT"], "1")
        self.assertEqual(values["VKBASALT_DISABLED"], "")

    def test_inactive_renderer_does_not_report_a_stale_wsi_choice(self):
        config = ConfigurationManager.get_defaults()
        config["frame_generation_provisioned"] = False
        config["scaling_enabled"] = False
        config["gamescope_wsi_compatibility"] = True

        values = self._evaluate(config=config)

        self.assertEqual(values["DISABLE_MAKO"], "1")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertNotIn("Gamescope WSI skipped", self.last_stderr)

    def test_scaling_without_wsi_uses_combined_renderer_with_staged_layers(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            self.service.gamescope_wsi_compatibility_dir = root / "wsi"
            self.service.spatial_scaling_layer_dir = root / "spatial"
            for directory, name in (
                (self.service.gamescope_wsi_compatibility_dir,
                 configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64),
                (self.service.spatial_scaling_layer_dir,
                 configuration_module.SPATIAL_SCALING_JSON_FILENAME),
            ):
                directory.mkdir()
                (directory / name).write_text("{}", encoding="utf-8")
            flatpak_dir = root / "flatpak"
            flatpak_dir.mkdir()
            (flatpak_dir / configuration_module.SPATIAL_SCALING_JSON_FILENAME).write_text(
                "{}", encoding="utf-8"
            )
            for sandboxed, frame_generation, method in product(
                (False, True), (False, True),
                ("native", "mako", "ls1", "ls1-performance"),
            ):
                with self.subTest(
                    sandboxed=sandboxed, fg=frame_generation, method=method,
                ):
                    config = ConfigurationManager.get_defaults()
                    config.update(
                        scaling_enabled=True,
                        scaling_method=method,
                        frame_generation_enabled=frame_generation,
                        gamescope_wsi_compatibility=False,
                    )
                    original = config.copy()
                    with patch.object(
                        configuration_module, "FLATPAK_IMPLICIT_LAYER_DIR",
                        str(flatpak_dir if sandboxed else root / "absent"),
                    ):
                        values = self._evaluate({
                            **self.gamescope_environment,
                            "ENABLE_GAMESCOPE_WSI": "1",
                            "ENABLE_MAKO_SPATIAL_SCALING": "1",
                            "MAKO_SPLIT_LAYER_CHAIN": "2",
                        }, config)

                    self.assertEqual(
                        values["IMPLICIT"], str(flatpak_dir) if sandboxed
                        else "/private/mako/implicit_layer.d",
                    )
                    self.assertEqual(values["ENABLE"], "1")
                    self.assertEqual(values["INSTANCE"], "")
                    self.assertEqual(values["SPLIT"], "")
                    self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
                    self.assertEqual(values["ENABLE_GAMESCOPE"], "")
                    self.assertEqual(values["DISABLE_SCALING"], "1")
                    self.assertEqual(values["ENABLE_SCALING"], "")
                    self.assertEqual(values["HDR_EXPOSURE_DISABLED"], "1")
                    self.assertEqual(self.last_stderr, "")
                    self.assertEqual(config, original)

    def test_scaling_with_explicit_wsi_admits_presentation_split_at_start(self):
        with (
            tempfile.TemporaryDirectory() as compatibility_dir,
            tempfile.TemporaryDirectory() as scaling_dir,
        ):
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            scaling_path = Path(scaling_dir)
            (
                scaling_path /
                configuration_module.SPATIAL_SCALING_JSON_FILENAME
            ).write_text("{}", encoding="utf-8")
            self.service.spatial_scaling_layer_dir = scaling_path
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(self.gamescope_environment, config)

        self.assertEqual(
            values["IMPLICIT"],
            f"/private/mako/implicit_layer.d:{compatibility_dir}:{scaling_dir}",
        )
        self.assertEqual(values["DISABLE_GAMESCOPE"], "")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["SPLIT"], "2")
        self.assertEqual(values["DISABLE_SCALING"], "")
        self.assertEqual(values["ENABLE_SCALING"], "")
        self.assertEqual(values["ENABLE"], "")
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_FROG_gamescope_wsi_x86_64:"
            "VK_LAYER_MAKO_spatial_scaling",
        )
        self.assertEqual(values["DEVICE_SELECT_DISABLED"], "1")
        self.assertEqual(values["MESA_ANTI_LAG_DISABLED"], "1")

    def test_scaling_profile_fails_closed_without_staged_gamescope_wsi(self):
        with tempfile.TemporaryDirectory() as compatibility_dir:
            self.service.gamescope_wsi_compatibility_dir = Path(
                compatibility_dir
            )
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(
                {
                    **self.gamescope_environment,
                    "ENABLE_GAMESCOPE_WSI": "1",
                },
                config,
            )

        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["SPLIT"], "")
        self.assertEqual(values["DISABLE_SCALING"], "1")
        self.assertEqual(values["ENABLE_SCALING"], "")

    def test_scaling_profile_fails_closed_without_spatial_manifest(self):
        with tempfile.TemporaryDirectory() as compatibility_dir:
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(self.gamescope_environment, config)

        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["SPLIT"], "")
        self.assertEqual(values["DISABLE_SCALING"], "1")
        self.assertEqual(values["ENABLE_SCALING"], "")

    def test_disabled_profile_does_not_force_the_managed_scaling_chain(self):
        with (
            tempfile.TemporaryDirectory() as compatibility_dir,
            tempfile.TemporaryDirectory() as scaling_dir,
        ):
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            scaling_path = Path(scaling_dir)
            (
                scaling_path /
                configuration_module.SPATIAL_SCALING_JSON_FILENAME
            ).write_text("{}", encoding="utf-8")
            self.service.spatial_scaling_layer_dir = scaling_path
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            config["disable_mako"] = True
            values = self._evaluate(
                {"VK_INSTANCE_LAYERS": "VK_LAYER_existing"},
                config,
            )

        self.assertEqual(values["INSTANCE"], "VK_LAYER_existing")
        self.assertEqual(values["DISABLE_MAKO"], "1")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["DISABLE_SCALING"], "1")

    def test_scaling_engine_combines_gamescope_wsi_with_mangohud(self):
        with (
            tempfile.TemporaryDirectory() as compatibility_dir,
            tempfile.TemporaryDirectory() as scaling_dir,
            tempfile.TemporaryDirectory() as system_dir,
        ):
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            scaling_path = Path(scaling_dir)
            (
                scaling_path /
                configuration_module.SPATIAL_SCALING_JSON_FILENAME
            ).write_text("{}", encoding="utf-8")
            self.service.spatial_scaling_layer_dir = scaling_path
            self.service.mangohud_layer_dir = Path(system_dir)
            (
                self.service.mangohud_layer_dir /
                configuration_module.MANGOHUD_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            config["scaling_method"] = "native"
            config["external_vulkan_layer"] = "mangohud"
            values = self._evaluate(self.gamescope_environment, config)
            config["mangohud_count_real_frames"] = True
            real = self._evaluate(self.gamescope_environment, config)

        self.assertEqual(
            values["IMPLICIT"],
            f"/private/mako/implicit_layer.d:{compatibility_dir}:{scaling_dir}:{system_dir}",
        )
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["ENABLE_SCALING"], "")
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_FROG_gamescope_wsi_x86_64:"
            "VK_LAYER_MAKO_spatial_scaling:"
            "VK_LAYER_MANGOHUD_overlay_x86_64",
        )
        self.assertEqual(
            real["INSTANCE"],
            "VK_LAYER_MANGOHUD_overlay_x86_64:"
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_FROG_gamescope_wsi_x86_64:"
            "VK_LAYER_MAKO_spatial_scaling",
        )
        self.assertEqual(real["MANGOHUD"], "")

    def test_explicit_gamescope_wsi_combines_with_vkbasalt(self):
        with (
            tempfile.TemporaryDirectory() as compatibility_dir,
            tempfile.TemporaryDirectory() as system_dir,
        ):
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            self.service.vkbasalt_layer_dir = Path(system_dir)
            (
                self.service.vkbasalt_layer_dir /
                configuration_module.VKBASALT_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["gamescope_wsi_compatibility"] = True
            config["external_vulkan_layer"] = "vkbasalt"
            values = self._evaluate(self.gamescope_environment, config)

        self.assertEqual(
            values["IMPLICIT"],
            f"/private/mako/implicit_layer.d:{compatibility_dir}:{system_dir}",
        )
        self.assertEqual(values["VKBASALT"], "")
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_FROG_gamescope_wsi_x86_64:"
            "VK_LAYER_VKBASALT_post_processing",
        )

    def test_mangohud_profile_admits_only_its_guarded_manifest_directory(self):
        with tempfile.TemporaryDirectory() as system_dir:
            self.service.mangohud_layer_dir = Path(system_dir)
            (
                self.service.mangohud_layer_dir /
                configuration_module.MANGOHUD_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            values = self._evaluate(
                {
                    "MANGOHUD_CONFIG": "fps,frametime,position=top-right",
                    "DISABLE_MANGOHUD": "1",
                },
                config,
            )

        self.assertEqual(
            values["IMPLICIT"],
            f"/private/mako/implicit_layer.d:{system_dir}",
        )
        self._assert_mangohud_below_renderer(values)
        self.assertEqual(values["MANGOHUD_DISABLED"], "")
        self.assertEqual(
            values["MANGOHUD_CONFIG"],
            "fps,frametime,position=top-right",
        )
        self.assertEqual(values["VKBASALT"], "")
        self.assertEqual(values["DEVICE_SELECT_DISABLED"], "1")
        self.assertEqual(values["MESA_ANTI_LAG_DISABLED"], "1")
        self.assertEqual(values["EXTERNAL_SELECTOR"], "")

    def test_mangohud_frame_count_selects_its_side_of_the_renderer(self):
        with tempfile.TemporaryDirectory() as system_dir:
            self.service.mangohud_layer_dir = Path(system_dir)
            for filename in (
                configuration_module.MANGOHUD_MANIFEST_FILENAME_64,
                configuration_module.MANGOHUD_MANIFEST_FILENAME_32,
            ):
                (self.service.mangohud_layer_dir / filename).write_text(
                    "{}", encoding="utf-8"
                )
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            output = self._evaluate(self.gamescope_environment, config)
            config["mangohud_count_real_frames"] = True
            real = self._evaluate(self.gamescope_environment, config)

        both = "VK_LAYER_MANGOHUD_overlay_x86_64:VK_LAYER_MANGOHUD_overlay_x86"
        self._assert_mangohud_below_renderer(output, both)
        self.assertEqual(output["IMPLICIT"], f"/private/mako/implicit_layer.d:{system_dir}")
        self.assertEqual(real["MANGOHUD"], "1")
        self.assertEqual(real["ENABLE"], "1")
        self.assertEqual(real["INSTANCE"], f"{both}:VK_LAYER_MAKO_render")
        self.assertEqual(real["IMPLICIT"], f"{system_dir}:/private/mako/implicit_layer.d")

    def _mangohud_layer_dir_with_both_manifests(self, system_dir):
        self.service.mangohud_layer_dir = Path(system_dir)
        for filename in (
            configuration_module.MANGOHUD_MANIFEST_FILENAME_64,
            configuration_module.MANGOHUD_MANIFEST_FILENAME_32,
        ):
            (self.service.mangohud_layer_dir / filename).write_text(
                "{}", encoding="utf-8"
            )

    def test_mangohud_fps_limit_always_caps_real_frames(self):
        both = "VK_LAYER_MANGOHUD_overlay_x86_64:VK_LAYER_MANGOHUD_overlay_x86"
        notice = "MAKO Decky: MangoHud fps_limit is set; MangoHud runs before Frame Generation so the limit caps real frames."
        with tempfile.TemporaryDirectory() as system_dir, \
                tempfile.TemporaryDirectory() as files:
            self._mangohud_layer_dir_with_both_manifests(system_dir)
            files_dir = Path(files)
            limited = files_dir / "limited.conf"
            limited.write_text("no_display\n  fps_limit = 30\r\n", encoding="utf-8")
            toggled = files_dir / "toggled.conf"
            toggled.write_text("fps_limit=0,30", encoding="utf-8")
            unlimited = files_dir / "unlimited.conf"
            unlimited.write_text(
                "# fps_limit=30\nfps_limit=0 # was 30\nfps_limit_method=late\n",
                encoding="utf-8",
            )
            default_file = files_dir / "xdg/MangoHud/MangoHud.conf"
            default_file.parent.mkdir(parents=True)
            default_file.write_text("fps_limit=45\n", encoding="utf-8")
            cases = (
                ({"MANGOHUD_CONFIG": "fps_limit_method=early,fps_limit=30"}, True),
                ({"MANGOHUD_CONFIG": "no_display:fps_limit=0+30"}, True),
                ({"MANGOHUD_CONFIG": "fps_limit=0,fps_limit_method=early"}, False),
                ({"MANGOHUD_FPS_LIMIT": "30"}, True),
                ({"MANGOHUD_FPS_LIMIT": "0"}, False),
                ({"MANGOHUD_CONFIG": "fps;fps_limit=30"}, True),
                ({"MANGOHUD_CONFIG": "fps_limit=30;fps_limit=0"}, False),
                ({"MANGOHUD_CONFIG": r"custom_text=x\,fps_limit=30"}, False),
                ({"MANGOHUD_CONFIG": "fps,position=top-left"}, False),
                ({"MANGOHUD_CONFIGFILE": str(limited)}, True),
                ({"MANGOHUD_CONFIGFILE": str(toggled)}, True),
                ({"MANGOHUD_CONFIGFILE": str(unlimited)}, False),
                ({"MANGOHUD_CONFIGFILE": str(files_dir / "missing.conf")}, False),
                ({"MANGOHUD_CONFIGFILE": str(files_dir)}, False),
                # Without read_cfg, MANGOHUD_CONFIG replaces the file.
                ({"MANGOHUD_CONFIGFILE": str(limited),
                  "MANGOHUD_CONFIG": "no_display"}, False),
                ({"MANGOHUD_CONFIGFILE": str(limited),
                  "MANGOHUD_CONFIG": "read_cfg,no_display"}, True),
                ({"MANGOHUD_CONFIGFILE": str(limited),
                  "MANGOHUD_CONFIG": "read_cfg,fps_limit=0"}, False),
                ({"MANGOHUD_CONFIGFILE": str(limited), "MANGOHUD_CONFIG": "read_cfg=0"}, False),
                ({"MANGOHUD_CONFIGFILE": str(limited), "MANGOHUD_CONFIG": ""}, False),
                ({"XDG_CONFIG_HOME": str(files_dir / "xdg")}, True),
            )
            for environment, limit in cases:
                with self.subTest(environment=environment):
                    config = ConfigurationManager.get_defaults()
                    config["external_vulkan_layer"] = "mangohud"
                    values = self._evaluate(
                        {**self.gamescope_environment, **environment}, config
                    )
                    if limit:
                        self.assertEqual(values["MANGOHUD"], "1")
                        self.assertEqual(values["ENABLE"], "1")
                        self.assertEqual(values["INSTANCE"], f"{both}:VK_LAYER_MAKO_render")
                        self.assertEqual(
                            values["IMPLICIT"],
                            f"{system_dir}:/private/mako/implicit_layer.d",
                        )
                        self.assertIn(notice, self.last_stderr.splitlines())
                    else:
                        self._assert_mangohud_below_renderer(values, both)
                        self.assertNotIn("fps_limit", self.last_stderr)

            # The setting already selects this side, so only the order is checked.
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            config["mangohud_count_real_frames"] = True
            values = self._evaluate(
                {"MANGOHUD_CONFIG": "fps_limit=30"}, config
            )
            self.assertEqual(values["INSTANCE"], f"{both}:VK_LAYER_MAKO_render")
            self.assertNotIn("fps_limit", self.last_stderr)

    def test_system_mangohud_limit_precedes_user_file_and_yields_to_shared_layout(self):
        shared = self._prepare_mangohud_config()
        shared.unlink()
        user = self.service.config_dir / "MangoHud/MangoHud.conf"
        user.parent.mkdir()
        user.write_text("fps_limit=0\n")
        self.system_mangohud_config.write_text("fps_limit=30\n")
        environment = {"XDG_CONFIG_HOME": str(self.service.config_dir)}
        config = {**ConfigurationManager.get_defaults(), "external_vulkan_layer": "mangohud"}
        values = self._evaluate(environment, config)
        self.assertEqual(values["INSTANCE"], "VK_LAYER_MANGOHUD_overlay_x86_64:VK_LAYER_MAKO_render")
        shared.write_text("fps_limit=0\n")
        self._assert_mangohud_below_renderer(self._evaluate(environment, config))

    def test_shared_mangohud_config_fps_limit_caps_real_frames(self):
        path = self._prepare_mangohud_config()
        path.write_text("fps\nfps_limit=30\n", encoding="utf-8")
        config = ConfigurationManager.get_defaults()
        config["external_vulkan_layer"] = "mangohud"
        values = self._evaluate(
            {"MANGOHUD_CONFIGFILE": "/inherited/without-limit.conf"}, config
        )

        self.assertEqual(values["MANGOHUD_CONFIGFILE"], str(path))
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MANGOHUD_overlay_x86_64:VK_LAYER_MAKO_render",
        )

    def test_mangohud_fps_limit_without_renderer_keeps_implicit_order(self):
        with tempfile.TemporaryDirectory() as system_dir:
            self._mangohud_layer_dir_with_both_manifests(system_dir)
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            config["frame_generation_provisioned"] = False
            config["scaling_enabled"] = False
            values = self._evaluate({"MANGOHUD_CONFIG": "fps_limit=30"}, config)

        self.assertEqual(values["MANGOHUD"], "1")
        self.assertEqual(values["INSTANCE"], "")
        self.assertNotIn("fps_limit", self.last_stderr)

    def test_launch_environment_records_mangohud_position_and_limit(self):
        log_path = self.service.config_dir / "records.log"
        cases = (
            ({}, False, "below-renderer", "0"),
            ({"MANGOHUD_CONFIG": "fps_limit=30"}, False, "above-renderer", "1"),
            ({}, True, "above-renderer", "0"),
        )
        with tempfile.TemporaryDirectory() as system_dir:
            self._mangohud_layer_dir_with_both_manifests(system_dir)
            for environment, real_frames, position, limit in cases:
                with self.subTest(environment=environment, real_frames=real_frames):
                    log_path.unlink(missing_ok=True)
                    config = ConfigurationManager.get_defaults()
                    config["external_vulkan_layer"] = "mangohud"
                    config["mangohud_count_real_frames"] = real_frames
                    self._evaluate({
                        **environment,
                        "MAKO_PRESENT_DIAGNOSTICS": "1",
                        "MAKO_PRESENT_DIAGNOSTICS_LOG": str(log_path),
                    }, config)
                    record = next(
                        line for line in log_path.read_text(encoding="utf-8").splitlines()
                        if "operation=launch-environment" in line
                    )
                    self.assertIn(
                        f" mangohud_position={position} mangohud_fps_limit={limit} proton_log=0",
                        record,
                    )
                    self.assertTrue(record.endswith(" proton_log=0"))

    def test_mangohud_fps_limit_policy_matches_independent_native_launcher(self):
        launcher = Path(__file__).resolve().parents[2] / "engine/scripts/mako-launch"
        policy = launcher.read_text(encoding="utf-8").split(
            "# BEGIN MAKO_MANGOHUD_FPS_LIMIT_POLICY\n", 1
        )[1].split("# END MAKO_MANGOHUD_FPS_LIMIT_POLICY", 1)[0]
        self.assertEqual(policy.splitlines(), mangohud_fps_limit_policy_lines())

    def test_mangohud_without_renderer_keeps_its_activation_gate(self):
        with tempfile.TemporaryDirectory() as system_dir:
            self.service.mangohud_layer_dir = Path(system_dir)
            (
                self.service.mangohud_layer_dir /
                configuration_module.MANGOHUD_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            config["frame_generation_provisioned"] = False
            config["scaling_enabled"] = False
            values = self._evaluate(config=config)

        self.assertEqual(values["MANGOHUD"], "1")
        self.assertEqual(values["INSTANCE"], "")

    def test_mangohud_profile_retains_guarded_32bit_only_installation(self):
        with tempfile.TemporaryDirectory() as system_dir:
            self.service.mangohud_layer_dir = Path(system_dir)
            (
                self.service.mangohud_layer_dir /
                configuration_module.MANGOHUD_MANIFEST_FILENAME_32
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            values = self._evaluate(config=config)

        self.assertEqual(
            values["IMPLICIT"],
            f"/private/mako/implicit_layer.d:{system_dir}",
        )
        self.assertEqual(values["MANGOHUD"], "1")
        self.assertEqual(values["VKBASALT"], "")

    def _assert_mangohud_below_renderer(self, values, layers="VK_LAYER_MANGOHUD_overlay_x86_64"):
        # Older loaders, such as 1.3.239, need the gates; with them set, the
        # Steam Linux Runtime's loader follows discovery order, which matches.
        self.assertEqual(values["MANGOHUD"], "1")
        self.assertEqual(values["ENABLE"], "1")
        self.assertEqual(values["INSTANCE"], f"VK_LAYER_MAKO_render:{layers}")
        self.assertTrue(values["IMPLICIT"].startswith("/private/mako/implicit_layer.d:"))

    def _prepare_mangohud_config(self, manifest="MangoHud.x86_64.json"):
        self.service.mangohud_layer_dir = self.service.config_dir / "layers"
        self.service.mangohud_layer_dir.mkdir()
        (self.service.mangohud_layer_dir / manifest).write_text("{}", encoding="utf-8")
        path = self.service.config_dir / "mangohud.conf"
        path.write_text("fps\n", encoding="utf-8")
        return path

    def test_shared_mangohud_config_replaces_inherited_path_for_both_architectures(self):
        shared = self._prepare_mangohud_config()
        config = {**ConfigurationManager.get_defaults(), "external_vulkan_layer": "mangohud"}
        for manifest in ("MangoHud.x86_64.json", "MangoHud.x86.json"):
            for path in self.service.mangohud_layer_dir.iterdir():
                path.unlink()
            (self.service.mangohud_layer_dir / manifest).write_text("{}", encoding="utf-8")
            for inherited in (None, "", "/run/user/1000/gamescope.123/mangohud.config", "/custom/game.conf"):
                with self.subTest(manifest=manifest, inherited=inherited):
                    environment = {"MANGOHUD_CONFIG": "fps,read_cfg"}
                    if inherited is not None:
                        environment["MANGOHUD_CONFIGFILE"] = inherited
                    values = self._evaluate(environment, config)
                    if manifest == "MangoHud.x86_64.json":
                        self._assert_mangohud_below_renderer(values)
                    else:
                        self.assertEqual(values["MANGOHUD"], "1")
                    self.assertEqual(values["MANGOHUD_CONFIGFILE"], str(shared))
                    self.assertEqual(values["MANGOHUD_CONFIG"], "fps,read_cfg")
                    self.assertEqual(environment.get("MANGOHUD_CONFIGFILE"), inherited)

    def test_missing_or_nonregular_mangohud_config_preserves_inherited_path(self):
        shared = self._prepare_mangohud_config()
        shared.unlink()
        config = {**ConfigurationManager.get_defaults(), "external_vulkan_layer": "mangohud"}
        for kind in ("missing", "directory", "fifo", "dangling-symlink"):
            with self.subTest(kind=kind):
                if kind == "directory":
                    shared.mkdir()
                elif kind == "fifo":
                    os.mkfifo(shared)
                elif kind == "dangling-symlink":
                    shared.symlink_to(shared.parent / "missing-target")
                for inherited in (None, "/run/user/1000/gamescope.123/mangohud.config"):
                    environment = {} if inherited is None else {"MANGOHUD_CONFIGFILE": inherited}
                    values = self._evaluate(environment, config)
                    self._assert_mangohud_below_renderer(values)
                    self.assertEqual(values["MANGOHUD_CONFIGFILE"], inherited or "")
                if kind == "directory":
                    shared.rmdir()
                elif kind != "missing":
                    shared.unlink()

    def test_unreadable_mangohud_config_preserves_inherited_path(self):
        shared = self._prepare_mangohud_config()
        # Root can read mode-000 files; run that case as an unprivileged UID.
        self.service.config_dir.chmod(0o755)
        shared.chmod(0)
        values = self._evaluate(
            {"MANGOHUD_CONFIGFILE": "/inherited.conf"},
            {**ConfigurationManager.get_defaults(), "external_vulkan_layer": "mangohud"},
            user=65534 if os.geteuid() == 0 else None,
        )
        self._assert_mangohud_below_renderer(values)
        self.assertEqual(values["MANGOHUD_CONFIGFILE"], "/inherited.conf")

    def test_shared_mangohud_config_requires_supported_activation(self):
        self._prepare_mangohud_config()
        config = {**ConfigurationManager.get_defaults(), "external_vulkan_layer": "mangohud"}
        for tool in ("", "vkbasalt"):
            with self.subTest(tool=tool):
                values = self._evaluate(
                    {"MANGOHUD_CONFIGFILE": "/inherited.conf"},
                    {**config, "external_vulkan_layer": tool},
                )
                self.assertEqual(values["MANGOHUD_CONFIGFILE"], "/inherited.conf")
        with patch.object(configuration_module, "FLATPAK_IMPLICIT_LAYER_DIR", str(self.service.config_dir)):
            values = self._evaluate({"MANGOHUD_CONFIGFILE": "/inherited.conf"}, config)
            self.assertEqual(values["MANGOHUD_CONFIGFILE"], "/inherited.conf")
        values = self._evaluate(
            {"MANGOHUD_CONFIGFILE": "/inherited.conf"}, config,
            arguments=("flatpak", "run", "example.Game"),
        )
        self.assertEqual(values["MANGOHUD_CONFIGFILE"], "/inherited.conf")
        for manifest in self.service.mangohud_layer_dir.iterdir():
            manifest.unlink()
        values = self._evaluate({"MANGOHUD_CONFIGFILE": "/inherited.conf"}, config)
        self.assertEqual(values["MANGOHUD_CONFIGFILE"], "/inherited.conf")

    def test_mangohud_config_is_selected_at_launch_and_allows_per_game_override(self):
        # Shell metacharacters in the canonical config path must stay literal.
        self.service.config_dir /= "custom 'config' $HOME `false` $(false)"
        self.service.config_dir.mkdir()
        shared = self._prepare_mangohud_config()
        shared.unlink()
        config = {**ConfigurationManager.get_defaults(), "external_vulkan_layer": "mangohud"}
        wrapper = self.service.config_dir / "mako-run"
        wrapper.write_text(self.service._generate_script_content(config), encoding="utf-8")
        wrapper.chmod(0o755)
        environment = {"PATH": os.environ.get("PATH", ""), "MANGOHUD_CONFIGFILE": "/inherited.conf"}

        def launch(*arguments):
            result = subprocess.run(
                [str(wrapper), *arguments, "/usr/bin/env"], env=environment,
                check=True, capture_output=True, text=True, timeout=10,
            )
            return dict(line.split("=", 1) for line in result.stdout.splitlines())

        self.assertEqual(launch()["MANGOHUD_CONFIGFILE"], "/inherited.conf")
        shared.write_text("fps\n", encoding="utf-8")
        self.assertEqual(launch()["MANGOHUD_CONFIGFILE"], str(shared))
        self.assertEqual(
            launch("/usr/bin/env", "MANGOHUD_CONFIGFILE=/per-game config.conf")["MANGOHUD_CONFIGFILE"],
            "/per-game config.conf",
        )
        shared.unlink()
        self.assertEqual(launch()["MANGOHUD_CONFIGFILE"], "/inherited.conf")

    def test_shared_mangohud_config_follows_each_automatically_selected_profile(self):
        shared = self._prepare_mangohud_config()
        defaults = ConfigurationManager.get_defaults()
        profiles = {name: dict(defaults) for name in ("mako", "first", "second", "disabled")}
        settings = {
            name: self.service._normalize_wrapper_settings({
                **defaults,
                "external_vulkan_layer": "" if name == "disabled" else "mangohud",
            })
            for name in profiles
        }
        script = generate_profile_script_content(
            ProfileData(current_profile="mako", profiles=profiles, global_config={}),
            settings,
            {name: {"steam_app_id": app_id} for name, app_id in (
                ("first", "101"), ("second", "102"), ("disabled", "103"),
            )},
            self.service._wrapper_generation_context(),
        )
        wrapper = self.service.config_dir / "mako-run"
        wrapper.write_text(script, encoding="utf-8")
        wrapper.chmod(0o755)
        for app_id in ("", "101", "102", "103"):
            with self.subTest(app_id=app_id):
                result = subprocess.run(
                    [str(wrapper), "/usr/bin/env"],
                    env={"PATH": os.environ.get("PATH", ""), "SteamAppId": app_id,
                         "MANGOHUD_CONFIGFILE": "/inherited.conf"},
                    check=True, capture_output=True, text=True, timeout=10,
                )
                values = dict(line.split("=", 1) for line in result.stdout.splitlines())
                self.assertEqual(
                    values["MANGOHUD_CONFIGFILE"],
                    "/inherited.conf" if app_id == "103" else str(shared),
                )

    def test_selected_postprocess_tool_fails_closed_without_staged_manifest(self):
        with tempfile.TemporaryDirectory() as empty_dir:
            self.service.mangohud_layer_dir = Path(empty_dir)
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "mangohud"
            values = self._evaluate(
                {"MANGOHUD": "1", "ENABLE_VKBASALT": "1"},
                config,
            )

        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["VKBASALT"], "")
        self.assertEqual(values["DEVICE_SELECT_DISABLED"], "")
        self.assertEqual(values["MESA_ANTI_LAG_DISABLED"], "")

    def test_vkbasalt_profile_never_falls_back_to_host_activation(self):
        with tempfile.TemporaryDirectory() as empty_private_dir:
            self.service.vkbasalt_layer_dir = Path(empty_private_dir)
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "vkbasalt"
            values = self._evaluate(
                {
                    "ENABLE_VKBASALT": "1",
                    "VKBASALT_CONFIG_FILE": "/outside/vkbasalt.conf",
                    "VK_IMPLICIT_LAYER_PATH":
                        "/usr/share/vulkan/implicit_layer.d",
                    "VK_ADD_IMPLICIT_LAYER_PATH":
                        "/usr/local/share/vulkan/implicit_layer.d",
                    "VK_INSTANCE_LAYERS":
                        "VK_LAYER_VKBASALT_post_processing",
                },
                config,
            )

        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["ADD"], "")
        self.assertEqual(values["INSTANCE"], "")
        self.assertEqual(values["VKBASALT"], "")
        self.assertEqual(values["VKBASALT_DISABLED"], "1")
        self.assertEqual(values["VKBASALT_CONFIG"], "")

    def test_vkbasalt_profile_is_mutually_exclusive_with_mangohud(self):
        with tempfile.TemporaryDirectory() as system_dir:
            self.service.vkbasalt_layer_dir = Path(system_dir)
            (
                self.service.vkbasalt_layer_dir /
                configuration_module.VKBASALT_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "vkbasalt"
            values = self._evaluate(
                {
                    "MANGOHUD": "1",
                    "DISABLE_VKBASALT": "1",
                },
                config,
            )

        self.assertEqual(
            values["IMPLICIT"],
            f"/private/mako/implicit_layer.d:{system_dir}",
        )
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["VKBASALT"], "1")
        self.assertEqual(values["VKBASALT_DISABLED"], "")
        self.assertEqual(values["VKBASALT_RELOAD"], "")
        self.assertEqual(values["DEVICE_SELECT_DISABLED"], "1")
        self.assertEqual(values["MESA_ANTI_LAG_DISABLED"], "1")

    def test_explicit_gamescope_wsi_compatibility_is_independent(self):
        with tempfile.TemporaryDirectory() as compatibility_dir:
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            config = ConfigurationManager.get_defaults()
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(
                {
                    **self.gamescope_environment,
                    "DISABLE_GAMESCOPE_WSI": "1",
                    "MANGOHUD": "1",
                    "ENABLE_VKBASALT": "1",
                },
                config,
            )

        self.assertEqual(
            values["IMPLICIT"],
            f"/private/mako/implicit_layer.d:{compatibility_dir}",
        )
        self.assertEqual(values["DISABLE_GAMESCOPE"], "")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_FROG_gamescope_wsi_x86_64",
        )
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["VKBASALT"], "")
        self.assertEqual(values["DEVICE_SELECT_DISABLED"], "1")
        self.assertEqual(values["MESA_ANTI_LAG_DISABLED"], "1")

    def test_gamescope_wsi_compatibility_fails_closed_without_its_manifest(self):
        with tempfile.TemporaryDirectory() as compatibility_dir:
            self.service.gamescope_wsi_compatibility_dir = Path(
                compatibility_dir
            )
            config = ConfigurationManager.get_defaults()
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(
                {
                    **self.gamescope_environment,
                    "ENABLE_GAMESCOPE_WSI": "1",
                },
                config,
            )

        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")

    def test_default_profile_rejects_inherited_external_activation(self):
        values = self._evaluate(
            {
                "MANGOHUD": "1",
                "ENABLE_VKBASALT": "1",
                "VKBASALT_CONFIG_FILE": "/outside/vkbasalt.conf",
                "VK_INSTANCE_LAYERS":
                    "VK_LAYER_existing:VK_LAYER_VKBASALT_post_processing",
            },
            ConfigurationManager.get_defaults(),
        )

        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["VKBASALT"], "")
        self.assertEqual(values["VKBASALT_DISABLED"], "1")
        self.assertEqual(values["VKBASALT_CONFIG"], "")
        self.assertEqual(values["INSTANCE"], "VK_LAYER_existing")

    def test_external_layer_schema_rejects_unknown_tools(self):
        config = ConfigurationManager.get_defaults()
        config["external_vulkan_layer"] = "renderdoc"

        with self.assertRaisesRegex(ValueError, "external_vulkan_layer"):
            ConfigurationManager.validate_config(config)

    def test_external_layer_schema_rejects_released_v22_gamescope_value(self):
        config = ConfigurationManager.get_defaults()
        config["external_vulkan_layer"] = "gamescope-wsi"

        with self.assertRaisesRegex(ValueError, "external_vulkan_layer"):
            ConfigurationManager.validate_config(config)

    def test_vkbasalt_schema_rejects_invalid_managed_values(self):
        invalid_values = {
            "vkbasalt_sharpening": "unsharp-mask",
            "vkbasalt_sharpness": 1.01,
            "vkbasalt_dls_denoise": -0.01,
            "vkbasalt_antialiasing": "taa",
            "vkbasalt_shader": "bloom",
        }
        for field_name, value in invalid_values.items():
            with self.subTest(field_name=field_name):
                config = ConfigurationManager.get_defaults()
                config[field_name] = value
                with self.assertRaisesRegex(ValueError, field_name):
                    ConfigurationManager.validate_config(config)

    def test_vkbasalt_schema_accepts_every_bundled_shader(self):
        for shader in VKBASALT_SHADER_VALUES:
            with self.subTest(shader=shader):
                config = ConfigurationManager.get_defaults()
                config["vkbasalt_shader"] = shader
                self.assertEqual(
                    ConfigurationManager.validate_config(config)[
                        "vkbasalt_shader"
                    ],
                    shader,
                )

    def test_existing_instance_layer_order_is_preserved(self):
        values = self._evaluate({
            "VK_INSTANCE_LAYERS": "VK_LAYER_existing_one:VK_LAYER_existing_two",
        })
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_existing_one:VK_LAYER_existing_two",
        )

    def test_inherited_managed_layer_is_rebuilt_by_the_wrapper(self):
        values = self._evaluate({
            "VK_INSTANCE_LAYERS":
                "VK_LAYER_existing:VK_LAYER_MAKO_render",
        })
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_existing",
        )

    def test_scaling_chain_precedes_caller_requested_instance_layers(self):
        with (
            tempfile.TemporaryDirectory() as compatibility_dir,
            tempfile.TemporaryDirectory() as scaling_dir,
        ):
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            scaling_path = Path(scaling_dir)
            (
                scaling_path /
                configuration_module.SPATIAL_SCALING_JSON_FILENAME
            ).write_text("{}", encoding="utf-8")
            self.service.spatial_scaling_layer_dir = scaling_path
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(
                {
                    **self.gamescope_environment,
                    "VK_INSTANCE_LAYERS":
                        "VK_LAYER_existing_one:VK_LAYER_existing_two",
                },
                config,
            )

        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_FROG_gamescope_wsi_x86_64:"
            "VK_LAYER_MAKO_spatial_scaling:"
            "VK_LAYER_existing_one:VK_LAYER_existing_two",
        )

    def test_desktop_scaling_skips_gamescope_wsi_without_a_modal_path(self):
        with (
            tempfile.TemporaryDirectory() as compatibility_dir,
            tempfile.TemporaryDirectory() as scaling_dir,
        ):
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            scaling_path = Path(scaling_dir)
            (
                scaling_path /
                configuration_module.SPATIAL_SCALING_JSON_FILENAME
            ).write_text("{}", encoding="utf-8")
            self.service.spatial_scaling_layer_dir = scaling_path
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(config=config)

        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["DISABLE_SCALING"], "1")
        self.assertEqual(values["SPLIT"], "")
        self.assertEqual(values["INSTANCE"], "")
        self.assertIn(
            "MAKO Decky: Gamescope WSI skipped: no active Gamescope session",
            self.last_stderr,
        )

    def test_nested_wayland_session_does_not_admit_gamescope_wsi(self):
        with tempfile.TemporaryDirectory() as compatibility_dir:
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            config = ConfigurationManager.get_defaults()
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(
                {
                    "GAMESCOPE_WAYLAND_DISPLAY": "gamescope-0",
                    "WAYLAND_DISPLAY": "wayland-0",
                },
                config,
            )

        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["INSTANCE"], "")
        self.assertIn("no active Gamescope session", self.last_stderr)

    def test_matching_wayland_session_admits_gamescope_wsi(self):
        with tempfile.TemporaryDirectory() as compatibility_dir:
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            config = ConfigurationManager.get_defaults()
            config["gamescope_wsi_compatibility"] = True
            values = self._evaluate(
                {
                    "GAMESCOPE_WAYLAND_DISPLAY": "gamescope-0",
                    "WAYLAND_DISPLAY": "gamescope-0",
                },
                config,
            )

        self.assertEqual(values["DISABLE_GAMESCOPE"], "")
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:"
            "VK_LAYER_FROG_gamescope_wsi_x86_64",
        )
        self.assertEqual(self.last_stderr, "")

    def _evaluate_profile_selection(self, lines, extra_environment=None):
        script = "\n".join(lines + [
            'printf "PROFILE=%s\\n" "${MAKO_PROFILE:-}"',
            'printf "FALLBACK=%s\\n" "${MAKO_PROFILE_FALLBACK:-}"',
        ])
        result = subprocess.run(
            ["bash", "-c", script],
            check=True,
            capture_output=True,
            text=True,
            env={"PATH": os.environ.get("PATH", ""), **(extra_environment or {})},
        )
        return dict(line.split("=", 1) for line in result.stdout.splitlines())

    def test_caller_profile_wins_over_the_decky_selected_profile(self):
        lines = self.service._profile_selection_lines(
            "decky-mako",
            {"active_in": ""},
            automatic_matching_enabled=False,
        )

        values = self._evaluate_profile_selection(
            lines,
            {"MAKO_PROFILE": "dolphin-starfox"},
        )

        self.assertEqual(values["PROFILE"], "dolphin-starfox")
        self.assertEqual(values["FALLBACK"], "")

    def test_selected_profile_is_the_fallback_without_a_caller_override(self):
        lines = self.service._profile_selection_lines(
            "decky-mako",
            {"active_in": ""},
            automatic_matching_enabled=False,
        )

        values = self._evaluate_profile_selection(lines)

        self.assertEqual(values["PROFILE"], "")
        self.assertEqual(values["FALLBACK"], "decky-mako")

    def test_automatic_matching_retains_a_low_priority_default_fallback(self):
        lines = self.service._profile_selection_lines(
            "mako",
            {"active_in": "CoolGame.exe"},
            automatic_matching_enabled=True,
        )

        values = self._evaluate_profile_selection(lines)

        self.assertEqual(values["PROFILE"], "")
        self.assertEqual(values["FALLBACK"], "mako")

    def test_existing_additional_paths_are_excluded_on_host(self):
        values = self._evaluate(
            {"VK_ADD_IMPLICIT_LAYER_PATH": "/caller/one:/caller/two"},
            ConfigurationManager.get_defaults(),
        )
        self.assertEqual(values["ADD"], "")
        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")

    def test_caller_override_path_is_replaced_on_host(self):
        values = self._evaluate(
            {
                "VK_IMPLICIT_LAYER_PATH": "/caller/override",
                "VK_ADD_IMPLICIT_LAYER_PATH": "/ignored/by/loader",
            },
            ConfigurationManager.get_defaults(),
        )
        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["ADD"], "")

    def test_sdr_boundary_uses_deterministic_layer_discovery(self):
        values = self._evaluate(
            {
                "MAKO_DISABLE_HDR_EXPOSURE": "1",
                "VK_IMPLICIT_LAYER_PATH": "/caller/override",
                "VK_ADD_IMPLICIT_LAYER_PATH": "/caller/additional",
            },
            {"disable_hdr_exposure": True},
        )
        self.assertEqual(values["IMPLICIT"], "/private/mako/implicit_layer.d")
        self.assertEqual(values["ADD"], "")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["DXVK_HDR"], "")

    def test_flatpak_uses_deterministic_extension_boundary(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            previous = configuration_module.FLATPAK_IMPLICIT_LAYER_DIR
            configuration_module.FLATPAK_IMPLICIT_LAYER_DIR = temp_dir
            try:
                values = self._evaluate(config=ConfigurationManager.get_defaults())
            finally:
                configuration_module.FLATPAK_IMPLICIT_LAYER_DIR = previous

        self.assertEqual(values["ADD"], "")
        self.assertEqual(values["IMPLICIT"], temp_dir)
        self.assertEqual(values["ENABLE"], "1")

    def test_flatpak_discards_caller_layer_paths(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            previous = configuration_module.FLATPAK_IMPLICIT_LAYER_DIR
            configuration_module.FLATPAK_IMPLICIT_LAYER_DIR = temp_dir
            try:
                values = self._evaluate(
                    {
                        "VK_IMPLICIT_LAYER_PATH": "/caller/override",
                        "VK_ADD_IMPLICIT_LAYER_PATH": "/caller/additional",
                    }
                )
            finally:
                configuration_module.FLATPAK_IMPLICIT_LAYER_DIR = previous

        self.assertEqual(values["ADD"], "")
        self.assertEqual(values["IMPLICIT"], temp_dir)

    def test_flatpak_does_not_admit_selected_host_external_layer(self):
        with tempfile.TemporaryDirectory() as flatpak_dir:
            with tempfile.TemporaryDirectory() as system_dir:
                self.service.mangohud_layer_dir = Path(system_dir)
                (
                    self.service.mangohud_layer_dir /
                    configuration_module.MANGOHUD_MANIFEST_FILENAME_64
                ).write_text("{}", encoding="utf-8")
                config = ConfigurationManager.get_defaults()
                config["external_vulkan_layer"] = "mangohud"
                with patch.object(
                    configuration_module,
                    "FLATPAK_IMPLICIT_LAYER_DIR",
                    flatpak_dir,
                ):
                    values = self._evaluate(config=config)

        self.assertEqual(values["IMPLICIT"], flatpak_dir)
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["VKBASALT"], "")

    def test_flatpak_admits_only_its_packaged_vkbasalt(self):
        with tempfile.TemporaryDirectory() as flatpak_dir:
            (
                Path(flatpak_dir) /
                configuration_module.VKBASALT_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "vkbasalt"
            with patch.object(
                configuration_module,
                "FLATPAK_IMPLICIT_LAYER_DIR",
                flatpak_dir,
            ):
                values = self._evaluate(
                    {"DISABLE_VKBASALT": "1"},
                    config,
                )

        self.assertEqual(values["IMPLICIT"], flatpak_dir)
        self.assertEqual(values["MANGOHUD"], "")
        self.assertEqual(values["VKBASALT"], "1")
        self.assertEqual(values["VKBASALT_DISABLED"], "")

    def test_flatpak_admits_staged_gamescope_wsi_compatibility_mode(self):
        with tempfile.TemporaryDirectory() as flatpak_dir:
            with tempfile.TemporaryDirectory() as compatibility_dir:
                compatibility_path = Path(compatibility_dir)
                (
                    compatibility_path /
                    configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
                ).write_text("{}", encoding="utf-8")
                self.service.gamescope_wsi_compatibility_dir = (
                    compatibility_path
                )
                config = ConfigurationManager.get_defaults()
                config["gamescope_wsi_compatibility"] = True
                with patch.object(
                    configuration_module,
                    "FLATPAK_IMPLICIT_LAYER_DIR",
                    flatpak_dir,
                ):
                    values = self._evaluate(
                        self.gamescope_environment,
                        config,
                    )

        self.assertEqual(
            values["IMPLICIT"],
            f"{flatpak_dir}:{compatibility_path}",
        )
        self.assertEqual(values["DISABLE_GAMESCOPE"], "")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:VK_LAYER_FROG_gamescope_wsi_x86_64",
        )

    def test_flatpak_scaling_uses_packaged_spatial_layer_after_staged_wsi(self):
        with tempfile.TemporaryDirectory() as flatpak_dir:
            with tempfile.TemporaryDirectory() as compatibility_dir:
                compatibility_path = Path(compatibility_dir)
                (
                    compatibility_path /
                    configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
                ).write_text("{}", encoding="utf-8")
                self.service.gamescope_wsi_compatibility_dir = (
                    compatibility_path
                )
                (
                    Path(flatpak_dir) /
                    configuration_module.SPATIAL_SCALING_JSON_FILENAME
                ).write_text("{}", encoding="utf-8")
                config = ConfigurationManager.get_defaults()
                config["scaling_enabled"] = True
                config["gamescope_wsi_compatibility"] = True
                with patch.object(
                    configuration_module,
                    "FLATPAK_IMPLICIT_LAYER_DIR",
                    flatpak_dir,
                ):
                    values = self._evaluate(
                        self.gamescope_environment,
                        config,
                    )

        self.assertEqual(
            values["IMPLICIT"],
            f"{flatpak_dir}:{compatibility_path}",
        )
        self.assertEqual(values["DISABLE_GAMESCOPE"], "")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["SPLIT"], "2")
        self.assertEqual(values["DISABLE_SCALING"], "")
        self.assertEqual(values["ENABLE_SCALING"], "")
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_MAKO_render:VK_LAYER_FROG_gamescope_wsi_x86_64:VK_LAYER_MAKO_spatial_scaling",
        )

    def test_direct_flatpak_shortcut_receives_ordered_chain_per_launch(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            flatpak_layer_dir = "/usr/lib/extensions/vulkan/"
            flatpak_layer_dir += "makorender/share/vulkan/implicit_layer.d"
            compatibility_path = root / "gamescope-wsi"
            compatibility_path.mkdir()
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            self.service.config_dir = root / "config"
            self.service.config_file_path = self.service.config_dir / "conf.toml"

            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            with patch.object(
                configuration_module,
                "FLATPAK_IMPLICIT_LAYER_DIR",
                str(flatpak_layer_dir),
            ):
                wrapper = root / "mako-run"
                wrapper.write_text(
                    self.service._generate_script_content(config),
                    encoding="utf-8",
                )
            wrapper.chmod(0o755)

            captured = root / "flatpak-arguments"
            fake_flatpak = root / "flatpak"
            fake_flatpak.write_text(
                "#!/bin/bash\nprintf '%s\\n' \"$@\" > \"$MAKO_CAPTURE\"\n",
                encoding="utf-8",
            )
            fake_flatpak.chmod(0o755)

            subprocess.run(
                [
                    str(wrapper),
                    str(fake_flatpak),
                    "run",
                    "--branch=stable",
                    "org.DolphinEmu.dolphin-emu",
                    "--batch",
                ],
                check=True,
                env={
                    "PATH": os.environ.get("PATH", ""),
                    "MAKO_CAPTURE": str(captured),
                    **self.gamescope_environment,
                },
            )

            arguments = captured.read_text(encoding="utf-8").splitlines()
            self.assertEqual(arguments[0], "run")
            self.assertIn("--env=MAKO_SPLIT_LAYER_CHAIN=2", arguments)
            self.assertIn(
                "--env=VK_INSTANCE_LAYERS="
                "VK_LAYER_MAKO_render:"
                "VK_LAYER_FROG_gamescope_wsi_x86_64:"
                "VK_LAYER_MAKO_spatial_scaling",
                arguments,
            )
            self.assertIn(
                f"--env=VK_IMPLICIT_LAYER_PATH={flatpak_layer_dir}:"
                f"{compatibility_path}",
                arguments,
            )
            self.assertIn("--unset-env=DISABLE_GAMESCOPE_WSI", arguments)
            self.assertIn("--unset-env=ENABLE_MAKO", arguments)
            self.assertEqual(
                arguments[-3:],
                [
                    "--branch=stable",
                    "org.DolphinEmu.dolphin-emu",
                    "--batch",
                ],
            )

    def test_direct_flatpak_shortcut_receives_vkbasalt_per_launch(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            flatpak_layer_dir = (
                "/usr/lib/extensions/vulkan/makorender/"
                "share/vulkan/implicit_layer.d"
            )
            self.service.config_dir = root / "config"
            self.service.config_file_path = self.service.config_dir / "conf.toml"
            config = ConfigurationManager.get_defaults()
            config["external_vulkan_layer"] = "vkbasalt"
            self.service._write_vkbasalt_profile_configs({
                "mako": self.service._normalize_wrapper_settings(config),
            })
            managed_config = self.service.vkbasalt_global_config_path
            with patch.object(
                configuration_module,
                "FLATPAK_IMPLICIT_LAYER_DIR",
                flatpak_layer_dir,
            ):
                wrapper = root / "mako-run"
                wrapper.write_text(
                    self.service._generate_script_content(config),
                    encoding="utf-8",
                )
            wrapper.chmod(0o755)

            captured = root / "flatpak-arguments"
            fake_flatpak = root / "flatpak"
            fake_flatpak.write_text(
                "#!/bin/bash\nprintf '%s\\n' \"$@\" > \"$MAKO_CAPTURE\"\n",
                encoding="utf-8",
            )
            fake_flatpak.chmod(0o755)
            subprocess.run(
                [str(wrapper), str(fake_flatpak), "run", "example.Game"],
                check=True,
                env={
                    "PATH": os.environ.get("PATH", ""),
                    "MAKO_CAPTURE": str(captured),
                },
            )

            arguments = captured.read_text(encoding="utf-8").splitlines()
            self.assertIn(
                f"--env=VK_IMPLICIT_LAYER_PATH={flatpak_layer_dir}",
                arguments,
            )
            self.assertIn("--env=ENABLE_VKBASALT=1", arguments)
            self.assertIn("--unset-env=DISABLE_VKBASALT", arguments)
            self.assertIn(
                f"--env=VKBASALT_CONFIG_FILE={managed_config}",
                arguments,
            )
            self.assertIn("--env=VKBASALT_CONFIG_RELOAD=1", arguments)
            self.assertEqual(arguments[-1], "example.Game")

            subprocess.run(
                [str(wrapper), str(fake_flatpak), "run", "example.Game"],
                check=True,
                env={
                    "PATH": os.environ.get("PATH", ""),
                    "MAKO_CAPTURE": str(captured),
                    "SteamAppId": "3737680422",
                },
            )
            arguments = captured.read_text(encoding="utf-8").splitlines()
            game_config = self.service.vkbasalt_profile_config_dir / "steam-3737680422.conf"
            self.assertIn(f"--env=VKBASALT_CONFIG_FILE={game_config}", arguments)
            self.assertIn("--env=VKBASALT_CONFIG_RELOAD=1", arguments)
            self.assertEqual(game_config.readlink(), managed_config)
            self.assertEqual(game_config.read_text(), managed_config.read_text())

    def test_direct_flatpak_shortcut_disables_unprovisioned_renderer(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            self.service.config_dir = root / "config"
            self.service.config_file_path = self.service.config_dir / "conf.toml"
            config = ConfigurationManager.get_defaults()
            config["frame_generation_provisioned"] = False
            config["scaling_enabled"] = False
            wrapper = root / "mako-run"
            wrapper.write_text(
                self.service._generate_script_content(config),
                encoding="utf-8",
            )
            wrapper.chmod(0o755)

            captured = root / "flatpak-arguments"
            fake_flatpak = root / "flatpak"
            fake_flatpak.write_text(
                "#!/bin/bash\nprintf '%s\\n' \"$@\" > \"$MAKO_CAPTURE\"\n",
                encoding="utf-8",
            )
            fake_flatpak.chmod(0o755)
            subprocess.run(
                [str(wrapper), str(fake_flatpak), "run", "example.Game"],
                check=True,
                env={
                    "PATH": os.environ.get("PATH", ""),
                    "MAKO_CAPTURE": str(captured),
                    "ENABLE_MAKO": "1",
                },
            )

            arguments = captured.read_text(encoding="utf-8").splitlines()
            self.assertIn("--unset-env=ENABLE_MAKO", arguments)
            self.assertIn("--env=DISABLE_MAKO=1", arguments)
            self.assertIn("--env=MAKO_DISABLE_HDR_EXPOSURE=1", arguments)
            self.assertIn("--unset-env=DXVK_HDR", arguments)
            self.assertNotIn("--env=ENABLE_MAKO=1", arguments)
            self.assertEqual(arguments[-1], "example.Game")

    def test_direct_flatpak_hdr_opt_in_overrides_persisted_sdr(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            self.service.config_dir = root / "config"
            self.service.config_file_path = self.service.config_dir / "conf.toml"
            config = ConfigurationManager.get_defaults()
            config["frame_generation_provisioned"] = False
            config["scaling_enabled"] = False
            config["disable_hdr_exposure"] = False
            wrapper = root / "mako-run"
            wrapper.write_text(
                self.service._generate_script_content(config),
                encoding="utf-8",
            )
            wrapper.chmod(0o755)

            captured = root / "flatpak-arguments"
            fake_flatpak = root / "flatpak"
            fake_flatpak.write_text(
                "#!/bin/bash\nprintf '%s\\n' \"$@\" > \"$MAKO_CAPTURE\"\n",
                encoding="utf-8",
            )
            fake_flatpak.chmod(0o755)
            subprocess.run(
                [str(wrapper), str(fake_flatpak), "run", "example.Game"],
                check=True,
                env={
                    "PATH": os.environ.get("PATH", ""),
                    "MAKO_CAPTURE": str(captured),
                    "ENABLE_MAKO": "1",
                },
            )

            arguments = captured.read_text(encoding="utf-8").splitlines()
            self.assertIn("--env=MAKO_DISABLE_HDR_EXPOSURE=0", arguments)
            self.assertIn("--env=DXVK_HDR=1", arguments)
            self.assertIn("--env=ENABLE_MAKO=1", arguments)
            self.assertNotIn("--env=MAKO_DISABLE_HDR_EXPOSURE=1", arguments)
            self.assertNotIn("--unset-env=DXVK_HDR", arguments)
            self.assertEqual(arguments[-1], "example.Game")

    def test_flatpak_sdr_boundary_keeps_gamescope_wsi_out_of_umu_chain(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            previous = configuration_module.FLATPAK_IMPLICIT_LAYER_DIR
            configuration_module.FLATPAK_IMPLICIT_LAYER_DIR = temp_dir
            try:
                values = self._evaluate(
                    {
                        "MAKO_DISABLE_HDR_EXPOSURE": "1",
                        "VK_IMPLICIT_LAYER_PATH": "/caller/override",
                        "VK_ADD_IMPLICIT_LAYER_PATH": "/caller/additional",
                        "ENABLE_GAMESCOPE_WSI": "1",
                    },
                    {"disable_hdr_exposure": True},
                )
            finally:
                configuration_module.FLATPAK_IMPLICIT_LAYER_DIR = previous

        self.assertEqual(values["IMPLICIT"], temp_dir)
        self.assertEqual(values["ADD"], "")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
        self.assertEqual(values["DXVK_HDR"], "")

    def test_hdr_recovery_profile_generates_wrapper_export(self):
        lines = get_script_generation_logic()({"disable_hdr_exposure": True})
        self.assertIn("export MAKO_DISABLE_HDR_EXPOSURE=1", lines)

    def test_full_wrapper_emits_forced_hdr_disable_once(self):
        script = self.service._generate_script_content(
            ConfigurationManager.get_defaults()
        )
        self.assertEqual(
            script.count("export MAKO_DISABLE_HDR_EXPOSURE=1"),
            1,
        )

    def test_required_wrapper_markers_are_unique(self):
        self.assertEqual(
            len(self.service._REQUIRED_WRAPPER_EXPORTS),
            len(set(self.service._REQUIRED_WRAPPER_EXPORTS)),
        )

    def test_freshly_generated_default_wrapper_is_current(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            self.service.mako_script_path = Path(temp_dir) / "wrapper"
            self.service.mako_script_path.write_text(
                self.service._generate_script_content(
                    ConfigurationManager.get_defaults()
                ),
                encoding="utf-8",
            )

            self.assertFalse(self.service.migrate_launch_script_if_needed())

    def test_hdr_is_blocked_by_default(self):
        self.assertTrue(CONFIG_SCHEMA["disable_hdr_exposure"].default)
        settings = self.service._wrapper_settings_defaults()
        self.assertTrue(settings["disable_hdr_exposure"])

    def test_saved_hdr_opt_in_is_preserved(self):
        settings = self.service._normalize_wrapper_settings({
            "disable_hdr_exposure": False,
        })
        self.assertFalse(settings["disable_hdr_exposure"])

    def test_released_v22_gamescope_selector_survives_wrapper_regeneration(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            root = Path(temp_dir)
            self.service.config_dir = root / "config"
            self.service.config_file_path = self.service.config_dir / "conf.toml"
            self.service.wrapper_profile_settings_path = (
                self.service.config_dir / "profile-wrapper-settings.json"
            )
            self.service.profile_metadata_path = (
                self.service.config_dir / "profile-metadata.json"
            )
            self.service.mako_script_path = root / "bin" / "mako-run"
            self.service.local_share_dir = root / "implicit_layer.d"
            self.service.gamescope_wsi_compatibility_dir = (
                root / "gamescope_wsi_compatibility.d"
            )
            self.service.gamescope_wsi_compatibility_dir.mkdir(parents=True)
            (
                self.service.gamescope_wsi_compatibility_dir /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")

            defaults = ConfigurationManager.get_defaults()
            profile_data = ProfileData(
                current_profile="mako",
                profiles={"mako": defaults},
                global_config={
                    "dll": defaults["dll"],
                    "allow_fp16": defaults["allow_fp16"],
                },
            )
            self.service._save_profile_data(profile_data)
            self.service.migrate_profile_metadata_if_needed()
            self.service.wrapper_profile_settings_path.write_text(
                json.dumps({
                    "version": 1,
                    "profiles": {
                        "mako": {
                            "external_vulkan_layer": "gamescope-wsi",
                        },
                    },
                }) + "\n",
                encoding="utf-8",
            )
            self.service.mako_script_path.parent.mkdir(parents=True)
            self.service.mako_script_path.write_text(
                "\n".join([
                    "#!/bin/bash",
                    "# mako-wrapper-format: 45",
                    'mako_wrapper_profile="${MAKO_PROFILE:-mako}"',
                    'case "$mako_wrapper_profile" in',
                    "    mako)",
                    "        export MAKO_EXTERNAL_VULKAN_LAYER=gamescope-wsi",
                    "        ;;",
                    "esac",
                    'exec "$@"',
                    "",
                ]),
                encoding="utf-8",
            )

            with patch.object(
                    configuration_module,
                    "FLATPAK_IMPLICIT_LAYER_DIR",
                    str(root / "absent-flatpak-extension"),
            ):
                self.assertTrue(self.service.migrate_launch_script_if_needed())

            settings = self.service._read_wrapper_profile_settings()["mako"]
            self.assertTrue(settings["gamescope_wsi_compatibility"])
            self.assertEqual(settings["external_vulkan_layer"], "")

            generated_wrapper = self.service.mako_script_path.read_text(
                encoding="utf-8"
            )
            self.assertIn(self.service._WRAPPER_FORMAT_MARKER, generated_wrapper)
            self.assertNotIn("gamescope-wsi", generated_wrapper)

            probe = "\n".join([
                'printf "IMPLICIT=%s\\n" "${VK_IMPLICIT_LAYER_PATH:-}"',
                'printf "ENABLE=%s\\n" "${ENABLE_GAMESCOPE_WSI:-}"',
                'printf "DISABLE=%s\\n" "${DISABLE_GAMESCOPE_WSI:-}"',
                'printf "INSTANCE=%s\\n" "${VK_INSTANCE_LAYERS:-}"',
                'printf "SELECTOR=%s\\n" "${MAKO_EXTERNAL_VULKAN_LAYER:-}"',
            ])
            result = subprocess.run(
                [
                    str(self.service.mako_script_path),
                    "/bin/bash",
                    "-c",
                    probe,
                ],
                check=True,
                capture_output=True,
                text=True,
                env={
                    "PATH": os.environ.get("PATH", ""),
                    **self.gamescope_environment,
                },
            )
            values = dict(
                line.split("=", 1) for line in result.stdout.splitlines()
            )
            self.assertEqual(
                values["IMPLICIT"],
                f"{self.service.local_share_dir}:"
                f"{self.service.gamescope_wsi_compatibility_dir}",
            )
            self.assertEqual(values["ENABLE"], "")
            self.assertEqual(values["DISABLE"], "")
            self.assertEqual(
                values["INSTANCE"],
                "VK_LAYER_MAKO_render:"
                "VK_LAYER_FROG_gamescope_wsi_x86_64",
            )
            self.assertEqual(values["SELECTOR"], "")

    def test_explicit_hdr_opt_in_retains_gamescope_wsi_isolation(self):
        lines = self.service._hdr_activation_lines({
            "disable_hdr_exposure": False,
        })
        self.assertEqual(lines, [
            "export MAKO_DISABLE_HDR_EXPOSURE=0",
            "export DXVK_HDR=1",
        ])

        values = self._evaluate(
            {
                "VK_INSTANCE_LAYERS":
                    "VK_LAYER_existing_one:VK_LAYER_existing_two",
                "ENABLE_GAMESCOPE_WSI": "1",
                "ENABLE_MAKO": "1",
            },
            {"disable_hdr_exposure": False},
        )
        self.assertEqual(
            values["INSTANCE"],
            "VK_LAYER_existing_one:VK_LAYER_existing_two",
        )
        self.assertEqual(values["ENABLE"], "1")
        self.assertEqual(values["ENABLE_GAMESCOPE"], "")
        self.assertEqual(values["HDR_EXPOSURE_DISABLED"], "0")
        self.assertEqual(values["DXVK_HDR"], "1")
        self.assertEqual(values["DISABLE_MAKO"], "")
        self.assertEqual(values["DISABLE_GAMESCOPE"], "1")

    def test_default_sdr_profile_never_exports_hdr_bootstrap(self):
        lines = self.service._hdr_activation_lines({
            "disable_hdr_exposure": True,
        })
        self.assertEqual(lines, [
            "export MAKO_DISABLE_HDR_EXPOSURE=1",
            "unset DXVK_HDR",
        ])
        values = self._evaluate(
            {"VK_INSTANCE_LAYERS": "VK_LAYER_existing"},
            {"disable_hdr_exposure": True},
        )
        self.assertEqual(values["INSTANCE"], "VK_LAYER_existing")
        self.assertEqual(values["HDR_EXPOSURE_DISABLED"], "1")
        self.assertEqual(values["DXVK_HDR"], "")

    def test_hdr_only_launch_loads_renderer_only_when_opted_in(self):
        for disabled, shaders in product((False, True), (False, True)):
            with self.subTest(disabled=disabled, shaders=shaders):
                values = self._evaluate(self.gamescope_environment, {
                    **ConfigurationManager.get_defaults(),
                    "frame_generation_provisioned": False,
                    "frame_generation_enabled": False,
                    "scaling_enabled": False,
                    "external_vulkan_layer": "vkbasalt" if shaders else "none",
                    "disable_hdr_exposure": disabled,
                })
                self.assertEqual(values["ENABLE"], "" if disabled else "1")
                self.assertEqual(values["HDR_EXPOSURE_DISABLED"], "1" if disabled else "0")
                self.assertEqual(values["DISABLE_GAMESCOPE"], "1")
                self.assertEqual(values["ENABLE_GAMESCOPE"], "")

    def test_full_layer_disable_keeps_hdr_exposure_blocked(self):
        lines = self.service._hdr_activation_lines({
            "disable_hdr_exposure": False,
            "disable_mako": True,
        })
        self.assertIn("unset DXVK_HDR", lines)
        self.assertNotIn("export DISABLE_GAMESCOPE_WSI=1", lines)
        self.assertNotIn("VK_INSTANCE_LAYERS", "\n".join(lines))

    def test_full_layer_disable_targets_mako_identity(self):
        lines = get_script_generation_logic()({"disable_mako": True})
        self.assertIn("export DISABLE_MAKO=1", lines)

    def test_wrapper_never_exports_obsolete_wow64_workaround(self):
        self.assertNotIn("enable_wow64", ALL_FIELDS)
        lines = get_script_generation_logic()({"enable_wow64": True})
        self.assertNotIn("export PROTON_USE_WOW64=1", lines)

    def test_base_fps_cap_is_engine_owned(self):
        self.assertIn("base_fps_cap", ALL_FIELDS)
        self.assertNotIn("dxvk_frame_rate", ALL_FIELDS)
        lines = get_script_generation_logic()({"base_fps_cap": 60})
        self.assertNotIn("export DXVK_FRAME_RATE=60", lines)

    def test_adaptive_auto_cap_is_engine_owned_and_serialized(self):
        self.assertIn("adaptive_auto_base_fps_cap", ALL_FIELDS)
        self.assertIn("adaptive_fractional_real_frame_priority", ALL_FIELDS)
        config = ConfigurationManager.get_defaults()
        self.assertTrue(config["adaptive_auto_base_fps_cap"])
        self.assertEqual(
            config["adaptive_fractional_real_frame_priority"], "auto"
        )
        config["adaptive"] = True
        config["adaptive_auto_base_fps_cap"] = True
        config["adaptive_fractional_real_frame_priority"] = "high"
        config["target_fps"] = 165
        toml = ConfigurationManager.generate_toml_content(config)
        self.assertIn("adaptive_auto_base_fps_cap = true", toml)
        self.assertIn(
            'adaptive_fractional_real_frame_priority = "high"', toml
        )
        self.assertIn("target_fps = 165", toml)
        self.assertNotIn("ADAPTIVE_AUTO_BASE_FPS_CAP", "\n".join(
            get_script_generation_logic()(config)
        ))

    def test_wrapper_never_exports_obsolete_recreation_request(self):
        lines = self.service._generate_layer_environment_lines()
        self.assertFalse(any(
            "MAKO_PRESENT_RECOVERY_RECREATE" in line for line in lines
        ))

    def test_published_wrapper_keeps_diagnostics_opt_in(self):
        lines = self.service._generate_layer_environment_lines()
        self.assertIn(
            'export MAKO_PRESENT_DIAGNOSTICS="${MAKO_PRESENT_DIAGNOSTICS:-0}"',
            lines,
        )
        self.assertEqual(
            self.service._diagnostics_default_marker(),
            "# development presentation diagnostics default: disabled",
        )

    def test_desktop_gamescope_wsi_skip_is_written_to_diagnostics_log(self):
        with (
            tempfile.TemporaryDirectory() as compatibility_dir,
            tempfile.TemporaryDirectory() as scaling_dir,
            tempfile.TemporaryDirectory() as diagnostics_dir,
        ):
            compatibility_path = Path(compatibility_dir)
            (
                compatibility_path /
                configuration_module.GAMESCOPE_WSI_MANIFEST_FILENAME_64
            ).write_text("{}", encoding="utf-8")
            self.service.gamescope_wsi_compatibility_dir = compatibility_path
            scaling_path = Path(scaling_dir)
            (
                scaling_path /
                configuration_module.SPATIAL_SCALING_JSON_FILENAME
            ).write_text("{}", encoding="utf-8")
            self.service.spatial_scaling_layer_dir = scaling_path
            log_path = Path(diagnostics_dir) / "present-diagnostics.log"
            config = ConfigurationManager.get_defaults()
            config["scaling_enabled"] = True
            config["gamescope_wsi_compatibility"] = True
            script = "\n".join([
                *self.service._script_configuration_lines(config),
                *self.service._generate_layer_environment_lines(),
            ])

            result = subprocess.run(
                ["bash", "-c", script],
                check=False,
                capture_output=True,
                text=True,
                env={
                    "PATH": os.environ.get("PATH", ""),
                    "MAKO_PRESENT_DIAGNOSTICS": "1",
                    "MAKO_PRESENT_DIAGNOSTICS_LOG": str(log_path),
                },
            )
            log_contents = log_path.read_text(encoding="utf-8")

        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, "")
        self.assertIn(
            "MAKO Decky: Gamescope WSI skipped: no active Gamescope session",
            log_contents,
        )

    def test_enabled_diagnostics_retains_exactly_ten_launch_sessions(self):
        with tempfile.TemporaryDirectory() as temporary_directory:
            log_path = Path(temporary_directory) / "present-diagnostics.log"
            script = "\n".join([
                *self.service._generate_layer_environment_lines(),
                'printf "%s\\n" "$MAKO_TEST_SESSION" >&2',
            ])

            for session in range(1, 12):
                result = subprocess.run(
                    ["bash", "-c", script],
                    check=False,
                    capture_output=True,
                    text=True,
                    env={
                        **os.environ,
                        "MAKO_PRESENT_DIAGNOSTICS": "1",
                        "MAKO_PRESENT_DIAGNOSTICS_LOG": str(log_path),
                        "MAKO_TEST_SESSION": f"run-{session}",
                    },
                )
                self.assertEqual(result.returncode, 0, result.stderr)

            for index, session in enumerate(range(11, 1, -1)):
                suffix = f".{index}" if index else ""
                records = Path(f"{log_path}{suffix}").read_text(encoding="utf-8").splitlines()
                self.assertEqual(len(records), 2)
                self.assertRegex(records[0], r"^MAKO Renderer: present diagnostics: operation=launch-environment pid=\d+ steam_overlay_preload_filter_requested=1 steam_overlay_preload_removed=0 mangohud_position=off mangohud_fps_limit=0 proton_log=0$")
                self.assertEqual(records[1], f"run-{session}")
            self.assertEqual(
                sorted(path.name for path in log_path.parent.iterdir()),
                [
                    "present-diagnostics.log",
                    *(f"present-diagnostics.log.{index}" for index in range(1, 10)),
                ],
            )

    def test_launch_record_names_the_proton_log_that_receives_game_output(self):
        script = "\n".join(self.service._generate_layer_environment_lines())
        cases = (
            ({"PROTON_LOG": "1", "SteamGameId": "4206942", "PROTON_LOG_DIR": "/logs/with space"},
             "1 proton_log_file=/logs/with space/steam-4206942.log"),
            ({"PROTON_LOG": "+relay", "SteamGameId": "7", "HOME": "/home/tester"},
             "1 proton_log_file=/home/tester/steam-7.log"),
            # Proton writes no per-game log without a game ID, or when logging is off.
            ({"PROTON_LOG": "1", "HOME": "/home/tester"}, "0"),
            ({"PROTON_LOG": "0", "SteamGameId": "7"}, "0"),
            ({"PROTON_LOG": "", "SteamGameId": "7"}, "0"),
            ({"SteamGameId": "7"}, "0"),
        )
        for extra, expected in cases:
            with self.subTest(extra=extra), tempfile.TemporaryDirectory() as directory:
                log_path = Path(directory) / "present-diagnostics.log"
                environment = {
                    key: value for key, value in os.environ.items()
                    if key not in ("PROTON_LOG", "PROTON_LOG_DIR", "SteamGameId")
                }
                result = subprocess.run(
                    ["bash", "-c", script],
                    check=False,
                    capture_output=True,
                    text=True,
                    env={
                        **environment,
                        "MAKO_PRESENT_DIAGNOSTICS": "1",
                        "MAKO_PRESENT_DIAGNOSTICS_LOG": str(log_path),
                        **extra,
                    },
                )
                self.assertEqual(result.returncode, 0, result.stderr)
                record = log_path.read_text(encoding="utf-8").splitlines()[0]
                self.assertTrue(record.endswith(f" proton_log={expected}"), record)

    def test_disabled_diagnostics_preserves_existing_session_history(self):
        with tempfile.TemporaryDirectory() as temporary_directory:
            log_path = Path(temporary_directory) / "present-diagnostics.log"
            retained_paths = [
                Path(f"{log_path}.{index}") for index in range(1, 10)
            ]
            log_path.write_text("latest\n", encoding="utf-8")
            for index, retained_path in enumerate(retained_paths, start=1):
                retained_path.write_text(f"previous-{index}\n", encoding="utf-8")
            script = "\n".join(
                self.service._generate_layer_environment_lines()
            )

            result = subprocess.run(
                ["bash", "-c", script],
                check=False,
                capture_output=True,
                text=True,
                env={
                    **os.environ,
                    "MAKO_PRESENT_DIAGNOSTICS": "0",
                    "MAKO_PRESENT_DIAGNOSTICS_LOG": str(log_path),
                },
            )

            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(log_path.read_text(encoding="utf-8"), "latest\n")
            for index, retained_path in enumerate(retained_paths, start=1):
                self.assertEqual(
                    retained_path.read_text(encoding="utf-8"),
                    f"previous-{index}\n",
                )

    def test_diagnostics_preserves_unsafe_paths_and_still_launches(self):
        for slot in range(10):
            for kind in ("directory", "symlink", "dangling-symlink", "fifo"):
                with self.subTest(slot=slot, kind=kind), tempfile.TemporaryDirectory() as directory:
                    root = Path(directory)
                    log = root / "present-diagnostics.log"
                    history = [log, *(Path(f"{log}.{index}") for index in range(1, 10))]
                    for index, path in enumerate(history):
                        path.write_text(f"session-{index}\n")
                    unsafe = history[slot]
                    unsafe.unlink()
                    target = root / "unrelated"
                    if kind == "directory":
                        unsafe.mkdir()
                    elif kind == "fifo":
                        os.mkfifo(unsafe)
                    else:
                        if kind == "symlink":
                            target.write_text("keep\n")
                        unsafe.symlink_to(target)
                    script = "\n".join([
                        *self.service._generate_layer_environment_lines(),
                        'printf "game-launched\\n" >&2',
                    ])
                    result = subprocess.run(
                        ["bash", "-c", script], capture_output=True, text=True,
                        timeout=5,
                        env={**os.environ, "MAKO_PRESENT_DIAGNOSTICS": "1",
                             "MAKO_PRESENT_DIAGNOSTICS_LOG": str(log)},
                    )
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertIn("game-launched", result.stderr)
                    for index, path in enumerate(history):
                        if index != slot:
                            self.assertEqual(path.read_text(), f"session-{index}\n")
                    if kind == "symlink":
                        self.assertEqual(target.read_text(), "keep\n")
                    elif kind == "dangling-symlink":
                        self.assertFalse(target.exists())
                    elif kind == "directory":
                        self.assertEqual(list(unsafe.iterdir()), [])

    def test_development_wrapper_keeps_diagnostics_opt_in(self):
        service = ConfigurationService(
            logger=_Logger(),
            development_build=True,
        )
        lines = service._generate_layer_environment_lines()
        self.assertIn(
            'export MAKO_PRESENT_DIAGNOSTICS="${MAKO_PRESENT_DIAGNOSTICS:-0}"',
            lines,
        )
        self.assertEqual(
            service._diagnostics_default_marker(),
            "# development presentation diagnostics default: disabled",
        )

    def test_unsupported_armada_host_bypasses_mako_and_wraps_once(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            temp_path = Path(temp_dir)
            device_env = temp_path / "device-env"
            game_launch = temp_path / "armada-game-launch"
            game = temp_path / "game"
            test_bin = temp_path / "test-bin"
            test_bin.mkdir()
            test_uname = test_bin / "uname"
            test_uname.write_text(
                "#!/bin/sh\nprintf 'x86_64\\n'\n",
                encoding="utf-8",
            )
            test_uname.chmod(0o755)
            test_environment = {
                **os.environ,
                "PATH": f"{test_bin}:{os.environ.get('PATH', '')}",
            }
            game_launch.write_text(
                "#!/bin/bash\nprintf 'armada\\n'\nexec \"$@\"\n",
                encoding="utf-8",
            )
            game_launch.chmod(0o755)
            game.write_text(
                "#!/bin/bash\nprintf 'game enable=%s disable=%s\\n' "
                '"${ENABLE_MAKO:-}" "${DISABLE_MAKO:-}"\n',
                encoding="utf-8",
            )
            game.chmod(0o755)

            with (
                patch.object(configuration_module, "ARMADA_DEVICE_ENV", device_env),
                patch.object(configuration_module, "ARMADA_GAME_LAUNCH", game_launch),
            ):
                lines = self.service._generate_host_compatibility_guard_lines()
            lines.extend([
                "export ENABLE_MAKO=1",
                'exec "$@"',
            ])

            direct = subprocess.run(
                ["bash", "-c", "\n".join(lines), "mako-test", str(game)],
                check=True,
                capture_output=True,
                text=True,
                env=test_environment,
            )
            self.assertEqual(direct.stdout, "game enable=1 disable=\n")

            device_env.write_text("", encoding="utf-8")
            wrapped = subprocess.run(
                ["bash", "-c", "\n".join(lines), "mako-test", str(game)],
                check=True,
                capture_output=True,
                text=True,
                env=test_environment,
            )
            self.assertEqual(
                wrapped.stdout,
                "armada\ngame enable= disable=1\n",
            )

            already_wrapped = subprocess.run(
                [
                    "bash", "-c", "\n".join(lines), "mako-test",
                    str(game_launch), str(game),
                ],
                check=True,
                capture_output=True,
                text=True,
                env=test_environment,
            )
            self.assertEqual(
                already_wrapped.stdout,
                "armada\ngame enable= disable=1\n",
            )

    def test_native_aarch64_host_bypasses_without_armada_marker(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            temp_path = Path(temp_dir)
            test_bin = temp_path / "test-bin"
            test_bin.mkdir()
            test_uname = test_bin / "uname"
            test_uname.write_text(
                "#!/bin/sh\nprintf 'aarch64\\n'\n",
                encoding="utf-8",
            )
            test_uname.chmod(0o755)
            game = temp_path / "game"
            game.write_text(
                "#!/bin/sh\nprintf 'enable=%s disable=%s\\n' "
                '"${ENABLE_MAKO:-}" "${DISABLE_MAKO:-}"\n',
                encoding="utf-8",
            )
            game.chmod(0o755)

            with (
                patch.object(
                    configuration_module,
                    "ARMADA_DEVICE_ENV",
                    temp_path / "missing-device-env",
                ),
                patch.object(
                    configuration_module,
                    "ARMADA_GAME_LAUNCH",
                    temp_path / "missing-armada-game-launch",
                ),
            ):
                lines = self.service._generate_host_compatibility_guard_lines()
            lines.extend(["export ENABLE_MAKO=1", 'exec "$@"'])

            result = subprocess.run(
                ["bash", "-c", "\n".join(lines), "mako-test", str(game)],
                check=True,
                capture_output=True,
                text=True,
                env={
                    **os.environ,
                    "PATH": f"{test_bin}:{os.environ.get('PATH', '')}",
                },
            )

            self.assertEqual(result.stdout, "enable= disable=1\n")

    def test_generated_wrapper_places_host_guard_before_mako_exports(self):
        script = self.service._generate_script_content(
            ConfigurationManager.get_defaults()
        )

        self.assertLess(
            script.index(self.service._HOST_COMPATIBILITY_MARKER),
            script.index("export ENABLE_MAKO=1"),
        )

    def test_diagnostics_default_marker_change_regenerates_wrapper(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            self.service.mako_script_path = Path(temp_dir) / "wrapper"
            self.service.mako_script_path.write_text(
                self.service._generate_script_content(
                    ConfigurationManager.get_defaults()
                ).replace(
                    self.service._diagnostics_default_marker(),
                    "# development presentation diagnostics default: enabled",
                ),
                encoding="utf-8",
            )
            self.service._get_profile_data = lambda: {}
            self.service.update_mako_script_from_profile_data = (
                lambda _profile_data: {"success": True}
            )

            self.assertTrue(self.service.migrate_launch_script_if_needed())

    def test_any_non_current_wrapper_format_is_regenerated(self):
        current_script = self.service._generate_script_content(
            ConfigurationManager.get_defaults()
        )
        current_version = self.service._WRAPPER_FORMAT_VERSION
        for stale_version in (1, current_version - 1, current_version + 1):
            with self.subTest(stale_version=stale_version):
                with tempfile.TemporaryDirectory() as temp_dir:
                    self.service.mako_script_path = Path(temp_dir) / "wrapper"
                    self.service.mako_script_path.write_text(
                        current_script.replace(
                            self.service._WRAPPER_FORMAT_MARKER,
                            f"# mako-wrapper-format: {stale_version}",
                        ),
                        encoding="utf-8",
                    )
                    self.service._get_profile_data = lambda: {}
                    self.service.update_mako_script_from_profile_data = (
                        lambda _profile_data: {"success": True}
                    )

                    self.assertTrue(
                        self.service.migrate_launch_script_if_needed()
                    )

    def test_obsolete_wow64_profile_setting_is_discarded(self):
        settings = self.service._normalize_wrapper_settings({
            "enable_wow64": True,
            "unknown_launcher_option": "unsafe",
            "disable_hdr_exposure": True,
        })
        self.assertNotIn("enable_wow64", settings)
        self.assertNotIn("unknown_launcher_option", settings)
        self.assertTrue(settings["disable_hdr_exposure"])

    def test_unknown_wrapper_settings_version_falls_back_safely(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            self.service.wrapper_profile_settings_path = (
                Path(temp_dir) / "wrapper-settings.json"
            )
            self.service.wrapper_profile_settings_path.write_text(
                json.dumps({
                    "version": 99,
                    "profiles": {
                        "mako": {"disable_mako": True},
                    },
                }),
                encoding="utf-8",
            )

            self.assertEqual(self.service._read_wrapper_profile_settings(), {})

if __name__ == "__main__":
    unittest.main()

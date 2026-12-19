"""Keep Decky's profile allowlist aligned with Renderer TOML fields."""

from pathlib import Path
import json
import re
import unittest

from shared_config import (
    ADAPTIVE_MAX_MULTIPLIER_MAX,
    ADAPTIVE_MAX_MULTIPLIER_MIN,
    ADAPTIVE_MINIMUM_BASE_FPS,
    BASE_FPS_CAP_MAX,
    BASE_FPS_CAP_MIN,
    PARTITIONED_REAL_FPS_MAX,
    CONFIG_SCHEMA_DEF,
    GPU_HEADROOM_PERCENT_VALUES,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN,
    DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_VALUES,
    FIXED_MULTIPLIER_UI_MAX,
    FIXED_MULTIPLIER_UI_MIN,
    FLOW_SCALE_MAX,
    FLOW_SCALE_MIN,
    FRAME_GENERATION_REFRESH_THRESHOLD_MAX,
    FRAME_GENERATION_REFRESH_THRESHOLD_MIN,
    SCALING_FACTOR_MAX,
    SCALING_FACTOR_MIN,
    SCALING_METHOD_MAKO,
    SCALING_SHARPNESS_MAX,
    DEFAULT_PROFILE_NAME,
    OVERLAY_BAR_POSITION_VALUES,
    OVERLAY_POSITION_VALUES,
    OVERLAY_STYLE_VALUES,
    FG_CAMERA_INPUT_VALUES,
    FG_MOVEMENT_INPUT_VALUES,
    FG_MOTION_BOOST_VALUES,
    LEGACY_LSFG_MODEL_NAMES,
    LSFG_MODEL_VALUES,
    OVERLAY_SIZE_VALUES,
    SCALING_SHARPNESS_MIN,
    TARGET_FPS_MAX,
    TARGET_FPS_MIN,
    ULTRA_PERFORMANCE_FLOW_SCALE,
    ULTRA_PERFORMANCE_MAKO_FG_FLOW_SCALE,
)
from py_modules.mako_plugin.config_schema import CONFIG_FORMAT_VERSION
from py_modules.mako_plugin.launcher_exclusions_generated import EXCLUDED_WINDOWS_LAUNCHERS
from py_modules.mako_plugin.constants import (
    STEAM_ROOT_DIRECTORIES,
    TRANSLATOR_RUNTIME_DIRECTORIES,
    CONFIG_DIR,
    CONFIG_FILENAME,
    COMPETING_LSFG_DISABLE_ENVS,
    DXVK_HDR_ENV,
    GAMESCOPE_WSI_DISABLE_ENV,
    GAMESCOPE_WSI_ENABLE_ENV,
    HDR_EXPOSURE_DISABLE_ENV,
    MAKO_CONFIG_ENV,
    MAKO_LAYER_DISABLE_ENV,
    MAKO_LAYER_ENABLE_ENV,
    MAKO_PROFILE_ENV,
    MAKO_PROFILE_FALLBACK_ENV,
    MANGOHUD_CONFIG_FILENAME,
    MANGOHUD_CONFIG_FILE_ENV,
    PRESENT_ACQUIRE_TIMEOUT_ENV,
    PRESENT_DIAGNOSTICS_ENV,
    PRESENT_DIAGNOSTICS_LOG_ENV,
    PRESENT_DIAGNOSTICS_LOG_FILENAME,
    PRESENT_DIAGNOSTICS_RETAINED_SESSION_COUNT,
    RUNTIME_STATE_DIRNAME,
    STEAM_FRAME_LIMIT_FILENAME,
    VK_ADD_IMPLICIT_LAYER_PATH_ENV,
    VK_IMPLICIT_LAYER_PATH_ENV,
)


REPOSITORY_ROOT = Path(__file__).resolve().parents[2]
RENDERER_CONFIG_SOURCE = (
    REPOSITORY_ROOT / "engine/mako-common/src/configuration/config.cpp"
)


class RendererConfigContractTests(unittest.TestCase):
    def test_steam_frame_limit_location_matches_renderer(self):
        reader = (REPOSITORY_ROOT / "engine/mako-render/src/runtime_status.cpp").read_text()
        self.assertIn(
            f'findConfigurationFile().parent_path() / "{RUNTIME_STATE_DIRNAME}" / "{STEAM_FRAME_LIMIT_FILENAME}"',
            " ".join(reader.split()),
        )

    def test_gpu_headroom_presets_match_native_renderer(self):
        source = (REPOSITORY_ROOT / "engine/mako-common/include/mako-common/configuration/config.hpp").read_text()
        presets = re.search(r"gpuHeadroomPercentPresets\{([^}]+)\}", source)
        self.assertIsNotNone(presets)
        self.assertEqual(tuple(int(value.strip()) for value in presets[1].split(",")), GPU_HEADROOM_PERCENT_VALUES)
        self.assertEqual(CONFIG_SCHEMA_DEF["gpu_headroom_percent"]["default"], 0)

    def test_launcher_exclusions_match_renderer_activation_guard(self):
        source = (REPOSITORY_ROOT /
                  "engine/mako-common/src/configuration/launcher_exclusions_generated.hpp").read_text()
        declaration = re.search(
            r"excludedWindowsLauncherExecutables\s*\{(.*?)\n    \};",
            source, re.DOTALL,
        )
        self.assertIsNotNone(declaration)
        names = re.findall(r'std::string_view\{"([^"\n]+)"\}', declaration[1])
        entries = json.loads((REPOSITORY_ROOT /
                              "engine/mako-common/launcher_exclusions.json").read_text())
        expected = {name.lower() for entry in entries for name in entry["executables"]}
        self.assertEqual(set(names), expected)
        self.assertEqual(EXCLUDED_WINDOWS_LAUNCHERS, expected)

    def test_decky_toml_fields_match_renderer_parser_and_writer(self):
        source = RENDERER_CONFIG_SOURCE.read_text(encoding="utf-8")
        decky_fields = {
            name
            for name, field in CONFIG_SCHEMA_DEF.items()
            if field["location"] in {"global", "toml", "profile"}
        }
        parser_fields = set(
            re.findall(r'tbl\s*\[\s*"([^"]+)"\s*\]', source)
        )
        writer_fields = set(
            re.findall(
                r'(?:global|profile)\.insert\(\s*"([^"]+)"',
                source,
            )
        )

        # Renderer owns the structural profile name; Decky owns it separately
        # from the configurable field allowlist.
        renderer_profile_fields = parser_fields - {"name"}
        renderer_written_fields = writer_fields - {"name"}

        self.assertEqual(renderer_profile_fields, decky_fields)
        self.assertEqual(renderer_written_fields, decky_fields)

    def test_decky_defaults_equal_renderer_defaults(self):
        """New and reset profiles start alike in MAKO Decky and the Qt app."""
        configuration = REPOSITORY_ROOT / "engine/mako-common/include/mako-common/configuration"
        config = (configuration / "config.hpp").read_text(encoding="utf-8")
        defaults = config[config.index("struct GameConfDefaults"):config.index("struct GameConfLimits")]

        def value(literal: str):
            literal = " ".join(literal.split())
            if literal in ("true", "false"):
                return literal == "true"
            if literal.startswith('"'):
                return literal.strip('"')
            if "::" in literal:
                # A name parser maps the configuration value to the enum, as
                # for "lsfg-3.1" and LsfgModel::Lsfg31; other enum names are
                # the kebab-case of their configuration values.
                named = re.search(
                    rf'if \(name == "([^"]+)"\) return {re.escape(literal)};', config
                )
                if named:
                    return named[1]
                return re.sub(r"(?<!^)(?=[A-Z])", "-", literal.split("::")[-1]).lower()
            return float(literal.rstrip("F"))

        def members(header: str, struct: str) -> dict[str, object]:
            source = (configuration / header).read_text(encoding="utf-8")
            start = source.index("{", source.index(f"struct {struct} {{"))
            depth = 0
            for end, character in enumerate(source[start:], start):
                depth += {"{": 1, "}": -1}.get(character, 0)
                if depth == 0:
                    break
            body = source[start + 1:end]
            return {name: value(literal) for name, literal in re.findall(r"\b(\w+)\{([^{}]*)\};", body)}

        renderer = {
            re.sub(r"(?<!^)(?=[A-Z])", "_", name).lower(): value(literal)
            for name, literal in re.findall(r"static constexpr [\w:]+\s+(\w+)\s*=\s*([^;]+);", defaults)
        }
        self.assertEqual(ULTRA_PERFORMANCE_FLOW_SCALE, renderer.pop("ultra_performance_flow_scale"))
        self.assertEqual(ULTRA_PERFORMANCE_MAKO_FG_FLOW_SCALE, renderer.pop("ultra_performance_mako_fg_flow_scale"))
        profile_fields = {
            name for name, definition in CONFIG_SCHEMA_DEF.items()
            if definition["location"] in ("toml", "profile")
        } - {"active_in", "gpu"}
        self.assertEqual(profile_fields, set(renderer), "every profile setting needs one shared default")
        shaders = members("vkbasalt.hpp", "VkBasaltConf")
        self.assertFalse(shaders.pop("enabled"))
        self.assertEqual("", CONFIG_SCHEMA_DEF["external_vulkan_layer"]["default"])
        renderer.update({"vkbasalt_" + name: setting for name, setting in shaders.items()})
        renderer.update(members("launch.hpp", "LaunchConf"))
        renderer["allow_fp16"] = members("config.hpp", "GlobalConf")["allow_fp16"]
        for name, setting in renderer.items():
            with self.subTest(setting=name):
                self.assertEqual(CONFIG_SCHEMA_DEF[name]["default"], setting)

    def test_decky_ranges_and_defaults_fit_renderer_acceptance(self):
        source = (
            REPOSITORY_ROOT
            / "engine/mako-common/include/mako-common/configuration/config.hpp"
        ).read_text(encoding="utf-8")

        def renderer_constant(name: str) -> float:
            match = re.search(
                rf"static constexpr [^;=]+\s+{name}\s*=\s*([0-9.]+)F?;",
                source,
            )
            self.assertIsNotNone(match, f"missing Renderer constant {name}")
            return float(match.group(1))

        ranges = (
            (
                BASE_FPS_CAP_MIN,
                BASE_FPS_CAP_MAX,
                CONFIG_SCHEMA_DEF["base_fps_cap"]["default"],
                renderer_constant("minimumBaseFpsCap"),
                renderer_constant("maximumBaseFpsCap"),
            ),
            (
                TARGET_FPS_MIN,
                TARGET_FPS_MAX,
                CONFIG_SCHEMA_DEF["target_fps"]["default"],
                renderer_constant("minimumTargetFps"),
                renderer_constant("maximumTargetFps"),
            ),
            (
                FRAME_GENERATION_REFRESH_THRESHOLD_MIN,
                FRAME_GENERATION_REFRESH_THRESHOLD_MAX,
                CONFIG_SCHEMA_DEF["frame_generation_refresh_threshold"]["default"],
                renderer_constant("minimumFrameGenerationRefreshThreshold"),
                renderer_constant("maximumFrameGenerationRefreshThreshold"),
            ),
            (
                ADAPTIVE_MAX_MULTIPLIER_MIN,
                ADAPTIVE_MAX_MULTIPLIER_MAX,
                CONFIG_SCHEMA_DEF["adaptive_max_multiplier"]["default"],
                renderer_constant("minimumAdaptiveMaxMultiplier"),
                renderer_constant("maximumAdaptiveMaxMultiplier"),
            ),
            (
                DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MIN,
                DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_MAX,
                CONFIG_SCHEMA_DEF[
                    "dynamic_cadence_probe_interval_seconds"
                ]["default"],
                renderer_constant(
                    "minimumDynamicCadenceProbeIntervalSeconds"
                ),
                renderer_constant(
                    "maximumDynamicCadenceProbeIntervalSeconds"
                ),
            ),
            (
                FLOW_SCALE_MIN,
                FLOW_SCALE_MAX,
                CONFIG_SCHEMA_DEF["flow_scale"]["default"],
                renderer_constant("minimumFlowScale"),
                renderer_constant("maximumFlowScale"),
            ),
            (
                SCALING_FACTOR_MIN,
                SCALING_FACTOR_MAX,
                CONFIG_SCHEMA_DEF["scaling_factor"]["default"],
                renderer_constant("minimumScalingFactor"),
                renderer_constant("maximumScalingFactor"),
            ),
            (
                SCALING_SHARPNESS_MIN,
                SCALING_SHARPNESS_MAX,
                CONFIG_SCHEMA_DEF["scaling_sharpness"]["default"],
                renderer_constant("minimumScalingSharpness"),
                renderer_constant("maximumScalingSharpness"),
            ),
        )
        for (
            decky_minimum,
            decky_maximum,
            default,
            renderer_minimum,
            renderer_maximum,
        ) in ranges:
            self.assertGreaterEqual(decky_minimum, renderer_minimum)
            self.assertLessEqual(decky_maximum, renderer_maximum)
            self.assertGreaterEqual(default, renderer_minimum)
            self.assertLessEqual(default, renderer_maximum)

        # The Renderer and the configuration app accept Partitioned's Real FPS up to
        # the Real FPS Limit's Renderer maximum, so Decky must read every value they save.
        self.assertEqual(
            PARTITIONED_REAL_FPS_MAX,
            renderer_constant("maximumBaseFpsCap"),
        )
        self.assertEqual(0, CONFIG_SCHEMA_DEF["partitioned_real_fps"]["default"])
        self.assertGreaterEqual(
            FIXED_MULTIPLIER_UI_MIN,
            renderer_constant("minimumMultiplier"),
        )
        self.assertLessEqual(
            FIXED_MULTIPLIER_UI_MAX,
            renderer_constant("maximumMultiplier"),
        )
        self.assertEqual(
            CONFIG_SCHEMA_DEF[
                "dynamic_cadence_probe_interval_seconds"
            ]["default"],
            renderer_constant("dynamicCadenceProbeIntervalSeconds"),
        )
        self.assertEqual(
            ULTRA_PERFORMANCE_FLOW_SCALE,
            renderer_constant("ultraPerformanceFlowScale"),
        )
        self.assertEqual(
            ULTRA_PERFORMANCE_MAKO_FG_FLOW_SCALE,
            renderer_constant("ultraPerformanceMakoFgFlowScale"),
        )
        self.assertEqual(
            CONFIG_SCHEMA_DEF["flow_scale"]["default"],
            renderer_constant("flowScale"),
        )
        self.assertEqual(
            CONFIG_SCHEMA_DEF["scaling_factor"]["default"],
            renderer_constant("scalingFactor"),
        )
        self.assertEqual(
            CONFIG_SCHEMA_DEF["scaling_sharpness"]["default"],
            renderer_constant("scalingSharpness"),
        )
        self.assertFalse(CONFIG_SCHEMA_DEF["scaling_enabled"]["default"])
        self.assertIn(
            "static constexpr bool scalingEnabled = false;",
            source,
        )
        self.assertEqual(
            CONFIG_SCHEMA_DEF["scaling_method"]["default"],
            SCALING_METHOD_MAKO,
        )
        self.assertIn(
            "static constexpr ScalingMethod scalingMethod = ScalingMethod::Mako;",
            source,
        )
        self.assertEqual(
            CONFIG_SCHEMA_DEF["frame_generation_model"]["default"],
            "mako-fg",
        )
        self.assertIn(
            "static constexpr FrameGenerationModel frameGenerationModel = FrameGenerationModel::MakoFg;",
            source,
        )

        preset_match = re.search(
            r"dynamicCadenceProbeIntervalPresetsSeconds\s*\{([^}]*)\}",
            source,
            re.DOTALL,
        )
        self.assertIsNotNone(
            preset_match,
            "missing Renderer cadence probe interval presets",
        )
        renderer_presets = tuple(
            float(value)
            for value in re.findall(r"([0-9.]+)F", preset_match.group(1))
        )
        self.assertEqual(
            DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS_VALUES,
            renderer_presets,
        )

    def test_lsfg_model_identifiers_match_renderer(self):
        config = (REPOSITORY_ROOT / "engine/mako-common/include/mako-common/configuration/config.hpp").read_text()
        body = re.search(r"lsfgModelFromName\([^{]+\{(.*?)return std::nullopt;", config, flags=re.DOTALL)
        self.assertIsNotNone(body)
        models = dict(re.findall(r'name == "([a-z0-9.-]+)"\) return LsfgModel::(\w+);', body[1]))
        self.assertEqual(tuple(models), LSFG_MODEL_VALUES + tuple(LEGACY_LSFG_MODEL_NAMES))
        # Each legacy name reads as the model Decky renames it to.
        for legacy, current in LEGACY_LSFG_MODEL_NAMES.items():
            self.assertEqual(models[legacy], models[current])
        self.assertEqual(CONFIG_SCHEMA_DEF["lsfg_model"]["default"], LSFG_MODEL_VALUES[0])
        self.assertIn("LsfgModel lsfgModel = LsfgModel::Lsfg31;", config)

    def test_translator_runtime_directories_match_renderer(self):
        # Flatpak setups grant the folders where the Renderer looks for libvkd3d-shader.
        translation = (
            REPOSITORY_ROOT / "engine/mako-backend/src/extraction/dxbc_translation.cpp"
        ).read_text()
        names = re.search(r"constexpr std::array runtimeNames\{(.*?)\};", translation, re.DOTALL)
        self.assertIsNotNone(names)
        self.assertEqual(
            tuple(re.findall(r'"([A-Za-z0-9_]+)"', names[1])), TRANSLATOR_RUNTIME_DIRECTORIES
        )
        # Flatpak setups also search the Renderer's Steam installations.
        paths = (
            REPOSITORY_ROOT / "engine/mako-common/include/mako-common/helpers/paths.hpp"
        ).read_text()
        roots = re.search(r"steamRootFragments\{(.*?)\};", paths, re.DOTALL)
        self.assertIsNotNone(roots)
        self.assertEqual(tuple(re.findall(r'"([^"]+)"', roots[1])), STEAM_ROOT_DIRECTORIES)

    def test_overlay_identifiers_match_renderer(self):
        config = (REPOSITORY_ROOT / "engine/mako-common/include/mako-common/configuration/config.hpp").read_text()
        for field, parser, values in (
            ("overlay_style", "overlayStyleFromName", OVERLAY_STYLE_VALUES),
            ("overlay_bar_position", "overlayBarPositionFromName", OVERLAY_BAR_POSITION_VALUES),
            ("fg_camera_input", "fgCameraInputFromName", FG_CAMERA_INPUT_VALUES),
            ("fg_movement_input", "fgMovementInputFromName", FG_MOVEMENT_INPUT_VALUES),
            ("fg_motion_boost", "fgMotionBoostFromName", FG_MOTION_BOOST_VALUES),
        ):
            body = re.search(rf"{parser}\([^{{]+{{(.*?)return std::nullopt;", config, flags=re.DOTALL)
            self.assertIsNotNone(body)
            accepted = tuple(re.findall(r'value == "([a-z-]+)"', body[1]))
            if field == "fg_motion_boost":
                self.assertEqual(values, ("off", "medium", "strong", "extreme"))
                self.assertEqual(accepted, ("off", "medium", "mild", "strong", "extreme"))
            else:
                self.assertEqual(accepted, values)
            self.assertEqual(CONFIG_SCHEMA_DEF[field]["default"], values[0])
        names = re.search(r"overlayPositionName\(.*?\{(.*?)\n        \}", config, flags=re.DOTALL)
        self.assertIsNotNone(names)
        self.assertEqual(tuple(re.findall(r'return "([a-z-]+)";', names[1])), OVERLAY_POSITION_VALUES)
        self.assertEqual(CONFIG_SCHEMA_DEF["overlay"]["default"], False)
        self.assertEqual(CONFIG_SCHEMA_DEF["overlay_position"]["default"], OVERLAY_POSITION_VALUES[0])
        sizes = re.search(r"overlaySizeName\(.*?\{(.*?)\n        \}", config, flags=re.DOTALL)
        self.assertIsNotNone(sizes)
        self.assertEqual(tuple(re.findall(r'return "([a-z]+)";', sizes[1])), OVERLAY_SIZE_VALUES)
        self.assertEqual(CONFIG_SCHEMA_DEF["overlay_size"]["default"], "medium")
        self.assertIn("OverlaySize overlaySize = OverlaySize::Medium;", config)

    def test_renderer_reads_decky_profile_display_names(self):
        # The MAKO Overlay and Qt list read Decky's friendly profile names
        # from the metadata sidecar beside conf.toml; Decky owns the file.
        from py_modules.mako_plugin.constants import PROFILE_METADATA_FILENAME
        from py_modules.mako_plugin.profile_storage import ProfileMetadataEntry

        header = (
            REPOSITORY_ROOT / "engine/mako-common/include/mako-common/configuration/profile_metadata.hpp"
        ).read_text()
        self.assertIn(f'profileMetadataFileName = "{PROFILE_METADATA_FILENAME}"', header)
        configuration = (REPOSITORY_ROOT / "plugin/py_modules/mako_plugin/configuration.py").read_text()
        version = re.search(r"_PROFILE_METADATA_VERSION = (\d+)", configuration)
        self.assertIsNotNone(version)
        self.assertIn(f"profileMetadataVersion = {version[1]};", header)
        self.assertIn(f'defaultProfileName = "{DEFAULT_PROFILE_NAME}"', header)
        self.assertIn('defaultProfileLabel = "Default"', header)
        self.assertIn("display_name", ProfileMetadataEntry.__annotations__)
        reader = (REPOSITORY_ROOT / "engine/mako-common/src/configuration/profile_metadata.cpp").read_text()
        self.assertIn('*key == "display_name"', reader)
        qt = (REPOSITORY_ROOT / "engine/mako-ui/src/backend.cpp").read_text()
        self.assertIn("ls::profileMetadataFileName", qt)
        self.assertIn('QStringLiteral("display_name")', qt)
        present = (REPOSITORY_ROOT / "engine/mako-render/src/swapchain/present.cpp").read_text()
        self.assertIn("ls::profileMetadataFileName", present)

    def test_overlay_shader_names_match_decky_labels(self):
        source = (REPOSITORY_ROOT / "engine/mako-common/src/configuration/vkbasalt.cpp").read_text()
        block = re.search(r"SHADER_LABELS\{(.*?)\n\};", source, flags=re.DOTALL)
        self.assertIsNotNone(block)
        renderer = dict(re.findall(r'\{"([a-z0-9_]+)", "([^"]+)"\}', block[1]))
        template = json.loads((REPOSITORY_ROOT / "plugin/defaults/i18n/template.json").read_text(encoding="utf-8"))
        decky = {
            key.removeprefix("CONFIG_VKBASALT_SHADER_").lower(): value
            for key, value in template.items()
            if key.startswith("CONFIG_VKBASALT_SHADER_") and not key.endswith("_DESC")
        }
        self.assertEqual(renderer, decky)

    def test_config_format_version_matches_renderer(self):
        source = (
            REPOSITORY_ROOT
            / "engine/mako-common/include/mako-common/configuration/config.hpp"
        ).read_text(encoding="utf-8")
        match = re.search(
            r"static constexpr int64_t\s+formatVersion\s*=\s*([0-9]+);",
            source,
        )
        self.assertIsNotNone(match)
        self.assertEqual(CONFIG_FORMAT_VERSION, int(match.group(1)))

    def test_pacing_value_matches_renderer_parser_and_writer(self):
        source = RENDERER_CONFIG_SOURCE.read_text(encoding="utf-8")
        pacing = CONFIG_SCHEMA_DEF["pacing"]["default"]

        self.assertEqual(pacing, "none")
        self.assertIn(f'if (str == "{pacing}")', source)
        self.assertIn(f'profile.insert("pacing", "{pacing}")', source)

    def test_renderer_ui_exposes_profile_controls(self):
        ui_source = (
            REPOSITORY_ROOT / "engine/mako-ui/rsc/UI.qml"
        ).read_text(encoding="utf-8")
        backend_source = (
            REPOSITORY_ROOT / "engine/mako-ui/src/backend.hpp"
        ).read_text(encoding="utf-8")

        for field, property_type in (
            ("scaling_enabled", "bool"),
            ("scaling_factor", "float"),
            ("scaling_sharpness", "float"),
            ("frame_generation_refresh_threshold", "uint"),
            ("dynamic_cadence_recovery", "bool"),
            ("dynamic_cadence_probe_interval_seconds", "double"),
            ("ultra_performance", "bool"),
            ("overlay", "bool"),
            ("overlay_style", "QString"),
            ("overlay_bar_position", "QString"),
            ("overlay_position", "QString"),
            ("overlay_size", "QString"),
            ("anti_lag", "bool"),
            ("overlay_opacity", "uint"),
            ("fg_camera_input", "QString"),
            ("fg_movement_input", "QString"),
            ("fg_motion_boost", "QString"),
            ("lsfg_model", "QString"),
        ):
            with self.subTest(field=field):
                self.assertIn(f"backend.{field}", ui_source)
                self.assertIn(
                    f"Q_PROPERTY({property_type} {field}", backend_source
                )

        self.assertNotIn("backend.pacing_mode", ui_source)
        self.assertNotIn("Q_PROPERTY(int pacing_mode", backend_source)

    def test_launchers_apply_the_same_profile_anti_lag(self):
        # MAKO Decky's wrapper and standalone mako-launch are deployed
        # independently, so each declares the values; they must agree and
        # both read the shared profile through the Renderer's own matcher.
        from py_modules.mako_plugin import wrapper_generation
        from py_modules.mako_plugin.constants import ANTI_LAG_MARKER_ENV

        launcher = (
            REPOSITORY_ROOT / "engine/scripts/mako-launch"
        ).read_text(encoding="utf-8")
        context = type("Context", (), {"renderer_bin_dir": Path("/renderer/bin")})()
        wrapper_lines = wrapper_generation.anti_lag_lines(context)
        tool = "/renderer/bin/mako-cli"
        self.assertIn(f"if [ -x {tool} ]; then", wrapper_lines)
        self.assertIn(
            f'    mako_launch_profile_settings="$({tool} launch-profile -- "$@" 2>/dev/null)" ||',
            wrapper_lines,
        )
        self.assertIn(
            'mako_launch_profile_settings="$("$mako_launch_profile_tool" '
            'launch-profile -- "$@" 2>/dev/null)" ||',
            launcher,
        )
        launcher_lines = [line.strip() for line in launcher.splitlines()]
        for line in wrapper_lines:
            if line.startswith("if [[") or line.startswith("    export "):
                with self.subTest(line=line):
                    self.assertIn(line.strip(), launcher_lines)
        # The Renderer CLI prints the key both launchers look for, and the
        # Renderer reads the same marker for the MAKO Overlay.
        cli = (
            REPOSITORY_ROOT / "engine/mako-cli/src/tools/launch_profile.cpp"
        ).read_text(encoding="utf-8")
        self.assertIn('"anti_lag="', cli)
        self.assertIn("anti_lag=1", "\n".join(wrapper_lines))
        renderer = (
            REPOSITORY_ROOT / "engine/mako-render/src/anti_lag.hpp"
        ).read_text(encoding="utf-8")
        self.assertIn(f'antiLagEnv = "{ANTI_LAG_MARKER_ENV}"', renderer)

    def test_renderer_ui_exposes_safe_standalone_launch_controls(self):
        ui_source = (
            REPOSITORY_ROOT / "engine/mako-ui/rsc/UI.qml"
        ).read_text(encoding="utf-8")
        backend_source = (
            REPOSITORY_ROOT / "engine/mako-ui/src/backend.hpp"
        ).read_text(encoding="utf-8")

        for field in (
            "enable_zink",
            "zink_gamescope_composition",
            "force_alsa_audio",
            "enable_vkbasalt",
            "enable_mangohud",
            "mangohud_available",
            "mangohud_checking",
            "mangohud_count_real_frames",
        ):
            with self.subTest(field=field):
                self.assertIn(f"backend.{field}", ui_source)
                self.assertIn(f"Q_PROPERTY(bool {field}", backend_source)

        for field, property_type in (
            ("vkbasalt_sharpening", "QString"),
            ("vkbasalt_sharpness", "float"),
            ("vkbasalt_dls_denoise", "float"),
            ("vkbasalt_antialiasing", "QString"),
            ("vkbasalt_shader", "QString"),
        ):
            with self.subTest(field=field):
                self.assertIn(f"backend.{field}", ui_source)
                self.assertIn(
                    f"Q_PROPERTY({property_type} {field}", backend_source
                )

        for unsupported_layer_control in (
            "disable_steamdeck_mode",
            "external_vulkan_layer",
            "gamescope_wsi",
        ):
            with self.subTest(control=unsupported_layer_control):
                self.assertNotIn(
                    f"backend.{unsupported_layer_control}",
                    ui_source.lower(),
                )

    def test_native_mangohud_uses_the_shared_profile_and_layout_contract(self):
        backend = (REPOSITORY_ROOT / "engine/mako-ui/src/backend.cpp").read_text(encoding="utf-8")
        launcher = (REPOSITORY_ROOT / "engine/scripts/mako-launch").read_text(encoding="utf-8")
        self.assertIn('QStringLiteral("external_vulkan_layer")', backend)
        self.assertIn('QStringLiteral("mangohud")', backend)
        self.assertIn('QStringLiteral("MANGOHUD=1")', backend)
        self.assertIn('"--check-mangohud"', backend)
        self.assertIn("mako-render/" + MANGOHUD_CONFIG_FILENAME, launcher)
        self.assertIn(f'export {MANGOHUD_CONFIG_FILE_ENV}="$mako_mangohud_config"', launcher)
        self.assertIn('layer.get("enable_environment") != {"MANGOHUD": "1"}', launcher)
        self.assertIn('layer.get("disable_environment") != {"DISABLE_MANGOHUD": "1"}', launcher)
        # Qt stores Decky's per-profile frame-count field and hands the same
        # choice to the standalone launcher through its copied launch option.
        self.assertIn("mangohud_count_real_frames", CONFIG_SCHEMA_DEF)
        self.assertIn('QStringLiteral("mangohud_count_real_frames")', backend)
        self.assertIn('QStringLiteral("MAKO_MANGOHUD_REAL_FRAMES=1")', backend)
        self.assertIn('mako_mangohud_real_frames="${MAKO_MANGOHUD_REAL_FRAMES:-0}"', launcher)

    def test_adaptive_minimum_base_fps_matches_renderer_policy(self):
        source = (
            REPOSITORY_ROOT
            / "engine/mako-render/src/adaptive_policy_limits.hpp"
        ).read_text(encoding="utf-8")
        match = re.search(
            r"adaptiveMinimumBaseFps\s*=\s*([0-9.]+);",
            source,
        )
        self.assertIsNotNone(match)
        self.assertEqual(ADAPTIVE_MINIMUM_BASE_FPS, float(match.group(1)))

    def test_launcher_environment_names_match_renderer_consumers(self):
        consumers = {
            MAKO_CONFIG_ENV: "engine/mako-common/src/configuration/config.cpp",
            MAKO_PROFILE_ENV: "engine/mako-common/src/configuration/detection.cpp",
            MAKO_PROFILE_FALLBACK_ENV: (
                "engine/mako-common/src/configuration/detection.cpp"
            ),
            PRESENT_ACQUIRE_TIMEOUT_ENV: "engine/mako-render/src/swapchain/create.cpp",
            PRESENT_DIAGNOSTICS_ENV: (
                "engine/mako-render/src/present_diagnostics.cpp"
            ),
            PRESENT_DIAGNOSTICS_LOG_ENV: "scripts/mako-diagnostics",
            HDR_EXPOSURE_DISABLE_ENV: "engine/mako-render/src/instance.cpp",
            DXVK_HDR_ENV: "engine/mako-render/src/instance.cpp",
            MAKO_LAYER_DISABLE_ENV: "engine/mako-render/src/instance.cpp",
            GAMESCOPE_WSI_DISABLE_ENV: "engine/mako-render/src/instance.cpp",
            GAMESCOPE_WSI_ENABLE_ENV: (
                "engine/mako-render/src/gamescope_hdr_feedback.cpp"
            ),
        }
        for environment_name, relative_source in consumers.items():
            with self.subTest(environment_name=environment_name):
                source = (REPOSITORY_ROOT / relative_source).read_text(
                    encoding="utf-8"
                )
                self.assertIn(environment_name, source)

    def test_diagnostic_and_config_paths_match_root_tools(self):
        diagnostic_relative_path = (
            f"{CONFIG_DIR}/{PRESENT_DIAGNOSTICS_LOG_FILENAME}"
        )
        config_relative_path = f"{CONFIG_DIR}/{CONFIG_FILENAME}"
        collector = (REPOSITORY_ROOT / "scripts/mako-diagnostics").read_text(
            encoding="utf-8"
        )
        trace_capture = (REPOSITORY_ROOT / "scripts/capture-trace.sh").read_text(
            encoding="utf-8"
        )

        self.assertIn(diagnostic_relative_path, collector)
        self.assertIn(diagnostic_relative_path, trace_capture)
        self.assertIn(config_relative_path, trace_capture)
        self.assertIn(
            f"retained_session_count={PRESENT_DIAGNOSTICS_RETAINED_SESSION_COUNT}",
            collector,
        )

        renderer_config = RENDERER_CONFIG_SOURCE.read_text(encoding="utf-8")
        config_directory = Path(CONFIG_DIR)
        renderer_suffix = (
            f'/ "{config_directory.name}" / "{CONFIG_FILENAME}"'
        )
        self.assertEqual(renderer_config.count(renderer_suffix), 2)
        self.assertRegex(
            renderer_config,
            rf'/\s*"{re.escape(config_directory.parent.name)}"\s*'
            rf'/\s*"{re.escape(config_directory.name)}"\s*'
            rf'/\s*"{re.escape(CONFIG_FILENAME)}"',
        )
        self.assertIn(
            f'"/etc/{config_directory.name}/{CONFIG_FILENAME}"',
            renderer_config,
        )

    def test_standalone_launcher_shares_core_environment_ids(self):
        launcher = (
            REPOSITORY_ROOT / "engine/scripts/mako-launch"
        ).read_text(encoding="utf-8")
        shared_identifiers = (
            *COMPETING_LSFG_DISABLE_ENVS,
            VK_IMPLICIT_LAYER_PATH_ENV,
            VK_ADD_IMPLICIT_LAYER_PATH_ENV,
            GAMESCOPE_WSI_DISABLE_ENV,
            GAMESCOPE_WSI_ENABLE_ENV,
            HDR_EXPOSURE_DISABLE_ENV,
            DXVK_HDR_ENV,
            MAKO_LAYER_ENABLE_ENV,
        )
        for environment_name in shared_identifiers:
            with self.subTest(environment_name=environment_name):
                self.assertIn(environment_name, launcher)


if __name__ == "__main__":
    unittest.main()

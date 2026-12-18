"""Cross-language checks for MAKO Decky's public RPC method names."""

import ast
from pathlib import Path
import re
import sys
from types import SimpleNamespace
from typing import get_args, get_type_hints
import unittest


class _Logger:
    def __getattr__(self, _name):
        return lambda *_args, **_kwargs: None


sys.modules.setdefault("decky", SimpleNamespace(logger=_Logger()))

from py_modules.mako_plugin.flatpak_service import (  # noqa: E402
    FlatpakApp,
    FlatpakAppInfo,
    FlatpakOverrideResponse,
)
from py_modules.mako_plugin import frame_recording  # noqa: E402
from py_modules.mako_plugin.shader_parameters import ShaderParameter, ShaderEffectParameters, ShaderParameterPresentation
from py_modules.mako_plugin.types import (  # noqa: E402
    ShaderParametersResponse,
    CustomShaderEffect,
    ConfigurationResponse,
    DllDetectionResponse,
    FgmodCheckResponse,
    InstallationCheckResponse,
    InstallationResult,
    LaunchOptionResponse,
    MakoFgShaderPreparationResponse,
    MakoFgShaderState,
    MakoFgShaderStatusResponse,
    ProfileDetails,
    ProfileResponse,
    ProfilesResponse,
    RuntimeContextState,
    RuntimeFrameGenerationUnavailable,
    RuntimePendingFrameGenerationPolicy,
    RuntimePendingState,
    RuntimeProfileSnapshot,
    RuntimeSpatialScalingState,
    RuntimeStatusResponse,
    RemotePlayResponse,
    ModelStatusResponse,
)


PLUGIN_ROOT = Path(__file__).resolve().parents[1]


class RpcContractTests(unittest.TestCase):
    @staticmethod
    def _frontend_interface_contract(source: str, name: str):
        match = re.search(
            rf"export interface {name}\s*\{{(.*?)\n\}}",
            source,
            re.DOTALL,
        )
        if match is None:
            raise AssertionError(f"frontend interface {name} was not found")
        return {
            field_match.group(1): {
                "type": field_match.group(3).strip(),
                "optional": bool(field_match.group(2)),
                "nullable": (
                    "Nullable<" in field_match.group(3)
                    or re.search(r"(?:^|\W)null(?:$|\W)", field_match.group(3))
                    is not None
                ),
            }
            for field_match in re.finditer(
                r"^\s+([a-zA-Z_][a-zA-Z0-9_]*)(\?)?:\s*([^;]+);",
                match.group(1),
                re.MULTILINE,
            )
        }

    @staticmethod
    def _annotation_is_nullable(annotation) -> bool:
        return type(None) in get_args(annotation)

    def test_frontend_bindings_match_backend_public_async_methods(self):
        backend_tree = ast.parse(
            (PLUGIN_ROOT / "py_modules/mako_plugin/plugin.py").read_text(
                encoding="utf-8"
            )
        )
        plugin_class = next(
            node
            for node in backend_tree.body
            if isinstance(node, ast.ClassDef) and node.name == "Plugin"
        )
        backend_methods = {
            node.name
            for node in plugin_class.body
            if isinstance(node, ast.AsyncFunctionDef)
            and not node.name.startswith("_")
        }

        frontend_source = (
            PLUGIN_ROOT / "src/api/makoApi.ts"
        ).read_text(encoding="utf-8")
        frontend_bindings = re.findall(
            r'callable(?:<[^;]*?>)?\s*\(\s*"([a-z0-9_]+)"',
            frontend_source,
            re.DOTALL,
        )

        self.assertEqual(len(frontend_bindings), len(set(frontend_bindings)))
        self.assertEqual(set(frontend_bindings), backend_methods)

    def test_frame_recording_shortcut_event_matches_the_frontend(self):
        frontend_source = (
            PLUGIN_ROOT / "src/utils/frameRecording.ts"
        ).read_text(encoding="utf-8")
        self.assertIn(
            f'FRAME_RECORDING_SHORTCUT_EVENT = "{frame_recording.SHORTCUT_EVENT}"',
            frontend_source,
        )
        self.assertIn(
            f'FRAME_RECORDING_ARMED_EVENT = "{frame_recording.ARMED_EVENT}"',
            frontend_source,
        )

    def test_dll_availability_accepts_an_optional_authoritative_path(self):
        from py_modules.mako_plugin.plugin import Plugin
        import inspect
        parameter = inspect.signature(Plugin.check_lossless_scaling_dll).parameters["dll"]
        self.assertEqual(parameter.default, "")
        self.assertIs(parameter.annotation, str)
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text()
        self.assertIn("checkLosslessScalingDll = callable<[string?], DllDetectionResult>", frontend)

    def test_frame_generation_model_check_accepts_an_optional_lsfg_model(self):
        # The frontend omits LSFG 3.1 so an older backend can still check it.
        from py_modules.mako_plugin.plugin import Plugin
        import inspect
        from shared_config import CONFIG_SCHEMA_DEF, LSFG_MODEL_VALUES
        parameters = inspect.signature(Plugin.check_frame_generation_model).parameters
        self.assertEqual(list(parameters)[1:], ["dll", "allow_fp16", "lsfg_model"])
        self.assertIs(parameters["lsfg_model"].annotation, str)
        self.assertEqual(parameters["lsfg_model"].default, CONFIG_SCHEMA_DEF["lsfg_model"]["default"])
        self.assertEqual(LSFG_MODEL_VALUES[0], CONFIG_SCHEMA_DEF["lsfg_model"]["default"])
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text()
        self.assertIn(
            "[dll: string, allowFp16: boolean, lsfgModel?: string],\n"
            "  ModelStatusResult\n>(\"check_frame_generation_model\")",
            frontend,
        )
        choices = (PLUGIN_ROOT / "src/config/frameGenerationModelChoice.ts").read_text()
        for value, constant in zip(LSFG_MODEL_VALUES, ("LSFG_MODEL_3_1", "LSFG_MODEL_NEXT")):
            self.assertIn(f'export const {constant} = "{value}";', choices)

    def test_runtime_status_accepts_an_optional_running_app(self):
        from py_modules.mako_plugin.plugin import Plugin
        import inspect
        parameters = inspect.signature(Plugin.get_runtime_status).parameters
        self.assertEqual(list(parameters)[1:], ["profile_name", "app_id"])
        self.assertTrue(all(
            parameters[name].default == "" and parameters[name].annotation is str
            for name in ("profile_name", "app_id")
        ))
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text()
        self.assertIn("[profileName?: string, appId?: string],\n  RuntimeStatusResult", frontend)

    def test_shader_refresh_uses_the_existing_catalog_response(self):
        from py_modules.mako_plugin.plugin import Plugin
        annotations = get_type_hints(Plugin.reload_profile_shaders)
        self.assertIs(annotations["profile_name"], str)
        self.assertIs(annotations["return"], ConfigurationResponse)
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text()
        self.assertIn("reloadProfileShaders = callable<[string], ConfigResult>", frontend)

    def test_shader_deletion_uses_typed_ids_and_the_existing_catalog_response(self):
        from py_modules.mako_plugin.plugin import Plugin
        annotations = get_type_hints(Plugin.delete_profile_shaders)
        self.assertIs(annotations["profile_name"], str)
        self.assertEqual(annotations["shader_ids"], list[str])
        self.assertIs(annotations["return"], ConfigurationResponse)
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text()
        self.assertIn("deleteProfileShaders = callable<[string, string[]], ConfigResult>", frontend)

    def test_mako_fg_shader_states_match_the_frontend(self):
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text(encoding="utf-8")
        declaration = re.search(r"export type MakoFgShaderState =([^;]+);", frontend)
        self.assertIsNotNone(declaration)
        self.assertEqual(
            re.findall(r'"([a-z-]+)"', declaration.group(1)),
            list(get_args(MakoFgShaderState)),
        )
        self.assertIn(
            "getMakoFgShaderStatus = callable<[], MakoFgShaderStatusResult>",
            frontend,
        )
        self.assertIn(
            "prepareMakoFgShaders = callable<[], MakoFgShaderPreparationResult>",
            frontend,
        )

    def test_waiting_policy_always_carries_partitioned_real_fps(self):
        # The backend fills 0 for Renderers that omit it, so the frontend can
        # read it as a required number rather than handle absence itself.
        self.assertIn(
            "partitioned_real_fps",
            RuntimePendingFrameGenerationPolicy.__required_keys__,
        )
        self.assertIs(
            get_type_hints(RuntimePendingFrameGenerationPolicy)["partitioned_real_fps"],
            int,
        )
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text(encoding="utf-8")
        contract = self._frontend_interface_contract(
            frontend, "RuntimePendingFrameGenerationPolicy"
        )
        self.assertEqual(
            contract["partitioned_real_fps"],
            {"type": "number", "optional": False, "nullable": False},
        )

    def test_partitioned_output_limit_is_separate_from_display_refresh(self):
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text(encoding="utf-8")
        contract = self._frontend_interface_contract(frontend, "RuntimeContextState")
        for field in ("display_refresh_hz", "partitioned_output_limit_fps"):
            self.assertIn(field, RuntimeContextState.__required_keys__)
            self.assertEqual(get_type_hints(RuntimeContextState)[field], int | None)
            self.assertEqual(
                contract[field],
                {"type": "Nullable<number>", "optional": False, "nullable": True},
            )

    def test_steam_limit_is_an_app_scoped_nullable_number(self):
        from py_modules.mako_plugin.plugin import Plugin
        self.assertEqual(get_type_hints(Plugin.set_steam_frame_limit), {
            "app_id": int, "fps": int | None, "return": bool,
        })
        frontend = (PLUGIN_ROOT / "src/api/makoApi.ts").read_text(encoding="utf-8")
        self.assertIn('[appId: number, fps: number | null],\n  boolean\n>("set_steam_frame_limit")', frontend)

    def test_shared_response_field_names_match_frontend_interfaces(self):
        frontend_source = (
            PLUGIN_ROOT / "src/api/makoApi.ts"
        ).read_text(encoding="utf-8")
        response_pairs = {
            InstallationResult: "InstallationResult",
            InstallationCheckResponse: "InstallationStatus",
            MakoFgShaderStatusResponse: "MakoFgShaderStatusResult",
            MakoFgShaderPreparationResponse: "MakoFgShaderPreparationResult",
            DllDetectionResponse: "DllDetectionResult",
            ModelStatusResponse: "ModelStatusResult",
            ConfigurationResponse: "ConfigResult",
            ShaderParametersResponse: "ShaderParametersResult",
            ShaderParameter: "ShaderParameter",
            ShaderParameterPresentation: "ShaderParameterPresentation",
            ShaderEffectParameters: "ShaderEffectParameters",
            CustomShaderEffect: "CustomShaderEffect",
            LaunchOptionResponse: "LaunchOptionResult",
            FgmodCheckResponse: "FgmodCheckResult",
            ProfileDetails: "ProfileDetails",
            ProfilesResponse: "ProfilesResult",
            ProfileResponse: "ProfileResult",
            RuntimeProfileSnapshot: "RuntimeProfileSnapshot",
            RuntimePendingFrameGenerationPolicy: "RuntimePendingFrameGenerationPolicy",
            RuntimePendingState: "RuntimePendingState",
            RuntimeSpatialScalingState: "RuntimeSpatialScalingState",
            RuntimeContextState: "RuntimeContextState",
            RuntimeFrameGenerationUnavailable: "RuntimeFrameGenerationUnavailable",
            RuntimeStatusResponse: "RuntimeStatusResult",
            RemotePlayResponse: "RemotePlayResult",
            FlatpakApp: "FlatpakApp",
            FlatpakAppInfo: "FlatpakAppInfo",
            FlatpakOverrideResponse: "FlatpakOperationResult",
        }

        for backend_response, frontend_interface in response_pairs.items():
            with self.subTest(frontend_interface=frontend_interface):
                frontend_contract = self._frontend_interface_contract(
                    frontend_source,
                    frontend_interface,
                )
                frontend_fields = set(frontend_contract)
                self.assertEqual(
                    frontend_fields,
                    set(backend_response.__annotations__),
                )
                self.assertEqual(
                    {
                        field_name
                        for field_name, contract in frontend_contract.items()
                        if not contract["optional"]
                    },
                    set(backend_response.__required_keys__),
                )
                self.assertEqual(
                    {
                        field_name
                        for field_name, contract in frontend_contract.items()
                        if contract["optional"]
                    },
                    set(backend_response.__optional_keys__),
                )
                backend_hints = get_type_hints(backend_response)
                for field_name, annotation in backend_hints.items():
                    if annotation is bool:
                        self.assertEqual(frontend_contract[field_name]["type"], "boolean")
                    if field_name == "system_renderer_notice":
                        self.assertEqual(frontend_contract[field_name]["type"], "Nullable<string>")
                        self.assertTrue(self._annotation_is_nullable(annotation))
                    if field_name == "runtime_version":
                        self.assertEqual(
                            frontend_contract[field_name]["type"],
                            "Nullable<FlatpakRuntimeVersion>",
                        )
                self.assertEqual(
                    {
                        field_name
                        for field_name, annotation in backend_hints.items()
                        if self._annotation_is_nullable(annotation)
                    },
                    {
                        field_name
                        for field_name, contract in frontend_contract.items()
                        if contract["nullable"]
                    },
                )


if __name__ == "__main__":
    unittest.main()

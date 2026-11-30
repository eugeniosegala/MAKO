"""Exercise direct deployment against competing native installation layouts."""

import importlib.util
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from py_modules.mako_plugin import constants as paths
from py_modules.mako_plugin.layer_manifests import manifest_library
from py_modules.mako_plugin.development_renderer import RECEIPT_PATH, read_development_receipt


PLUGIN_ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "dev_renderer_selection", PLUGIN_ROOT / "scripts/dev-renderer-selection.py")
selection = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(selection)


class DevRendererDeploymentTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="mako dev deployment ")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.home = self.root / "home"
        self.plugin = self.root / "checkout/plugin"
        self.engine = self.root / "checkout/engine"
        self.installed_plugin = self.home / "homebrew/plugins/Mako"
        for relative in (
            "scripts/deploy-dev.sh", "scripts/dev-renderer-selection.py",
            "scripts/read_flatpak_runtime_contract.py", "shared_config.py",
            "shared_flatpak_runtimes.py",
            "py_modules/mako_plugin/__init__.py",
            "py_modules/mako_plugin/package_paths.py",
            "py_modules/mako_plugin/constants.py",
            "py_modules/mako_plugin/layer_manifests.py",
            "py_modules/mako_plugin/development_renderer.py",
            "py_modules/mako_plugin/managed_files.py",
            "defaults/build_flavor.dev.py", "plugin.json",
        ):
            target = self.plugin / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(PLUGIN_ROOT / relative, target)
        self.write(self.plugin / "dist/index.js", "new frontend")
        self.write(self.plugin / "scripts/generate_ts_schema.py", "")
        self.write(self.installed_plugin / "plugin.json", (PLUGIN_ROOT / "plugin.json").read_text())
        self.write(self.installed_plugin / "dist/index.js", "old frontend")
        self.write(self.installed_plugin / "package.json", '{"version": "test"}')
        (self.installed_plugin / "bin").mkdir()
        self.write(self.root / "bin/node", "#!/bin/sh\nexit 0\n", executable=True)
        self.write(self.engine / "scripts/build-steamos-dev.sh", """#!/bin/sh
printf '%s\\n' "$@" > "$(dirname "$0")/build-args.txt"
""", executable=True)
        shutil.copy2(PLUGIN_ROOT.parent / 'engine/scripts/mako-fg-package.py',
                     self.engine / 'scripts/mako-fg-package.py')
        self.release('1.7', 'synthetic active MAKO FG weights')
        self.write(self.engine / "scripts/mako-vrr-lease", "#!/bin/sh\nexit 0\n", executable=True)
        self.write(self.engine / "scripts/mako-launch", "#!/bin/sh\n# new launcher\nexit 0\n", executable=True)
        self.write(self.engine / "vkbasalt-fixture/bin/mako-shader-tool", "#!/bin/sh\n# new shader tool\nexit 0\n", executable=True)
        self.built_cli = self.engine / "build/steamos-dev/mako-cli" / paths.CLI_FILENAME
        self.installed_cli = self.home / paths.CLI_DIR / paths.CLI_FILENAME
        self.write(self.built_cli, "#!/bin/sh\n# new model inspector\nexit 0\n", executable=True)
        self.write(self.engine / 'build/steamos-dev/scripts/mako_remote_play/libmako-remote-play-sdr.so', 'new SDR helper')
        self.write(self.engine / "scripts/manage-vkbasalt-release.py", """
import json, pathlib, shutil, sys
source = pathlib.Path(__file__).parents[1] / 'vkbasalt-fixture'
(source.parent / 'vkbasalt-args.json').write_text(json.dumps(sys.argv[1:]))
if '--local-archive' in sys.argv:
    archive = pathlib.Path(sys.argv[sys.argv.index('--local-archive') + 1])
    if archive.read_text() == 'rejected candidate':
        raise SystemExit('invalid local candidate')
shutil.copytree(source, sys.argv[sys.argv.index('--stage-native') + 1], dirs_exist_ok=True)
""", executable=True)
        self.env = {**os.environ, "HOME": str(self.home),
                    "PATH": f"{self.root / 'bin'}:{os.environ['PATH']}"}
        for name in ("MAKO_BUILD_DIR", "MAKO_BUILD_32_DIR", "MAKO_ENGINE_REPO", "DECKY_PLUGIN_DIR", "MAKO_VKBASALT_LOCAL_ARCHIVE"):
            self.env.pop(name, None)
        for bits in (64, 32):
            build = self.build_dir(bits)
            self.write(build / paths.LIB_FILENAME, self.fg_layer(bits))
            self.write(build / paths.SPATIAL_SCALING_LIB_FILENAME, f"new spatial {bits}")
            renderer_name = paths.JSON_FILENAME if bits == 64 else paths.JSON32_FILENAME
            self.write(build / "private-manifest" / renderer_name, json.dumps({
                "file_format_version": "1.2.1",
                "layer": {"name": paths.MAKO_LAYER_NAME, "library_arch": str(bits),
                          "library_path": "build-relative/libmako-render.so",
                          "enable_environment": {"ENABLE_MAKO": "1"},
                          "instance_extensions": [{"name": "VK_EXT_swapchain_colorspace", "spec_version": "4"}]},
            }))
            spatial = paths.SPATIAL_SCALING_JSON_FILENAME if bits == 64 else paths.SPATIAL_SCALING_JSON32_FILENAME
            self.manifest(build / "private-scaling-manifest" / spatial,
                          self.library_dir("decky", bits) / paths.SPATIAL_SCALING_LIB_FILENAME,
                          paths.SPATIAL_SCALING_LAYER_NAME)
            libdir = "lib" if bits == 64 else "lib32"
            stage = self.engine / "vkbasalt-fixture"
            self.write(stage / libdir / "vkbasalt" / paths.VKBASALT_LIB_FILENAME, f"new vkBasalt {bits}")
            name = paths.VKBASALT_MANIFEST_FILENAME_64 if bits == 64 else paths.VKBASALT_MANIFEST_FILENAME_32
            self.manifest(stage / "share/mako-render/vulkan/vkbasalt.d" / name,
                          Path("unused-vkbasalt.so"), paths.VKBASALT_LAYER_NAME_64)

    @staticmethod
    def write(path, content, executable=False):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
        if executable:
            path.chmod(0o755)

    def release(self, version, weights):
        """An open-weight MAKO FG release as MAKO FG's release command mirrors it."""
        self.model_weights = weights
        self.write(self.engine / f'models/mako-fg/V{version}/model/weights.bin', weights)
        self.write(self.engine / f'models/mako-fg/V{version}/MANIFEST.json', json.dumps({'format': 2, 'files': [
            {'name': 'model/weights.bin', 'sha256': hashlib.sha256(weights.encode()).hexdigest()}]}))
        self.write(self.engine / 'models/mako-fg/versions.json', json.dumps({
            'active': version, 'versions': [{'version': version, 'folder': f'V{version}'}]}))

    def fg_layer(self, bits):
        return f'new FG {bits}\n'

    def manifest(self, path, library, identity=paths.MAKO_LAYER_NAME):
        self.write(path, json.dumps({"layer": {"name": identity, "library_path": str(library)}}))

    def build_dir(self, bits):
        return self.engine / "build" / ("steamos-dev" if bits == 64 else "steamos-dev-32") / "mako-render"

    def library_dir(self, owner, bits):
        if owner == "decky":
            return self.home / (paths.LOCAL_LIB if bits == 64 else paths.LOCAL_LIB32)
        return self.home / ".local" / ("lib" if bits == 64 else "lib32")

    def prepare(self, owner):
        self.selected_bin = self.home / (".local/bin" if owner == "standalone" else paths.CLI_DIR)
        self.inactive_bin = self.home / (paths.CLI_DIR if owner == "standalone" else ".local/bin")
        self.installed_cli = self.selected_bin / paths.CLI_FILENAME
        for directory in (self.selected_bin, self.inactive_bin):
            for filename in (paths.CLI_FILENAME, paths.SHADER_TOOL_FILENAME, paths.VRR_LEASE_FILENAME):
                self.write(directory / filename, f"#!/bin/sh\n# old {directory} {filename}\nexit 1\n", executable=True)
        for bits in (64, 32):
            for installed_owner in ("decky", "standalone"):
                libdir = self.library_dir(installed_owner, bits)
                for filename in (paths.LIB_FILENAME, paths.SPATIAL_SCALING_LIB_FILENAME,
                                 f"vkbasalt/{paths.VKBASALT_LIB_FILENAME}"):
                    self.write(libdir / filename, f"old {installed_owner} {bits}")
            filename = paths.JSON_FILENAME if bits == 64 else paths.JSON32_FILENAME
            selected = self.library_dir(owner, bits) / paths.LIB_FILENAME
            for directory in (paths.VULKAN_LAYER_DIR, paths.USER_VULKAN_LAYER_DIR):
                manifest = self.home / directory / filename
                self.manifest(manifest, Path(os.path.relpath(selected, manifest.parent)))
        self.write(self.home / ".config/mako-render/conf.toml", "keep profiles")
        self.write(self.home / paths.MAKO_ROOT / paths.ACTIVE_RENDERER_STATE_FILENAME,
                   json.dumps({"schema_version": 1, "owner": owner, "version": "4.0.0"}))

    def deploy(self, bits, *extra):
        return subprocess.run(
            ["bash", str(self.plugin / "scripts/deploy-dev.sh"),
             "--engine" if bits == 64 else "--engine-32", *extra],
            env=self.env, text=True, capture_output=True, timeout=30)

    def test_deploy_updates_selected_owner_and_only_requested_architecture(self):
        for owner in ("decky", "standalone"):
            for bits in (64, 32):
                with self.subTest(owner=owner, bits=bits):
                    self.prepare(owner)
                    state = self.home / paths.MAKO_ROOT / paths.ACTIVE_RENDERER_STATE_FILENAME
                    original_state = state.read_bytes()
                    original_cli = self.installed_cli.read_bytes()
                    inactive_tools = {path: path.read_bytes() for path in self.inactive_bin.iterdir()}
                    original_shader = (self.selected_bin / paths.SHADER_TOOL_FILENAME).read_bytes()
                    original_manifest = (self.build_dir(bits) / "private-scaling-manifest" /
                        (paths.SPATIAL_SCALING_JSON_FILENAME if bits == 64 else paths.SPATIAL_SCALING_JSON32_FILENAME))
                    original_build_manifest = original_manifest.read_bytes()
                    renderer_name = paths.JSON_FILENAME if bits == 64 else paths.JSON32_FILENAME
                    renderer_source = self.build_dir(bits) / "private-manifest" / renderer_name
                    original_renderer_manifest = renderer_source.read_bytes()
                    result = self.deploy(bits)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    self.assertIn(f"verified active {bits}-bit {owner}", result.stdout)
                    self.assertNotIn("--experimental-lsfg-fp16",
                                     (self.engine / "scripts/build-args.txt").read_text())
                    if bits == 64:
                        self.assertEqual((self.home / '.local/share/mako-render/mako_remote_play/libmako-remote-play-sdr.so').read_text(), 'new SDR helper')
                        self.assertEqual(self.installed_cli.read_bytes(), self.built_cli.read_bytes())
                        self.assertTrue(os.access(self.installed_cli, os.X_OK))
                        self.assertIn("verified installed 64-bit CLI", result.stdout)
                        self.assertEqual((self.selected_bin / paths.SHADER_TOOL_FILENAME).read_bytes(),
                                         (self.engine / "vkbasalt-fixture/bin/mako-shader-tool").read_bytes())
                    else:
                        self.assertEqual(self.installed_cli.read_bytes(), original_cli)
                        self.assertEqual((self.selected_bin / paths.SHADER_TOOL_FILENAME).read_bytes(), original_shader)
                    self.assertEqual((self.selected_bin / paths.VRR_LEASE_FILENAME).read_bytes(),
                                     (self.engine / "scripts/mako-vrr-lease").read_bytes())
                    for path, content in inactive_tools.items():
                        self.assertEqual(path.read_bytes(), content)
                    _, libraries = selection.selected_libraries(self.home, bits)
                    for library, content in zip(libraries, (self.fg_layer(bits), f"new spatial {bits}", f"new vkBasalt {bits}")):
                        self.assertEqual(library.read_text(), content)
                    other_owner = "decky" if owner == "standalone" else "standalone"
                    self.assertEqual((self.library_dir(other_owner, bits) / paths.LIB_FILENAME).read_text(), f"old {other_owner} {bits}")
                    other_bits = 32 if bits == 64 else 64
                    self.assertEqual((self.library_dir(owner, other_bits) / paths.LIB_FILENAME).read_text(), f"old {owner} {other_bits}")
                    self.assertEqual(state.read_bytes(), original_state)
                    receipt = read_development_receipt(self.installed_plugin, state)
                    self.assertIsNotNone(receipt)
                    for library in libraries:
                        self.assertEqual(receipt["files"][str(library)],
                                         hashlib.sha256(library.read_bytes()).hexdigest())
                    self.assertEqual(original_manifest.read_bytes(), original_build_manifest)
                    self.assertEqual(renderer_source.read_bytes(), original_renderer_manifest)
                    expected = json.loads(original_renderer_manifest)
                    expected["layer"]["library_path"] = str((self.library_dir(owner, bits) / paths.LIB_FILENAME).resolve())
                    for directory in (paths.VULKAN_LAYER_DIR, paths.USER_VULKAN_LAYER_DIR):
                        self.assertEqual(json.loads((self.home / directory / renderer_name).read_text()), expected)
                    self.assertEqual((self.home / ".config/mako-render/conf.toml").read_text(), "keep profiles")

    def test_sequential_architecture_deployments_retain_both_verified_overlays(self):
        self.prepare("decky")
        for bits in (64, 32):
            result = self.deploy(bits)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        receipt = read_development_receipt(
            self.installed_plugin, self.home / paths.MAKO_ROOT / paths.ACTIVE_RENDERER_STATE_FILENAME)
        self.assertEqual(len(receipt["files"]), 6)
        for bits in (64, 32):
            for library in selection.selected_libraries(self.home, bits)[1]:
                self.assertEqual(receipt["files"][str(library)], selection.sha256(library))

    def test_failed_deployment_does_not_record_an_overlay(self):
        self.prepare("decky")
        self.built_cli.unlink()
        self.assertNotEqual(self.deploy(64).returncode, 0)
        self.assertFalse((self.installed_plugin / RECEIPT_PATH).exists())

    def test_deployment_records_the_copied_mako_fg_program_and_model(self):
        self.prepare("decky")
        release = self.engine / "models/mako-fg/V1.7"
        self.write(release / "runtime/x64/bin/mako-fg-host", "synthetic FG host")
        self.write(release / "version.json", '{"version": "1.7"}')
        self.write(release / "MODEL_CARD.md", "# MAKO FG V1.7")
        self.write(release / "mako-fg-banner.webp", "test artwork")
        result = self.deploy(64)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        receipt = read_development_receipt(
            self.installed_plugin, self.home / paths.MAKO_ROOT / paths.ACTIVE_RENDERER_STATE_FILENAME)
        for relative in ("mako-fg-host", "version.json", "model/weights.bin"):
            installed = self.library_dir("decky", 64) / "mako-fg" / relative
            self.assertEqual(receipt["files"][str(installed)], selection.sha256(installed))

        docs = self.library_dir("decky", 64).parent / paths.MAKO_FG_DOC_DIR
        for name in ("MODEL_CARD.md", "mako-fg-banner.webp"):
            self.assertEqual((docs / name).read_bytes(), (release / name).read_bytes())
            self.assertEqual(receipt["files"][str(docs / name)], selection.sha256(release / name))

    def test_new_package_drops_receipts_for_previously_deployed_files(self):
        self.prepare("decky")
        self.assertEqual(self.deploy(64).returncode, 0)
        self.write(self.installed_plugin / "package.json", '{"version": "next"}')
        self.assertEqual(self.deploy(32).returncode, 0)
        receipt = read_development_receipt(
            self.installed_plugin, self.home / paths.MAKO_ROOT / paths.ACTIVE_RENDERER_STATE_FILENAME)
        self.assertEqual(len(receipt["files"]), 3)
        self.assertNotIn(str(self.library_dir("decky", 64) / paths.LIB_FILENAME), receipt["files"])

    def test_qt_deploy_is_explicit_and_verified(self):
        self.prepare("decky")
        built_ui = self.engine / "build/steamos-dev/mako-ui/mako-ui"
        self.write(built_ui, "#!/bin/sh\n# selected Qt build\nexit 0\n", executable=True)
        result = self.deploy(64, "--ui")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.home / ".local/bin/mako-ui").read_bytes(), built_ui.read_bytes())
        self.assertIn("verified installed Qt app", result.stdout)
        self.assertIn("--with-ui", (self.engine / "scripts/build-args.txt").read_text())
        # The app prefers the tools beside it. They link to the active owner's
        # copies, from which mako-cli finds mako-fg-host.
        beside = self.home / ".local/bin"
        for name in (paths.CLI_FILENAME, paths.SHADER_TOOL_FILENAME, paths.VRR_LEASE_FILENAME):
            self.assertTrue((beside / name).is_symlink(), name)
            self.assertEqual((beside / name).resolve(), (self.selected_bin / name).resolve(), name)
        self.assertEqual((beside / paths.CLI_FILENAME).read_bytes(), self.built_cli.read_bytes())
        self.assertEqual((beside / paths.VRR_LEASE_FILENAME).read_bytes(),
                         (self.engine / "scripts/mako-vrr-lease").read_bytes())
        self.assertEqual((beside / "mako-launch").read_bytes(),
                         (self.engine / "scripts/mako-launch").read_bytes())
        self.assertEqual(sorted(path.name for path in beside.glob(".*.link")), [])

    def test_qt_deploy_beside_a_standalone_renderer_keeps_its_files(self):
        self.prepare("standalone")
        self.write(self.engine / "build/steamos-dev/mako-ui/mako-ui", "#!/bin/sh\nexit 0\n", executable=True)
        result = self.deploy(64, "--ui")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        cli = self.home / ".local/bin" / paths.CLI_FILENAME
        self.assertFalse(cli.is_symlink())
        self.assertEqual(cli.read_bytes(), self.built_cli.read_bytes())

    def test_qt_deploy_without_a_shader_tool_retires_the_copy_beside_the_app(self):
        self.prepare("decky")
        self.write(self.engine / "build/steamos-dev/mako-ui/mako-ui", "#!/bin/sh\nexit 0\n", executable=True)
        (self.engine / "vkbasalt-fixture/bin/mako-shader-tool").unlink()
        result = self.deploy(64, "--ui")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse((self.home / ".local/bin" / paths.SHADER_TOOL_FILENAME).exists())
        self.assertFalse((self.selected_bin / paths.SHADER_TOOL_FILENAME).exists())

    def test_tool_verification_ignores_a_matching_inactive_cli(self):
        self.prepare("standalone")
        shutil.copy2(self.built_cli, self.inactive_bin / paths.CLI_FILENAME)
        with self.assertRaisesRegex(ValueError, "Selected native tool differs"):
            selection.verify_tools(self.home, [
                self.built_cli, self.engine / "vkbasalt-fixture/bin/mako-shader-tool",
                self.engine / "scripts/mako-vrr-lease",
            ])

    def test_missing_shader_tool_retires_only_the_selected_owners_copy(self):
        self.prepare("standalone")
        (self.engine / "vkbasalt-fixture/bin/mako-shader-tool").unlink()
        inactive = self.inactive_bin / paths.SHADER_TOOL_FILENAME
        original = inactive.read_bytes()
        result = self.deploy(64)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse((self.selected_bin / paths.SHADER_TOOL_FILENAME).exists())
        self.assertEqual(inactive.read_bytes(), original)

    def test_a_layer_containing_mako_fg_in_either_architecture_stops_before_installation(self):
        for bits in (64, 32):
            with self.subTest(bits=bits):
                self.prepare('standalone')
                self.write(self.build_dir(bits) / paths.LIB_FILENAME, f'renderer with {self.model_weights}')
                result = self.deploy(bits)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('must stay a separate program', result.stderr)
                self.assertEqual((self.library_dir('standalone', bits) / paths.LIB_FILENAME).read_text(),
                                 f'old standalone {bits}')
                self.assertEqual((self.installed_plugin / 'dist/index.js').read_text(), 'old frontend')
                self.write(self.build_dir(bits) / paths.LIB_FILENAME, self.fg_layer(bits))

    def test_deploy_follows_a_future_active_release_without_script_changes(self):
        self.prepare('standalone')
        self.release('2.0', 'synthetic future MAKO FG weights')
        result = self.deploy(64)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('MAKO FG: release 2.0 verified for', result.stdout)

    def test_missing_qt_app_fails_before_replacing_renderer(self):
        self.prepare("decky")
        before = (self.library_dir("decky", 64) / paths.LIB_FILENAME).read_bytes()
        result = self.deploy(64, "--ui")
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual((self.library_dir("decky", 64) / paths.LIB_FILENAME).read_bytes(), before)

    def test_experimental_precision_is_forwarded_only_when_requested(self):
        for bits in (64, 32):
            with self.subTest(bits=bits):
                self.prepare("standalone")
                result = self.deploy(bits, "--experimental-lsfg-fp16")
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                args = (self.engine / "scripts/build-args.txt").read_text().splitlines()
                self.assertIn("--experimental-lsfg-fp16", args)
                self.assertEqual("--32-bit-only" in args, bits == 32)
                self.assertNotIn("--with-32-bit", args)

    def test_local_shader_candidate_uses_shared_verifier_and_requested_architecture(self):
        archive = self.engine / "out/local shaders.tar.xz"
        self.write(archive, "verified candidate fixture")
        self.env["MAKO_VKBASALT_LOCAL_ARCHIVE"] = "engine/out/local shaders.tar.xz"
        for bits in (64, 32):
            with self.subTest(bits=bits):
                self.prepare("standalone")
                result = self.deploy(bits)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                args = json.loads((self.engine / "vkbasalt-args.json").read_text())
                self.assertEqual(args[args.index("--local-archive") + 1], str(archive))
                self.assertEqual("--64-bit-only" in args, bits == 64)
                self.assertIn(f"verified active {bits}-bit standalone", result.stdout)

    def test_invalid_local_shader_path_fails_before_build_or_deploy(self):
        for path in ("/tmp/candidate.tar.xz", "../candidate.tar.xz", "engine/out/missing.tar.xz"):
            with self.subTest(path=path):
                self.prepare("standalone")
                self.env["MAKO_VKBASALT_LOCAL_ARCHIVE"] = path
                result = self.deploy(64)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("existing repository-relative archive", result.stderr)
                self.assertFalse((self.engine / "scripts/build-args.txt").exists())
                self.assertEqual((self.installed_plugin / "dist/index.js").read_text(), "old frontend")
                self.assertEqual((self.library_dir("standalone", 64) / paths.LIB_FILENAME).read_text(), "old standalone 64")

    def test_rejected_local_shader_candidate_leaves_installation_unchanged(self):
        self.prepare("standalone")
        self.write(self.engine / "out/rejected.tar.xz", "rejected candidate")
        self.env["MAKO_VKBASALT_LOCAL_ARCHIVE"] = "engine/out/rejected.tar.xz"
        result = self.deploy(64)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("invalid local candidate", result.stderr)
        self.assertEqual((self.installed_plugin / "dist/index.js").read_text(), "old frontend")
        self.assertEqual((self.library_dir("standalone", 64) / paths.LIB_FILENAME).read_text(), "old standalone 64")

    def test_experimental_precision_rejects_missing_native_or_flatpak_scope(self):
        for scope in ("--frontend", "--flatpaks", "--e2e"):
            with self.subTest(scope=scope):
                self.prepare("standalone")
                result = subprocess.run(
                    ["bash", str(self.plugin / "scripts/deploy-dev.sh"), scope,
                     "--experimental-lsfg-fp16"], env=self.env, text=True,
                    capture_output=True, timeout=30)
                self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
                self.assertFalse((self.engine / "scripts/build-args.txt").exists())
                self.assertEqual((self.installed_plugin / "dist/index.js").read_text(), "old frontend")

    def test_missing_or_non_executable_cli_fails_before_deploy(self):
        for executable in (None, False):
            with self.subTest(executable=executable):
                self.prepare("standalone")
                original_cli = self.installed_cli.read_bytes()
                if executable is None:
                    self.built_cli.unlink()
                else:
                    self.write(self.built_cli, "not executable")
                result = self.deploy(64)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(self.installed_cli.read_bytes(), original_cli)
                self.assertEqual((self.installed_plugin / "dist/index.js").read_text(), "old frontend")
                self.assertEqual((self.library_dir("standalone", 64) / paths.LIB_FILENAME).read_text(), "old standalone 64")

    def test_invalid_build_manifest_fails_before_deploy(self):
        source = self.build_dir(64) / "private-manifest" / paths.JSON_FILENAME
        valid = source.read_text()
        for case in ("missing", "malformed", "wrong-architecture", "wrong-identity"):
            with self.subTest(case=case):
                self.prepare("standalone")
                source.write_text(valid)
                if case == "missing":
                    source.unlink()
                elif case == "malformed":
                    source.write_text("[]")
                else:
                    data = json.loads(valid)
                    data["layer"]["library_arch" if case == "wrong-architecture" else "name"] = "wrong"
                    source.write_text(json.dumps(data))
                result = self.deploy(64)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual((self.installed_plugin / "dist/index.js").read_text(), "old frontend")
                self.assertEqual((self.library_dir("standalone", 64) / paths.LIB_FILENAME).read_text(), "old standalone 64")

    def test_ambiguous_or_missing_selection_fails_before_deploy(self):
        private = self.home / paths.VULKAN_LAYER_DIR / paths.JSON_FILENAME
        registered = self.home / paths.USER_VULKAN_LAYER_DIR / paths.JSON_FILENAME
        for case in ("unknown", "missing", "malformed", "identity", "disagreement"):
            with self.subTest(case=case):
                self.prepare("standalone")
                if case == "unknown":
                    self.manifest(private, self.home / "custom/libmako-render.so")
                elif case == "missing":
                    private.unlink()
                elif case == "malformed":
                    private.write_text("[]")
                elif case == "identity":
                    self.manifest(private, self.library_dir("standalone", 64) / paths.LIB_FILENAME, "wrong-layer")
                else:
                    self.manifest(registered, self.library_dir("decky", 64) / paths.LIB_FILENAME)
                result = self.deploy(64)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual((self.installed_plugin / "dist/index.js").read_text(), "old frontend")
                self.assertEqual((self.library_dir("standalone", 64) / paths.LIB_FILENAME).read_text(), "old standalone 64")

    def test_verification_rejects_stale_active_copy_and_wrong_secondary_selection(self):
        self.prepare("standalone")
        result = self.deploy(64)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        built = [self.build_dir(64) / paths.LIB_FILENAME,
                 self.build_dir(64) / paths.SPATIAL_SCALING_LIB_FILENAME,
                 self.engine / "vkbasalt-fixture/lib/vkbasalt" / paths.VKBASALT_LIB_FILENAME]
        active = self.library_dir("standalone", 64) / paths.LIB_FILENAME
        active.write_text("stale renderer")
        with self.assertRaisesRegex(ValueError, "differs from"):
            selection.verify(self.home, 64, built)
        shutil.copyfile(built[0], active)
        registered = self.home / paths.USER_VULKAN_LAYER_DIR / paths.JSON_FILENAME
        correct = registered.read_text()
        stale = json.loads(correct)
        stale["layer"].pop("instance_extensions")
        registered.write_text(json.dumps(stale))
        with self.assertRaisesRegex(ValueError, "manifest differs from the build"):
            selection.verify(self.home, 64, built)
        registered.write_text(correct)
        spatial = self.home / paths.SPATIAL_SCALING_LAYER_DIR / paths.SPATIAL_SCALING_JSON_FILENAME
        self.assertEqual(manifest_library(spatial), (self.library_dir("standalone", 64) / paths.SPATIAL_SCALING_LIB_FILENAME).resolve())
        self.manifest(spatial, self.library_dir("decky", 64) / paths.SPATIAL_SCALING_LIB_FILENAME, paths.SPATIAL_SCALING_LAYER_NAME)
        with self.assertRaisesRegex(ValueError, "another library"):
            selection.verify(self.home, 64, built)

"""AArch64 and DroidDeck compatibility for MAKO Decky."""

import json
import os
from pathlib import Path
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

from py_modules.mako_plugin import host_environment as host_environment_module  # noqa: E402
from py_modules.mako_plugin.configuration import ConfigurationService  # noqa: E402
from py_modules.mako_plugin.installation import InstallationService  # noqa: E402
from py_modules.mako_plugin.package_paths import packaged_host_architectures  # noqa: E402
from py_modules.mako_plugin.wrapper_generation import (  # noqa: E402
    AARCH64_SUPPORTED_MARKER,
    droiddeck_environment_lines,
    host_compatibility_guard_lines,
)


class DroidDeckAarch64Tests(unittest.TestCase):
    def test_packaged_host_architectures_reads_bundled_aarch64(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "package.json").write_text(
                json.dumps({
                    "bundled_renderer": {
                        "host_architectures": ["aarch64"],
                    }
                }),
                encoding="utf-8",
            )
            self.assertEqual(packaged_host_architectures(root), ["aarch64"])

    def test_droiddeck_is_detected_from_game_env_marker(self):
        with tempfile.TemporaryDirectory() as temporary:
            marker = Path(temporary) / "droiddeck-game-env"
            marker.write_text("#!/bin/sh\n", encoding="utf-8")
            self.assertTrue(
                host_environment_module.detect_droiddeck(
                    markers=(marker,),
                    android_build_prop=Path(temporary) / "missing-build-prop",
                    android_linker=Path(temporary) / "missing-linker",
                )
            )

    def test_native_aarch64_package_does_not_bypass_mako(self):
        with tempfile.TemporaryDirectory() as temporary:
            temp_path = Path(temporary)
            test_bin = temp_path / "test-bin"
            test_bin.mkdir()
            test_uname = test_bin / "uname"
            test_uname.write_text("#!/bin/sh\nprintf 'aarch64\\n'\n", encoding="utf-8")
            test_uname.chmod(0o755)
            game = temp_path / "game"
            game.write_text(
                "#!/bin/sh\nprintf 'enable=%s disable=%s\\n' "
                '"${ENABLE_MAKO:-}" "${DISABLE_MAKO:-}"\n',
                encoding="utf-8",
            )
            game.chmod(0o755)
            lines = host_compatibility_guard_lines(
                temp_path / "missing-device-env",
                temp_path / "missing-armada-game-launch",
                aarch64_supported=True,
            )
            self.assertIn(AARCH64_SUPPORTED_MARKER, lines)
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
            self.assertEqual(result.stdout, "enable=1 disable=\n")

    def test_droiddeck_wrapper_disables_gamescope_wsi(self):
        lines = "\n".join(droiddeck_environment_lines())
        self.assertIn("droiddeck-game-env", lines)
        self.assertIn("DISABLE_GAMESCOPE_WSI=1", lines)
        self.assertIn("ENABLE_GAMESCOPE_WSI=0", lines)

    def test_configuration_guard_follows_packaged_aarch64_support(self):
        service = ConfigurationService(logger=_Logger())
        with patch(
            "py_modules.mako_plugin.configuration.packaged_host_architectures",
            return_value=["aarch64"],
        ):
            lines = service._generate_host_compatibility_guard_lines()
        self.assertIn(AARCH64_SUPPORTED_MARKER, lines)
        self.assertFalse(any("uname -m" in line for line in lines))

    def test_aarch64_management_tools_exclude_optional_vkbasalt(self):
        with patch(
            "py_modules.mako_plugin.installation.packaged_host_architectures",
            return_value=["aarch64"],
        ):
            service = InstallationService(logger=_Logger())
            destinations = service._management_destinations()
        self.assertFalse(any("vkbasalt" in name for name in destinations))
        self.assertIn("bin/mako-installer", destinations)
        self.assertIn("bin/mako-remote-play", destinations)

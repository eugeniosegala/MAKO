"""MAKO Decky's reading and starting of the shared MAKO FG shader preparation."""

import asyncio
import fcntl
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))


class _Logger:
    def __init__(self):
        self.records = []

    def __getattr__(self, name):
        return lambda *arguments, **_keywords: self.records.append((name, arguments))


sys.modules.setdefault("decky", SimpleNamespace(logger=_Logger()))

from py_modules.mako_plugin.mako_fg_shaders import MakoFgShaderService  # noqa: E402


def _record(**fields):
    record = {
        "schema": 1,
        "state": "ready",
        "identity": "schema=1;install=abc",
        "completed_steps": 2,
        "total_steps": 2,
        "started_at": 1794535548,
        "finished_at": 1794535577,
        "seconds": 28.5,
        "error": None,
    }
    record.update(fields)
    return record


class MakoFgShaderStatusTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.home = Path(self.temporary.name)
        self.logger = _Logger()
        self.service = MakoFgShaderService(self.logger)
        self.service.user_home = self.home
        self.cache = self.home / ".cache/mako-render/mako-fg"
        self.cache.mkdir(parents=True)

    def tearDown(self):
        self.temporary.cleanup()

    def _write(self, record):
        (self.cache / "prepared.json").write_text(
            record if isinstance(record, str) else json.dumps(record), encoding="utf-8"
        )

    def test_games_and_decky_share_the_cache_under_home(self):
        self.assertEqual(self.service.cache_dir, self.home / ".cache/mako-render/mako-fg")

    def test_a_missing_cache_compiles_at_the_next_launch(self):
        (self.cache / "prepared.json").unlink(missing_ok=True)
        self.assertEqual(self.service.get_status(), {
            "success": True, "state": "not-prepared", "completed_steps": 0,
            "total_steps": 0, "seconds": None, "finished_at": None, "error": None,
        })

    def test_finished_preparations_report_their_result(self):
        self._write(_record())
        self.assertEqual(self.service.get_status(), {
            "success": True, "state": "ready", "completed_steps": 2,
            "total_steps": 2, "seconds": 28.5, "finished_at": 1794535577, "error": None,
        })
        self._write(_record(state="failed", error="AMD GPU (FP16): device lost"))
        status = self.service.get_status()
        self.assertEqual((status["state"], status["error"]), ("failed", "AMD GPU (FP16): device lost"))
        self._write(_record(state="unavailable", completed_steps=0, total_steps=0,
                            error="This MAKO Renderer build has no MAKO FG support"))
        self.assertEqual(self.service.get_status()["state"], "unavailable")

    def test_a_running_preparation_reports_its_progress(self):
        self._write(_record(state="preparing", completed_steps=1, finished_at=None, seconds=None))
        lock = os.open(self.cache / "prepare.lock", os.O_RDWR | os.O_CREAT)
        try:
            fcntl.flock(lock, fcntl.LOCK_EX)
            status = self.service.get_status()
        finally:
            os.close(lock)
        self.assertEqual(
            (status["state"], status["completed_steps"], status["total_steps"]),
            ("preparing", 1, 2),
        )

    def test_an_interrupted_preparation_compiles_at_the_next_launch(self):
        self._write(_record(state="preparing", completed_steps=1))
        (self.cache / "prepare.lock").touch()
        self.assertEqual(self.service.get_status()["state"], "not-prepared")
        # Reading the status never holds the lock a new preparation needs.
        lock = os.open(self.cache / "prepare.lock", os.O_RDWR)
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        finally:
            os.close(lock)

    def test_damaged_and_foreign_records_compile_at_the_next_launch(self):
        for record in ("{", "[]", _record(schema=2), _record(state="compiling"),
                       _record(completed_steps=3), _record(total_steps=True),
                       _record(completed_steps=-1)):
            with self.subTest(record=record):
                self._write(record)
                self.assertEqual(self.service.get_status()["state"], "not-prepared")

    def test_unexpected_optional_values_are_dropped(self):
        self._write(_record(seconds="fast", finished_at=1.5, error=7))
        status = self.service.get_status()
        self.assertEqual(
            (status["state"], status["seconds"], status["finished_at"], status["error"]),
            ("ready", None, None, None),
        )


class MakoFgShaderPreparationTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.home = Path(self.temporary.name)
        self.service = MakoFgShaderService(_Logger())
        self.service.user_home = self.home
        self.bin = self.home / ".local/share/mako-render/bin"
        self.bin.mkdir(parents=True)

    def tearDown(self):
        self.temporary.cleanup()

    def _process(self, returncode=None):
        process = SimpleNamespace(returncode=returncode)
        process.communicate = AsyncMock(return_value=(
            b"", b"MAKO Renderer: prepare-mako-fg operation=ready cached=1\n"
        ))
        return process

    def test_preparation_runs_the_selected_cli_unattended_with_only_home(self):
        cli = self.bin / "mako-cli"
        cli.touch()
        process = self._process()
        with patch.object(self.service, "_selected_renderer_bin_dir", return_value=self.bin), \
                patch("asyncio.create_subprocess_exec", AsyncMock(return_value=process)) as start:
            async def run():
                first = await self.service.start_preparation()
                # A preparation already running is not started twice, and counts as started.
                second = await self.service.start_preparation()
                await self.service._report
                return first, second
            results = asyncio.run(run())
        start.assert_awaited_once()
        self.assertEqual(results, ({"success": True, "error": None}, {"success": True, "error": None}))
        arguments, keywords = start.await_args
        self.assertEqual(arguments, (str(cli), "prepare-mako-fg", "--background"))
        self.assertEqual(keywords["env"], {"PATH": "/usr/bin:/bin", "HOME": str(self.home)})
        self.assertTrue(keywords["start_new_session"])

    def test_install_starts_new_cli_even_if_previous_build_is_preparing(self):
        previous = self.bin / "mako-cli"
        previous.touch()
        current = self.home / "new" / "bin" / "mako-cli"
        current.parent.mkdir(parents=True)
        current.touch()
        old_job, new_job = self._process(), self._process()
        with patch.object(self.service, "_selected_renderer_bin_dir", side_effect=[self.bin, current.parent]), \
                patch("asyncio.create_subprocess_exec", AsyncMock(side_effect=[old_job, new_job])) as start:
            async def run():
                await self.service.start_preparation()
                old_report = self.service._report
                result = await self.service.start_preparation(after_install=True)
                await self.service.start_preparation()
                await asyncio.gather(old_report, self.service._report)
                return result
            self.assertTrue(asyncio.run(run())["success"])
        self.assertEqual([call.args for call in start.await_args_list], [
            (str(previous), "prepare-mako-fg", "--background"),
            (str(current), "prepare-mako-fg", "--background", "--force"),
        ])
        old_job.communicate.assert_awaited_once()
        new_job.communicate.assert_awaited_once()

    def test_preparation_needs_an_installed_cli(self):
        with patch.object(self.service, "_selected_renderer_bin_dir", return_value=self.bin), \
                patch("asyncio.create_subprocess_exec", AsyncMock()) as start:
            result = asyncio.run(self.service.start_preparation())
        start.assert_not_awaited()
        self.assertEqual(result, {"success": False, "error": "MAKO Renderer is not installed"})

    def test_a_preparation_that_cannot_start_says_why(self):
        (self.bin / "mako-cli").touch()
        with patch.object(self.service, "_selected_renderer_bin_dir", return_value=self.bin), \
                patch("asyncio.create_subprocess_exec", AsyncMock(side_effect=PermissionError("denied"))):
            result = asyncio.run(self.service.start_preparation())
        self.assertEqual(result, {"success": False, "error": "denied"})

    def test_a_failed_preparation_is_logged(self):
        (self.bin / "mako-cli").touch()
        logger = _Logger()
        self.service.log = logger
        process = self._process()
        process.communicate = AsyncMock(return_value=(
            b"", b"noise\nMAKO Renderer: prepare-mako-fg operation=failed seconds=3.0\n"
        ))
        with patch.object(self.service, "_selected_renderer_bin_dir", return_value=self.bin), \
                patch("asyncio.create_subprocess_exec", AsyncMock(return_value=process)):
            async def run():
                await self.service.start_preparation()
                process.returncode = 1
                await self.service._report
            asyncio.run(run())
        self.assertEqual(logger.records[-1][0], "warning")
        self.assertEqual(logger.records[-1][1][1:], (
            1, "MAKO Renderer: prepare-mako-fg operation=failed seconds=3.0",
        ))


if __name__ == "__main__":
    unittest.main()

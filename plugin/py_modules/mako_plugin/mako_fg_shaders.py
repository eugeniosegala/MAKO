"""
MAKO FG shader preparation for MAKO Decky.

``mako-cli prepare-mako-fg`` compiles MAKO FG's GPU shaders into the cache that
every mako-fg-host shares and records its progress in ``prepared.json``. This
service starts it unattended from the selected native Renderer and reads that
record for the status RPC. It never runs MAKO FG or reads the cache itself.
``tests/test_mako_fg_shader_contract.py`` keeps this reader in agreement with
the Renderer's writer and the Qt app's reader.
"""

import asyncio
import fcntl
import json
import os
from pathlib import Path
from typing import Any, Optional

from .base_service import BaseService
from .constants import (
    CLI_FILENAME,
    MAKO_FG_SHADER_CACHE_DIR,
    MAKO_FG_SHADER_LOCK,
    MAKO_FG_SHADER_RECORD,
    MAKO_FG_SHADER_RECORD_SCHEMA,
)
from .types import MakoFgShaderPreparationResponse, MakoFgShaderStatusResponse

PREPARE_COMMAND = "prepare-mako-fg"
PREPARE_ARGUMENTS = ("--background",)
FINISHED_STATES = ("ready", "failed", "unavailable")


def _count(value: Any) -> Optional[int]:
    return value if type(value) is int and value >= 0 else None


class MakoFgShaderService(BaseService):
    """Start shader preparation and report its saved state."""

    def __init__(self, logger=None):
        super().__init__(logger)
        self._preparation: Optional[asyncio.subprocess.Process] = None
        self._report: Optional[asyncio.Task] = None

    @property
    def cache_dir(self) -> Path:
        return self.user_home / MAKO_FG_SHADER_CACHE_DIR

    def _preparation_running(self) -> bool:
        """Whether a preparation holds the cache lock.

        A shared lock taken and released at once cannot be mistaken for a
        running preparation, which retries its exclusive lock briefly.
        """
        try:
            descriptor = os.open(self.cache_dir / MAKO_FG_SHADER_LOCK, os.O_RDONLY | os.O_CLOEXEC)
        except OSError:
            return False
        try:
            fcntl.flock(descriptor, fcntl.LOCK_SH | fcntl.LOCK_NB)
        except BlockingIOError:
            return True
        except OSError:
            return False
        finally:
            os.close(descriptor)
        return False

    def get_status(self) -> MakoFgShaderStatusResponse:
        """Report the saved preparation. Missing, damaged, foreign and
        interrupted records all mean the shaders compile at the next launch."""
        status: MakoFgShaderStatusResponse = {
            "success": True,
            "state": "not-prepared",
            "completed_steps": 0,
            "total_steps": 0,
            "seconds": None,
            "finished_at": None,
            "error": None,
        }
        try:
            record = json.loads(
                (self.cache_dir / MAKO_FG_SHADER_RECORD).read_text(encoding="utf-8")
            )
        except (OSError, ValueError):
            return status
        if not isinstance(record, dict) or record.get("schema") != MAKO_FG_SHADER_RECORD_SCHEMA:
            return status
        state = record.get("state")
        completed = _count(record.get("completed_steps"))
        total = _count(record.get("total_steps"))
        if completed is None or total is None or completed > total:
            return status
        if state == "preparing":
            if not self._preparation_running():
                return status
        elif state not in FINISHED_STATES:
            return status
        seconds = record.get("seconds")
        finished_at = record.get("finished_at")
        error = record.get("error")
        status.update(
            state=state,
            completed_steps=completed,
            total_steps=total,
            seconds=float(seconds) if type(seconds) in (int, float) else None,
            finished_at=finished_at if type(finished_at) is int else None,
            error=error if isinstance(error, str) else None,
        )
        return status

    async def start_preparation(self, *, after_install: bool = False) -> MakoFgShaderPreparationResponse:
        """Prepare the shaders in the background when needed.

        Startup reuses a matching record. After installation the new CLI
        waits for any previous writer and prepares its own shaders even for
        a same-version replacement. It can outlive the Decky backend.
        """
        if not after_install and self._preparation is not None and self._preparation.returncode is None:
            return {"success": True, "error": None}
        cli = self._selected_renderer_bin_dir() / CLI_FILENAME
        arguments = (*PREPARE_ARGUMENTS, "--force") if after_install else PREPARE_ARGUMENTS
        try:
            if not cli.is_file() or self.user_home.stat().st_uid != os.geteuid():
                return {"success": False, "error": "MAKO Renderer is not installed"}
            self._preparation = await asyncio.create_subprocess_exec(
                str(cli), PREPARE_COMMAND, *arguments,
                # Only HOME, as a game Steam starts has, so both resolve the
                # same shared cache.
                env={"PATH": "/usr/bin:/bin", "HOME": str(self.user_home)},
                stdin=asyncio.subprocess.DEVNULL,
                stdout=asyncio.subprocess.DEVNULL,
                stderr=asyncio.subprocess.PIPE,
                start_new_session=True,
            )
        except OSError as error:
            self.log.warning("MAKO Decky: could not start MAKO FG shader preparation: %s", error)
            return {"success": False, "error": str(error)}
        self._report = asyncio.create_task(self._report_preparation(self._preparation))
        return {"success": True, "error": None}

    async def _report_preparation(self, process: asyncio.subprocess.Process) -> None:
        _, stderr = await process.communicate()
        outcome = [
            line.strip() for line in stderr.decode("utf-8", errors="replace").splitlines()
            if "prepare-mako-fg operation=" in line
        ]
        summary = outcome[-1] if outcome else "no report"
        if process.returncode == 0:
            self.log.info("MAKO Decky: MAKO FG shader preparation finished: %s", summary)
        else:
            self.log.warning(
                "MAKO Decky: MAKO FG shader preparation exited with status %s: %s",
                process.returncode, summary,
            )

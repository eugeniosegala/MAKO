"""Static agreement on the shared MAKO FG shader cache record.

`mako-cli prepare-mako-fg` writes ``prepared.json``. MAKO Decky and the Qt app
read it independently, and MAKO Decky, the Qt app and the native installer
start the command. None imports another, so this test compares their sources.
"""

from pathlib import Path
import re
import sys
import unittest
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.modules.setdefault("decky", SimpleNamespace(logger=None))

from py_modules.mako_plugin import constants  # noqa: E402
from py_modules.mako_plugin import mako_fg_shaders  # noqa: E402
from py_modules.mako_plugin.types import MakoFgShaderState  # noqa: E402
from typing import get_args  # noqa: E402

REPOSITORY = Path(__file__).resolve().parents[2]
CLI = REPOSITORY / "engine/mako-cli/src"
RECORD = (CLI / "tools/prepare_record.hpp").read_text(encoding="utf-8")
WRITER = (CLI / "tools/prepare_mako_fg.cpp").read_text(encoding="utf-8")
CLI_MAIN = (CLI / "main.cpp").read_text(encoding="utf-8")
PATHS = (REPOSITORY / "engine/mako-common/src/helpers/paths.cpp").read_text(encoding="utf-8")
HOST = (REPOSITORY / "engine/mako-backend/src/mako_fg.cpp").read_text(encoding="utf-8")
QT_READER = (REPOSITORY / "engine/mako-ui/src/mako_fg_shaders.cpp").read_text(encoding="utf-8")
QT_UI = (REPOSITORY / "engine/mako-ui/rsc/UI.qml").read_text(encoding="utf-8")
INSTALLER = (REPOSITORY / "engine/scripts/mako-installer").read_text(encoding="utf-8")


class MakoFgShaderRecordContractTests(unittest.TestCase):
    def test_every_reader_uses_the_writers_files_and_schema(self):
        schema = int(re.search(r"recordSchema = (\d+);", RECORD).group(1))
        record = re.search(r'recordFile = "([^"]+)";', RECORD).group(1)
        lock = re.search(r'lockFile = "([^"]+)";', RECORD).group(1)
        self.assertEqual(
            (constants.MAKO_FG_SHADER_RECORD_SCHEMA, constants.MAKO_FG_SHADER_RECORD,
             constants.MAKO_FG_SHADER_LOCK),
            (schema, record, lock),
        )
        self.assertIn(f"recordSchema = {schema};", QT_READER)
        self.assertIn(f'recordFile = "{record}";', QT_READER)
        self.assertIn(f'lockFile = "{lock}";', QT_READER)

    def test_every_reader_uses_the_cache_the_program_uses(self):
        # The program and the writer resolve the folder with the same helper.
        self.assertIn("ls::makoFgShaderCachePath()", HOST)
        self.assertIn("ls::makoFgShaderCachePath()", WRITER)
        self.assertIn("ls::makoFgShaderCachePath()", QT_READER)
        self.assertIn('std::filesystem::path(home) / ".cache"', PATHS)
        self.assertIn('base / "mako-render" / "mako-fg"', PATHS)
        # MAKO Decky starts the command with HOME only, like a game Steam starts.
        self.assertEqual(constants.MAKO_FG_SHADER_CACHE_DIR, ".cache/mako-render/mako-fg")

    def test_readers_know_every_state_the_writer_saves(self):
        written = set(re.findall(r'state = "([a-z-]+)"', WRITER))
        written |= set(re.findall(r'record\.state = failure \? "([a-z-]+)" : "([a-z-]+)"', WRITER)[0])
        self.assertEqual(written, {"preparing", "ready", "failed", "unavailable"})
        self.assertEqual(
            set(mako_fg_shaders.FINISHED_STATES) | {"preparing"}, written,
        )
        # Readers add only the state for a missing or interrupted preparation.
        self.assertEqual(set(get_args(MakoFgShaderState)), written | {"not-prepared"})
        for state in written:
            self.assertIn(f'"{state}"', QT_READER + QT_UI)

    def test_readers_use_the_written_member_names(self):
        written = set(re.findall(r'\\"([a-z_]+)\\": ', RECORD))
        self.assertEqual(written, {
            "schema", "state", "identity", "completed_steps", "total_steps",
            "started_at", "finished_at", "seconds", "error",
        })
        reader = Path(mako_fg_shaders.__file__).read_text(encoding="utf-8")
        for member in ("schema", "state", "completed_steps", "total_steps",
                       "finished_at", "seconds", "error"):
            self.assertIn(f'"{member}"', reader)
        for member in ("schema", "state", "completed_steps", "total_steps", "error"):
            self.assertIn(f'QStringLiteral("{member}")', QT_READER)

    def test_every_starter_runs_the_command_unattended(self):
        self.assertIn('command == "prepare-mako-fg"', CLI_MAIN)
        self.assertIn('{ "background", no_argument', CLI_MAIN)
        self.assertEqual(
            (mako_fg_shaders.PREPARE_COMMAND, mako_fg_shaders.PREPARE_ARGUMENTS),
            ("prepare-mako-fg", ("--background",)),
        )
        self.assertIn(
            '{QStringLiteral("prepare-mako-fg"), QStringLiteral("--background")}', QT_READER,
        )
        self.assertIn('bin/mako-cli" prepare-mako-fg --background --force', INSTALLER)
        self.assertRegex(CLI_MAIN, r'\{ "force",\s+no_argument')


if __name__ == "__main__":
    unittest.main()

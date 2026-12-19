"""Keep `mako-cli inspect-dll` aligned with MAKO Decky's and the Qt app's readers.

The CLI, MAKO Decky and the configuration app are deployed independently and
never import each other, so this static contract reads their sources. Renaming
a JSON field, option or lane in one owner fails here instead of silently turning
every model check into "unknown" or every shader fingerprint into "untested".
"""

import ast
from pathlib import Path
import re
import unittest

from shared_config import (
    LEGACY_LSFG_MODEL_NAMES,
    LSFG_MODEL_VALUES,
    SCALING_METHOD_LS1,
    SCALING_METHOD_LS1_PERFORMANCE,
)


REPOSITORY_ROOT = Path(__file__).resolve().parents[2]
CLI_REPORT = REPOSITORY_ROOT / "engine/mako-cli/src/tools/inspect_dll.cpp"
CLI_OPTIONS = REPOSITORY_ROOT / "engine/mako-cli/src/main.cpp"
DECKY_READER = REPOSITORY_ROOT / "plugin/py_modules/mako_plugin/dll_detection.py"
QT_READER = REPOSITORY_ROOT / "engine/mako-ui/src/model_inspection.cpp"
LANE_GENERATOR = REPOSITORY_ROOT / "engine/scripts/generate-lossless-tested-models.py"
LANE_NAMES = REPOSITORY_ROOT / "engine/mako-backend/src/extraction/model_fingerprint.cpp"
RENDERER_CONFIG = REPOSITORY_ROOT / "engine/mako-common/include/mako-common/configuration/config.hpp"
DECKY_BRANCH_TIP = REPOSITORY_ROOT / "plugin/src/components/ModelWarning.tsx"


def _source(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def _between(source: str, start: str, end: str) -> str:
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


class ModelInspectionContractTests(unittest.TestCase):
    def test_readers_use_the_fields_the_cli_writes(self):
        report = _between(
            _source(CLI_REPORT), "int report(", "return status.compatible ? 0 : 1;"
        )
        written = set(re.findall(r'\\"([a-z_]+)\\":', report))
        self.assertEqual(
            written, {"schema_version", "compatible", "tested", "branch_advice"}
        )
        self.assertIn('\\"schema_version\\":1,', report)

        decky = _source(DECKY_READER)
        decky_reads = set(re.findall(r'result(?:\.get\(|\[)"([a-z_]+)"', decky))
        qt = _source(QT_READER)
        qt_reads = set(
            re.findall(r'result\.value\(QStringLiteral\("([a-z_]+)"\)\)', qt)
        )
        self.assertEqual(decky_reads, written)
        self.assertEqual(qt_reads, written)
        # Both readers accept only schema 1 and the exit status that matches it.
        self.assertIn('result["schema_version"] != 1', decky)
        self.assertIn('completed.returncode != (0 if result["compatible"] else 1)', decky)
        self.assertIn("schema.toDouble() == 1", qt)
        self.assertIn("code == (compatible.toBool() ? 0 : 1)", qt)

    def test_recommended_branch_fits_both_readers(self):
        cli = _source(CLI_REPORT)
        branches = dict(re.findall(
            r'constexpr std::string_view (\w+Branch)\s*=\s*"([^"]+)"', cli
        ))
        self.assertIn("recommendedBranch", branches)
        self.assertIn("defaultBranch", branches)
        decky = re.search(
            r'_BRANCH_NAME = re\.compile\(r"([^"]+)"\)', _source(DECKY_READER)
        )
        qt = re.search(
            r'branchName\(QStringLiteral\("([^"]+)"\)\)', _source(QT_READER)
        )
        self.assertIsNotNone(decky)
        self.assertIsNotNone(qt)
        for name, branch in branches.items():
            with self.subTest(branch=name):
                self.assertIsNotNone(re.fullmatch(decky.group(1), branch))
                self.assertIsNotNone(re.search(qt.group(1), branch))
        # MAKO Decky words the tip for Lossless Scaling's default branch
        # without naming it.
        self.assertIn(
            f'const DEFAULT_BRANCH = "{branches["defaultBranch"]}";',
            _source(DECKY_BRANCH_TIP),
        )

    def test_reader_options_are_inspect_dll_options(self):
        parser = _between(
            _source(CLI_OPTIONS), "void on_inspect_dll(", "std::exit(inspect_dll::run(opts));"
        )
        accepted = {
            f"--{name}"
            for name in re.findall(r'\{\s*"([a-z0-9-]+)",\s*\w+_argument', parser)
        }
        self.assertEqual(
            accepted,
            {"--dll", "--ls1", "--sharpness", "--lsfg", "--no-fp16", "--lsfg-model"},
        )
        decky_reader = _between(
            _source(DECKY_READER), "def check_scaling_model(", "def check_lossless_scaling_dll("
        )
        decky_options = set(re.findall(r'"(--[a-z0-9-]+)"', decky_reader))
        qt_options = set(
            re.findall(r'QStringLiteral\("(--[a-z0-9-]+)"\)', _source(QT_READER))
        )
        self.assertEqual(decky_options, accepted)
        self.assertEqual(qt_options, accepted)
        self.assertIn('"inspect-dll", "--dll"', decky_reader)
        self.assertIn('arguments.prepend(QStringLiteral("inspect-dll"));', _source(QT_READER))
        # Both apps pass their saved LS1 scaling method to --ls1 unchanged.
        ls1_values = set(
            re.findall(r'std::string_view\(optarg\) == "([a-z0-9-]+)"', parser)
        )
        self.assertEqual(
            ls1_values, {SCALING_METHOD_LS1, SCALING_METHOD_LS1_PERFORMANCE}
        )
        # --lsfg-model accepts the saved lsfg_model values the Renderer parses.
        self.assertIn("ls::lsfgModelFromName(optarg)", parser)
        lsfg_models = re.findall(
            r'if \(name == "([a-z0-9.-]+)"\) return LsfgModel::',
            _source(RENDERER_CONFIG),
        )
        self.assertEqual(
            tuple(lsfg_models), LSFG_MODEL_VALUES + tuple(LEGACY_LSFG_MODEL_NAMES)
        )

    def test_fingerprint_lanes_match_the_backend(self):
        tree = ast.parse(_source(LANE_GENERATOR))
        lanes = next(
            ast.literal_eval(node.value)
            for node in tree.body
            if isinstance(node, ast.Assign)
            and any(
                isinstance(target, ast.Name) and target.id == "LANES"
                for target in node.targets
            )
        )
        backend = set(re.findall(r'"((?:lsfg(?:-4\.0)?|ls1)-[a-z0-9-]+)"', _source(LANE_NAMES)))
        self.assertEqual(len(lanes), len(set(lanes)))
        self.assertEqual(set(lanes), backend)


if __name__ == "__main__":
    unittest.main()

#!/usr/bin/env python3
"""Generate the Renderer's list of tested Lossless Scaling shader fingerprints.

The record names each Lossless Scaling build MAKO has qualified and the
SHA-256 fingerprints of the shaders it consumes from that build. It never
contains shader bytes. Structural checks still decide whether a model can
load; a fingerprint missing from this list only adds an "untested" warning.
"""

import argparse
import json
from pathlib import Path
import re
import sys
from typing import TypedDict


ENGINE_ROOT = Path(__file__).resolve().parents[1]
REPOSITORY_ROOT = ENGINE_ROOT.parent
SOURCE = ENGINE_ROOT / "mako-backend/lossless-tested-models.json"
OUTPUT = ENGINE_ROOT / (
    "mako-backend/src/extraction/lossless_tested_models_generated.hpp"
)
COMMAND = "python3 engine/scripts/generate-lossless-tested-models.py"

# Keep in step with the lane names in model_fingerprint.cpp.
LANES = (
    "lsfg-spirv-fp32",
    "lsfg-spirv-fp16",
    "lsfg-dxbc",
    "lsfg-4.0-dxbc",
    "ls1-quality",
    "ls1-performance",
)
BUILD_KEYS = {
    "product_version", "steam_branch", "steam_build", "dll_sha256",
    "recorded", "evidence", "fingerprints",
}
SHA256 = re.compile(r"[0-9a-f]{64}")


class TestedBuild(TypedDict):
    product_version: str
    steam_branch: str
    steam_build: str
    dll_sha256: str
    recorded: str
    evidence: str
    fingerprints: dict[str, str]


def load_record(path: Path = SOURCE) -> list[TestedBuild]:
    """Validate the record before generating code from it."""
    document = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(document, dict) or set(document) != {"schema_version", "builds"}:
        raise ValueError("The record needs exactly schema_version and builds")
    if document["schema_version"] != 1:
        raise ValueError("Unsupported schema_version")
    builds = document["builds"]
    if not isinstance(builds, list):
        raise ValueError("builds must be a list")
    result: list[TestedBuild] = []
    identities: set[tuple[str, str]] = set()
    for build in builds:
        if not isinstance(build, dict) or set(build) != BUILD_KEYS:
            raise ValueError("Each build needs exactly: " + ", ".join(sorted(BUILD_KEYS)))
        for key in BUILD_KEYS - {"fingerprints"}:
            if not isinstance(build[key], str) or not build[key].strip():
                raise ValueError(f"Each build needs a nonempty {key}")
        if not re.fullmatch(r"[A-Za-z0-9._-]{1,64}", build["steam_branch"]):
            raise ValueError(f"Invalid Steam branch: {build['steam_branch']!r}")
        if not re.fullmatch(r"[0-9]{1,12}", build["steam_build"]):
            raise ValueError(f"Invalid Steam build: {build['steam_build']!r}")
        if not SHA256.fullmatch(build["dll_sha256"]):
            raise ValueError("dll_sha256 must be 64 lowercase hex digits")
        if not re.fullmatch(r"[0-9]{4}-[0-9]{2}-[0-9]{2}", build["recorded"]):
            raise ValueError("recorded must be YYYY-MM-DD")
        identity = (build["steam_branch"], build["steam_build"])
        if identity in identities:
            raise ValueError(f"Duplicate build: {identity[0]} {identity[1]}")
        identities.add(identity)
        fingerprints = build["fingerprints"]
        if not isinstance(fingerprints, dict) or not fingerprints:
            raise ValueError("Each build needs at least one fingerprint")
        for lane, digest in fingerprints.items():
            if lane not in LANES:
                raise ValueError(f"Unknown lane: {lane!r}")
            if not isinstance(digest, str) or not SHA256.fullmatch(digest):
                raise ValueError(f"{lane} needs 64 lowercase hex digits")
        result.append(TestedBuild(**build))
    return result


def generated_header(builds: list[TestedBuild]) -> str:
    pairs = sorted({
        (lane, digest)
        for build in builds
        for lane, digest in build["fingerprints"].items()
    }, key=lambda pair: (LANES.index(pair[0]), pair[1]))
    source = SOURCE.relative_to(REPOSITORY_ROOT)
    lines = [
        "/* SPDX-License-Identifier: GPL-3.0-or-later */",
        f"// Generated from {source}; do not edit.",
        f"// Regenerate: {COMMAND}",
        "#pragma once",
        "",
        "#include <array>",
        "#include <string_view>",
        "",
        "namespace mako::backend::detail {",
        "    struct TestedLosslessModel {",
        "        std::string_view lane;",
        "        std::string_view sha256;",
        "    };",
        "",
        f"    inline constexpr std::array<TestedLosslessModel, {len(pairs)}> "
        "testedLosslessModels{" + ("{" if pairs else "};"),
        *(f"        {{{json.dumps(lane)}, {json.dumps(digest)}}},"
          for lane, digest in pairs),
        *(["    }};"] if pairs else []),
        "}",
        "",
    ]
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Check without writing")
    args = parser.parse_args()
    try:
        content = generated_header(load_record())
        current = OUTPUT.read_text(encoding="utf-8") if OUTPUT.is_file() else None
        if current != content:
            if args.check:
                print("Tested Lossless Scaling fingerprints are stale: "
                      f"{OUTPUT.relative_to(REPOSITORY_ROOT)}", file=sys.stderr)
                print(f"Run: {COMMAND}", file=sys.stderr)
                return 1
            OUTPUT.write_text(content, encoding="utf-8")
    except (OSError, ValueError, TypeError) as error:
        print(f"Tested Lossless Scaling fingerprints: {error}", file=sys.stderr)
        return 1
    print("Tested Lossless Scaling fingerprints are current.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

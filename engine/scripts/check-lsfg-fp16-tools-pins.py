#!/usr/bin/env python3
"""Check that the Flatpak manifests use prepare-lsfg-fp16-tools.sh's pins.

prepare-lsfg-fp16-tools.sh owns the SPIRV-Tools and SPIRV-Headers commits and
archive digests; the offline Flatpak build repeats them as archive sources.
"""
import pathlib
import re
import sys

engine = pathlib.Path(__file__).resolve().parents[1]
script = (engine / "scripts/prepare-lsfg-fp16-tools.sh").read_text()
pins = dict(re.findall(r"^(tools_commit|headers_commit|tools_sha|headers_sha)=([0-9a-f]+)$", script, re.M))
expected = [
    (f"SPIRV-Tools/tar.gz/{pins['tools_commit']}", pins["tools_sha"]),
    (f"SPIRV-Headers/tar.gz/{pins['headers_commit']}", pins["headers_sha"]),
]
manifests = sorted((engine / "dist/flatpak/mako-render").glob("org.freedesktop.Platform.VulkanLayer.makorender*.yml*"))
problems = []
for manifest in manifests:
    text = manifest.read_text()
    for url, sha in expected:
        if text.count(url) != 2 or text.count(f"sha256: {sha}") != 2:
            problems.append(f"{manifest.name}: expected both modules to pin {url} with {sha}")
    if text.count(f"FORCED_BUILD_VERSION_DESCRIPTION: {pins['tools_commit']}") != 2:
        problems.append(f"{manifest.name}: optimizer version description does not match the pin")
if not manifests or problems:
    print("\n".join(problems or ["no Flatpak manifests found"]), file=sys.stderr)
    sys.exit(1)
print(f"LSFG FP16 optimizer pins agree in {len(manifests)} Flatpak manifests.")

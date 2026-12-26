"""Import-safe paths for the installed MAKO Decky package."""

import json
from pathlib import Path


# This module must remain independent from shared_config: package import uses
# it to expose the plugin root before any generated/shared contract is loaded.
PLUGIN_ROOT = Path(__file__).parent.parent.parent


def packaged_host_architectures(plugin_root: Path | None = None) -> list[str]:
    """Return the native host ISAs declared by the installed plugin package."""
    root = PLUGIN_ROOT if plugin_root is None else plugin_root
    try:
        manifest = json.loads((root / "package.json").read_text(encoding="utf-8"))
        binary = manifest.get("bundled_renderer")
        if not isinstance(binary, dict):
            binaries = manifest.get("remote_binary")
            binary = binaries[0] if isinstance(binaries, list) and binaries else {}
        architectures = binary.get("host_architectures", ["x86_64"])
        if (
            isinstance(architectures, list)
            and architectures
            and all(architecture in {"x86_64", "aarch64"} for architecture in architectures)
        ):
            return list(architectures)
    except (OSError, json.JSONDecodeError, TypeError, ValueError, IndexError, KeyError):
        pass
    return ["x86_64"]

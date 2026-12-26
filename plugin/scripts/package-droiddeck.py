#!/usr/bin/env python3
"""Assemble a self-contained DroidDeck/AArch64 MAKO Decky ZIP."""

from __future__ import annotations

import hashlib
import json
import shutil
import tarfile
import tempfile
import zipfile
from pathlib import Path


PLUGIN_ROOT = Path(__file__).resolve().parent.parent
REPO_ROOT = PLUGIN_ROOT.parent
PACKAGE_NAME = "Mako"
VERSION = (REPO_ROOT / "engine" / "VERSION").read_text(encoding="utf-8").strip()
ARCHIVE_NAME = f"MAKO-Renderer-v{VERSION}-linux.tar.xz"
LOCAL_VERSION = f"{VERSION}-local.droiddeck-aarch64"


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def payload_checksum(archive_path: Path) -> str:
    with tarfile.open(archive_path, "r:xz") as archive:
        member = next(
            (
                entry
                for entry in archive.getmembers()
                if entry.name.removeprefix("./") == "MAKO-Renderer-install-manifest.txt"
                and entry.isfile()
            ),
            None,
        )
        if member is None:
            raise SystemExit("Renderer archive is missing MAKO-Renderer-install-manifest.txt")
        source = archive.extractfile(member)
        if source is None:
            raise SystemExit("Renderer payload manifest could not be read")
        with source:
            return hashlib.sha256(source.read()).hexdigest()


def copy_tree(source: Path, destination: Path) -> None:
    if destination.exists():
        shutil.rmtree(destination)
    shutil.copytree(
        source,
        destination,
        ignore=shutil.ignore_patterns("__pycache__", "*.pyc", "*.pyo"),
    )


def main() -> None:
    archive = REPO_ROOT / "engine" / "out" / ARCHIVE_NAME
    frontend = PLUGIN_ROOT / "dist" / "index.js"
    source_map = PLUGIN_ROOT / "dist" / "index.js.map"
    if not archive.is_file():
        raise SystemExit(f"Missing AArch64 Renderer archive: {archive}")
    if not frontend.is_file() or not source_map.is_file():
        raise SystemExit("Build the Decky frontend before packaging")

    output = PLUGIN_ROOT / "out" / "MAKO-Decky-droiddeck-aarch64.zip"
    output.parent.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="mako-droiddeck-") as temporary:
        package_dir = Path(temporary) / PACKAGE_NAME
        package_dir.mkdir()
        (package_dir / "bin").mkdir()
        shutil.copy2(archive, package_dir / "bin" / ARCHIVE_NAME)
        shutil.copy2(
            REPO_ROOT / "scripts" / "mako-diagnostics",
            package_dir / "bin" / "mako-diagnostics",
        )
        management_dir = package_dir / "bin" / "renderer-management"
        (management_dir / "bin").mkdir(parents=True)
        (management_dir / "share" / "applications").mkdir(parents=True)
        (management_dir / "share" / "mako-render" / "mako_remote_play").mkdir(parents=True)
        shutil.copy2(
            REPO_ROOT / "engine" / "scripts" / "mako-installer",
            management_dir / "bin" / "mako-installer",
        )
        shutil.copy2(
            REPO_ROOT / "engine" / "scripts" / "mako-remote-play",
            management_dir / "bin" / "mako-remote-play",
        )
        shutil.copy2(
            REPO_ROOT / "engine" / "mako-ui" / "rsc" / "io.github.eugeniosegala.mako.uninstaller.desktop",
            management_dir / "share" / "applications" / "io.github.eugeniosegala.mako.uninstaller.desktop",
        )
        for management_module in (
            "__init__.py",
            "remote_play_core.py",
            "remote_play_launch.py",
            "managed_files.py",
        ):
            shutil.copy2(
                REPO_ROOT / "engine" / "scripts" / "mako_remote_play" / management_module,
                management_dir / "share" / "mako-render" / "mako_remote_play" / management_module,
            )

        for name in (
            "plugin.json",
            "main.py",
            "README.md",
            "shared_config.py",
            "shared_flatpak_runtimes.py",
        ):
            shutil.copy2(PLUGIN_ROOT / name, package_dir / name)
        for name in ("LICENSE.md", "THIRD_PARTY_NOTICES.md", "ASSET_PROVENANCE.md"):
            shutil.copy2(REPO_ROOT / name, package_dir / name)
        shutil.copy2(PLUGIN_ROOT / "docs" / "DROIDDECK.md", package_dir / "DROIDDECK.md")

        copy_tree(PLUGIN_ROOT / "dist", package_dir / "dist")
        copy_tree(PLUGIN_ROOT / "py_modules", package_dir / "py_modules")
        flavor = PLUGIN_ROOT / "defaults" / "build_flavor.dev.py"
        if flavor.is_file():
            shutil.copy2(flavor, package_dir / "py_modules" / "mako_plugin" / "build_flavor.py")

        licenses = package_dir / "third_party_licenses"
        licenses.mkdir()
        license_sources = {
            PLUGIN_ROOT / "node_modules" / "@decky" / "api" / "LICENSE":
                licenses / "@decky-api-LGPL-2.1.txt",
            PLUGIN_ROOT / "node_modules" / "react-icons" / "LICENSE":
                licenses / "react-icons-LICENSE.txt",
            PLUGIN_ROOT / "node_modules" / "tslib" / "LICENSE.txt":
                licenses / "tslib-0BSD.txt",
        }
        for source, destination in license_sources.items():
            if not source.is_file():
                raise SystemExit(f"Missing production dependency license: {source}")
            shutil.copy2(source, destination)

        manifest = json.loads((PLUGIN_ROOT / "package.json").read_text(encoding="utf-8"))
        manifest["version"] = LOCAL_VERSION
        manifest["bundled_renderer"] = {
            "name": ARCHIVE_NAME,
            "version": LOCAL_VERSION,
            "lineage_version": VERSION,
            "source_repository": "https://github.com/eugeniosegala/MAKO",
            "release_tag": "local-droiddeck-aarch64",
            "sha256hash": sha256(archive),
            "payload_sha256hash": payload_checksum(archive),
            "architectures": ["64"],
            "host_architectures": ["aarch64"],
        }
        manifest.pop("remote_binary", None)
        manifest.pop("remote_binary_bundling", None)
        (package_dir / "package.json").write_text(
            json.dumps(manifest, indent=2) + "\n",
            encoding="utf-8",
        )

        if output.exists():
            output.unlink()
        with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as bundle:
            for path in sorted(package_dir.rglob("*")):
                if path.is_file():
                    bundle.write(path, path.relative_to(package_dir.parent).as_posix())

    print(f"Created {output}")
    print(f"SHA-256 {sha256(output)}")


if __name__ == "__main__":
    main()

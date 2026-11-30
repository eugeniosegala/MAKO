"""Discover game processes without inspecting unrelated applications."""

from pathlib import Path
import os
import re
from typing import Dict, Iterable, Optional

from .constants import (
    MAKO_FG_HOST_FILENAME,
    SCRIPT_NAME,
    STEAM_APP_ID_ENV_KEYS,
    UMU_STEAM_GAME_ID_ENV,
)
from .launcher_exclusions_generated import EXCLUDED_WINDOWS_LAUNCHERS

_HELPER_PROCESS_NAMES = {
    "audio.crutility",
    "bash",
    "bwrap",
    "comet",
    "conhost.exe",
    "crbrowsermain",
    "crgpumain",
    "crrenderermain",
    "explorer.exe",
    "flatpak",
    "gamemoderun",
    "gameoverlayui",
    "gamescope",
    "heroic-run",
    # MAKO FG's host inherits the game's environment but is never the game.
    MAKO_FG_HOST_FILENAME,
    Path(SCRIPT_NAME).name,
    "network.crutili",
    "ntoskrnl.exe",
    "plugplay.exe",
    "pressure-vessel-wrap",
    "proton",
    "pv-adverb",
    "pv-bwrap",
    "reaper",
    "rpcss.exe",
    "services.exe",
    "sh",
    "srt-bwrap",
    "steam",
    "steam.exe",
    "steam-runtime-launch-client",
    "steamwebhelper",
    "storage.crutili",
    "svchost.exe",
    "tabtip.exe",
    "video_capture.c",
    "winedevice.exe",
    "wine",
    "wine64",
    "wineboot.exe",
    "winemenubuilder.exe",
    "wine-preloader",
    "wine64-preloader",
    "wineserver",
    "xalia.exe",
    "xdg-dbus-proxy",
} | EXCLUDED_WINDOWS_LAUNCHERS | {
    name[:15] for name in EXCLUDED_WINDOWS_LAUNCHERS
}

_WINDOWS_EXECUTABLE = re.compile(r"([^/\\\s\x00]+\.exe)(?:\x00|\s|$)", re.IGNORECASE)
_PYTHON_HELPER = re.compile(r"python(?:\d+(?:\.\d+)*)?", re.IGNORECASE)
_KERNEL_PROCESS_NAME_LENGTH = 15


def _read_environment(path: Path) -> Dict[str, str]:
    values: Dict[str, str] = {}
    for item in path.read_bytes().split(b"\0"):
        if b"=" not in item:
            continue
        raw_key, raw_value = item.split(b"=", 1)
        key = raw_key.decode("utf-8", errors="ignore")
        values[key] = raw_value.decode("utf-8", errors="ignore")
    return values


def _clean_candidate(value: str) -> Optional[str]:
    candidate = value.strip().strip('"\'').replace("\\", "/").rsplit("/", 1)[-1]
    lowered = candidate.lower()
    if (
        not candidate
        or lowered in _HELPER_PROCESS_NAMES
        or _PYTHON_HELPER.fullmatch(lowered)
    ):
        return None
    if lowered.startswith(("pressure-vessel", "steam-runtime-")):
        return None
    if candidate.startswith(".") or lowered.endswith((".so", ".dll")):
        return None
    return candidate


def _mapped_file_name(line: str) -> str:
    """The file name of a /proc maps entry, spaces included, as the Renderer reads it."""
    path_start = line.find("/")
    path = line[path_start:] if path_start >= 0 else line.rsplit(" ", 1)[-1]
    return re.split(r"[/\\]", path)[-1]


def is_matchable_process_name(value: str) -> bool:
    """Return whether a process identity is specific enough for a profile."""
    return _clean_candidate(str(value)) is not None


def _candidate_names(process_dir: Path) -> Iterable[str]:
    try:
        executable = os.readlink(process_dir / "exe")
    except OSError:
        executable = ""

    try:
        mapped_content = (process_dir / "maps").read_text(
            encoding="utf-8", errors="ignore"
        )
    except OSError:
        mapped_content = ""

    identity = executable
    windows_executable = None
    if "wine" in executable or "proton" in executable:
        for line in mapped_content.splitlines():
            if not line.lower().endswith(".exe"):
                continue
            mapped_executable = _WINDOWS_EXECUTABLE.search(line)
            if mapped_executable:
                identity = mapped_executable.group(1)
                # The alias pattern stops at spaces; Wine names the process
                # after the whole file name.
                windows_executable = _mapped_file_name(line)
                break
    # Match the Renderer's executable authority before considering mutable
    # thread names or a future game's executable in launcher arguments.
    if identity.replace("\\", "/").rsplit("/", 1)[-1].lower() in EXCLUDED_WINDOWS_LAUNCHERS:
        return

    candidate = _clean_candidate(executable)
    if candidate:
        yield candidate

    try:
        candidate = _clean_candidate(
            (process_dir / "comm").read_text(encoding="utf-8", errors="ignore")
        )
        # Wine names the process after its executable, cut to the kernel's
        # 15 characters. A game can rename its main thread, and with it the
        # process, to a name other games share ("Main"); the Renderer ignores
        # such names, so capture skips them too.
        if candidate and (
            windows_executable is None
            or candidate.casefold()
            == windows_executable[:_KERNEL_PROCESS_NAME_LENGTH].casefold()
        ):
            yield candidate
    except OSError:
        pass

    # Proton's Linux process is normally a Wine loader. Its mapped Windows
    # executable and command line contain the identity used by the renderer's
    # own active_in matcher.
    try:
        command_line = (process_dir / "cmdline").read_bytes().decode(
            "utf-8", errors="ignore"
        ).replace("\0", " ")
    except OSError:
        command_line = ""
    for content in (command_line, mapped_content):
        for match in _WINDOWS_EXECUTABLE.finditer(content):
            candidate = _clean_candidate(match.group(1))
            if candidate:
                yield candidate


def _steam_app_identity(app_id: str) -> Optional[tuple[str, str]]:
    """Return a Steam AppID and the game ID UMU preserves for it."""
    normalized_app_id = str(app_id).strip()
    if not re.fullmatch(r"[0-9]{1,10}", normalized_app_id):
        return None
    numeric_app_id = int(normalized_app_id)
    if not 0 < numeric_app_id <= 0xFFFFFFFF:
        return None

    # UMU replaces the usual Steam IDs with its compatibility identity, but
    # preserves the original SteamGameId. A shortcut stores its unsigned AppID
    # in the upper 32 bits and the shortcut type in the low word. Compare the
    # complete value so another game or a different GameID type cannot match.
    preserved_game_id = str(
        (numeric_app_id << 32) | 0x02000000
        if numeric_app_id & 0x80000000 else numeric_app_id
    )
    return normalized_app_id, preserved_game_id


def _carries_steam_app(process_dir: Path, identity: tuple[str, str]) -> bool:
    try:
        environment = _read_environment(process_dir / "environ")
    except (OSError, ValueError):
        return False
    app_id, preserved_game_id = identity
    return app_id in {
        environment.get(key, "").strip() for key in STEAM_APP_ID_ENV_KEYS
    } or environment.get(UMU_STEAM_GAME_ID_ENV, "").strip() == preserved_game_id


def process_belongs_to_steam_app(
    process_id: int,
    app_id: str,
    proc_root: Path = Path("/proc"),
) -> bool:
    """Return whether one host process carries a Steam application's identity."""
    identity = _steam_app_identity(app_id)
    return (
        identity is not None
        and process_id > 0
        and _carries_steam_app(proc_root / str(process_id), identity)
    )


def detect_processes_for_steam_app(
    app_id: str,
    proc_root: Path = Path("/proc"),
) -> list[str]:
    """Return executable names belonging to one running Steam application.

    The environment gate is intentional: the scanner never collects process
    names from a different game, Decky, Steam, or another plugin.
    """
    identity = _steam_app_identity(app_id)
    if identity is None:
        return []

    candidates: set[str] = set()
    try:
        process_dirs = list(proc_root.iterdir())
    except OSError:
        return []

    for process_dir in process_dirs:
        if not process_dir.name.isdigit() or not process_dir.is_dir():
            continue
        if not _carries_steam_app(process_dir, identity):
            continue
        candidates.update(_candidate_names(process_dir))

    return sorted(candidates, key=str.casefold)

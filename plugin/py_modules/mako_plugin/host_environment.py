"""Native-host detection shared by Renderer and Flatpak safety boundaries."""

from dataclasses import dataclass
import platform
from pathlib import Path
from typing import Any, Optional

from .constants import ARMADA_DEVICE_ENV


DROIDDECK_MARKERS = (
    Path("/usr/local/bin/droiddeck-game-env"),
    Path("/usr/local/bin/droiddeck-fex"),
    Path("/root/.config/droiddeck"),
)


def detect_droiddeck(
        markers: Optional[tuple[Path, ...]] = None,
        android_build_prop: Optional[Path] = None,
        android_linker: Optional[Path] = None,
) -> bool:
    """Return whether this Linux session is DroidDeck on Android."""
    for marker in DROIDDECK_MARKERS if markers is None else markers:
        if marker.exists():
            return True
    build_prop = Path("/system/build.prop") if android_build_prop is None else android_build_prop
    linker = Path("/system/bin/linker64") if android_linker is None else android_linker
    return build_prop.is_file() and linker.is_file()


@dataclass(frozen=True)
class HostEnvironment:
    """Describe the plugin process and the native host beneath translation."""

    process_architecture: str
    native_architecture: str
    armada: bool
    droiddeck: bool = False

    @property
    def translated(self) -> bool:
        return self.process_architecture != self.native_architecture


def normalize_host_architecture(machine: str) -> str:
    """Return the canonical architecture spelling used by package metadata."""
    normalized = machine.strip().lower()
    if normalized in {"amd64", "x86_64"}:
        return "x86_64"
    if normalized in {"arm64", "aarch64"}:
        return "aarch64"
    return normalized or "unknown"


def _elf_host_architecture(executable: Path) -> Optional[str]:
    """Read only the ELF identity needed to identify a native host process."""
    with executable.open("rb") as host_executable:
        elf_header = host_executable.read(20)
    if elf_header[:4] != b"\x7fELF" or elf_header[5] not in (1, 2):
        return None
    byte_order = "little" if elf_header[5] == 1 else "big"
    return {
        62: "x86_64",
        183: "aarch64",
    }.get(int.from_bytes(elf_header[18:20], byte_order))


def detect_host_environment(
        logger: Optional[Any] = None,
        *,
        process_machine: Optional[str] = None,
        armada_marker: Optional[Path] = None,
        native_process: Optional[Path] = None,
) -> HostEnvironment:
    """Detect the native ISA even when Decky's Python process runs in FEX.

    Armada's root-owned device marker is the authoritative platform signal.
    PID 1's ELF identity remains a generic translated-host fallback, while an
    ordinary native process uses ``platform.machine()``.
    """
    process_architecture = normalize_host_architecture(
        process_machine if process_machine is not None else platform.machine()
    )
    marker = ARMADA_DEVICE_ENV if armada_marker is None else armada_marker
    host_process = Path("/proc/1/exe") if native_process is None else native_process

    if marker.is_file():
        if logger:
            logger.info("Detected native AArch64 Armada host through device-env")
        return HostEnvironment(
            process_architecture=process_architecture,
            native_architecture="aarch64",
            armada=True,
            droiddeck=detect_droiddeck(),
        )

    native_architecture = process_architecture
    try:
        detected = _elf_host_architecture(host_process)
        if detected:
            native_architecture = detected
            if logger and detected != process_architecture:
                logger.info(
                    "Detected native %s host through PID 1 (plugin process: %s)",
                    detected,
                    process_architecture,
                )
    except OSError as error:
        if logger:
            logger.debug("Could not inspect native host architecture: %s", error)

    return HostEnvironment(
        process_architecture=process_architecture,
        native_architecture=native_architecture,
        armada=False,
        droiddeck=detect_droiddeck(),
    )


def detect_power_source(root: Path = Path("/sys/class/power_supply")) -> str:
    """Match the independently deployed Renderer's system-supply policy."""
    def read(path: Path) -> str:
        try:
            return path.read_text(encoding="utf-8").strip()
        except OSError:
            return ""

    try:
        entries = list(root.iterdir())
    except OSError:
        return ""
    if len(entries) > 64:
        return ""
    battery = supply = incomplete = False
    for path in entries:
        if read(path / "scope") == "Device":
            continue
        kind = read(path / "type")
        if kind == "Battery":
            battery |= read(path / "present") != "0"
        elif kind in {"Mains", "USB", "USB_C", "USB_PD", "USB_DCP", "USB_CDP", "USB_ACA", "Wireless"}:
            supply = True
            online = read(path / "online")
            if online == "1":
                return "docked"
            incomplete |= online != "0"
        elif not kind:
            incomplete = True
    return "handheld" if battery and supply and not incomplete else ""

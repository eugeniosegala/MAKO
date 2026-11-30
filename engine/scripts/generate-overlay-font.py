#!/usr/bin/env python3
"""Regenerate or verify the MAKO Overlay glyph header.

The MAKO Overlay draws its text on the CPU, so the Renderer embeds a small
anti-aliased bitmap font instead of loading fonts from the game's runtime.
This script rasterizes DejaVu Sans Mono with pango-view at a few pixel sizes,
keeps 4-bit coverage inside each glyph's ink bounds, and writes
`mako-render/src/overlay_font.hpp`.

Rasterization depends on the installed font file, Pango, Cairo and FreeType,
so `--check` compares output only when the recorded font hash and Pango
version match the local tools.
"""

from __future__ import annotations

import argparse
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib


ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "mako-render/src/overlay_font.hpp"
FAMILY = "DejaVu Sans Mono"
EXPECTED_FILE = "DejaVuSansMono.ttf"
# 14, 19, 24 and 32 px serve the Large panel by display height; the smaller
# faces serve Medium and Small at about 75% and 50% of that size.
PIXEL_SIZES = (7, 10, 12, 14, 16, 19, 24, 32)
EXTRA_CODEPOINTS = (
    0x00B0,  # degree sign
    0x00B7,  # middle dot
    0x00D7,  # multiplication sign
    0x2026,  # horizontal ellipsis
    0x2192,  # rightwards arrow
    0x2191,  # upwards arrow
    0x2193,  # downwards arrow
    0x2248,  # almost equal to
    0x2264,  # less-than or equal to
)
CODEPOINTS = tuple(range(0x20, 0x7F)) + EXTRA_CODEPOINTS
LICENSE_NOTICE = """\
Glyphs are rasterized from DejaVu Sans Mono. DejaVu changes are in the public
domain. Bitstream Vera Fonts Copyright (c) 2003 by Bitstream, Inc. All Rights
Reserved. Bitstream Vera is a trademark of Bitstream, Inc. This rasterized
derivative is not named Bitstream or Vera; the complete Bitstream Vera
permission notice is in THIRD_PARTY_NOTICES.md and accompanies every package
that contains it."""


def run(command: list[str]) -> str:
    return subprocess.run(command, check=True, capture_output=True, text=True).stdout


def font_file() -> Path:
    path = Path(run(["fc-match", "--format=%{file}", FAMILY]).strip())
    if path.name != EXPECTED_FILE:
        raise SystemExit(f"fontconfig resolved {FAMILY} to {path}, not {EXPECTED_FILE}")
    return path


def pango_version() -> str:
    output = run(["pango-view", "--version"]).strip()
    match = re.search(r"(\d+\.\d+\.\d+)", output)
    if match is None:
        raise SystemExit(f"Unrecognized pango-view version: {output}")
    return match.group(1)


def read_png(path: Path) -> tuple[int, int, list[bytes]]:
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"{path} is not a PNG file")
    offset = 8
    idat = b""
    width = height = colour_type = 0
    while offset < len(data):
        (length,) = struct.unpack(">I", data[offset:offset + 4])
        kind = data[offset + 4:offset + 8]
        chunk = data[offset + 8:offset + 8 + length]
        offset += 12 + length
        if kind == b"IHDR":
            width, height, depth, colour_type, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
            if depth != 8 or interlace != 0 or colour_type not in (0, 2, 6):
                raise SystemExit(f"Unsupported PNG layout in {path}")
        elif kind == b"IDAT":
            idat += chunk
    channels = {0: 1, 2: 3, 6: 4}[colour_type]
    stride = width * channels
    raw = zlib.decompress(idat)
    rows: list[bytes] = []
    previous = bytearray(stride)
    position = 0
    for _ in range(height):
        method = raw[position]
        position += 1
        line = bytearray(raw[position:position + stride])
        position += stride
        for index in range(stride):
            left = line[index - channels] if index >= channels else 0
            up = previous[index]
            corner = previous[index - channels] if index >= channels else 0
            if method == 1:
                line[index] = (line[index] + left) & 0xFF
            elif method == 2:
                line[index] = (line[index] + up) & 0xFF
            elif method == 3:
                line[index] = (line[index] + ((left + up) >> 1)) & 0xFF
            elif method == 4:
                estimate = left + up - corner
                distances = (abs(estimate - left), abs(estimate - up), abs(estimate - corner))
                predictor = (left, up, corner)[distances.index(min(distances))]
                line[index] = (line[index] + predictor) & 0xFF
            elif method != 0:
                raise SystemExit(f"Unsupported PNG filter {method} in {path}")
        # Keep only the first channel: white text on black stores coverage.
        rows.append(bytes(line[0::channels]))
        previous = line
    return width, height, rows


def render_face(size: int, workdir: Path) -> dict[str, object]:
    # Separate glyphs with one space so overhanging ink cannot touch a
    # neighbour, then cut a window of two advances around each glyph.
    text = " " + " ".join(chr(codepoint) for codepoint in CODEPOINTS) + " "
    output = workdir / f"face-{size}.png"
    subprocess.run([
        "pango-view", "--no-display", f"--font={FAMILY} {size}px", "--pixels",
        "--antialias=gray", "--hinting=full", "--hint-metrics=on", "--margin=0",
        "--background=black", "--foreground=white", "--text", text, "--output", str(output),
    ], check=True, capture_output=True)
    width, height, rows = read_png(output)
    cells = len(text)
    if width % cells != 0:
        raise SystemExit(f"{size}px rendering is not monospaced ({width} px for {cells} cells)")
    advance = width // cells
    half = advance // 2
    glyphs = []
    for index in range(len(CODEPOINTS)):
        origin = (1 + 2 * index) * advance
        left = max(0, origin - half)
        right = min(width, origin + advance + half)
        ink = [
            (x, y, rows[y][x])
            for y in range(height)
            for x in range(left, right)
            if rows[y][x] >= 9
        ]
        if not ink:
            glyphs.append((0, 0, 0, 0, b""))
            continue
        x0 = min(x for x, _, _ in ink)
        x1 = max(x for x, _, _ in ink) + 1
        y0 = min(y for _, y, _ in ink)
        y1 = max(y for _, y, _ in ink) + 1
        nibbles = [
            min(15, (rows[y][x] * 15 + 127) // 255)
            for y in range(y0, y1)
            for x in range(x0, x1)
        ]
        if len(nibbles) % 2:
            nibbles.append(0)
        packed = bytes(nibbles[i] | (nibbles[i + 1] << 4) for i in range(0, len(nibbles), 2))
        glyphs.append((x0 - origin, y0, x1 - x0, y1 - y0, packed))
    return {"size": size, "advance": advance, "line": height, "glyphs": glyphs}


def format_bytes(data: bytes) -> str:
    rows = []
    for offset in range(0, len(data), 20):
        rows.append("        " + ", ".join(f"0x{value:02x}" for value in data[offset:offset + 20]) + ",")
    return "\n".join(rows)


def render_header(font_hash: str, pango: str, faces: list[dict[str, object]]) -> str:
    codepoints = "\n".join(
        "        " + ", ".join(f"0x{codepoint:04x}" for codepoint in CODEPOINTS[offset:offset + 12]) + ","
        for offset in range(0, len(CODEPOINTS), 12)
    )
    blocks = []
    face_entries = []
    for face in faces:
        size = face["size"]
        glyphs = face["glyphs"]
        payload = b""
        metrics = []
        for x, y, w, h, packed in glyphs:
            metrics.append(f"{{{len(payload)}, {x}, {y}, {w}, {h}}}")
            payload += packed
        metric_rows = []
        for offset in range(0, len(metrics), 6):
            metric_rows.append("        " + ", ".join(metrics[offset:offset + 6]) + ",")
        blocks.append(
            f"    inline constexpr std::array<Glyph, {len(glyphs)}> glyphs{size}{{{{\n"
            + "\n".join(metric_rows)
            + "\n    }};\n"
            + f"    inline constexpr std::array<uint8_t, {len(payload) or 1}> coverage{size}{{{{\n"
            + (format_bytes(payload) if payload else "        0x00,")
            + "\n    }};\n"
        )
        face_entries.append(
            f"        Face{{{size}, {face['advance']}, {face['line']}, "
            f"glyphs{size}.data(), coverage{size}.data()}},"
        )
    notice = "\n".join(f"// {line}" if line else "//" for line in LICENSE_NOTICE.splitlines())
    return f"""/* SPDX-License-Identifier: GPL-3.0-or-later */
// Generated by engine/scripts/generate-overlay-font.py. Do not edit.
// Source font SHA-256: {font_hash}
// Rasterizer: pango-view {pango}, gray antialiasing, full hinting.
{notice}

#pragma once

#include <array>
#include <cstdint>

namespace mako::layer::overlay_font {{

    /// Ink bounds relative to the cell origin and the first 4-bit coverage
    /// byte. Two pixels share a byte, low nibble first, row-major.
    struct Glyph {{
        uint32_t offset;
        int8_t x;
        int8_t y;
        uint8_t width;
        uint8_t height;
    }};

    struct Face {{
        uint8_t pixelSize;
        uint8_t advance;
        uint8_t lineHeight;
        const Glyph* glyphs;
        const uint8_t* coverage;
    }};

    inline constexpr std::array<char32_t, {len(CODEPOINTS)}> codepoints{{{{
{codepoints}
    }}}};

{chr(10).join(blocks)}
    /// Ascending pixel sizes. Callers choose a face for the panel size and
    /// step down while the panel does not fit.
    inline constexpr std::array<Face, {len(faces)}> faces{{{{
{chr(10).join(face_entries)}
    }}}};

}}
"""


def generate() -> str:
    path = font_file()
    font_hash = hashlib.sha256(path.read_bytes()).hexdigest()
    pango = pango_version()
    with tempfile.TemporaryDirectory(prefix="mako-overlay-font-") as directory:
        faces = [render_face(size, Path(directory)) for size in PIXEL_SIZES]
    return render_header(font_hash, pango, faces)


def recorded(header: str, label: str) -> str | None:
    match = re.search(rf"^// {re.escape(label)}: ?(\S+)", header, flags=re.MULTILINE)
    return match.group(1) if match else None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="verify the committed header with matching local tools")
    arguments = parser.parse_args()
    if not arguments.check:
        OUTPUT.write_text(generate(), encoding="utf-8")
        print(f"Wrote {OUTPUT.relative_to(ROOT.parent)}")
        return 0
    current = OUTPUT.read_text(encoding="utf-8")
    font_hash = hashlib.sha256(font_file().read_bytes()).hexdigest()
    if recorded(current, "Source font SHA-256") != font_hash:
        raise SystemExit("The installed DejaVu Sans Mono differs from the recorded source font; cannot verify.")
    if f"pango-view {pango_version()}," not in current:
        raise SystemExit("The installed pango-view differs from the recorded rasterizer; cannot verify.")
    if generate() != current:
        raise SystemExit(f"{OUTPUT.relative_to(ROOT.parent)} is stale; run engine/scripts/generate-overlay-font.py")
    print("MAKO Overlay font is current.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

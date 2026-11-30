#!/usr/bin/env python3
"""Regenerate or verify MAKO Renderer's embedded MAKO Overlay blend SPIR-V."""

from __future__ import annotations

from pathlib import Path

from embedded_spirv import EmbeddedShader, main


ROOT = Path(__file__).resolve().parent.parent
OVERLAY_BLEND = EmbeddedShader(
    shader=ROOT / "mako-render/src/shaders/overlay_blend.comp",
    output=ROOT / "mako-render/src/shaders/overlay_blend_spirv.hpp",
    manifest=ROOT / "mako-render/src/shaders/overlay_blend_spirv.hashes",
    variants=(
        ("overlayBlend8Spirv", ()),
        ("overlayBlendPacked10Spirv", ("-DMAKO_OVERLAY_BLEND_PACKED10=1",)),
        ("overlayBlendRgba16fSpirv", ("-DMAKO_OVERLAY_BLEND_RGBA16F=1",)),
    ),
    script="generate-overlay-blend-spirv.py",
    label="MAKO Overlay blend",
    temp_prefix="mako-overlay-spirv-",
)


if __name__ == "__main__":
    main(OVERLAY_BLEND)

#!/usr/bin/env python3
"""Regenerate or verify MAKO Renderer's embedded Cross12 SPIR-V."""

from __future__ import annotations

from pathlib import Path

from embedded_spirv import EmbeddedShader, main


ROOT = Path(__file__).resolve().parent.parent
CROSS12 = EmbeddedShader(
    shader=ROOT / "mako-render/src/shaders/cross12.comp",
    output=ROOT / "mako-render/src/shaders/cross12_spirv.hpp",
    manifest=ROOT / "mako-render/src/shaders/cross12_spirv.hashes",
    variants=(
        ("cross12Spirv", ("-DCROSS12_SCALE=1",)),
        ("cross12Fp16Spirv", ("-DCROSS12_SCALE=1", "-DCROSS12_FP16=1")),
        # Fused neighborhood blend into the scale pass; drops the blend store.
        ("cross12ScaleSmaaSpirv", ("-DCROSS12_SCALE_SMAA=1",)),
        ("cross12ScaleSmaaFp16Spirv", (
            "-DCROSS12_SCALE_SMAA=1", "-DCROSS12_FP16=1")),
        ("cross12EdgeSpirv", ("-DCROSS12_SMAA_EDGE=1",)),
        ("cross12WeightsSpirv", ("-DCROSS12_SMAA_WEIGHTS=1",)),
        # Subgroup ballot needs SPIR-V 1.3; the universal variants stay 1.0.
        ("cross12CompactWeightsSpirv", (
            "-DCROSS12_SMAA_WEIGHTS=1", "-DCROSS12_SMAA_COMPACT=1",
            "--target-env", "vulkan1.1")),
        # Standalone blend retained for A/B against the fused scale path.
        ("cross12BlendSpirv", ("-DCROSS12_SMAA_BLEND=1",)),
    ),
    script="generate-cross12-spirv.py",
    label="cross12",
    temp_prefix="mako-cross12-spirv-",
)


if __name__ == "__main__":
    main(CROSS12)

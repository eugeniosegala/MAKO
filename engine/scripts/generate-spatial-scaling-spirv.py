#!/usr/bin/env python3
"""Regenerate or verify MAKO Renderer's embedded spatial-scaling SPIR-V,
including the optional SMAA anti-aliasing passes before MAKO Scaler."""

from __future__ import annotations

from pathlib import Path

from embedded_spirv import EmbeddedShader, main


ROOT = Path(__file__).resolve().parent.parent
SPATIAL_SCALING = EmbeddedShader(
    shader=ROOT / "mako-render/src/shaders/spatial_scaling.comp",
    output=ROOT / "mako-render/src/shaders/spatial_scaling_spirv.hpp",
    manifest=ROOT / "mako-render/src/shaders/spatial_scaling_spirv.hashes",
    variants=(
        ("spatialScalingRgba8Spirv", ()),
        ("spatialScalingRgba16fSpirv", ("-DMAKO_SCALING_RGBA16F=1",)),
        ("spatialScalingRgba8Fp16Spirv", ("-DMAKO_SCALING_FP16=1",)),
        ("spatialScalingRgba16fFp16Spirv", ("-DMAKO_SCALING_RGBA16F=1", "-DMAKO_SCALING_FP16=1")),
        ("spatialScalingDirectSpirv", ("-DMAKO_SCALING_DIRECT_OUTPUT=1",)),
        ("spatialScalingDirectFp16Spirv", ("-DMAKO_SCALING_DIRECT_OUTPUT=1", "-DMAKO_SCALING_FP16=1")),
    ),
    script="generate-spatial-scaling-spirv.py",
    label="spatial-scaling",
    temp_prefix="mako-scaling-spirv-",
)

SMAA = EmbeddedShader(
    shader=ROOT / "mako-render/src/shaders/smaa.comp",
    output=ROOT / "mako-render/src/shaders/smaa_spirv.hpp",
    manifest=ROOT / "mako-render/src/shaders/smaa_spirv.hashes",
    variants=(
        ("smaaEdgesSpirv", ("-DMAKO_SMAA_EDGES=1",)),
        ("smaaEdgesLinearSpirv", ("-DMAKO_SMAA_EDGES=1", "-DMAKO_SMAA_LINEAR_INPUT=1")),
        ("smaaWeightsSpirv", ("-DMAKO_SMAA_WEIGHTS=1",)),
        ("smaaBlendRgba8Spirv", ("-DMAKO_SMAA_BLEND=1",)),
        ("smaaBlendRgba16fSpirv", ("-DMAKO_SMAA_BLEND=1", "-DMAKO_SMAA_RGBA16F=1")),
    ),
    script="generate-spatial-scaling-spirv.py",
    label="SMAA",
    temp_prefix="mako-smaa-spirv-",
    spdx="MIT",
)


if __name__ == "__main__":
    main(SPATIAL_SCALING, SMAA)

# Procedural image-quality regression

MAKO includes deterministic procedural scenes and three real-GPU commands for catching corruption, temporal trails, detail loss, and disocclusion errors. Default source images are deliberately odd-sized at 321×181; spatial and combined references are rendered directly at the presentation resolution.

The available scenes are `motion-boundary`, `traffic`, `crowd`, `camera-pan`, and `hud-disocclusion`.

## Real-GPU commands

Run one LSFG interpolation:

```bash
mako-cli quality-regression \
  --scene traffic \
  --interpolation 0.5 \
  --flow 1.0 \
  --output ./mako-quality-result
```

Run one production spatial scaler offscreen:

```bash
mako-cli spatial-quality-regression \
  --scene crowd \
  --method ls1 \
  --factor 1.5 \
  --width 2560 \
  --height 1440 \
  --sharpness 0.5 \
  --scene-time 0.5 \
  --output ./mako-spatial-result
```

Run the direct pre-Frame Generation spatial-to-LSFG handoff:

```bash
mako-cli combined-quality-regression \
  --scene camera-pan \
  --method ls1-performance \
  --factor 1.5 \
  --width 3840 \
  --height 2160 \
  --sharpness 0.5 \
  --interpolation 0.67 \
  --flow 0.75 \
  --performance-mode \
  --output ./mako-combined-result
```

Use `--dll /path/to/Lossless.dll` when automatic discovery is unavailable and `--gpu "GPU name"` on a multi-GPU system. `--performance-mode` selects the lighter frame-generation model. Spatial methods are `native`, `mako`, `ls1`, and `ls1-performance`. `--width` and `--height` must be supplied together; they select the exact presentation resolution while the production factor policy derives the source extent.

LSFG and combined commands request FP16 by default and report an error when the selected GPU or model cannot provide it. Pass `--no-fp16` for FP32; `--allow-fp16` explicitly requests FP16. The [experimental native build](BUILDING-FROM-SOURCE.md#experimental-forced-lsfg-fp16) may convert an FP32-only LSFG graph when FP16 is requested; game image quality remains unqualified, and the build guide owns its precision protections and validation limits. Check `experimental_fp16=forced` to distinguish it from native FP16, and retain quality failures as failures. Standalone spatial commands preserve their FP32 default and accept the same flags. Combined commands apply the choice to LSFG and MAKO Scaler. LS1 Quality and LS1 Performance always run at FP32, including when combined with FP16 LSFG. An actual LS1 model or pipeline failure still falls back to MAKO Scaler at the selected precision; strict CLI quality runs reject that method fallback. Precision comparisons must specify the intended flag for each run and check the backend's `precision=fp16` or `precision=fp32` inspection record; `FP16 allowed` alone does not prove hardware support.

The spatial command runs the production scaler and fails if an LS1 request falls back to MAKO. `--anti-aliasing` adds MAKO Scaler's SMAA stage to the spatial, combined and `spatial-profile` commands and fails when it cannot run, for example with another method or an HDR presentation format. The procedural references draw hard geometric edges, so anti-aliasing raises their errors slightly; on the RX 7600 it raised mean absolute error by 1–6% while every scene still passed, with fewer severe focus errors in `crowd` and `camera-pan`. Inspect the written images for the staircase edges it is meant to remove rather than expecting lower scores. The combined command reconstructs each endpoint directly into a presentation-sized LSFG source and scores the generated result against a presentation-resolution reference. It does not exercise the high-resolution post-Frame Generation placement or a WSI swapchain; those remain MAKO Gym boundaries.

For HDR single-pair checks, add `--hdr10`, optionally `--hdr-reduced-precision` and `--hdr-white-nits N` (default 203, maximum 10000). `--hdr-encoding` selects the exchange: `packed` HDR10 (default), half-float PQ (`pq16`) or linear scRGB (`scrgb`). Fixtures convert to PQ BT.2020, or to scRGB for `scrgb`; readback converts to relative sRGB for existing quality guards and PPM previews. This checks bounded-scene corruption and moving edges, not physical HDR output or wide-gamut extrema. HDR temporal-sequence mode is unsupported. MAKO Gym’s quality runner owns collection.

## Saved real-frame pairs

Use `quality-regression --input-pair INPUT_DIRECTORY --output NEW_OUTPUT_DIRECTORY --interpolation 0.5` to run the same production backend on retained real frames. The input directory contains `previous.ppm`, `current.ppm` and `reference.ppm`, all with identical extents. Inputs use canonical binary RGB8 PPM: three header lines (`P6`, `WIDTH HEIGHT`, `255`), followed by exactly three bytes per pixel; comments, other depths, symlinks, trailing bytes, dimensions outside 2–16384 pixels or more than 16,000,000 pixels in total are rejected. No resizing or colour conversion is performed. The target reference is used only for scoring, never passed to inference.

Select the licensed light model with `--performance-mode --dll /absolute/path/Lossless.dll`, or use the explicit development MAKO FG package override described in [MAKO FG](MAKO-FG.md#installed-release). Preserve the actual backend/precision inspection log and executable, package, input, and DLL hashes; keep the licensed DLL in its installed location. Frame preparation, comparison orchestration, regional/temporal analysis and retained hardware evidence belong to MAKO Gym. Output contains the input/reference copies and generated PPM for exact offline comparison. The command reports `MAKO Renderer: image-pair result=OBSERVED`; procedural pass/fail thresholds are not applied to arbitrary gameplay. A fresh output directory is required and partial failures are retained.

This SDR single-pair mode rejects procedural scenes, temporal sequence plans, HDR and explicit extent overrides. It primes history with the first endpoint, requests the selected intermediate time, and waits for readback; it does not measure GPU throughput, continuous temporal-state behavior or display cadence. Compare all three target times for 30→120 FPS; midpoint-only results do not qualify 4×. Use matched input bytes and generated-time selection across backends.

## Temporal frame-generation sequences

For a procedural scene, `quality-regression --sequence-plan` keeps one backend context alive across 12–240 source steps. At least one step must generate a frame. Separate source steps with semicolons. Each step is `history` or one to four strictly increasing interpolation positions between zero and one, separated by commas. The context allocates the maximum requested output count once; the sequence exercises changing output counts, timestamps, and history without replacing it. `--interpolation` belongs to the ordinary single-pair mode; the sequence plan supplies every temporal interpolation position.

```bash
mako-cli quality-regression --scene traffic --no-fp16 --flow 1.0 \
  --sequence-plan '0.5;0.25,0.75;0.2,0.4,0.6,0.8;history;0.33,0.67;0.5;history;0.2,0.4,0.6,0.8;0.25,0.5,0.75;0.5;0.1,0.9;0.5' \
  --output ./mako-temporal-result
```

The scene advances through a deterministic 24-step forward/reverse cycle. Both source images are initialized before priming history, and each subsequent source image is uploaded after previous GPU users complete. Every generated output is read back, scored against its corresponding reference, and returned to its reusable image layout. This mode measures correctness, not throughput: uploads, waits, scoring, and readbacks are intentional and untimed.

Artifacts include `sources/0.ppm` through the final source step, one `frame-N-output-M/` directory per generated image, and `sequence.tsv` with every output or history-only step. The completion marker identifies the recipe, scene clock, source/output/history counts, and output capacity. `--width` and `--height` together override the default 321×181 temporal source extent, with a maximum of 16,777,216 pixels in total and 16,384 per dimension. These flags remain presentation extents for spatial and combined commands.

MAKO Gym owns the temporal plan, case selection, repeated execution, complete artifact validation, and byte-for-byte repeatability checks. A passing sequence establishes bounded procedural correctness; it does not prove perceptual equivalence to another model or correctness for all game motion.

### Replay a source sequence

Use `quality-regression --sequence-input DIR --sequence-plan PLAN --output NEW_DIR` for continuous native comparisons. Supply 2–241 [canonical P6 files](#saved-real-frame-pairs) of the same size starting at `0.ppm`. In `timestamps.txt`, write one nonnegative nanosecond timestamp per source image, one per line in strictly increasing order. Use a regular file of at most 8,192 bytes. The plan needs one entry per consecutive pair (1–240 steps), with at least one generated output. Omit `--scene`, `--width` and `--height`. The CLI warms one history frame and submits the recorded source intervals in one persistent context. `--mako-fg-mode` selects a MAKO FG preset. The generated images are `FRAME-OUTPUT.ppm` (first frame 1, first output 0). `sequence.tsv` binds them to the input clock and phases. A successful capture reports OBSERVED; the fixture owner scores it against independently held targets.

## Defined benchmark inputs

`mako-cli benchmark` uploads the deterministic full-resolution traffic scene at times zero and one before timing begins. It then repeatedly alternates that endpoint pair through the existing capacity loop. The `MAKO_BENCHMARK recipe=2` record identifies SDR as `content=traffic-pair-v1` and [HDR10 profiling](FRAME-PROFILING.md) as `content=traffic-pair-hdr10-203nit-v1`. Older benchmarks left the source pixels uninitialized. Old and new throughput baselines must not be compared as a Renderer regression. GPU image upload and procedural scene construction are outside the timed loop; the result remains backend capacity rather than live-game performance.

## Scoring

Procedural quality checks report normalized whole-frame error, focus-region error, the fraction of severe focus errors and fine-detail error. Saved pairs report whole-frame mean absolute error. Replayed sequences leave scoring to the fixture owner. These broad guardrails catch corruption, endpoint duplication, destructive ghosting, and major detail loss; they do not rank visual quality perceptually.

Frame-generation artifacts contain `previous.ppm`, `current.ppm`, `reference.ppm`, and `generated.ppm`. Spatial artifacts contain `source.ppm`, `reference.ppm`, and `generated.ppm`. Combined artifacts contain low-resolution `previous.ppm` and `current.ppm` plus presentation-resolution `reference.ppm` and `generated.ppm`.

## MAKO Gym hardware validation

Portable CTest verifies scene generation, masks, extents, scoring, invalid inputs, and perfect or corrupted references without a GPU or licensed input. The private sibling MAKO Gym repository owns real AMD execution, licensed-input discovery, artifacts, repeatability, scaler timing, and synchronization validation.

From the repository root, point the bridge at your built `mako-cli`. This example uses the `just build-engine` output.

```bash
./engine/scripts/run-mako-gym.sh --suite quality \
  --cli "$PWD/engine/build/mako-cli/mako-cli"
```

Use `--require` when absence of MAKO Gym must fail. Other arguments, including `--dll`, `--gpu`, `--filter`, and `--output-root`, are forwarded to Gym. `MAKO-Gym/docs/AMD-QUALITY-REGRESSION.md` owns the current cases and limitations.

The quality commands report whether optional `robustImageAccess2` support was enabled; an unsupported device keeps the normal path.

The synthetic contracts are part of the full CTest build described in the [root testing guide](../../TESTING.md). From `engine/`:

```bash
cmake -S . -B build/quality-policy -DBUILD_TESTING=ON -DMAKO_BUILD_UI=OFF
cmake --build build/quality-policy --target mako-device-feature-tests mako-image-quality-tests mako-cli
ctest --test-dir build/quality-policy --output-on-failure -R '^(optional-device-features|procedural-image-quality-scene|cli-i18n-contract)$'
```

A skipped GPU test is not image-quality evidence. Offscreen tests also do not prove WSI presentation, compositor scanout, subjective quality, latency, power, HDR, Proton translation, or another GPU and driver.

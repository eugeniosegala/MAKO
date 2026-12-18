# Frame Generation profiling

Use the opt-in CLI diagnostic mode to separate GPU work from CPU submission and synchronization:

```bash
mako-cli benchmark --dll "/path/to/Lossless.dll" --width 1280 --height 800 \
    --multiplier 2 --flow 1 --no-fp16 --profile \
    --profile-samples 1000 --profile-warmup 5000
```

Choose `--allow-fp16` or `--no-fp16` explicitly and add `--performance-mode` for the lighter LSFG model. This mode uses the same defined traffic pair and production backend graph as the capacity benchmark, warms every cached source/history phase, then measures a bounded number of iterations instead of `--duration`. Ordinary capacity runs retain their existing recipe and allocate no timing queries.

Setting `MAKO_FG_PACKAGE` to an absolute package directory profiles MAKO FG instead of LSFG; see [MAKO FG](MAKO-FG.md#installed-release). `--mako-fg-mode` selects its preset (default `quality`), and `--performance-mode` and `--profile-hdr-reduced-precision` do not apply to it. The benchmark sends no real-frame intervals, so MAKO FG treats the pair as evenly paced, and a profiled MAKO FG context keeps its default GPU variants unless `MAKO_FG_TUNE=1` ([per-GPU choice](MAKO-FG.md#motion-reuse-and-source-timing)).

Add `--profile-hdr10` with `--profile` to measure packed RGB10A2 exchange and linear HDR generation. Before timing, the traffic pair is converted from sRGB/BT.709 to PQ BT.2020 at 203-nit reference white. Unsupported packed HDR10 devices fail explicitly. MAKO Gym’s `renderer_profile.py --color paired` alternates SDR/HDR runs and validates encoding and stage sums. The bounded scene does not qualify bright-highlight quality.

The six-iteration minimum warms command recordings; GPU power and clock behavior can take longer to settle. Use a longer warm-up such as the example above, inspect early/late timing drift, and extend it when necessary. A fixed iteration count alone does not establish steady performance.

`MAKO Renderer: benchmark-profile operation=summary` schema 2 identifies the encoding, recipe and Vulkan timestamp properties. `MAKO Renderer: benchmark-profile operation=sample` retains every measured iteration in microseconds, and `MAKO Renderer: benchmark-profile operation=metric` reports minimum, median, p95, maximum and population coefficient of variation. GPU fields cover preprocessing, each generated output, their generation sum and the full batch span through the final source-image ownership release, including gaps. GPU substages split preprocessing into input conversion/motion estimation and generation into synthesis/output conversion; SDR conversion spans are zero. Do not add substages to their parent spans. CPU fields cover the shared-semaphore signal, scheduling, previous-work fence wait, preprocessing/output submissions, output wait and complete iteration. The previous wait and submission fields are contained in scheduling; CPU output wait overlaps GPU execution, so these timings are not additive. GPU spans include command/barrier costs rather than isolated shader instructions. Timestamp boundaries can perturb GPU overlap.

Query readback is outside the measured CPU iteration and is reported separately as `cpu_profile_read`; it still changes spacing between iterations. Profiling is diagnostic evidence, not interchangeable capacity FPS, game FPS, scanout or input-latency evidence. MAKO Gym owns repeated collection, hardware/identity checks, strict raw-sample validation and sanitized local reports through `scripts/renderer_profile.py`.

Single-output iterations submit preprocessing and generation together: `cpu_generation_submit` includes the complete call and `cpu_prepass_submit` is zero. Multiple-output iterations and history-only work retain a separate preprocessing submission. Compare the sum of the two submission fields across output counts or older builds. GPU stage boundaries retain their original meaning; lower CPU submission cost does not imply faster model shaders.

For LSFG, add `--profile-hdr-reduced-precision` with `--profile-hdr10` for approximate PQ interpolation and coarser motion analysis. This halves the requested Flow Scale down to 0.25; compare against the previous reduced mode at the same requested settings, not only full HDR precision. The summary reports `encoding=hdr10-pq-approximate` with unchanged packed input/output and zero conversion spans. Gym’s `--color precision-paired` compares it with full HDR10 at identical settings.

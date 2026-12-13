# Advanced configuration reference

For normal setup, use the [configuration guide](CONFIGURATION.md). This page covers manual `conf.toml` editing and environment variables. The usual path is `~/.config/mako-render/conf.toml`. A nonempty `MAKO_CONFIG` selects the file directly. Otherwise, the Renderer uses `$XDG_CONFIG_HOME/mako-render/conf.toml` if `XDG_CONFIG_HOME` is nonempty, then the usual path if `HOME` is nonempty. If all three variables are empty or unset, it uses `/etc/mako-render/conf.toml`. Edit shared profiles in one UI at a time.

## Format compatibility

Only `version = 2` is supported. Unknown keys are ignored and removed on the next UI save. Launcher, shader, and HDR exposure options belong in their UI controls or supported launcher files; HDR buffer precision is a native profile field.

## Profiles

`active_in` matches executable names, process names, or executable-path suffixes. For Wine or Proton with an identified Windows executable, use the mapped `.exe` name or path. The Linux process name is then eligible only when it matches the first 15 bytes of that executable’s basename, with ASCII case folding. `MAKO_PROFILE` selects an exact profile and overrides automatic matching. If nothing matches, MAKO Renderer stays inactive. A minimal example:

```toml
version = 2

[global]
allow_fp16 = true

[[profile]]
name = "My game"
active_in = ["Game.exe"]
frame_generation_provisioned = true
frame_generation_enabled = true
multiplier = 2

scaling_enabled = false
scaling_method = "mako"
scaling_factor = 1.5
scaling_supersampling = false
scaling_sharpness = 0.8
scaling_anti_aliasing = false
```

### AC and battery settings

Both optional `handheld` and `docked` tables must exist when enabled. They inherit omitted Renderer values from their base `[[profile]]` table and cannot override its name or matches. DLL, FP16, Shaders, and launcher settings stay shared.

```toml
[[profile]]
name = "My game"
active_in = ["Game.exe"]
adaptive = true
target_fps = 90

[profile.handheld]
target_fps = 60

[profile.docked]
target_fps = 120
```

Battery selects Handheld; confirmed AC selects Docked. Unavailable startup detection uses Base; failures during play retain the last confirmed source. Use current matching editors, as older versions may discard these tables.

### Launcher exclusions

Known launchers and helpers stay inactive while their child games can match. The [shared registry](../mako-common/launcher_exclusions.json) owns the exact exclusions; generic `Launcher.exe` is not globally excluded. If only a launcher is detected, wait for gameplay and match the game executable instead. Maintainers can find registry changes in [the compatibility ledger](../../CLEANUPS.md).

## Global settings

| Setting | Default | Meaning |
| --- | --- | --- |
| `dll` | Automatic | Optional absolute path to `Lossless.dll`. Only the optional Lossless Scaling frame generation model and LS1 require it; MAKO FG, MAKO Scaler, Native Resolution, and Shaders do not. |
| `allow_fp16` | `true` | Selects FP16 arithmetic for supported LSFG models and MAKO Scaler. MAKO FG uses half-precision storage with FP32 arithmetic, except that its motion search compares pixels in half precision on GPUs with FP16 arithmetic. Set `false` for FP32, including when an LSFG model lacks native FP16. LS1 always uses FP32. Requires restart; Ultra Performance respects this choice. [Experimental source builds](BUILDING-FROM-SOURCE.md#experimental-forced-lsfg-fp16) have separate limits. |

## Profile settings

### Frame Generation

| Setting | Default | Meaning |
| --- | --- | --- |
| `frame_generation_provisioned` | `true` | Prepares Frame Generation at process start. Set `false` for Scaling-only use. Requires restart. |
| `frame_generation_enabled` | `true` | Live execution state. `false` is the UI's `0x` position, or the right end of Partitioned's Real FPS slider. |
| `multiplier` | `2` | Fixed total output multiplier, from 2–5. Partitioned uses it as its ceiling. |
| `adaptive` | `false` | Enables Adaptive instead of Fixed or Partitioned generation; `partitioned_real_fps` has no effect while it is on. |
| `target_fps` | `90` | Adaptive generation target from 10–1000, or saved fallback when refresh matching is on. Fractional Automatic permits sustained native FPS above this target when the manual base cap is off or at least the target; the cap remains enforced. |
| `adaptive_target_refresh_rate` | `false` | Matches Adaptive's output target to confirmed Gamescope display refresh, or outside Gamescope the X11 window's RandR refresh read at swapchain creation, clamped to the Renderer’s 10–1000 FPS range. Applies live; unavailable or zero refresh uses the saved `target_fps`. Fixed ignores this choice. |
| `adaptive_max_multiplier` | `3` | Adaptive multiplier ceiling, from 2–5. |
| `adaptive_auto_base_fps_cap` | `true` | Enables Steady Base Cap behavior. Set `false` for Fractional Adaptive. |
| `adaptive_fractional_real_frame_priority` | `auto` | Fractional real-frame preference: `auto`, `low`, `medium`, `high`, or `very-high`. |
| `adaptive_stable_cadence` | `true` | Favours a stable validated cadence when available. |
| `gamescope_vrr_mode` | `follow-steam` | Per-profile live Gamescope VRR choice: `follow-steam`, `on`, or `off`. On and Off take effect only when Gamescope reports that the active display supports VRR; otherwise they are saved but leave the live setting untouched. |
| `base_fps_cap` | `0` | **Real FPS Limit**, the manual cap on real frames, from 1–1000. Set `0` to turn it off. Eligible Fixed and Fractional Adaptive Zink games still use [automatic refresh-based pacing](ADAPTIVE-VALIDATION.md#zink-fifo-pacing) when Dynamic Cadence Recovery is off. |
| `partitioned_real_fps` | `0` | **Partitioned**'s Real FPS outside Adaptive, from 1–1000; `0` is Fixed. Another cap on real frames: with a Real FPS Limit, the lower one applies. Generation fills the display refresh up to `multiplier`. A detected lower Steam limit caps the combined real and generated FPS without changing either saved value. Outside Gamescope the refresh comes from the X11 window's RandR mode. Dynamic Cadence Recovery clears it. |
| `frame_generation_refresh_threshold` | `0` | Pauses generation at or below a confirmed Gamescope refresh, or outside Gamescope the X11 window's RandR refresh, from 1–1000 Hz; `0` disables it. |
| `dynamic_cadence_recovery` | `false` | Rechecks native cadence for games that switch rates between gameplay and menus. Temporarily reduces generated work while sampling; checks can lower output FPS or cause hitches under sustained GPU load. While `true`, the Renderer treats `adaptive_auto_base_fps_cap`, `base_fps_cap`, `partitioned_real_fps` and `gpu_headroom_percent` as off and `adaptive_fractional_real_frame_priority` as `auto`. |
| `dynamic_cadence_probe_interval_seconds` | `2.0` | Recovery interval from 0.1–3 seconds. |

See [Adaptive validation](ADAPTIVE-VALIDATION.md) for scheduling details.

### Scaling

| Setting | Default | Meaning |
| --- | --- | --- |
| `scaling_enabled` | `false` | Enables scaling at process start. Requires restart. |
| `scaling_method` | `mako` | `native`, `mako`, `ls1`, or `ls1-performance`. LS1 failures fall back to MAKO Scaler. |
| `scaling_factor` | `1.5` | Target output-to-source ratio per dimension from 1.0–2.0; the surface, display target, and resource limits may reduce the effective ratio. |
| `scaling_supersampling` | `false` | Allows supported variable Gamescope surfaces to render beyond the display target before downsampling. |
| `scaling_sharpness` | `0.8` | Sharpening strength from 0.0–1.0. |
| `scaling_anti_aliasing` | `false` | Anti-aliases SDR frames with SMAA 1x before MAKO Scaler reconstructs them. Dormant for Native Resolution and LS1; HDR output scales without it. See [anti-aliasing](SCALING.md#anti-aliasing). |
| `hdr_quality` | `'performance'` | Live HDR quality: `'quality'` retains full-precision shader/scaling buffers; `'balanced'` uses compact shader/scaling buffers; with LSFG it retains full motion analysis and linear-light generation. `'performance'` also uses approximate HDR10 interpolation and halves motion Flow Scale for LSFG, bounded at 0.25. MAKO FG uses its own HDR processing and selected Flow Scale. Output resolution and saved Flow Scale are preserved. SDR ignores it. See [HDR quality](HDR-PIPELINE.md#hdr-quality). |
| `swapchain_image_count_compatibility` | `false` | Preserves the game's requested swapchain image minimum. Use only for games that otherwise fail to start. Requires restart. |
| `mailbox_presentation_compatibility` | `false` | Presents ordered Frame Generation through MAILBOX instead of FIFO when the driver advertises it. Use only for games that hang or fail with FIFO presentation; a newer frame can replace a generated frame before it is shown. Requires restart. |

### Performance and device selection

| Setting | Default | Meaning |
| --- | --- | --- |
| `anti_lag` | `false` | Experimental. Sets [launch-time frame queue limits](#anti-lag) for DXVK and VKD3D-Proton. Requires restart. |
| `gpu_headroom_percent` | `0` | [GPU Headroom](#gpu-headroom) reserve of `0` (Off), `5`, `10`, `15`, or `20` percent. Applies live with Frame Generation on. |
| `flow_scale` | `0.8` | Motion-estimation resolution from 0.25–1.0. MAKO FG applies it relative to the packaged analysis grid and requires a compatible operator shader. For inputs with more pixels than 2560×1440, the Renderer reduces MAKO FG’s applied value to target the 1440p motion-grid size. The minimum is 0.25. At 3840×2160, 0.8 becomes about 0.53. See [MAKO FG Flow Scale](MAKO-FG.md#flow-scale). Lossless Scaling uses it unchanged. Lower values reduce GPU cost and may reduce quality; RGB output resolution stays unchanged. |
| `performance_mode` | `false` | Uses the lighter LSFG model, shown as **LSFG Performance** in the model picker. |
| `fg_camera_input` | `'off'` | Optional control that turns the game camera, read by MAKO FG: `'off'`, `'right-stick'`, `'left-stick'` or `'mouse'`. When a mapped control starts, stops, reverses or changes speed sharply, MAKO FG restarts its motion estimate for a few pairs, at a small extra GPU cost. Off reads no input and changes nothing. See [mapped controls](MAKO-FG.md#mapped-controls). Applies live. |
| `fg_movement_input` | `'off'` | Optional control that moves the character, read by MAKO FG like `fg_camera_input`: `'off'`, `'left-stick'`, `'right-stick'`, `'wasd'` or `'arrows'`. Applies live. |
| `ultra_performance` | `false` | Restart-bound lighter preset for either FG model: 60% Flow Scale for MAKO FG and 70% for Lossless Scaling, active-policy-sized capacity, at least the Performance `mako_fg_mode`, the lighter LSFG model for Lossless Scaling, and MAKO Scaler when scaling is enabled. Respects the global precision choice. |
| `gpu` | Automatic | Optional GPU name, vendor/device ID, or PCI bus ID. Cross-GPU Frame Generation is unsupported. |
| `pacing` | `none` | Compatibility field; `none` is the only supported value. |

### Anti-Lag

**Anti-Lag (Restart)** is the shared profile key `anti_lag`. Both launchers call `mako-cli launch-profile -- COMMAND` before the translation layer starts. The helper uses the Renderer’s profile matching order with the command arguments as candidate executables.

1. Use the selected profile for a selection-following stream, then try an explicit `MAKO_PROFILE`.
2. Scan nonempty arguments from last to first, skipping options that start with `-`. Try the executable path, mapped Windows executable, and process-name match for each candidate.
3. Try `MAKO_PROFILE_FALLBACK` if no earlier match succeeds.

The helper reads the matched profile’s startup AC or battery settings and prints `anti_lag=0` or `anti_lag=1`. MAKO Decky can export an explicit `MAKO_PROFILE` for a known Steam app ID or matched process, while respecting a caller override. If a standalone launcher stub hides the game executable from the launch command, prefix `mako-launch` with an explicit `MAKO_PROFILE='My game'`. A missing CLI, invalid configuration, no match or environment-only configuration yields no launcher-added Anti-Lag settings.

When the helper reports `anti_lag=1`, MAKO’s launchers set the following values.

- `DXVK_CONFIG="dxgi.maxFrameLatency = 1; d3d9.maxFrameLatency = 1; dxvk.latencySleep = True; dxvk.disableNvLowLatency2 = True; dxvk.enableNvLowLatency2 = False"`. The launcher appends the caller’s DXVK options so they take precedence.
- `VKD3D_SWAPCHAIN_LATENCY_FRAMES=1` when the caller has supplied no nonempty value.
- `MAKO_ANTI_LAG=1` to record that the launch requested these settings.

DXVK 2.6 to 3.1 also start each D3D9–D3D11 frame just in time with a built-in latency sleep, which operates on the game’s real frames. DXVK 3.2 removed that sleep and ignores `dxvk.latencySleep` and `dxvk.disableNvLowLatency2`, so with DXVK 3.2 or later, and with VKD3D-Proton, which never had one, Anti-Lag is the one-frame queue cap alone. The Proton build decides which DXVK a game gets; Proton Experimental moved to DXVK 3.2 first, in November 2026. The Renderer reads the version DXVK reports to Vulkan and decides for each swapchain from the translation layer that presents it. The defaults disable DXVK’s driver-level `VK_NV_low_latency2` path using the option names for older and newer DXVK builds. [Dynamic Cadence Recovery](ADAPTIVE-VALIDATION.md#dynamic-cadence-recovery) keeps its configured probe timer when the launch marker and a supported translation layer are present.

The MAKO Overlay can show Anti-Lag with Frame Generation off. Its status combines the launch marker, the detected translation layer and the saved profile.

- **Anti-Lag** means the launch requested the settings and the game presents through a DXVK with the latency sleep. Caller overrides and translation-layer support still determine what takes effect.
- **Anti-Lag (queue cap only)** means the launch requested the settings and the game presents through VKD3D-Proton or a DXVK without the latency sleep, so only the frame-queue cap acts.
- **Anti-Lag (no effect)** means MAKO detected neither supported translation layer.
- **Anti-Lag (not applied)** means the profile requests Anti-Lag for a detected translation layer, but the launch marker is absent. Restart after enabling it, and check the launch profile if the label persists.

A label that does not fit beside the other options takes its own row. The `runtime-state-applied` diagnostics record reports `anti_lag_applied`, `anti_lag_latency_sleep` for whether DXVK’s latency sleep acts on that swapchain, and `dxvk_version` for the DXVK the game loaded, or `none`.

The reported Final Fantasy VII Remake test at Fixed 3× and 40 real FPS found the queue cap felt more responsive with the same pacing and output. Hardware evidence for DXVK latency sleep, D3D12, Steady and Fractional was still pending when Anti-Lag was introduced.

### GPU Headroom

GPU Headroom is a soft utilization target for the application's Vulkan GPU. A 10% reserve aims for roughly 90% utilization. It requires readable AMD `gpu_busy_percent` telemetry for that exact DRM render node; unsupported devices, missing permissions and stale readings retain normal pacing. Gamescope is not required. Readings cover the whole GPU, including the compositor and other applications, so this is neither a game-only meter nor a power or temperature limit.

Changes apply live while Frame Generation is active. Off stops Headroom sampling and removes only its additional cap; existing manual and Adaptive caps still apply. Brief spikes may reach 100%. Loading pauses and unavailable telemetry release the extra cap so stale measurements cannot keep throttling a new scene.

Fixed retains its selected multiplier, so reserving capacity may lower both real and output FPS. Releasing Headroom does not force a native-frame probe: ordinary Fixed/FIFO pacing can retain that generated workload after the scene becomes lighter, including with Headroom Off. Use Adaptive when restoring a higher real-frame rate after load changes is important. Adaptive can use more generated frames within its configured ceiling and existing qualification rules. Neither policy changes model quality, Flow Scale or clocks. The controller never deliberately caps below 20 real FPS; Adaptive additionally respects `Target FPS / available maximum multiplier`. For example, a 90 FPS target with a 2× ceiling cannot trade away real frames below 45 FPS. A higher permitted multiplier allows more room but can increase interpolation artifacts and input latency. The utilization target is not guaranteed when generation is expensive, another process consumes the GPU, or the floor is reached.

GPU Headroom is dormant with Frame Generation disabled or refresh-paused, during confirmed Steam-menu suspension, and during ordered-acquire recovery. It does not independently control scaling or shaders. Dynamic Cadence Recovery is mutually exclusive: enabling Headroom in either UI disables Recovery; enabling Recovery clears Headroom. Profile and separate power-mode settings preserve the reserve. Live Status distinguishes unavailable telemetry and a reached real-frame floor; diagnostics record decisions independently of the saved setting.

See [Adaptive validation](ADAPTIVE-VALIDATION.md#gpu-headroom) for controller sampling and recovery, and [Runtime transitions](RUNTIME-TRANSITIONS.md) for when edits take effect.

### MAKO Overlay

| Setting | Default | Meaning |
| --- | --- | --- |
| `overlay` | `false` | Shows the MAKO Overlay on frames presented through a supported swapchain. Applies live. |
| `overlay_style` | `'rectangle'` | Selects the full panel (`'rectangle'`), horizontal bar (`'bar'`) or numeric FPS counter (`'fps-only'`). Applies live. |
| `overlay_bar_position` | `'top'` | Anchors the bar to the top or bottom edge (`'top'` or `'bottom'`). Saved independently of the rectangle and FPS counter position. Applies live. |
| `overlay_position` | `'top-left'` | Shared position for the rectangle and FPS counter. Accepts `'top-left'`, `'top-center'`, `'top-right'`, `'center'` (the middle of the screen), `'bottom-left'`, `'bottom-center'`, or `'bottom-right'`. Applies live. |
| `overlay_size` | `'medium'` | Selects `'small'`, `'medium'`, or `'large'`. Applies live. |
| `overlay_opacity` | `100` | Opacity of the entire panel in percent, an integer from `10` to `100`. Applies live. |

**FPS only** shows the current total output rate as a single rounded number. Real and generated frames both count. Size and opacity apply to the number and its padded background.

The bar keeps FPS and three seconds of real-frame history together. The graph occupies at most 14 text cells or one eighth of the bar, whichever is smaller. Frame Generation shows the Fixed multiplier, the Partitioned split or the active Adaptive policy (Fractional or Steady). The shader field lists active effects in order, with `+N` for additional effects. When names are unavailable it reports whether shaders are on, off or requested but unloaded. Narrow windows use shorter labels such as **Fractional** and **FX 2 on**. With room for more fields, the real and generated FPS follow total FPS, then the graph and real, output and peak frame times. The Adaptive target, Flow, delivered multiplier, skipped frames and scheduler activity sit with the generation mode. Scaling and shaders come next, followed by GPU load, clock, temperature and power, VRAM, CPU and busiest-core load, and display refresh. The text has equal padding inside both ends of the bar. The rectangle shows the detailed rows below.

For Partitioned, both layouts show the expected split at the current output target. For example, 50 real FPS on a 120 Hz display gives **Partitioned 50 · 2.4×**. A lower Steam limit of 90 FPS changes that to **1.8×**. If the output target is unknown, **≤3×** marks the saved ceiling. **Delivery** shows the measured ratio during play.

| Row | What it shows |
| --- | --- |
| Header | The active profile by the name MAKO Decky shows for it, read from Decky's `profile-metadata.json` beside `conf.toml`; **Default** for the built-in profile; otherwise the profile's TOML name. A name two profiles share adds the TOML name in brackets, as the profile menus do. |
| **FPS** | Images MAKO presented in the last second, split into real frames from the game and generated frames. |
| Graph | Gaps between the game's frames over the last three seconds. Typical frames sit at half height; a gap at least twice as long fills the graph in salmon. The corner value is the top of the scale. |
| **Timing** | Average real and output frame times, and the longest real gap in three seconds, highlighted when it is a hitch. |
| **Frame Gen** | The running model, MAKO FG Mode or LSFG model, and Ultra Performance status. The next line shows the Fixed multiplier, Partitioned real FPS and expected ratio, or the Steady or Fractional target and maximum multiplier. Flow Scale includes the applied value when MAKO FG lowers it above 1440p. Other details include a lower Steam limit for Partitioned, Adaptive's Smooth Cadence, Real Frame Priority and display-refresh target, Dynamic Cadence Recovery and Anti-Lag. Anti-Lag can appear with Frame Generation off. [Status meanings](#anti-lag) |
| **Delivery** | The output-to-real ratio now; generated frames the active policy asked for but did not present (refresh budget, admission, timeouts or recovery) as skipped per second; and, for Adaptive, what it is doing: warming up, settling, testing a higher multiplier, checking native cadence, recovering, or running up to its current ceiling. |
| **Note** | Model fallbacks, pending resolution changes, and settings waiting for restart, including an unapplied Fixed multiplier or Adaptive ceiling. |
| **Real cap** | The real-frame cap applied to the latest frame and its owner: Real FPS Limit, Real Frame Priority, Smooth Cadence, Zink pacing or GPU Headroom. Partitioned and Steady caps leave the owner off, because the Frame Gen line above already names them. |
| **Headroom** | A GPU Headroom reserve that is set but not currently limiting. |
| **Scaling** | The running model and effective factor, with **SMAA** when [anti-aliasing](SCALING.md#anti-aliasing) runs before MAKO Scaler; source and output resolution; a factor lowered by display or memory limits; an LS1 fallback with its reason; and why saved anti-aliasing is off. While scaling is inactive, the reason: in Gaming Mode, **turn off WSI or HDR** when **Gamescope WSI Compatibility** and **Enable HDR** are both on, or **use MAKO's launch option** when the game did not start through it; both need a game restart. |
| **Shaders** | Effects from the active vkBasalt configuration in order, using MAKO Decky's names, or "Requested, layer not loaded" when the launcher asked for shaders but the layer is absent from the game. |
| **GPU** | Busy percentage, clock, temperature and power for the whole GPU; on integrated GPUs such as the Steam Deck's, power covers the whole chip. |
| **Memory** | VRAM and, on AMD, GTT use; integrated GPUs keep most game memory in GTT. |
| **CPU** | System-wide CPU load and the busiest core. A busy core can help investigate a bottleneck, but the reading includes other processes. |
| **Display** | Refresh rate from Gamescope or the desktop display, VRR, MAKO's present mode and SDR or HDR encoding. Without refresh data the row names Gamescope or Desktop. |

Blue marks real frames and mint marks generated frames. GPU load and temperature use cyan, memory uses lavender, and CPU load uses pink. Amber starts at 85% GPU load, 80°C GPU temperature, and 80% CPU load (system-wide or busiest core). Salmon starts at 97%, 90°C, and 95% respectively, and also highlights hitches and skipped frames. The temperature colours are fixed visual cues. Thermal limits depend on the device.

FPS and output timing describe MAKO's present calls. Use Steam's performance overlay to check displayed output. The frame-time graph shows only gaps between real frames.

GPU readings require AMD telemetry or NVIDIA's proprietary driver and NVML library inside the game's environment. Missing readings show **Unavailable** in the affected row. The CPU row shows **Measuring** until its second sample. GPU Headroom still needs AMD telemetry. If the game log reports `MAKO Renderer: MAKO Overlay stopped`, turn the overlay off and on to retry.

If the overlay stays hidden after you enable it, restart the game. The game needs a supported swapchain and [a profile that loads the Renderer](../../plugin/docs/CONFIGURATION.md#mako-overlay). See the [code map](RENDERER-ARCHITECTURE.md#mako-overlay) for copy, telemetry, and failure behavior.

Text size follows output height and steps down to fit the image. The rectangle and FPS counter sit flush against their selected game-image edges, or centre on both axes at **Center**. The bar spans the top or bottom edge. Shaders also affect the panel. In HDR, the panel uses SDR reference white (203 nits).

Below 100% opacity, the text, frame graph and background blend with the game at the same opacity. Translucency adds a transfer read and a compute pass over the panel on each drawn frame. It requires readable swapchain images, compute support on the present queue and supported transfer and storage formats. If blending is unavailable, the panel stays opaque and the game log reports `MAKO Overlay draws an opaque panel`. If you enabled the overlay during play, a restart with it enabled can let MAKO request transfer-read usage at swapchain creation. [Blend and format details](RENDERER-ARCHITECTURE.md#mako-overlay)

## Explicit launch selection

```text
MAKO_CONFIG="$HOME/.config/mako-render/conf.toml" MAKO_PROFILE="My game" ~/.local/bin/mako-launch %command%
```

`DISABLE_MAKO=1` bypasses MAKO. Native Remote Play uses `MAKO_FOLLOW_CURRENT_PROFILE=1` to follow a valid root `current_profile` selection on reload, falling back to `MAKO_PROFILE`. Ordinary game launchers use normal matching. See the [Remote Play lifecycle](../../plugin/docs/BACKEND-ARCHITECTURE.md#native-remote-play-lifecycle) for shared selection and shader-cache ownership.

## Environment-only configuration

Set `MAKO_ENV=1` to build one profile from environment variables instead of TOML. Any value enables this mode, including `0`. Set the boolean variables below to `1` or `0`:

- global: `MAKO_DLL_PATH`, `MAKO_NO_FP16` (`1` selects FP32);
- Fixed and identity: `MAKO_GPU`, `MAKO_MULTIPLIER`, `MAKO_FRAME_GENERATION_PROVISIONED`, `MAKO_FRAME_GENERATION_ENABLED`, `MAKO_FRAME_GENERATION_REFRESH_THRESHOLD`, `MAKO_BASE_FPS_CAP`, `MAKO_PARTITIONED_REAL_FPS`;
- Adaptive: `MAKO_ADAPTIVE`, `MAKO_ADAPTIVE_AUTO_BASE_FPS_CAP`, `MAKO_ADAPTIVE_FRACTIONAL_REAL_FRAME_PRIORITY`, `MAKO_TARGET_FPS`, `MAKO_ADAPTIVE_TARGET_REFRESH_RATE`, `MAKO_ADAPTIVE_MAX_MULTIPLIER`, `MAKO_ADAPTIVE_STABLE_CADENCE`, `MAKO_DYNAMIC_CADENCE_RECOVERY`, `MAKO_DYNAMIC_CADENCE_PROBE_INTERVAL_SECONDS`;
- Gamescope VRR: `MAKO_GAMESCOPE_VRR_MODE` (`follow-steam`, `on`, or `off`);
- HDR quality: `MAKO_HDR_QUALITY` (`quality`, `balanced`, or `performance`; defaults to `performance`);
- Scaling: `MAKO_SCALING_ENABLED`, `MAKO_SCALING_METHOD`, `MAKO_SCALING_FACTOR`, `MAKO_SCALING_SUPERSAMPLING`, `MAKO_SCALING_SHARPNESS`, `MAKO_SCALING_ANTI_ALIASING`, `MAKO_SWAPCHAIN_IMAGE_COUNT_COMPATIBILITY`, `MAKO_MAILBOX_PRESENTATION_COMPATIBILITY`;
- GPU Headroom: `MAKO_GPU_HEADROOM_PERCENT` (only `0`, `5`, `10`, `15`, or `20`);
- resources: `MAKO_FRAME_GENERATION_MODEL` (`mako-fg` or `lossless-scaling`), `MAKO_ULTRA_PERFORMANCE`, `MAKO_FG_MODE`, `MAKO_FLOW_SCALE`, `MAKO_PERFORMANCE_MODE`, `MAKO_PACING`;
- MAKO FG controls: `MAKO_FG_CAMERA_INPUT` (`off`, `right-stick`, `left-stick`, or `mouse`) and `MAKO_FG_MOVEMENT_INPUT` (`off`, `left-stick`, `right-stick`, `wasd`, or `arrows`); and
- MAKO Overlay: `MAKO_OVERLAY` (`1` enables it), `MAKO_OVERLAY_STYLE` (`rectangle`, `bar` or `fps-only`), `MAKO_OVERLAY_BAR_POSITION` (`top` or `bottom`), `MAKO_OVERLAY_POSITION` (`top-left`, `top-center`, `top-right`, `center`, `bottom-left`, `bottom-center`, or `bottom-right`), `MAKO_OVERLAY_SIZE` (`small`, `medium`, or `large`), and `MAKO_OVERLAY_OPACITY` (an integer from `10` to `100`).

`WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK` defaults to `1` in MAKO Decky's game wrapper and standalone `mako-launch` when the Renderer is enabled. They set it before Wine starts and preserve explicit caller values, including `0` to opt out. This launch default bypasses the affected offscreen path on Proton 8 and 9; it is not a live Renderer setting or a guarantee of direct presentation on other versions. See [standalone setup](CONFIGURATION.md#proton-offscreen-windows) and the [Wine presentation contract](WSI-ISOLATION.md#wine-offscreen-windows).

`MAKO_DISABLE_HDR_EXPOSURE=1` disables HDR exposure by default. The restart-only HDR control exports `MAKO_DISABLE_HDR_EXPOSURE=0` and `DXVK_HDR=1` while retaining `DISABLE_GAMESCOPE_WSI=1`; see the [HDR launch contract](HDR-PIPELINE.md#toggle-and-launch-contract). Environment-only settings are process-start settings, not live profile controls.

Native Wayland Zink games use the 8-bit sRGB pass-through path by default. For a game that sets a different Wayland colour description, prefix its launch command with `MAKO_ZINK_WAYLAND_SDR=0` to keep real frames. An explicit `1` selects the default. See [swapchain classification](HDR-PIPELINE.md#swapchain-classification).

## Presentation acquisition timeout

`MAKO_PRESENT_ACQUIRE_TIMEOUT_MS` limits how long MAKO waits for generated-image availability before native recovery. MAKO Decky uses 50 ms; standalone launches have no explicit default, although Adaptive VRR delivery and image pools without a spare relief image enforce a 50 ms limit. For a focused stall reproduction, try `25` and include the log. See [presentation recovery](LIFECYCLE.md#pressure-and-recovery-policies) for deadline and fallback rules.

## Frame generation model

`mako_fg_mode` selects `"quality"`, `"balanced"` (default), `"performance"`, or `"extra-performance"`. The mode sets how often MAKO FG searches for motion. The interval can vary with the scene, including at 4× and above. Ultra Performance sets Flow Scale to 60% before the resolution adjustment and raises Quality or Balanced to Performance. Changing MAKO FG Mode rebuilds the private context during play. Lossless Scaling uses its own controls. `MAKO_FG_MODE` sets the mode in environment-only configuration. See [MAKO FG Mode](MAKO-FG.md#mako-fg-mode) for the preset intervals and [source timing](MAKO-FG.md#motion-reuse-and-source-timing) for the runtime behaviour.

`frame_generation_model` selects `"mako-fg"` (default) or `"lossless-scaling"` per profile, including AC/battery overrides. Missing fields use the current default; an explicitly saved value remains a choice, including values written by an earlier editor with a different default. The Decky and Qt model pickers present Lossless Scaling as **LSFG Quality** and **LSFG Performance**, which also write `performance_mode`; that lighter-model switch stays live. An unavailable LSFG backend falls back to bundled MAKO FG at startup without rewriting this field. The model actually initialized is fixed at process startup and remains pending across swapchain recreation until restart. `MAKO_FRAME_GENERATION_MODEL` sets it in environment-only mode. `MAKO_FG_PACKAGE` overrides the installed MAKO FG release with an absolute package directory for a test process. Without it, MAKO FG uses the release installed beside the Renderer; the override does not affect LS1 or Lossless Scaling. See [model setup](MAKO-FG.md).

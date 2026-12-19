# MAKO Renderer code map

This map identifies code owners and call boundaries. The behavior contracts remain in [Adaptive validation](ADAPTIVE-VALIDATION.md), [Runtime transitions](RUNTIME-TRANSITIONS.md), [Spatial scaling](SCALING.md), [WSI isolation](WSI-ISOLATION.md), and [Memory management](MEMORY-MANAGEMENT.md). For where the Renderer sits among Linux, Gamescope, Proton, and Vulkan, see the [graphics stack overview](GRAPHICS-STACK.md).

## Ownership from launch to present

| Concern | Owner | Boundary |
| --- | --- | --- |
| Profile parsing and defaults | `mako-common/src/configuration/` | Converts saved settings into validated Renderer configuration. |
| Process and Vulkan layer dispatch | `mako-render/src/entrypoint.cpp`, `instance.cpp` | Selects layer roles, devices, profiles, and application-owned Vulkan objects. |
| Gamescope observations | `mako-render/src/gamescope_hdr_feedback.cpp`, `instance.cpp` and `runtime_status.cpp` | Samples compositor state and reads [MAKO Decky’s per-game Steam limit](../../plugin/docs/BACKEND-ARCHITECTURE.md#steam-frame-limit) for Partitioned. `swapchain/profile.cpp` resolves the output limit without editing the profile. |
| X11 window observations | `mako-render/src/x11_presentation_target.*` | Checks Wine window nesting during surface negotiation and swapchain creation and reads desktop RandR refresh at swapchain creation. A private X Present queue provides completion times for pacing and Gamescope limiter detection without consuming the game's or WSI's events. |
| Sustained runtime health | `mako-render/src/runtime_health.*`, registered by `instance.cpp` under the existing presentation-diagnostics flag | Samples bounded proc/sysfs fields and canonical atomic memory counters on a worker; no frame requests, Vulkan calls, or recovery transitions. |
| Frame generation decisions | `mako-render/src/adaptive_scheduler.*`, `profile_update.hpp`, `presentation_policy.hpp` and `generated_frame_plan.hpp` | Adaptive owns its scheduler. [Partitioned](ADAPTIVE-VALIDATION.md#real-frame-limits-and-partitioned) uses Fixed’s frame budget with a real-frame cap and a separate output target. Both paths plan work and timestamps before Vulkan submission. |
| Swapchain state and transitions | `mako-render/src/swapchain/` | Owns the applied profile, private resources, recovery state, and game-owned swapchain boundary. |
| Spatial reconstruction | `mako-render/src/spatial_scaler.*`, `spatial_anti_aliasing.*`, and `spatial_scaling_policy.hpp` | Chooses geometry and records private anti-aliasing and scaling work without changing scheduler evidence. |
| Model execution | `mako-backend/` | Owns LSFG and LS1 resources and compute work behind the Renderer context; `context.hpp` defines the common context interface, and `mako_fg.cpp` is the client for the separate [MAKO FG](MAKO-FG.md) program. One LSFG context in `mako.cpp` owns imports, synchronization and submission for both Lossless Scaling models; it holds either the LSFG 3.1 chains or the LSFG 4.0 graph in `shaderchains/lsfg40.*`, chosen by the shader registry. |
| Qt Partitioned split | `mako-ui/src/partitioned_output.cpp` and `mako-ui/rsc/UI.qml` | Watches the [runtime status directory](RUNTIME-TRANSITIONS.md#context-records) for the newest live frame-generation context matching the applied profile. The game’s refresh and detected output limit update the preview independently of profile saves. |
| Qt model availability | `mako-ui/src/model_inspection.cpp` with `Backend` | Runs the canonical CLI inspector asynchronously; keeps per-family results separate, rejects stale responses, and never changes saved choices; it exposes failed, untested and branch-advice states for the Lossless Scaling notice. |
| Shader effects | The optional vkBasalt layer selected by `mako-launch` and MAKO Decky wrappers | Runs as a separate Vulkan layer; Renderer scaling and Frame Generation do not own its effect chain. |
| MAKO Overlay | `mako-render/src/performance_overlay.*`, `overlay_font.hpp`, and `nvidia_telemetry.*`, with snapshots and lifecycle in `swapchain/status.cpp` and `swapchain/present.cpp` | The Frame Generation layer owns the [overlay worker and copy](#mako-overlay). |
| Native Steam Remote Play | `scripts/mako_remote_play/`, `scripts/mako-remote-play`, and `mako-ui/src/remote_play.cpp` | One Python owner handles Steam file safety. Qt invokes the packaged command asynchronously; Decky bundles byte-identical bindings. Existing launchers and Renderer configuration owners retain feature and live-update policy. |

## Presentation files

`Swapchain` remains the sole state owner. Its presentation methods are grouped by the work they perform:

| File | Responsibility |
| --- | --- |
| `mako-render/src/swapchain/present.cpp` | Orchestrates one application present, including live feedback, pacing selection, and routing to real or generated delivery. |
| `mako-render/src/swapchain/present/admission.cpp` | Builds the Fixed, Partitioned or Adaptive plan, checks pipeline readiness and handles generated-image admission and recovery. |
| `mako-render/src/swapchain/present/generated_frames.cpp` | Submits and presents generated frames while preserving the requested, admitted, scheduled, and delivered counts. |
| `mako-render/src/swapchain/present/real_frames.cpp` | Presents native, scaled, and history-only real frames and records source-copy work. |
| `mako-render/src/swapchain/present/retirement.cpp` | Preserves upstream present fences and retires acquired images after a failed generation path. |
| `mako-render/src/swapchain/present_timing.hpp` | Bounds Renderer-owned Vulkan timing feedback, calibrates supported clocks, and supplies observed queue readiness to the shared ordered timeline. |
| `mako-render/src/swapchain/present/internal.hpp` | Shares only presentation-local diagnostics, timing, and image-barrier helpers. It owns no mutable state or policy. |

Keep new policy decisions in their existing policy or scheduler owner, and let `Swapchain::present()` consume the result. Keep live resource replacement in `swapchain/resources.cpp`, profile transitions in `swapchain/profile.cpp`, and runtime status in `swapchain/status.cpp`. A change that crosses those boundaries needs its corresponding contract test and the validation described in [Testing MAKO](../../TESTING.md).

## Anti-Lag at launch

`mako-launch` and Decky’s `wrapper_generation.py` call `mako-cli launch-profile -- COMMAND` before DXVK or VKD3D-Proton starts. The CLI reads the startup power source and calls `findLaunchProfile` in `mako-common/src/configuration/detection.cpp`. It scans arguments from last to first, skipping empty strings and options beginning with `-`. For each candidate, the helper skips excluded launchers, then tries the current profile for a selection-following stream, an explicit `MAKO_PROFILE`, the executable path, a Windows executable match and the process name, in that order. Only after the scan can `MAKO_PROFILE_FALLBACK` apply. The Decky wrapper can supply `MAKO_PROFILE` for a Steam app ID or matched process when the caller has no override.

Only `anti_lag=1` in the helper output triggers these exports. Missing tools, invalid configuration, environment-only mode and unmatched commands leave the caller’s settings alone.

- `DXVK_CONFIG="dxgi.maxFrameLatency = 1; d3d9.maxFrameLatency = 1; dxvk.latencySleep = True; dxvk.disableNvLowLatency2 = True; dxvk.enableNvLowLatency2 = False"`. The launcher appends the caller’s DXVK options so they take precedence.
- `VKD3D_SWAPCHAIN_LATENCY_FRAMES=1` when the caller has supplied no nonempty value.
- `MAKO_ANTI_LAG=1` to record that the launch requested these settings.

`mako-render/src/anti_lag.hpp` checks the engine name and version of the presenting device. A D3D12 game can also create a DXVK instance for DXGI. The presenting device determines whether the [overlay](CONFIGURATION-REFERENCE.md#anti-lag) reports DXVK’s latency sleep. MAKO classifies DXVK 2.6 through 3.1 as supporting it. DXVK 3.2 removed the sleep and ignores `dxvk.latencySleep` and `dxvk.disableNvLowLatency2`. Development builds that reported 3.2 between 16 October 2026 and the removal in early November also read as queue cap only. The launch options disable DXVK's `VK_NV_low_latency2` path using the names supported by older and newer builds. [Dynamic Cadence Recovery](ADAPTIVE-VALIDATION.md#dynamic-cadence-recovery) keeps its configured probe timer when the launch marker and a supported translation layer are present.

The `runtime-state-applied` record in `swapchain/profile.cpp` includes `anti_lag_applied`, `anti_lag_latency_sleep` for the presenting swapchain, and `dxvk_version` for the last DXVK instance seen in the process, or `none`.

The reported Final Fantasy VII Remake test at Fixed 3× and 40 real FPS found the queue cap felt more responsive with the same pacing and output. Hardware evidence for DXVK latency sleep, D3D12, Steady and Fractional was still pending when Anti-Lag was introduced.

## MAKO Overlay

`PerformanceOverlay` starts a worker on the first eligible present. It rasterizes and encodes the panel about ten times per second. The present thread records frames, uploads a new panel to an idle staging buffer when available, and copies it before the lower present in `queuePresentWithRetirementFence`. `liveStatusFacts()` supplies the same snapshot facts to the panel and Decky Live Status. `recordSkippedGeneratedFrames()` feeds the panel and Fixed diagnostics. See [memory management](MEMORY-MANAGEMENT.md) and [runtime transitions](RUNTIME-TRANSITIONS.md#transition-matrix) for copy-object lifetimes and the transfer-usage requirement.

The worker draws text and graph bars onto the panel at full opacity, including glyph antialiasing. The panel carries one opacity percentage for its background, text and graph. The worker builds the blend pipeline before publishing the first translucent panel and keeps it until the context ends.

The present thread copies the swapchain pixels under the panel into a storage image and uploads the panel when it changes. It passes the opacity to each blend dispatch as a four-byte push constant. `mako-render/src/shaders/overlay_blend.comp` composites in the output encoding, including PQ for HDR10, then the present thread copies the result back. `scripts/generate-overlay-blend-spirv.py` owns the embedded SPIR-V and shares generation and check code with the spatial-scaling generator in `scripts/embedded_spirv.py`.

Blending needs transfer reads from the swapchain format, compute support on the present queue’s family, and storage plus transfer support for the panel and backdrop format. The 8-bit and packed 10-bit paths use `R32_UINT`. The RGBA16F path uses `R16G16B16A16_SFLOAT`. If a requirement fails or blending becomes unavailable, MAKO logs `MAKO Overlay draws an opaque panel` and the present thread copies the panel at full opacity. [Allocation lifetimes](MEMORY-MANAGEMENT.md#resource-owners)

The FPS-only counter rounds the rate from the same one-second output-frame history as the detailed styles. Its worker skips system telemetry, shader and profile metadata, and the frame-time graph. The number sits in a padded panel with room for at least three digits and shares the rectangle's position and blend pipeline.

The horizontal bar uses one text row with a frame-time graph beside FPS. The worker samples the graph once per interior pixel and caps its width at 14 glyph advances or one eighth of the available row. It fits whole readings by priority, using shorter policy and shader labels below 56 text cells and restoring full labels when they fit. The worker places the selected readings in rectangle order, keeping one glyph cell between related fields and at least two between groups. It distributes spare width between groups. Text at either end has an inset of three glyph cells or 2% of the width, whichever is larger, capped at one sixteenth of the width for small windows. It reduces the font size when the output is too narrow for FPS and the graph or too short for one row. Each published raster carries its style, so live position edits use the matching rectangle position or bar edge while a redraw is pending. The bar spans the full swapchain width, flush with the first or last row of pixels.

The worker uses the device-specific sysfs reader on AMD. On NVIDIA it loads the driver's NVML library once and matches the GPU by the Vulkan device's PCI address. Each telemetry source fails independently. A failed redraw preserves the last panel, a failed copy omits the panel for that frame, and other overlay errors can stop the panel while the game continues. Disabling the overlay stops telemetry and copies.

`scripts/generate-overlay-font.py` owns the embedded font. Large starts at 14 px on an 800-line output and moves through 19, 24 and 32 px faces as height increases. Medium and Small choose the face nearest 75% and 50% of Large, respectively. Corner rectangles touch both selected edges. Top Center and Bottom Center touch the selected edge and centre the rectangle horizontally. Center centres it on both axes. Placement clips each dimension to the swapchain extent before computing its offset. The compositor can scale or letterbox the resulting game image on the display. [MAKO Overlay readings](CONFIGURATION-REFERENCE.md#mako-overlay)

## Deliberate large-file boundaries

`adaptive_scheduler.cpp` keeps cadence observation, workload probes, promotion, and output planning in one scheduler state owner. Its stage methods are forced inline into `planFrame()` in optimized builds. Splitting them across translation units would need the same hot-path property or measured CPU evidence. The scheduler returns a plan; it does not acquire images or own Gamescope feedback.

`entrypoint.cpp` holds the Vulkan loader entrypoints and the per-layer registries for instances, devices, surfaces, queues, swapchains, and retirement. Both compiled layer roles use that dispatch boundary. A future split must first give those registries an explicit lifetime owner and preserve lower-layer forwarding, surface provenance, and retirement under the existing WSI contracts. Splitting the file by function length while sharing anonymous global state would obscure those invariants. Keep optional vkBasalt shader configuration in the launcher and wrapper boundary; effect ordering and execution belong to that layer.

## GPU Headroom control

`gpu_headroom.hpp` owns the bounded utilization-to-source-cap controller. `runtime_health.cpp` owns the allowlisted exact-device reader and opt-in `GpuLoadMonitor`; Root shares at most four monitors by application device accounting identity. The first enabled presentation creates the monitor; a game that leaves Headroom Off makes no Headroom monitor allocation or DRM-device query and starts no worker or polling. Live Off immediately invalidates cached utilization and parks an existing worker without recurring wakeups; it does not wait for an already-started driver read on the presentation thread. Enabled workers publish one atomic, timestamped average and back off on missing or slow reads; they never call Vulkan. Presentation consumes only the latest value and combines the resulting cap with `RealFramePacer`. Fixed output deadlines use that effective cap; Adaptive retains its scheduler and generated capacity. Smooth Cadence source-cap/FIFO handoff ownership yields while headroom limits the source. No utilization reads occur on the present thread. Runtime status publishes only state transitions, while diagnostic samples are bounded to every two seconds.

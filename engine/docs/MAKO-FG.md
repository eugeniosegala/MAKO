# MAKO FG

MAKO FG is MAKO's default frame generation model. Select it under **Frame Generation → Frame Generation Model** in MAKO Decky or the Qt configuration app. The choice belongs to the selected game profile and its AC/battery settings, and new profiles and profiles without a saved model use MAKO FG. Changing the model requires a game restart. Unrelated live settings continue to work while a model change is pending.

Decky’s **Live Status** reports the running model. For model choices and warnings, see [MAKO Decky](../../plugin/docs/CONFIGURATION.md#frame-generation-model) or [MAKO Renderer Configuration](CONFIGURATION.md#frame-generation-model).

## Test a game

1. Close the game and select its profile in MAKO Decky or the Qt app.
2. Enable Frame Generation and choose **MAKO FG**. Start with Fixed **2×** and Scaling off, at 1280×720 or 1280×800 with a 30 FPS source cap. Those are starting conditions, not a resolution restriction.
3. Launch normally through the existing `mako-run %command%` Decky integration or `mako-launch %command%` standalone integration. Do not stack both launchers.
4. In Decky, check **Live Status → Frame Generation → Model: MAKO FG**. Renderer output also records `fg-model selected=MAKO FG VERSION source=release` (or the package's architecture under a `MAKO_FG_PACKAGE` override) and `mako-fg operation=context-open`. A saved selection alone does not prove successful generation.
5. Keep the same source cap, display settings and scene, then increase resolution and workload one change at a time, recording quality, responsiveness and frame-time behavior.

Native packages and Flatpak extensions each include one 64-bit MAKO FG program that serves both 32-bit and 64-bit games.

The program must use the game's graphics driver. For a 64-bit game started through its own dynamic linker, such as a self-contained AppImage bringing its own driver, the Renderer starts MAKO FG through that linker with the game's library search path and logs `mako-fg operation=host-launch`. Other games, including Proton and Flatpak games, start it directly. A 32-bit game with its own driver cannot run the 64-bit program through that linker.

The runtime accepts SDR (8-bit or high precision) and HDR (HDR10 as packed 10-bit or half-float PQ, and linear scRGB) frames. Frames other than 8-bit SDR are converted to and from a 10-bit working space around the model. It accepts ordered interpolation times, dimensions up to 8192 per axis and at most 3840×2160 pixels. Compatible packages support Flow Scale from 25% to 100%, changing motion-analysis resolution while leaving RGB reconstruction resolution unchanged.

Ultra Performance applies a 60% Flow Scale, active-policy capacity and MAKO Scaler to MAKO FG. MAKO FG's FP16 option selects half storage with FP32 arithmetic, plus half-precision pixel comparisons in its motion search on GPUs with FP16 arithmetic; full FP16 arithmetic is unsupported. Higher resolutions and multipliers increase cost. A successful launch does not establish quality, latency or throughput.

Flow Scale is available in both Decky and Qt and uses the existing private-context rebuild path. Higher values favor motion detail; lower values save GPU work. At 100%, a half-analysis package uses its original half grid; 50% approaches the quarter grid. Intermediate percentages produce stride-aligned intermediate grids, not a fixed choice between those two profiles. The motion search reaches a fixed number of grid cells, so on frames larger than 2560×1440 pixels the same percentage would build a larger grid that follows less of the same on-screen motion and costs more. MAKO Renderer therefore opens such contexts at the Flow Scale that gives the grid the setting has at 1440p: the selected value, including Ultra Performance's 60%, times the square root of 2560×1440 divided by the frame's pixels, never below 25%. For example, 80% opens at 53% and 100% at 67% for 3840×2160 frames; 1440p and smaller frames are unchanged. The rule follows the frames the game presents. Gamescope's scaling, including Steam's game resolution, happens after MAKO and leaves them unchanged. The MAKO Overlay shows both values, for example `Flow 80% > 53%`. The logged `flow_scale`, `analysis_width` and `analysis_height` report what was applied and allocated. `mako-cli` tools use the given Flow Scale unchanged.

New operator shaders declare Flow Scale support in the package capability metadata. Older packages retain their original behavior at 100% and reject other values explicitly. Set Flow Scale to 100% before rolling back to such a package. Keep the package, Renderer and shader versions together; do not replace shaders inside an existing immutable package.

Compatible direct-image packages pool motion input and reconstruct the generated output directly from the shared GPU images. This saves full-resolution float RGB conversions without changing trained weights or the selected analysis grid. The runtime reads the transport shader ABI before creating its descriptor layout, retains the older conversion path for archived packages and rejects unsupported declarations. A Renderer rollback requires its matching package. GPU profiling counts direct reconstruction under synthesis, so use complete GPU span when comparing versions.

## MAKO FG Mode

**MAKO FG Mode** sits under the model picker in MAKO Decky and the Qt app and applies live. At 2× and 3×, the presets use the following intervals for a full motion search.

| Mode | Normal interval at 2× and 3× | Between full searches |
| --- | --- | --- |
| **Quality** | Every real-frame pair | — |
| **Balanced** (default) | One pair in two | Corrects carried motion against the new real frame. Lighter filtering |
| **Performance** | One pair in three | Corrects carried motion; at 2× and 3× every third carried pair moves it forward unchanged. Lighter filtering |
| **Extra Performance** | One pair in four | Reuses carried motion at 2× and 3× while frames arrive evenly; corrects it otherwise. Lightest filtering |

Balanced at 2× and 3×, and Performance and Extra Performance at every multiplier, can carry motion up to two extra pairs when motion estimates agree and real-frame intervals stay within 1.5 times of each other; Balanced corrects twice for 30 FPS games. At 4× and above, Balanced corrects motion only when little of the scene changes. Quality searches every pair, except that from 45 FPS a pair after an agreeing search can reuse it. A mapped control that starts, stops, reverses or changes speed sharply forces a fresh search for that pair and the next two, as do scene cuts and large cadence changes. At display rates that are not a whole multiple of the game's, such as 60 FPS on 90 Hz, every mode keeps reusing motion.

Start with Balanced. Try Quality if fast reversals leave visible errors. Performance and Extra Performance free GPU time when the game struggles: about 5% to 10% and 20% to 25% less than Balanced on the model card's 1440p camera paths at 2× and 3×, with small quality losses; at 3×, Extra Performance loses more around fast-moving characters. Every mode reconstructs each output from the current two real frames. Ultra Performance uses at least Performance and sets Flow Scale to 60% before the resolution adjustment. [Motion reuse, source timing and measured GPU costs](#motion-reuse-and-source-timing)

## Record test frames

Record real game frames to evaluate frame generation on the same scene offline. Enable Frame Generation in the profile, then prepend `MAKO_RECORD_FRAMES=1` (burst) or `MAKO_RECORD_FRAMES=ring` (rolling) to the game's existing launch options. For example, a Decky burst launch uses this command.

```text
MAKO_RECORD_FRAMES=1 ~/.local/bin/mako-run %command%
```

Keep `mako-launch` if you use the standalone Renderer. The L3 + R3 shortcut requires MAKO Decky to be running with either launcher. The game also receives the button press.

| Mode | When to press L3 + R3 | What gets saved |
| --- | --- | --- |
| **Burst** (`MAKO_RECORD_FRAMES=1`) | Press before the action. Wait for the announced delay, then perform the motion during the recording window. | Frame generation pauses from the request until capture ends. By default the delay is 5 seconds (`MAKO_RECORD_FRAMES_DELAY`) and the recording lasts 3 seconds (`MAKO_RECORD_FRAMES_SECONDS`, up to 10). |
| **Rolling** (`MAKO_RECORD_FRAMES=ring`) | Press as soon as you see the problem. | Frame generation stays on. MAKO saves the most recent real frames, up to `MAKO_RECORD_FRAMES_SECONDS` (default 10, maximum 60) or the ring’s memory limit, whichever fills first. Continuous capture uses GPU and memory bandwidth. |

**Rolling memory limit.** In a 32-bit game each ring has a 256 MiB ceiling for frame data, including GPU copy buffers. `MAKO_RECORD_FRAMES_RING_GB=0.0625` lowers it to 64 MiB. At 1920×1080 with 8-bit colour, a 256 MiB ring can hold 24 recent frames plus eight copy buffers, about 0.4 seconds of history at 60 real FPS. Driver allocation sizes can reduce that count. In a 64-bit game the default frame history uses up to a quarter of system RAM, clamped to 4–64 GiB, with copy buffers allocated separately. At 2560×1440 and 60 real FPS, 4 GiB holds about 4.8 seconds of 8-bit frames.

MAKO declines a capture if it cannot fit three frames. If a rolling capture runs out of process memory, the recorder releases its frames and the game can continue. Decky reports the saved frame count, any drops, or the reason a request failed.

**Disk limits.** `MAKO_RECORD_FRAMES_MAX_GB` defaults to 40 GiB per recorder. Recreating the game’s swapchain starts a new recorder with a fresh budget. Each save reserves 2 GiB of free disk space. When space or budget runs low, a burst ends early and a rolling save keeps the newest frames that fit. After a save, MAKO deletes the oldest completed recordings to meet `MAKO_RECORD_FRAMES_KEEP_GB` (default 100 GiB). It always keeps the recording just saved.

**Find the recording.** By default, `~/.local/share/mako-render/captures/DATE-TIME-PROCESS/` contains the raw frames and `recording.json` with their presentation times and gaps. The Renderer uses `$XDG_DATA_HOME/mako-render/captures/` if `XDG_DATA_HOME` is set. Decky looks for the shortcut and status files under `~/.local/share/mako-render/captures/`, so both paths must resolve to the same directory for L3 + R3 to work.

The shortcut supports native Steam Input games without a virtual gamepad. If Steam’s button service is unavailable, Decky needs a readable virtual or physical gamepad with both stick buttons. [Recording shortcut ownership](../../plugin/docs/FRONTEND-ARCHITECTURE.md#recording-shortcut)

For offline evaluation, keep every second real frame as input for 2× or every fourth for 4×. The omitted frames provide the reference images. A steady source rate makes the comparison easier. Lower the game settings or use a sustainable cap if needed. Recordings stay on your device for local evaluation.

## Build and install locally

From this repository, after closing games that use MAKO:

```bash
pnpm --dir plugin run dev:host --ui --reload
```

`dev:host --ui --reload` builds and verifies both native Renderer architectures, the CLI and the Qt app, then reloads MAKO Decky. Update Flatpak extensions separately. Qt needs the [SteamOS development headers](BUILDING-FROM-SOURCE.md). `MAKO_OPENGL_INCLUDE_DIR` can point to cached compatible OpenGL headers. See [Decky packaging](../../plugin/docs/PACKAGING.md) for deployment options and [MAKO FG package checks](BUILDING-FROM-SOURCE.md#mako-fg) for native and Flatpak releases.

If a local release is selected, deployment installs it next to the Renderer. Source builds without `mako-fg-host` keep presenting real frames when a profile selects MAKO FG. For build flags and mandatory release checks, see [building with MAKO FG](BUILDING-FROM-SOURCE.md#mako-fg).

## Installed release

MAKO FG’s `release export`, `release select` and `release sync` commands maintain the local `engine/models/mako-fg/` tree. `versions.json` selects the version that packages install. MAKO FG owns the release history and publishes the program in binary form under the terms in `LICENSE`. The weights carry a non-commercial licence. Check the release-rights notice in the [public model card](mako-fg/MODEL_CARD.md) before distributing a build.

Each version includes weights and GPU shaders in `model/`, the 64-bit `mako-fg-host` in `runtime/x64/bin/`, `version.json`, a model card, artwork and licence. `MANIFEST.json` records file hashes, licence, distribution category and public-release clearance. The MAKO FG release command mirrors the [model card](mako-fg/MODEL_CARD.md#licence-and-terms), the platform guides for [Linux and SteamOS](mako-fg/LINUX.md) and [macOS](mako-fg/MACOS.md), and other documentation supplied by the selected release. Native and Flatpak packages install those files under `share/doc/mako-render/mako-fg/`.

`mako-backend/CMakeLists.txt` verifies the active version's model files and program against its `MANIFEST.json`, and the 64-bit build installs them in `mako-fg/` beside the 64-bit Renderer library, printing `MAKO FG: installing release VERSION`. The layer, `mako-cli` and the configuration app find the program with the same lookup, `ls::makoFgHostProgram` in `mako-common`, which also reaches the build's library directory, such as `lib64/`, from `bin/`. With `MAKO_REQUIRE_FG=ON`, it also requires `MANIFEST.json` to set `public_release_cleared`. Selecting MAKO FG then uses that release, and the log reports `fg-model selected=MAKO FG VERSION source=release`. `MAKO_FG_PACKAGE` (an absolute package directory, such as a MAKO FG native package or a release's `model/` folder) overrides it for a test process; the package must suit the installed program. `MAKO_FG_HOST` overrides the program path for a test process. Reinstall after selecting another version.

## Shader preparation

The first MAKO FG context on a new program, driver or GPU can pause swapchain setup while shaders compile. On a 12-thread Steam Machine with a NAVI33 GPU, the updated V1.28 program reduced cold compilation from 13.3 seconds to about 0.9 seconds by splitting refinement, thin-structure and static-overlay modules by stage and creating independent pipelines in parallel. Tested frames were byte-identical and generation speed was unchanged. Preparing both precisions took about 2 seconds on the idle test system.

In the original V1.28 build, one game took 12.8 seconds to open its first MAKO FG context and 0.08 seconds on the next launch. Preparation on that build took 28.8 seconds on the idle test system and 63 seconds alongside a compiler build. A cache can also contain shaders used by more than one release. In the tested downgrade from V1.28 to V1.27, only V1.27’s FP16 shaders recompiled (12.4 seconds), and switching back took 0.4 seconds.

### Prepare the native cache

Run `mako-cli prepare-mako-fg` before playing, or use the status and retry controls in [MAKO Renderer Configuration](CONFIGURATION.md#frame-generation-model) or [MAKO Decky](../../plugin/docs/CONFIGURATION.md#frame-generation-model). The native installer, the Qt app on opening, and MAKO Decky at startup and after Renderer installation also start preparation automatically. A game launched before preparation finishes compiles the shaders it still needs. Each Flatpak app fills its own cache inside its sandbox.

The command prepares FP16 and FP32 for each discrete GPU, falling back to integrated and then virtual GPUs when the preceding device type is absent. It opens 8-bit SDR and scRGB contexts and also prepares packed HDR10 where supported. A small 4× SDR run warms generation and motion correction. Frame size, Flow Scale, MAKO FG Mode and multiplier use the same shaders in the current runtime.

One preparation holds `prepare.lock` and records its progress and result in `prepared.json`. The command checks a ready record against the installed program and model hashes, the GPUs’ IDs, driver versions and pipeline cache UUIDs, the Renderer build, and the preparation variants and cache path. A matching record skips preparation. `--force` bypasses this record check, and `--background` requests idle CPU and I/O priority. An interrupted preparation can run again at the next start.

### Cache ownership and lifetime

MAKO uses `$XDG_CACHE_HOME/mako-render/mako-fg`, or `~/.cache/mako-render/mako-fg`, for both preparation and the MAKO FG process in native games. For `mako-fg-host`, it clears Steam’s per-game Mesa cache settings and sets `MESA_SHADER_CACHE_DIR` to that folder. For NVIDIA, it points `__GL_SHADER_DISK_CACHE_PATH` at the `nvidia/` subdirectory, sets `__GL_SHADER_DISK_CACHE_APP_NAME=mako-fg-host`, and clears `__GL_SHADER_DISK_CACHE_READ_ONLY_APP_NAME`. Each redirection preserves that driver’s disabled-cache setting and falls back to the inherited environment if its directory cannot be created. The game keeps its own cache settings. Portable tests cover NVIDIA environment forwarding. NVIDIA hardware cache reuse remains unverified.

MAKO retains the disposable cache on uninstall. With all games and preparation closed, you can delete it to force the next preparation or launch to rebuild it. A ready status reflects the preparation record. Use **Live Status** or the Renderer log to confirm Frame Generation in a running game.

## Configuration and runtime ownership

`frame_generation_model = "mako-fg"` selects MAKO FG in a native profile, and `MAKO_FRAME_GENERATION_MODEL` is its environment-only equivalent; the [configuration reference](CONFIGURATION-REFERENCE.md) lists every value. `MAKO_FG_PACKAGE` optionally overrides the installed release with a package directory for a test process; it does not override the saved model selection in the layer. CLI benchmarking/quality commands use that explicit package variable to select MAKO FG. A relative package path is rejected.

`mako-backend/src/context.hpp` owns the common internal context interface; `mako_fg.cpp` starts `mako-fg-host` once per process and selects the application GPU through it. `mako_fg_protocol.hpp` owns the Renderer's declaration of the socket messages; the program keeps its own, and packaging compares their versions. Image and timeline descriptors transfer once, including failure paths. Each context has its own socket, and every request waits for its reply, so generated work reaches the GPU in the same order as a direct call and the frame path takes no lock.

A 32-bit layer uses the same 64-bit program, which keeps the model and its driver out of a 32-bit game's address space. Vulkan shares memory and semaphores only within one driver, and a 32-bit driver can be a different build, so the Renderer compares the program's driver and device UUIDs with the game's and refuses a mismatch; the game then runs without MAKO FG.

A failed request reaches the Renderer's existing recovery as an error. A thread that sleeps on the host's socket notices a lost host at once, even when the game's threads are stuck, and signals the shared timeline so application work cannot wait on it forever. Later requests fail at once and the game continues with its real frames. The next present, or the next request a new swapchain makes, starts a replacement, up to three times per process, and rebuilds its context, which pauses that present briefly. Past that limit **Live Status** reports frame generation as stopped until the game restarts. On the Gamescope path a signalled render fence proves the program finished, so ordinary frames need no readiness round trip.

The host ends when the Renderer's process ends, however it ends, and the Renderer keeps no child process. Its environment has `LD_PRELOAD` removed, the layer-disabling variables of the backend instance set, and its shader cache moved to the [shared folder](#shader-preparation). Live frames remain on the GPU. All outputs in a generated batch currently complete together, and backend memory accounting is unavailable. The process-level backend stays fixed across profile changes and swapchain recreation until restart.

### Motion reuse and source timing

The Renderer measures the interval since the previous real frame accepted by the backend on the same cadence clock Adaptive uses. Generated and history-only batches both carry it; a new context resets the previous-frame timestamp. A first or non-increasing timestamp produces an unknown interval.

Host protocol 3 carries the interval as seconds in `Request::interval`; zero means unknown, and the request remains 176 bytes. Both native and Flatpak packaging require a matching `mako-fg-host`. The Renderer's declaration is [`mako_fg_protocol.hpp`](../mako-backend/src/mako_fg_protocol.hpp); MAKO FG owns the runtime policy.

The host classifies the last four known intervals as even when the longest is at most 1.1 times the shortest, uneven up to 1.5 times, and broken beyond that. A known current interval also needs a complete window without unknown entries; otherwise the pair solves fully. A current interval of zero retains the compatibility behavior of treating cadence as even. A hitch therefore forces full solves while it disrupts that window, rather than a fixed number of future pairs.

Between full searches, the host carries the previous motion field forward and keeps its static-overlay map. Balanced corrects it against the new frame; Performance also moves every third carried field forward unchanged at 2× and 3×, and Extra Performance reuses it at 2× and 3× while frames arrive evenly. Carried motion is scaled by the ratio of consecutive intervals, so an uneven cadence carries and corrects in one pass, as an even one does; reuse without correction still needs an even cadence. Correction takes two passes after a real frame without generated frames and in Balanced for 30 FPS games. At 4× and above, Balanced corrects only after sparse changes, and Performance and Extra Performance whenever recent estimates agree. Balanced, Performance and Extra Performance skip two smoothing filters, and Extra Performance skips motion re-selection at 4×. V1.31 has no separate thin-object search: at 3× and above, each generated frame picks its own motion among nearby candidates. See the [bundled model card](mako-fg/MODEL_CARD.md#architecture).

When a context starts, the host times equivalent ways to run its motion search and frame building on the GPU for its first 600 generated batches (about ten seconds at 60 real frames per second) and keeps the faster; every frame is the same either way, and `MAKO_FG_TUNE=0` keeps the defaults.

The [bundled model card](mako-fg/MODEL_CARD.md#evaluation) compares complete GPU cost for all four modes on one NAVI33 GPU, on rendered camera paths at 720p and 1440p and on a fixed synthetic pair at 1440p, at 80% Flow Scale. Game frame delivery and image quality need their own comparisons.

### Mapped controls

`fg_camera_input` and `fg_movement_input` name the controls that turn the camera and move the character. Both default to off, which reads no input. When either is set, the Renderer reads the matching evdev devices without grabbing them, so the game keeps every event. It summarises each real-frame interval as the time-weighted stick deflection, key direction, or mouse counts per millisecond, and sends that summary with the next generated or history-only batch. Each MAKO FG context keeps its own interval over the shared devices, so a retiring and a replacement swapchain presenting at once both receive every event, and an interval longer than one second restarts at rest. A mapped control without a readable device is reported as unmapped. The Renderer opens `/dev/input/event*` as the game's user. SteamOS lets the signed-in user read gamepads, keyboards and mice. Most desktop distributions grant that access only for gamepads, so a Mouse, WASD or Arrows mapping there reads nothing unless the user may read those devices, for example through the `input` group, which lets every program the user runs read keystrokes. The Qt app classifies connected devices from their sysfs capabilities with the Renderer's rules and warns on a mapped control whose device kind is connected but unreadable; a sandboxed Qt app cannot see the host's devices and does not warn. Steam Input's virtual gamepad appears while a game runs, and the Renderer finds new devices within two seconds, including one whose access udev grants a moment after it appears. Each change of mapping or readable devices writes one `MAKO Renderer: fg-input` log line.

`fg_camera_view` tells MAKO FG whether the game is played in third person or first person, or asks it to detect the view (`automatic`, the default). Every MAKO FG batch reports it, so a live change applies to the next batch. Third person protects a character that stays in place on screen while the camera turns. First person leaves that protection out, which keeps scenery, reticles and weapons sharper during fast turns. `automatic` sets `FrameInput::automaticView` instead of the first-person bit and asks the host to detect the view from the frames. A host that predates the field, or that cannot detect the view, keeps its third-person reconstruction.

Host protocol 3 carries the summary in fields only `Open` reads: `Request::period` holds the flags and the last four `times` slots hold camera and movement values. A Renderer without mapped controls leaves them zero, and a host that predates them ignores them, so the request stays 176 bytes. MAKO FG uses a start, stop, reversal or large speed change of a mapped control to solve motion afresh, without the previous pair's motion as its starting point, for that pair and the next two. Frames never depend on input alone, and a wrong mapping can only add full motion searches.

MAKO FG owns training and its native/PyTorch comparisons. MAKO Gym owns real-game trials, synchronization validation and full GPU-cost profiling. Follow their `docs/NATIVE.md`, `docs/MAKO-FG.md` and `docs/RENDER-PERFORMANCE.md`. Preserve the exact model, source, binary hashes, dependencies and raw evidence for each comparison. A one-game trial does not qualify all games, devices, resolutions, display paths or recovery behavior.

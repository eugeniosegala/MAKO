# MAKO FG

MAKO FG is the default frame generation model for **Fixed**, **Adaptive** and **Partitioned**. Choose it under **Frame Generation Model** on MAKO Decky’s **Frame-gen** tab or in Qt’s **Frame Generation** group. The choice is saved per game and power mode. Switching between MAKO FG and LSFG requires a game restart. Other live controls still work while the change is pending.

Decky’s **Live Status** reports the running model. For model choices and warnings, see [MAKO Decky](../../plugin/docs/CONFIGURATION.md#frame-generation-model) or [MAKO Renderer Configuration](CONFIGURATION.md#frame-generation-model).

## Test a game

1. Close the game and select its profile in MAKO Decky or the Qt app.
2. Enable Frame Generation and choose **MAKO FG**. Start with Fixed **2×** and Scaling off, at 1280×720 or 1280×800 with a 30 FPS source cap. Those are starting conditions, not a resolution restriction.
3. Launch normally through the existing `mako-run %command%` Decky integration or `mako-launch %command%` standalone integration. Do not stack both launchers.
4. In Decky, check **Live Status → Frame Generation → Model: MAKO FG**. Renderer output also records `fg-model selected=MAKO FG VERSION source=release` (or the package's architecture under a `MAKO_FG_PACKAGE` override) and `mako-fg operation=context-open`. A saved selection alone does not prove successful generation.
5. Keep the same source cap, display settings and scene, then increase resolution and workload one change at a time, recording quality, responsiveness and frame-time behavior.

Native packages and Flatpak extensions each include one 64-bit MAKO FG program that serves both 32-bit and 64-bit games.

The program must use the game's graphics driver. For a 64-bit game started through its own dynamic linker, such as a self-contained AppImage bringing its own driver, the Renderer starts MAKO FG through that linker with the game's library search path and logs `mako-fg operation=host-launch`. Other games, including Proton and Flatpak games, start it directly. A 32-bit game with its own driver cannot run the 64-bit program through that linker. On AArch64 the published `mako-fg-host` remains the x86-64 program; the Renderer starts it through FEX, preferring `droiddeck-fex` when that helper is present, and enables Vulkan thunks unless `FEX_THUNKS` is already set.

The runtime accepts SDR (8-bit or high precision) and HDR (HDR10 as packed 10-bit or half-float PQ, and linear scRGB) frames. Frames other than 8-bit SDR are converted to and from a 10-bit working space around the model. It accepts ordered interpolation times, dimensions up to 8192 per axis and at most 3840×2160 pixels. Compatible packages support Flow Scale from 25% to 100%, changing motion-analysis resolution while leaving RGB reconstruction resolution unchanged.

MAKO FG's FP16 option selects half storage with FP32 arithmetic, plus half-precision pixel comparisons in its motion search on GPUs with FP16 arithmetic; full FP16 arithmetic is unsupported. Higher resolutions and multipliers increase cost. A successful launch does not establish quality, latency or throughput.

## Menu text

In V1.33, all four modes help keep labels in place when the selection moves between menu rows. This works when the text reverses colour and when light text stays over a moving coloured highlight. The highlight may switch in a single step. Scrolling lists, faint highlights and moving backgrounds can still show some distortion.

## Flow Scale

Flow Scale applies live in both editors through a private context rebuild. Higher values favour motion detail. Lower values save GPU work without changing RGB output resolution. At 100%, a half-analysis package uses its original half grid. At 50%, it approaches a quarter grid. Intermediate values produce stride-aligned grids.

The motion search covers a fixed number of grid cells. Above 2560×1440 pixels, a larger grid costs more and covers less of the same on-screen motion. MAKO Renderer multiplies the selected Flow Scale (including Ultra Performance’s 60%) by `sqrt((2560 × 1440) / frame pixels)`, with a minimum of 25%. At 3840×2160, 80% becomes 53% and 100% becomes 67%. Inputs at or below the 1440p pixel count are unchanged.

The calculation uses the frames the game presents to MAKO, before Gamescope scales them. The MAKO Overlay shows both values, for example `Flow 80% > 53%`. The log reports the applied `flow_scale` and allocated `analysis_width` and `analysis_height`. `mako-cli` tools use the supplied Flow Scale unchanged.

New operator shaders declare Flow Scale support in the package capability metadata. Older packages retain their original behavior at 100% and reject other values explicitly. Set Flow Scale to 100% before rolling back to such a package. Keep the package, Renderer and shader versions together; do not replace shaders inside an existing immutable package.

## MAKO FG Mode

**MAKO FG Mode** sits under the model picker in MAKO Decky and the Qt app and applies live. At 2× and 3×, the presets use the following intervals for a full motion search.

| Mode | Normal interval at 2× and 3× | Between full searches |
| --- | --- | --- |
| **Quality** | Every real-frame pair | — |
| **Balanced** (default) | One pair in two | Corrects carried motion against the new real frame; twice for 30 FPS games |
| **Performance** | One pair in three | Corrects carried motion against the new real frame |
| **Extra Performance** | One pair in four | Reuses carried motion while frames arrive evenly; corrects it otherwise |

At 2× and 3×, Balanced and Performance can carry motion up to two extra pairs when motion estimates agree and real-frame intervals stay within 1.5 times of each other. At 4× and above, Balanced corrects a pair instead of searching only when little of the scene changes, while Performance and Extra Performance correct every carried pair. Quality searches every pair, except that from about 40 FPS a pair after an agreeing search can reuse it. In every mode, a [mapped control](#mapped-controls) that starts, stops, reverses or changes speed sharply makes MAKO FG search afresh for a few pairs.

Start with **Balanced** and **80% Flow Scale**, the defaults in MAKO. Try Quality if fast changes of direction leave visible trails. If GPU time is tight, try Performance or Extra Performance and check moving edges for artifacts. Every mode reconstructs each output from the current two real frames. [Ultra Performance](CONFIGURATION-REFERENCE.md#performance-and-device-selection) uses at least Performance and sets Flow Scale to 60% before the resolution adjustment. [Motion reuse, source timing and measured GPU costs](#motion-reuse-and-source-timing)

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

`dev:host --ui --reload` builds and verifies both native Renderer architectures, the CLI and the Qt app, then reloads MAKO Decky. Update Flatpak extensions separately. Qt needs the [SteamOS development headers](BUILDING-FROM-SOURCE.md). `MAKO_OPENGL_INCLUDE_DIR` can point to cached compatible OpenGL headers. See [Decky packaging](../../plugin/docs/PACKAGING.md) for deployment options.

When a release is staged, native deployment copies the program and model beside the 64-bit Renderer. If multiple releases are staged, [check which one the deployment script copies](../../plugin/docs/PACKAGING.md#native-model-and-qt-iteration) before comparing results. Source builds without `mako-fg-host` keep presenting real frames when a profile selects MAKO FG. For build flags and the mandatory native and Flatpak package checks, see [building with MAKO FG](BUILDING-FROM-SOURCE.md#mako-fg).

## Installed release

MAKO FG’s `release export`, `release select` and `release sync` commands maintain the local `engine/models/mako-fg/` tree. `versions.json` selects the version that packages install. MAKO FG owns the release history and publishes the program in binary form under the terms in `LICENSE`. The weights carry a non-commercial licence. Check the release-rights notice in the [public model card](mako-fg/MODEL_CARD.md) before distributing a build.

Each version includes weights and GPU shaders in `model/`, the 64-bit `mako-fg-host` in `runtime/x64/bin/`, `version.json`, a model card, artwork and licence. `MANIFEST.json` records file hashes, licence, distribution category and public-release clearance. The MAKO FG release command mirrors the [model card](mako-fg/MODEL_CARD.md#licence-and-terms), the platform guides for [Linux and SteamOS](mako-fg/LINUX.md) and [macOS](mako-fg/MACOS.md), and other documentation supplied by the selected release. Native and Flatpak packages install those files under `share/doc/mako-render/mako-fg/`.

`mako-backend/CMakeLists.txt` verifies the active version's model files and program against its `MANIFEST.json`, and the 64-bit build installs them in `mako-fg/` beside the 64-bit Renderer library, printing `MAKO FG: installing release VERSION`. The layer, `mako-cli` and the configuration app find the program with the same lookup, `ls::makoFgHostProgram` in `mako-common`, which also reaches the build's library directory, such as `lib64/`, from `bin/`. With `MAKO_REQUIRE_FG=ON`, it also requires `MANIFEST.json` to set `public_release_cleared`. Selecting MAKO FG then uses that release. `MAKO_FG_PACKAGE` (an absolute package directory, such as a MAKO FG native package or a release's `model/` folder) overrides it for a test process; the package must suit the installed program. `MAKO_FG_HOST` overrides the program path for a test process. Reinstall after selecting another version.

Compatible direct-image packages pool motion input and reconstruct the generated output directly from the shared GPU images. This saves full-resolution float RGB conversions without changing trained weights or the selected analysis grid. The runtime reads the transport shader ABI before creating its descriptor layout, retains the older conversion path for archived packages and rejects unsupported declarations. A Renderer rollback requires its matching package. GPU profiling counts direct reconstruction under synthesis, so use complete GPU span when comparing versions.

## Shader preparation

The first MAKO FG context on a new program, driver or GPU can pause swapchain setup while shaders compile. Measured with V1.28 on a 12-thread Steam Machine with a NAVI33 GPU, cold compilation took about 0.9 seconds and preparing both precisions about 2 seconds on an idle system. One cache can hold the shaders of several releases: in a tested downgrade from V1.28 to V1.27, only V1.27’s FP16 shaders recompiled, and switching back took 0.4 seconds.

### Prepare the native cache

Run `mako-cli prepare-mako-fg` before playing, or use the status and retry controls in [MAKO Renderer Configuration](CONFIGURATION.md#frame-generation-model) or [MAKO Decky](../../plugin/docs/CONFIGURATION.md#frame-generation-model). The native installer, the Qt app on opening, and MAKO Decky at startup and after Renderer installation also start preparation automatically. A game launched before preparation finishes compiles the shaders it still needs. Each Flatpak app fills its own cache inside its sandbox.

The command prepares FP16 and FP32 for each discrete GPU, falling back to integrated and then virtual GPUs when the preceding device type is absent. It opens 8-bit SDR and scRGB contexts and also prepares packed HDR10 where supported. A small 4× SDR run warms generation and motion correction. On compatible hosts it prepares both Off and the shader shared by all enabled Motion Boost levels. One history update in the scRGB context covers the internal format shared by both HDR encodings. Frame size, Flow Scale, MAKO FG Mode and multiplier use the same shaders in the current runtime.

After a native installation, Decky and the standalone installer request a fresh background preparation even for a replacement with the same version number. The new CLI waits for any earlier preparation to finish before writing the shared record. When replacing a Decky ZIP, apply the bundled Renderer update in Decky and restart any game still using the previous Renderer. Ordinary Decky and Qt startup can reuse a matching record. The graphics driver can reuse identical compiled shaders across updates.

One preparation holds `prepare.lock` and records its progress and result in `prepared.json`. The command checks a ready record against the installed program and model hashes, the GPUs’ IDs, driver versions and pipeline cache UUIDs, the Renderer build, and the preparation variants and cache path. A matching record skips preparation. `--force` bypasses this record check, and `--background` requests idle CPU and I/O priority. An interrupted preparation can run again at the next start.

### Cache ownership and lifetime

MAKO uses `$XDG_CACHE_HOME/mako-render/mako-fg`, or `~/.cache/mako-render/mako-fg`, for both preparation and the MAKO FG process in native games. For `mako-fg-host`, it clears Steam’s per-game Mesa cache settings and sets `MESA_SHADER_CACHE_DIR` to that folder. For NVIDIA, it points `__GL_SHADER_DISK_CACHE_PATH` at the `nvidia/` subdirectory, sets `__GL_SHADER_DISK_CACHE_APP_NAME=mako-fg-host`, and clears `__GL_SHADER_DISK_CACHE_READ_ONLY_APP_NAME`. Each redirection preserves that driver’s disabled-cache setting and falls back to the inherited environment if its directory cannot be created. The game keeps its own cache settings. Portable tests cover NVIDIA environment forwarding. NVIDIA hardware cache reuse remains unverified.

MAKO retains the disposable cache on uninstall. With all games and preparation closed, you can delete it to force the next preparation or launch to rebuild it. A ready status reflects the preparation record. Use **Live Status** or the Renderer log to confirm Frame Generation in a running game.

## Configuration and runtime ownership

`frame_generation_model = "mako-fg"` selects MAKO FG in a native profile, and `MAKO_FRAME_GENERATION_MODEL` is its environment-only equivalent; the [configuration reference](CONFIGURATION-REFERENCE.md) lists every value. The [`MAKO_FG_PACKAGE` override](#installed-release) changes which package MAKO FG loads, not the saved model selection in the layer; CLI benchmarking and quality commands use it to select MAKO FG. A relative package path is rejected.

`mako-backend/src/context.hpp` owns the common internal context interface; `mako_fg.cpp` shares one `mako-fg-host` across the process and selects the application GPU through it. `mako_fg_protocol.hpp` owns the Renderer's declaration of the socket messages; the program keeps its own. Native packaging runs `mako-fg-host --protocol` and rejects a different version, and the Renderer refuses a program whose protocol or request size differs when it connects. Image and timeline descriptors transfer once, including failure paths. Each context has its own socket, and every request waits for its reply, so generated work reaches the GPU in the same order as a direct call and the frame path takes no lock.

A 32-bit layer uses the same 64-bit program, which keeps the model and its driver out of a 32-bit game's address space. Vulkan shares memory and semaphores only within one driver, and a 32-bit driver can be a different build, so the Renderer compares the program's driver and device UUIDs with the game's and refuses a mismatch; the game then runs without MAKO FG.

The host ends when the Renderer's process ends, however it ends, and the Renderer keeps no child process. Its environment has `LD_PRELOAD` removed, the layer-disabling variables of the backend instance set, and its shader cache moved to the [shared folder](#shader-preparation). Live frames remain on the GPU. All outputs in a generated batch currently complete together, and backend memory accounting is unavailable. The process-level backend stays fixed across profile changes and swapchain recreation until restart.

MAKO FG owns training and its native/PyTorch comparisons. MAKO Gym owns real-game trials, synchronization validation and full GPU-cost profiling. Follow MAKO FG's `docs/NATIVE.md` and MAKO Gym's `docs/MAKO-FG.md` and `docs/RENDER-PERFORMANCE.md`. Preserve the exact model, source, binary hashes, dependencies and raw evidence for each comparison. A one-game trial does not qualify all games, devices, resolutions, display paths or recovery behavior.

### Host loss and recovery

A watcher monitors the host socket independently of the game threads. On loss it signals the shared timeline to release waiting application work. The host exits if the GPU can no longer finish its work, as after a GPU reset. A failed exchange permanently invalidates that context so a late reply cannot be mistaken for the next one. Context setup allows 120 seconds for a reply. Subsequent socket reads use a three-second timeout. On the Gamescope path a signalled render fence proves completion, so ordinary frames need no readiness round trip.

The Renderer keeps presenting real frames. Once its render fence and spatial work are clear, `Swapchain::recoverLostBackend()` in [admission.cpp](../mako-render/src/swapchain/present/admission.cpp) synchronously rebuilds the private resources. That present waits for the rebuild. Generation resumes on a later frame after history warm-up.

- **Per process.** [`MakoFG::replaceHost()`](../mako-backend/src/mako_fg.cpp) allows three replacement attempts. A new swapchain can also start a replacement. If another swapchain has already replaced the lost host, the old context can use the new host for its rebuild without spending another attempt.
- **Per swapchain.** Recovery attempts start at least two seconds apart after an exception. Four consecutive exceptions or refusal at the process limit stop recovery. **Live Status** reports that Frame Generation stopped and the game needs a restart.

### Motion reuse and source timing

The Renderer measures the interval since the previous real frame accepted by the backend on the same cadence clock Adaptive uses. Generated and history-only batches both carry it; a new context resets the previous-frame timestamp. A first or non-increasing timestamp produces an unknown interval.

Host protocol 3 carries the interval as seconds in `Request::interval`; zero means unknown, and the request remains 176 bytes. Schedule requests also carry the [mapped controls](#mapped-controls) in fields that only `Open` otherwise reads; without a mapped control they stay zero, which the host treats as no input. Each schedule reply carries a view value that the Renderer ignores. The Renderer's declaration is [`mako_fg_protocol.hpp`](../mako-backend/src/mako_fg_protocol.hpp); MAKO FG owns the runtime policy.

The host classifies the last four known intervals as even when the longest is at most 1.1 times the shortest, uneven up to 1.5 times, and broken beyond that. A known current interval also needs a complete window without unknown entries; otherwise the pair solves fully. A current interval of zero retains the compatibility behavior of treating cadence as even. A hitch therefore forces full solves while it disrupts that window, rather than a fixed number of future pairs.

Between full searches, the host carries the previous motion field forward and keeps its static-overlay map; [MAKO FG Mode](#mako-fg-mode) sets when a carried pair is corrected against the new frame or reused. Carried motion is scaled by the ratio of consecutive intervals, so an uneven cadence carries and corrects in one pass, as an even one does; reuse without correction still needs an even cadence. Correction takes two passes after a real frame without generated frames and in Balanced for 30 FPS games. At 4× and above, Balanced corrects only after sparse changes, and Performance and Extra Performance correct every carried pair. Every mode builds generated frames with the same reconstruction. At 4× and above, a separate stage places thin moving objects at each generated time and can skip its search for a few stable pairs when the last one found no thin detail. See the [bundled model card](mako-fg/MODEL_CARD.md#architecture).

When a context starts, the host times equivalent ways to run its motion search and frame building on the GPU for its first 600 generated batches (about ten seconds at 60 real frames per second) and keeps the faster; every frame is the same either way. `MAKO_FG_TUNE=0` keeps the defaults, and a profiled context keeps them unless `MAKO_FG_TUNE=1`.

Spectral Edge v2 derives motion vectors from consecutive rendered frames and their timing. V1.33 groups pixel calculations, reuses samples and combines shader passes. Steam Deck testers reported improvements over V1.30. The [measured comparison](mako-fg/MODEL_CARD.md#gpu-performance) covers an AMD Steam Machine at 80% Flow Scale. The 2× table reports time per generated frame across three clips. The 4× example times all three generated frames in one driving scene.

### Mapped controls

**Camera Control (Optional)** (`fg_camera_input`) and **Movement Control (Optional)** (`fg_movement_input`) tell MAKO FG when to recheck motion. When a mapped control starts, stops, reverses or changes speed sharply, [V1.33](mako-fg/LINUX.md) searches the current pair and the next two afresh. The frames themselves determine how far objects moved. This costs extra GPU time. If trails get worse, set both controls to **Off** (the default). With both off, MAKO opens no input device and sends no mapped input.

A background thread finds and opens matching `/dev/input/event*` devices as the game’s user without grabbing them. The game still receives every event. Each generated or history-only batch reads available events without blocking and carries the interval’s mean stick deflection, key direction or mouse speed. [Probe lifetime](LIFECYCLE.md#periodic-and-change-driven-probes)

A mapping needs read access to the device. On desktops where only gamepads are readable, Mouse, WASD and Arrows have no effect. Qt warns about unreadable devices. Each change of mapping or readable devices writes one `MAKO Renderer: fg-input` log line.

### Motion Boost

With **MAKO FG** selected, use the **Motion Boost** slider below the movement and camera controls. Move from **Off** (default) to **Medium**, **Strong** or **Extreme** while playing. If the game runs below 45 real FPS, try Medium first. Higher levels soften moving detail in generated frames. The effect adjusts to the frame resolution. Off preserves normal rendering at every resolution. Motion Boost works without mapped controls and does not reduce input latency. It requires a compatible runtime.

The per-game key is `fg_motion_boost`. Its values are `off`, `medium`, `strong` and `extreme`. Older profiles using `mild` load as Medium. The selection applies to every generated frame for a given pair. The first live enable can take a moment while the runtime prepares the effect. Older hosts, including the original V1.33 host, ignore this setting.

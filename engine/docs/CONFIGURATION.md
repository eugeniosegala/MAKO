# Configuration

**MAKO Renderer Configuration** (`mako-ui`) saves automatically. Options marked **Restart** need a game restart. MAKO Decky shares the same profiles; edit them in one UI at a time.

## Quick start

1. Open **MAKO Renderer Configuration** from the application launcher or run `~/.local/bin/mako-ui`.
2. Create or select a profile and choose Frame Generation, Scaling, Shaders or a combination.
3. Start the game, choose **Detect Running Game…** and [save the match](#profiles). Copy the full command from **Profile Matching Saved**.
4. Close the game, paste the command into **Steam Properties > General > Launch Options** and relaunch. You can close the configuration window during play.

For manual matching, terminal commands and Flatpaks, see [launch options](#native-launch-options).

The top of the settings pane shows the MAKO Renderer version and release codename, for example `v5.5.0 - deep-sea`. A manual source build shows just the version when its release notes describe a different version; the fast SteamOS builder and MAKO Decky's local test packages name the release in progress instead.

Under **Support MAKO**, choose **Open Ko-fi** to visit the support page or **Show QR Code** to scan it with your device. The section starts expanded and remembers when you collapse it.

## MAKO FG availability

Release packages include MAKO FG. If a source build lacks `mako-fg-host`, **MAKO FG** is greyed out. When the selected model or its fallback needs MAKO FG, **Frame Generation Model** warns that the game will show only real frames. Installing MAKO FG restores the saved choice.

## Lossless Scaling availability

**MAKO FG, MAKO Scaler and Shaders work without Lossless Scaling.** Only the Lossless Scaling frame generation model and LS1 require it. The editor stays available without it, and you can always select LSFG 3.1 Quality, LSFG 3.1 Performance, LSFG Next, LS1 Quality and LS1 Performance.

Warnings appear beside **Frame Generation Model** or **Scaling Method** for the profile and power mode you're editing. Qt keeps your choice. If the DLL is missing or a model fails to load, the Renderer tries MAKO FG for LSFG or [MAKO Scaler for LS1](#scaling). A separate notice indicates an inconclusive check or compatible but untested shaders. If MAKO recommends `lsfg-vk`, select that branch under **Lossless Scaling > Properties > Betas**. If it recommends Lossless Scaling's default version, opt out of the beta there.

**LSFG Next** is the Lossless Scaling model after LSFG 3.1. It runs only when your Lossless Scaling version includes it and MAKO can load it; otherwise MAKO FG runs and **Frame Generation Model** suggests updating Lossless Scaling, trying another Steam branch, or choosing LSFG 3.1. Each LSFG model has its own check.

Restart the game to switch between MAKO FG, LSFG 3.1 and LSFG Next. Qt still checks the frame generation choice at `0x` when Frame Generation is enabled. Ultra Performance uses MAKO Scaler and hides the LS1 warning.

The first LSFG launch may need to compile pipelines. [LSFG pipeline cache](SCALING.md#lossless-scaling-inspection)

## Profiles

**Create New Profile** copies the selected profile’s settings, matches, power modes, and shaders. Use **Rename Profile** or **Delete Profile** to manage copies. You can reset **Default** but cannot rename or delete it.

**Reset to Defaults** restores the selected profile’s Renderer defaults, removes separate power settings, turns off Shaders, restores the default sharpening and anti-aliasing, and unticks every effect. It keeps the profile name, process matches, shared DLL and FP16 settings, and global launch settings. Custom shader registrations and shader parameter adjustments are kept. MAKO Decky’s per-profile settings, including MangoHud, return to their defaults.

The profile list and MAKO Overlay use the game names saved by MAKO Decky. Renaming a profile updates its saved and displayed names. Duplicate labels include the saved name in brackets, for example **Dolphin (game-3172004768)**.

The profile list selects the profile you edit. In **Detect Running Game…**, choose **Open or Create Game Profile** to create a profile for the game, or **Link Game to Selected Profile** to use the profile you are editing. If the game already matches a profile, either button opens that profile. If detection fails, use **Show all applications** or manually add the executable that renders the game.

### AC and battery settings

Under **Power Profiles**, enable **Separate power settings**, then choose Handheld, Docked, or Base under **Editing settings for**.

Battery selects Handheld; charging selects Docked without requiring a dock. An external display alone does not switch sets. Base applies if startup power detection fails or separate settings are off. DLL, FP16, Shaders, and launcher settings stay shared; normal live/restart rules apply.

### Launcher exclusions

Known launchers and helpers are excluded so their child games can match normally. If detection finds only a launcher, wait for gameplay and try again.

## Native Steam Remote Play

On the receiving device, close streams and select **Override Remote Play**. Choose a saved profile before streaming. **Restore Steam Client** removes the override; **Refresh** checks its status. See the [Remote Play guide](../../plugin/docs/REMOTE-PLAY.md) for setup and limits.

## Profile settings

### Frame Generation

Turn on **Enable Frame-gen (Restart)** before launching. Choose `0x` or move Partitioned's **Real FPS** slider to the far right to pause generation and its FPS caps. Choose a multiplier or Real FPS again to resume.

**MAKO’s Real FPS Limit** counts only frames the game renders. At 2×, a limit of 45 real FPS allows 45 real + 45 generated. **Steam’s frame limit** in Gaming Mode applies to the combined output in Fixed, Adaptive and Partitioned. A 90 FPS Steam limit allows up to 90 displayed FPS even on a 120 Hz screen. A counter measured before display can read higher.

| Control | What it does |
| --- | --- |
| **Frame Generation Type** | **Fixed** requests the same multiplier for every real frame. **Adaptive** varies generation toward **Target FPS**. New Adaptive profiles default to Steady. Existing Adaptive profiles keep their settings. **Partitioned** lets you choose **Real FPS** and generates the remaining frames up to the display refresh or a lower detected Steam limit. |
| **Fixed Multiplier** | Requests 2×–5× output. Start at 2×. |
| **Real FPS** | A new Partitioned split starts at half the available output, rounded to a whole FPS. Slide left for more generated frames or right for more real frames in 1 FPS steps. One more right-arrow press at the last value pauses generation. A lower **Real FPS Limit** takes precedence. [How to read the split](#reading-the-partitioned-split) |
| **Target FPS** | Adaptive varies generation toward it (10–1000), up to **Maximum Adaptive Multiplier** (2x–5x). |
| **Match Display Refresh Rate** | Uses the display's refresh as the Adaptive target: Gamescope's in Gaming Mode, updated live. In Desktop Mode, X11 games use the game window's display rate, read when the game starts or rebuilds its output. **Fallback Target FPS** applies when neither is known. Turn matching off to edit the target. |
| **Steady Base Cap** | Adaptive only, and the default there. Initially caps real FPS at half the target for even, whole-number cadence; may reduce responsiveness. Turning on **Fractional Adaptive** turns it off and keeps more real frames, but delivery may feel less even. |
| **Real Frame Priority** | Low–Very High select a Fractional real-FPS cap; higher priority allows more real FPS. **Automatic** adds no priority cap. |
| **Real FPS Limit** | Under **Advanced Settings** for all three types. Choose **Off** (default) or 1–1000 real FPS. Partitioned uses the lower of this limit and **Real FPS**. In Fractional Adaptive, a game holding 70 real FPS can reach a 100 FPS target with 30 generated FPS. Steady Base Cap or an explicit Real Frame Priority overrides the limit, as shown beside the control. |
| **Auto-disable Frame Generation by Refresh Rate** | In **Advanced Settings**, turn this on to reveal **Refresh Rate Threshold**. At or below that display refresh rate, MAKO pauses generation and releases Adaptive caps. It uses Gamescope’s refresh rate or, for desktop X11 games, the rate of the game window’s display. **Real FPS Limit** and Partitioned’s **Real FPS** still apply. |
| **Smooth Cadence** | Favours consistent delivery; compare on/off for responsiveness. |
| **Gamescope VRR** | Follows Steam, or temporarily requests VRR on/off on a supported display during play. |

Raising the Fixed multiplier or Adaptive ceiling, or lowering Partitioned’s **Real FPS**, can briefly pause the game while it rebuilds its swapchain. If a restart is needed, the MAKO Overlay shows the pending setting. To avoid the rebuild, choose the highest multiplier or lowest real FPS you expect to use before launch.

#### Reading the Partitioned split

Blue shows real frames. Purple segments show generated frames. On a 120 Hz display, choosing 50 real FPS leaves room for 70 generated FPS. The expected ratio is 2.4×. With **Steam limit 90 FPS**, the same 50 real FPS leaves room for 40 generated FPS (1.8×). At 50 FPS or below, Steam’s limit leaves no room for generation. Grey marks output the saved multiplier cannot fill.

For the selected profile, Qt uses the running game’s refresh and any lower Steam limit reported by MAKO Renderer. MAKO Decky can relay Steam’s limit in Gaming Mode even with VRR on. Without Decky, Qt relies on Gamescope feedback and can miss a lower limit on ordinary X11 surfaces with active VRR.

Before launch or without [Renderer feedback](ADAPTIVE-VALIDATION.md#real-frame-limits-and-partitioned), Qt uses the configuration window’s screen refresh, or 120 Hz if unknown. Editing the split or **Real FPS Limit** saves the smallest multiplier that can fill the display, up to 5×. Changing Steam’s limit leaves both the saved real FPS and the multiplier intact.

#### Pacing and recovery

**Smooth Cadence** and **Gamescope VRR** apply to all three types. Select **Adaptive** and turn on **Fractional Adaptive** to show **Real Frame Priority**.

In [eligible Zink games](ADAPTIVE-VALIDATION.md#zink-fifo-pacing), Fixed can pace real frames at the Gamescope refresh divided by the multiplier, for example 60 real FPS at 2× on a 120 Hz display. Leave **Real FPS Limit** and **Dynamic Cadence Recovery** off for this pacing. Fractional Adaptive can use it too with a matching target, **Automatic** priority, **Smooth Cadence** and a stable multiplier.

With **Fractional Adaptive** and **Automatic** priority, the game can exceed the target on real frames alone if the manual limit allows it. After a heavy scene, MAKO can [recover real FPS](ADAPTIVE-VALIDATION.md#sources-held-by-mako) without Dynamic Cadence Recovery.

For games that switch between 30 FPS cutscenes and 60 FPS gameplay on a 60 Hz display, try Fractional Adaptive with a 2× ceiling, a 60 FPS target and **Dynamic Cadence Recovery**. Its probes can briefly lower FPS. **Auto-disable Frame Generation by Refresh Rate** responds to display Hz and cannot detect this gameplay change.

If a game [interpolates its own frames](../../plugin/docs/CONFIGURATION.md#games-that-interpolate-their-own-frames), set its frame rate to the refresh divided by the Fixed multiplier. For example, use 40 FPS at 3× on a 120 Hz display.

#### Proton offscreen windows

`mako-launch` automatically applies a Wine workaround that allows generated frames to reach the screen in affected Proton 8 and 9 games. It takes effect on the first launch with the updated launcher; restart an already running game to receive it.

If this causes display problems, preserve the rest of your launch command and opt out with:

```text
WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK=0 ~/.local/bin/mako-launch %command%
```

When MAKO detects Wine's hidden copy window, it keeps the native X11 surface and suspends Scaling and Frame Generation for that window. Both features can resume when the game recreates a visible surface.

If either feature remains unavailable or output looks unchanged despite a higher FPS counter, try another Proton version or window mode. Proton 7 lacks this switch, other versions can use different offscreen paths, and MAKO cannot detect every case. Direct Flatpak users must apply the [app environment setup](FLATPAK-GUIDE.md). See [Wine offscreen windows](WSI-ISOLATION.md#wine-offscreen-windows) for version and detection limits.

### Frame Generation Model

Select **MAKO FG**, **LSFG Next**, **LSFG 3.1 Quality**, or **LSFG 3.1 Performance** in the Frame Generation group. MAKO FG is the default unless the profile saves an LSFG model. The choice is saved per game and per power mode. Switching between MAKO FG, LSFG 3.1 and LSFG Next requires a game restart; switching between LSFG 3.1 Quality and LSFG 3.1 Performance applies live. LSFG Next needs a Lossless Scaling version that includes it; see [Lossless Scaling availability](#lossless-scaling-availability).

**MAKO FG Mode** applies live. Start with **Balanced**. Choose **Quality** if fast turns show artifacts, or try **Performance** or **Extra Performance** to reduce GPU work. At 4× and above, savings depend on the scene. Ultra Performance offers only Performance and Extra Performance. [Mode behaviour and limits](MAKO-FG.md#mako-fg-mode)

To help Spectral Edge v2 respond to sudden turns or movement, set **Camera Control (Optional)** and **Movement Control (Optional)** to the inputs you use in the game. Both apply live. Qt warns if it cannot read a device. If GPU cost or ghosting increases, return both to **Off** (the default). [Mapped controls](MAKO-FG.md#mapped-controls)

With **MAKO FG** selected, use the **Motion Boost** slider below the movement and camera controls. Move from **Off** (default) to **Medium**, **Strong** or **Extreme** while playing. If the game runs below 45 real FPS, try Medium first. Higher levels soften moving detail in generated frames. The effect adjusts to the frame resolution. Off preserves normal rendering at every resolution. Motion Boost works without mapped controls and does not reduce input latency. It requires a compatible runtime.

The **MAKO FG Shaders** section after **Remote Play** shows the status of the cache that every profile shares: **Ready**, **Preparing** with progress, **Not prepared**, or **Failed**. A failure reason appears below the status description. Choose **Prepare now** to start or retry. The native installer and configuration app start preparation in the background. From a terminal, you can run `mako-cli prepare-mako-fg` before playing, including after a graphics driver update. The section is hidden in the Flatpak build of the configuration app and when MAKO FG is missing. [Cache and command details](MAKO-FG.md#shader-preparation)

LSFG 3.1 Performance lowers GPU cost but can increase ghosting. Ultra Performance forces it for LSFG 3.1 and hides LSFG 3.1 Quality. LSFG Next has no lighter variant. LSFG 3.1 Quality with FP16 has an extra speed optimization on AMD GPUs using Mesa's RADV driver; other GPUs and settings use the standard path.

### Scaling

Enable Scaling before launching. Set Steam's **Game Resolution** to the display maximum, then choose a lower in-game resolution. Gamescope is recommended; try different display modes if needed.

| Method | Use it for |
| --- | --- |
| **Native Resolution** | Simple model-free reconstruction |
| **MAKO Scaler** | Open scaling with anti-ringing and sharpening |
| **LS1 Quality** | Highest-quality LS1 scaling; requires Lossless Scaling |
| **LS1 Performance** | Lower-cost LS1 scaling; requires Lossless Scaling |

**Scale Factor** targets 1.0x–2.0x output dimensions within display limits. **Scaling Sharpness** adjusts sharpening and is hidden for Native Resolution. **Quality Supersampling** can improve quality on supported Gamescope surfaces, with higher GPU and memory use.

If LS1 fails to load, MAKO tries MAKO Scaler. If the device cannot use the requested FP16 precision, MAKO uses Native Resolution. To try MAKO Scaler at FP32, turn off **Allow FP16 for All Profiles (Restart)** and restart the game.

**Anti-Alias Before Scaling**, shown for MAKO Scaler, smooths jagged edges with SMAA at the game's resolution before MAKO Scaler upscales it. It suits games without their own anti-aliasing and costs less than **Shaders** anti-aliasing, which works on the upscaled output; use one or the other. HDR output scales without it. See [anti-aliasing](SCALING.md#anti-aliasing).

#### Desktop scaling and resolution

For 1920×1080 output at 1.5x, aim for a 1280×720 input. Raising the factor without lowering resolution can increase GPU and memory cost. Check source and presentation sizes in [diagnostics](COLLECT_DIAGNOSTICS.md); see [Scaling](SCALING.md) for supported display setups.

### Performance and device selection

The first five controls are in **Performance Settings**, in this order.

| Control | What it does |
| --- | --- |
| **Ultra Performance (Restart)** | Uses 60% Flow Scale and at least the Performance mode with MAKO FG, 70% Flow Scale with LSFG and LSFG 3.1 Performance with LSFG 3.1, and MAKO Scaler when scaling is enabled. |
| **Flow Scale** | 25–100% motion-estimation resolution; lower saves GPU work at a quality cost. Ultra Performance locks it at 60% with MAKO FG and 70% with LSFG. For inputs with more pixels than 2560×1440, MAKO FG lowers the applied value, down to a minimum of 25%. At 3840×2160, a saved 80% becomes 53%. The overlay shows both values. |
| **Anti-Lag (Restart)** | Experimental and off by default. Reduces frame queueing in DXVK and VKD3D-Proton games. It can reduce input lag, with a possible FPS or pacing cost in GPU-heavy games. Saved per profile and shared with MAKO Decky. When a launcher stub hides the game executable, use an explicit `MAKO_PROFILE`. [Launch matching and status](CONFIGURATION-REFERENCE.md#anti-lag) |
| **GPU Headroom** | Live, Frame Generation-only control that reduces real FPS to target spare GPU capacity; see below. Off by default. |
| **Disable Steam Overlay (Restart)** | Global and on by default for `mako-launch` games. May reduce stutter, but disables Steam's in-game overlay and FPS counter and may affect Steam Input. Gaming Mode menus and performance overlay remain available. |
| **Allow FP16 for All Profiles (Restart)** | Under **Global Settings (All Profiles)**. Enables FP16 arithmetic for supported LSFG models and MAKO Scaler. MAKO FG uses FP16 storage with FP32 arithmetic, and its motion search compares pixels in FP16 where the GPU supports it. Turn it off for FP32 throughout. LS1 always uses FP32. |
| **Lossless.dll Path (Restart)** | Under **Global Settings (All Profiles)**. Optional override for LSFG and LS1; leave empty for automatic detection. |
| **GPU (Restart)** | Last in **Frame Generation**. Selects a GPU; multi-GPU Frame Generation is unsupported. |

### GPU Headroom

Enable **GPU Headroom** under **Performance Settings** and choose a 5%, 10%, 15% or 20% **Reserved GPU capacity**. Enabling it selects 10%, targeting roughly 90% utilization of the game's GPU, including the compositor and other applications. The toggle and reserve apply live while Frame Generation is active. Off removes its additional cap and stops its utilization sampling.

MAKO smooths readings and gradually reduces real FPS when usage stays high. Adaptive can use more generated frames within its qualified multiplier ceiling; Fixed keeps its multiplier, so output FPS can fall too. Adaptive is preferable when you want to regain real FPS as scenes become lighter. Brief spikes can still reach 100%, and the reserve is not a power or temperature limit.

Supported AMD telemetry must be readable for the game's GPU; Gamescope is optional. Missing readings restore ordinary pacing. Existing caps and a minimum real-frame rate limit how much load MAKO can remove. GPU Headroom does not independently control scaling or shaders. It is mutually exclusive with Dynamic Cadence Recovery, and each power profile can save its own reserve. See the [setting reference](CONFIGURATION-REFERENCE.md#gpu-headroom) for floors and compatibility limits.

### MAKO Overlay

Turn on **Advanced Settings > MAKO Overlay** and choose an **Overlay Style**. **Rectangle** (default) shows the active profile, FPS, timing and system readings. **Horizontal Bar** shows FPS and a frame-time graph in one row, with more readings when space allows. **FPS only** shows one rounded number for total output FPS, including generated frames.

The rectangle and counter share seven **Overlay Position** choices. The bar spans the game image and remembers its own **Top** or **Bottom** position. **Overlay Size** defaults to Medium, with Small and Large available. **Overlay Opacity** fades the whole overlay from 100% (default) down to 10%. All four controls apply live per profile.

If the panel stays hidden after you enable it, restart the game. If lowering **Overlay Opacity** leaves it opaque, the current swapchain or GPU may lack blend support. Shaders also affect the panel. [Overlay readings and requirements](CONFIGURATION-REFERENCE.md#mako-overlay)

### Shaders

Turn on **Enable shaders (Restart)** before launching to use bundled vkBasalt; more effects cost more GPU time.

- **Effects:** select effects in order; uncheck and recheck to move one last. **Off** clears the effect list. **HDR Look (SDR)** changes appearance without enabling HDR.
- **Sharpening:** Off, CAS, or DLS, with adjustable **Sharpness**. **DLS denoise** limits sharpening of grain and noise.
- **Anti-aliasing:** Off, FXAA, or SMAA.

Use **Customize shaders** to adjust enabled effects. Changes apply live if Shaders was enabled at launch. See [shared shader controls](../../plugin/docs/CONFIGURATION.md#shaders) for exact values, colour palettes, resets and which adjustments a profile keeps.

The movable editor opens on the left, stays above other windows, and temporarily hides the main configuration window. **Hide controls** collapses it for a clearer view of the game. Closing restores the main window and waits for pending saves; failed saves can be retried or discarded.

If the editor requests an update, install the matching Renderer. Custom effects must be vkBasalt-compatible; compile-time macros are not editable here. Reopen the editor after changing shader source or includes. See the [shader editor contract](LAYER-CHAINING.md#shader-parameter-editor-contract) for supported parameter types and implementation details.

**Add custom shader** registers a vkBasalt-compatible ReShade `.fx` file; enable it in **Effects**. Keep includes and textures accessible to Flatpak games. **Delete selected custom shaders** removes profile registrations, preserving original files. **Refresh** reloads external edits; failed loads keep the previous chain active.

#### Crop & Stretch

Select **Crop & Stretch** in **Effects**, then open **Customize shaders**. Crop each edge by up to 49% to remove bars inside the game image. Stretching also affects the HUD and subtitles. See [crop examples and limits](../../plugin/docs/CONFIGURATION.md#crop--stretch).

### Compatibility

Under **Compatibility Settings**, keep defaults unless a game needs a change:

- **Game Swapchain Images (Restart):** may help games that fail to start, with less generated-frame headroom.
    - **Extra Swapchain Image (Restart)** appears when Game Swapchain Images is on. It is off by default. Try one additional image if Fixed mode skips frames. Keep Mailbox Presentation off. Use 2× with Scaling off, or set a Real FPS Limit for 2×–5× with Scaling off or set to Native Resolution. Turn it off if the game no longer starts.
- **Mailbox Presentation (Restart):** may help games that hang or fail with Frame Generation; a newer frame can replace a generated frame, so smoothness and pacing may suffer.
- **Dynamic Cadence Recovery:** off by default. Rechecks games that change native FPS by briefly reducing generated work; these checks can lower output FPS or cause hitches under sustained GPU load. Clears base caps and GPU Headroom, resets Real Frame Priority and switches Partitioned to Fixed. Enabling a cap, GPU Headroom or Partitioned, or changing priority, turns Recovery off.
- **Cadence Probe Interval:** 0.1–3 seconds between recovery checks; default 2 seconds. Shorter intervals react sooner but can hitch more often.
- **Enable Zink for OpenGL (Restart)** runs OpenGL games through Vulkan. Turn it on to reveal **Gamescope Composition (Restart)**.
- **Force ALSA Audio (Restart)** can help with audio stutter or Zink compatibility. See [Native launch options](#native-launch-options) for how these settings apply across games.

## Applying changes

| Timing | Common settings |
| --- | --- |
| **Restart** | Enabling Frame Generation, Scaling, or Shaders; switching between MAKO FG, LSFG 3.1 and LSFG Next; DLL; FP16; GPU; Ultra Performance; Anti-Lag; launcher compatibility controls |
| **Live** | Most Frame Generation controls; switching between LSFG 3.1 Quality and LSFG 3.1 Performance; scaling method, sharpness and Anti-Alias Before Scaling; Flow Scale; shader adjustments; MAKO Overlay visibility, style, position, size and opacity |
| **May wait for resolution change or restart** | Scale Factor, Quality Supersampling, and changes needing more Frame Generation capacity |

Some live changes rebuild resources and may briefly hitch. See [Runtime transitions](RUNTIME-TRANSITIONS.md) for details.

## Interface and CLI language

**Interface Settings > Language** saves the Qt interface language. The first launch follows your system language, with English as the fallback.

Place `--lang` before a CLI command to localize validation, benchmark and debug messages, as in `mako-cli --lang zh-TW validate`. The CLI defaults to English and supports the same languages as Decky and Qt. Run `mako-cli --help` for the codes. Command help and low-level diagnostics use English.

<a id="launch-settings"></a>

## Native launch options

For native Steam and Proton games, **Detect Running Game…** shows **Profile Matching Saved** after you save a match. Its launch option includes `MAKO_PROFILE`, which selects that profile before automatic process matching. It also includes the launcher settings for Shaders or MangoHud. Repeat detection and replace the Steam launch option after renaming the profile, switching profiles or changing those launch settings.

To let the executable choose the profile, add it under **Matched Processes** and use the following command for a user-local installation. This basic command omits Shaders and MangoHud.

```text
~/.local/bin/mako-launch %command%
```

The Arch package uses `/usr/bin/mako-launch`. For a terminal launch, replace `%command%` with the executable and arguments. Flatpak applications need [Flatpak preparation](FLATPAK-GUIDE.md).

Zink, Gamescope Composition and ALSA are global launch options in **Compatibility Settings**. **Enable HDR (Restart)** in **Advanced Settings** and [Disable Steam Overlay](#performance-and-device-selection) also apply to all `mako-launch` games. **Real FPS Limit**, **Refresh Rate Threshold**, **HDR Quality** and the **MAKO Overlay** controls are saved per profile and apply live.

**Enable Zink for OpenGL (Restart)** runs OpenGL through Vulkan. It also disables RADV display compression and requests Gamescope composition during supported Game Mode launches to address colour speckles and tearing. The helper restores its change after the game exits when ownership can still be verified. While Zink is on, **Gamescope Composition (Restart)** controls that request: on by default, or off to let Gamescope scan the game out directly, which uses less GPU but can bring back tearing or black bands on some displays. Like Zink, it applies to every `mako-launch` game, so check each Zink game after changing it. See [Zink launch compatibility](WSI-ISOLATION.md#zink-launch-compatibility) for requirements and limits.

**Force ALSA Audio (Restart)** switches SDL and Wine/Proton audio from PulseAudio to ALSA, which may help with Zink or audio stutter. Steam Deck mode and Gamescope WSI controls are available in MAKO Decky.

**External Tools → Enable MangoHud (Restart)** applies to the selected profile and shares its saved selection with MAKO Decky. Install host MangoHud and Python 3, then use **Refresh MangoHud** if needed. Enabling MangoHud turns off Shaders; enabling Shaders turns off MangoHud. Copy the updated launch option to Steam after either change and restart the game. Flatpak games are unsupported. Both UIs use the optional [shared MangoHud layout](LAYER-CHAINING.md#shared-mangohud-layout).

**Count Real Frames Only (Restart)** asks MangoHud to count the game’s frames before generation. With the option off, MangoHud normally counts every output frame. MAKO also requests real-frame counting when it detects a MangoHud FPS limit. Copy the updated launch option after changing the setting. See [MangoHud frame counting](LAYER-CHAINING.md#mangohud-frame-counting) for configuration and loader limits.

## HDR

**HDR is experimental and disabled by default.** It works with Scaling, Frame Generation and Shaders in Gaming Mode on Steam Deck OLED or an HDR-capable external display, with HDR allowed in Gamescope. The Steam Deck LCD’s built-in display is SDR.

In **Advanced Settings**, turn on **Enable HDR (Restart)**, restart the game, then enable HDR in its settings. Restart after changing MAKO’s HDR toggle or switching between HDR and SDR displays.

**HDR Quality** defaults to **Performance**. **Quality** retains full-precision shader/scaling buffers; **Balanced** uses compact buffers. With LSFG, both retain linear-light generation and full motion analysis; **Performance** also uses approximate HDR10 generation and coarser motion analysis. MAKO FG uses its own HDR processing and applies the same resolution-based Flow Scale adjustment as in SDR. Output resolution stays unchanged. Changes apply live with a brief hitch; lower precision may add banding or motion artifacts. See the [HDR pipeline](HDR-PIPELINE.md) for details.

## Advanced configuration

For manual TOML fields, defaults, and environment variables, see the [advanced reference](CONFIGURATION-REFERENCE.md). For problems, see [troubleshooting](TROUBLESHOOTING.md) or [collect diagnostics](COLLECT_DIAGNOSTICS.md).

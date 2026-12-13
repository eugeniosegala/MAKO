# Configuration

**MAKO Renderer Configuration** (`mako-ui`) saves automatically. Options marked **Restart** need a game restart. Options that another setting reveals sit indented in a tinted band beneath it, with a purple guide for the options they reveal in turn. MAKO Decky shares the same profiles; edit them in one UI at a time.

## Quick start

1. Open **MAKO Renderer Configuration** from the application launcher or run `~/.local/bin/mako-ui`.
2. Create a profile and add the game's executable under **Matched Processes**. Or start the game, use **Detect Running Game…**, save the match, and close it.
3. Choose Frame Generation, Scaling, and/or Shaders.
4. Copy the complete launch option shown by the UI into the game's Steam properties, then launch the game again.

Detection finds the executable; MAKO activates on the next launch. The configuration window can be closed during play. Try display modes and V-Sync on/off if a feature does not work smoothly.

The top of the settings pane shows the MAKO Renderer version and release codename, for example `v5.5.0 - deep-sea`. A manual source build shows just the version when its release notes describe a different version; the fast SteamOS builder and MAKO Decky's local test packages name the release in progress instead.

Under **Support MAKO**, choose **Open Ko-fi** to visit the support page or **Show QR Code** to scan it with your device. The section starts expanded and remembers when you collapse it.

## MAKO FG availability

MAKO Renderer release packages include MAKO FG. A MAKO Renderer built from source without the MAKO FG release has no `mako-fg-host`, so the editor grays out **MAKO FG**. While Frame Generation would use it, because it is selected or would replace an unavailable LSFG, a warning under **Frame Generation Model** says that games show only their own frames. Your choice stays saved and works again once MAKO FG is installed.

## Lossless Scaling availability

**MAKO FG, MAKO Scaler and Shaders work without Lossless Scaling.** Only the Lossless Scaling frame generation model and LS1 require it. The editor stays available without it, and you can always select LSFG Quality, LSFG Performance, LS1 Quality and LS1 Performance.

Warnings appear beside **Frame Generation Model** or **Scaling Method** for the profile and power mode you're editing. Qt keeps your choice. If the DLL is missing or the model fails to initialize, the Renderer falls back to MAKO FG or MAKO Scaler. A separate notice indicates an inconclusive check or compatible but untested shaders. If MAKO recommends `lsfg-vk`, select that branch under **Lossless Scaling > Properties > Betas**.

Restart the game to switch between MAKO FG and LSFG. Qt still checks the frame generation choice at `0x` when Frame Generation is enabled. Ultra Performance uses MAKO Scaler and hides the LS1 warning.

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
| **Frame Generation Type** | **Fixed** multiplies every real frame by **Fixed Multiplier**. **Adaptive** varies generation toward **Target FPS**: Steady by default, or **Fractional Adaptive** to keep more real frames; profiles saved with Adaptive Frame Generation open here. **Partitioned** keeps the **Real FPS** you choose and fills the rest up to the display refresh or a lower detected Steam limit. For example, 50 real FPS at 120 Hz allows 70 generated FPS at up to 3×. Each type shows only its own controls. |
| **Fixed Multiplier** | Requests 2x–5x output. Start at 2x. Raising the Fixed or **Maximum Adaptive Multiplier** can require a swapchain rebuild during play, with a brief pause. If the change needs a restart, the MAKO Overlay names the waiting multiplier. Set the highest multiplier you plan to use before launch to avoid the rebuild. |
| **Real FPS** | Partitioned starts at half the available output FPS, rounded to a whole frame. Slide left for more generated frames or right for more real frames in 1 FPS steps. A lower **Real FPS Limit** takes precedence. The next arrow-key step or moving the slider to the far right pauses generation. |
| **Target FPS** | Adaptive varies generation toward it (10–1000), up to **Maximum Adaptive Multiplier** (2x–5x). |
| **Match Display Refresh Rate** | Uses the display's refresh as the Adaptive target: Gamescope's in Gaming Mode, updated live. In Desktop Mode, X11 games use the game window's display rate, read when the game starts or rebuilds its output. **Fallback Target FPS** applies when neither is known. Turn matching off to edit the target. |
| **Steady Base Cap** | Adaptive only, and the default there. Initially caps real FPS at half the target for even, whole-number cadence; may reduce responsiveness. Turning on **Fractional Adaptive** turns it off and keeps more real frames, but delivery may feel less even. |
| **Real Frame Priority** | Low–Very High select a Fractional real-FPS cap; higher priority allows more real FPS. **Automatic** adds no priority cap. |
| **Real FPS Limit** | Under **Advanced Settings** while **Enable Frame-gen** is on, in every Frame Generation Type. Caps only real frames. Generated frames can raise total FPS above this limit. Fixed multiplies it, Partitioned keeps the lower of it and **Real FPS**, and Fractional Adaptive fills the rest of **Target FPS** with generated frames, so a 100 FPS target with a 70 FPS limit gives 70 real + 30 generated FPS when the game holds 70. **Off** adds no manual limit. Steady Base Cap and an explicit Real Frame Priority take precedence, and the entry then names the one in control. Eligible Zink games have the refresh-based pacing described below. |
| **Smooth Cadence** | Favours consistent delivery; compare on/off for responsiveness. |
| **Gamescope VRR** | Follows Steam, or temporarily requests VRR on/off on a supported display during play. |

The **Partitioned** bar uses the running game’s display refresh and any lower Steam limit MAKO Renderer detects for the selected profile. At 120 Hz with a detected 90 FPS limit, the label reads **Steam limit 90 FPS**. Choosing 45 real gives 45 generated (2×). With 60 real, there is room for 30 generated (1.5×). The ratio and bar update without changing the saved real FPS or multiplier. Grey shows unfilled output when even 5× falls short.

The desktop app cannot read Steam’s Quick Access setting directly. In Gaming Mode, MAKO Decky can relay the running game’s limit to MAKO Renderer even with VRR enabled. Without MAKO Decky, detection depends on Gamescope feedback. Ordinary X11 games with active VRR can miss a lower limit.

Before launch or without [Renderer feedback](ADAPTIVE-VALIDATION.md#real-frame-limits-and-partitioned), the desktop app uses the configuration window’s screen refresh, or 120 Hz if unknown. If only the Steam limit is missing, it uses the full game display refresh. Editing the split or **Real FPS Limit** reserves the smallest multiplier that can fill the display, up to 5×, so lifting a temporary limit needs no further edits.

Select **Adaptive** to show **Fractional Adaptive**, the target, refresh matching, **Steady Base Cap** and **Maximum Adaptive Multiplier**; **Real Frame Priority** appears once Fractional Adaptive is on. **Smooth Cadence** and **Gamescope VRR** apply to every type.

With **Fixed** through Zink, MAKO automatically paces real frames at Gamescope's reported refresh divided by the multiplier: for example, 60 real FPS at 2x on a 120 Hz display. **Dynamic Cadence Recovery** disables this cap so it can measure the game's native rate. Without refresh feedback, ordinary Fixed pacing applies.

Eligible Zink games use the same pacing with **Fractional Adaptive**, **Automatic** Real Frame Priority and **Smooth Cadence** once MAKO accepts a constant multiplier. The target must match display refresh, with **Real FPS Limit** and **Dynamic Cadence Recovery** off. VRR may be on or off. See [Zink FIFO pacing](ADAPTIVE-VALIDATION.md#zink-fifo-pacing) for supported presentation paths, probes and recovery.

With **Fractional Adaptive** and **Automatic** Real Frame Priority, a game that can sustain the target on its own can run faster with generation idle. For example, a 60 FPS target on a 90 Hz display allows 75 real FPS when **Real FPS Limit** is off or set to 90. This works with Smooth Cadence on or off. A manual cap below the target, an explicit priority, or Steady keeps its selected pacing.

After a heavy scene, Fractional Adaptive can automatically recover real FPS if MAKO’s queued frames are holding the game back. It briefly tries real frames alone or increases their share in small steps. The selected Real Frame Priority or Real FPS Limit still applies. You can leave **Dynamic Cadence Recovery** off for this. [Adaptive recovery after a slow scene](ADAPTIVE-VALIDATION.md#sources-held-by-mako)

For games switching between 30 FPS cutscenes and 60 FPS gameplay on a 60 Hz display, try Fractional Adaptive with a 2x ceiling, a 60 FPS target, and **Dynamic Cadence Recovery** enabled. Recovery clears base caps and selects **Automatic** Real Frame Priority; keep those settings to let gameplay reach its native rate. Its checks can briefly lower output FPS or hitch. **Match Display Refresh Rate** can supply the target. **Auto-disable Frame Generation by Refresh Rate** instead checks display Hz, not the game's real FPS.

Games that create their own in-between frames for the display refresh, such as RT64 N64 recompilations with their frame rate set to **Display**, look choppy with Fixed: MAKO holds real frames to the refresh divided by the multiplier, and the game discards the frames that do not fit. Set the game's frame rate to the refresh divided by the multiplier instead, such as 40 at 3x on a 120 Hz display. [Games that interpolate their own frames](../../plugin/docs/CONFIGURATION.md#games-that-interpolate-their-own-frames)

#### Proton offscreen windows

`mako-launch` automatically applies a Wine workaround that allows generated frames to reach the screen in affected Proton 8 and 9 games. It takes effect on the first launch with the updated launcher; restart an already running game to receive it.

If this causes display problems, preserve the rest of your launch command and opt out with:

```text
WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK=0 ~/.local/bin/mako-launch %command%
```

When MAKO detects Wine's hidden copy window, it keeps the native X11 surface and suspends Scaling and Frame Generation for that window. Both features can resume when the game recreates a visible surface.

If either feature remains unavailable or output looks unchanged despite a higher FPS counter, try another Proton version or window mode. Proton 7 lacks this switch, other versions can use different offscreen paths, and MAKO cannot detect every case. Direct Flatpak users must apply the [app environment setup](FLATPAK-GUIDE.md). See [Wine offscreen windows](WSI-ISOLATION.md#wine-offscreen-windows) for version and detection limits.

### Frame Generation Model

Select **MAKO FG**, **LSFG Quality**, or **LSFG Performance** in the Frame Generation group. MAKO FG is the default unless the profile saves an LSFG model. The choice is saved per game and per power mode. Switching between MAKO FG and LSFG requires a game restart; switching between LSFG Quality and LSFG Performance applies live.

**MAKO FG Mode** applies live. Start with **Balanced**. Choose **Quality** if fast turns show artifacts, or try **Performance** or **Extra Performance** to reduce GPU work. At 4× and above, savings depend on the scene. Ultra Performance offers only Performance and Extra Performance. [Mode behaviour and limits](MAKO-FG.md#mako-fg-mode)

Optionally map **Camera Control** to the stick or mouse that turns the game's camera and **Movement Control** to the stick or keys that move your character. When a mapped control starts, stops, reverses or changes speed sharply, MAKO FG restarts its motion estimate for a few pairs, which reduces smearing at those moments for a small extra GPU cost. Both default to **Off**, which reads no input and changes nothing, and both apply live. If your user cannot read the connected mouse, keyboard or gamepad, which most desktop distributions allow only for gamepads, the control warns that it has no effect. [Mapped controls](MAKO-FG.md#mapped-controls)

The **MAKO FG Shaders** section after **Remote Play** shows the status of the cache that every profile shares: **Ready**, **Preparing** with progress, **Not prepared**, or **Failed**. A failure reason appears below the status description. Choose **Prepare now** to start or retry. The native installer and configuration app start preparation in the background. From a terminal, you can run `mako-cli prepare-mako-fg` before playing, including after a graphics driver update. The section is hidden in the Flatpak build of the configuration app and when MAKO FG is missing. [Cache and command details](MAKO-FG.md#shader-preparation)

LSFG Performance lowers GPU cost but can increase ghosting. Ultra Performance forces it and hides LSFG Quality. LSFG Quality with FP16 has an extra speed optimization on AMD GPUs using Mesa's RADV driver; other GPUs and settings use the standard path.

### Scaling

Enable Scaling before launching. Set Steam's **Game Resolution** to the display maximum, then choose a lower in-game resolution. Gamescope is recommended; try different display modes if needed.

| Method | Use it for |
| --- | --- |
| **Native Resolution** | Simple model-free reconstruction |
| **MAKO Scaler** | Open scaling with anti-ringing and sharpening |
| **LS1 Quality** | Highest-quality LS1 scaling; requires Lossless Scaling |
| **LS1 Performance** | Lower-cost LS1 scaling; requires Lossless Scaling |

**Scale Factor** targets 1.0x–2.0x output dimensions, within display limits; **Scaling Sharpness** adjusts sharpening and is hidden for Native Resolution. **Quality Supersampling** can improve quality on supported Gamescope surfaces, with higher GPU and memory use. LS1 failures fall back to MAKO Scaler.

**Anti-Alias Before Scaling**, shown for MAKO Scaler, smooths jagged edges with SMAA at the game's resolution before MAKO Scaler upscales it. It suits games without their own anti-aliasing and costs less than **Shaders** anti-aliasing, which works on the upscaled output; use one or the other. HDR output scales without it. See [anti-aliasing](SCALING.md#anti-aliasing).

#### Desktop scaling and resolution

For 1920×1080 output at 1.5x, aim for a 1280×720 input. Raising the factor without lowering resolution can increase GPU and memory cost. Check source and presentation sizes in [diagnostics](COLLECT_DIAGNOSTICS.md); see [Scaling](SCALING.md) for supported display setups.

### Performance and device selection

The first five controls are in **Performance Settings**, in this order.

| Control | What it does |
| --- | --- |
| **Ultra Performance (Restart)** | Uses 60% Flow Scale and at least the Performance mode with MAKO FG, 70% Flow Scale and LSFG Performance with LSFG, and MAKO Scaler when scaling is enabled. |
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

Select **Customize shaders** to adjust enabled effects. For finer adjustments, type a value beneath a slider. **Reset shader to defaults** resets only the selected effect, preserving values its author marked as non-resettable. Choose which effects to enable in **Effects**.

Palettes such as Nostalgia's **Custom palette** appear as colour swatches. Select a swatch to edit its RGB channels with sliders or exact values. Only the selected colour's controls are expanded; reset still applies to the whole effect. Colour controls require metadata from the matching Renderer helper; older helpers show numeric fields instead.

Adjustments save with the selected profile and are shared across AC and battery modes. Copies retain them; deleting the profile removes them. Unchecking a custom shader retains its values, while deleting its registration removes them. Changes apply live when Shaders was enabled at game launch. Rebuilding an effect may briefly hitch, and higher quality or iteration settings can increase GPU cost.

The movable editor opens on the left, stays above other windows, and temporarily hides the main configuration window. **Hide controls** collapses it for a clearer view of the game. Closing restores the main window and waits for pending saves; failed saves can be retried or discarded.

If the editor requests an update, install the matching Renderer. Custom effects must be vkBasalt-compatible; compile-time macros are not editable here. Reopen the editor after changing shader source or includes. See the [shader editor contract](LAYER-CHAINING.md#shader-parameter-editor-contract) for supported parameter types and implementation details.

**Add custom shader** registers a vkBasalt-compatible ReShade `.fx` file; enable it in **Effects**. Keep includes and textures accessible to Flatpak games. **Delete selected custom shaders** removes profile registrations, preserving original files. **Refresh** reloads external edits; failed loads keep the previous chain active.

#### Crop & Stretch

Select **Crop & Stretch** in **Effects**, then open **Customize shaders**. **Left crop (%)**, **Right crop (%)**, **Top crop (%)**, and **Bottom crop (%)** independently remove part of that edge and stretch the remaining image to fill the output. All four default to zero. For example, Top and Bottom at 5 remove 5% from each edge and stretch the remaining 90% vertically; Left and Right at zero keep the horizontal framing. **Reset shader to defaults** restores the original framing.

The controls apply live through the normal per-profile shader editor. Each edge is limited to 49% so opposing edges cannot cross. Cropping affects the whole game image, including HUD elements and subtitles, and independent horizontal/vertical stretching changes aspect ratio. It can remove bars within the game's image, but cannot remove borders added later by Gamescope or the display. Place it before other effects when those effects should use the stretched image.

### Compatibility

Under **Compatibility Settings**, keep defaults unless a game needs a change:

- **Game Swapchain Images (Restart):** may help games that fail to start, with less generated-frame headroom.
- **Mailbox Presentation (Restart):** may help games that hang or fail with Frame Generation; a newer frame can replace a generated frame, so smoothness and pacing may suffer.
- **Auto-disable Frame Generation by Refresh Rate / Refresh Rate Threshold:** pauses generation and Adaptive caps at or below the chosen refresh: Gamescope's, or in Desktop Mode the game window's display for X11 games; a manual Real FPS Limit remains.
- **Dynamic Cadence Recovery:** off by default. Rechecks games that change native FPS by briefly reducing generated work; these checks can lower output FPS or cause hitches under sustained GPU load. Clears base caps and GPU Headroom, resets Real Frame Priority and switches Partitioned to Fixed. Enabling a cap, GPU Headroom or Partitioned, or changing priority, turns Recovery off.
- **Cadence Probe Interval:** 0.1–3 seconds between recovery checks; default 2 seconds. Shorter intervals react sooner but can hitch more often.

## Applying changes

| Timing | Common settings |
| --- | --- |
| **Restart** | Enabling Frame Generation, Scaling, or Shaders; switching between MAKO FG and LSFG; DLL; FP16; GPU; Ultra Performance; Anti-Lag; launcher compatibility controls |
| **Live** | Most Frame Generation controls; switching between LSFG Quality and LSFG Performance; scaling method, sharpness and Anti-Alias Before Scaling; Flow Scale; shader adjustments; MAKO Overlay visibility, style, position, size and opacity |
| **May wait for resolution change or restart** | Scale Factor, Quality Supersampling, and changes needing more Frame Generation capacity |

Some live changes rebuild resources and may briefly hitch. See [Runtime transitions](RUNTIME-TRANSITIONS.md) for details.

## Interface and CLI language

**Interface Settings > Language** saves the Qt interface language. The first launch follows your system language, with English as the fallback.

Place `--lang` before a CLI command to localize validation, benchmark and debug messages, as in `mako-cli --lang zh-TW validate`. The CLI defaults to English and supports the same languages as Decky and Qt. Run `mako-cli --help` for the codes. Command help and low-level diagnostics use English.

<a id="launch-settings"></a>

## Native launch options

For native Steam and Proton games, copy the UI's complete launch option. Without shaders or an explicit profile, the user-local archive uses:

```text
~/.local/bin/mako-launch %command%
```

The Arch package uses `/usr/bin/mako-launch`. For a terminal launch, replace `%command%` with the executable and arguments. Flatpak applications need [Flatpak preparation](FLATPAK-GUIDE.md).

In **Advanced Settings**, **Enable HDR (Restart)**, **Enable Zink for OpenGL (Restart)** and **Force ALSA Audio (Restart)** apply globally to `mako-launch` games, as does [Disable Steam Overlay](#performance-and-device-selection). **Real FPS Limit**, **HDR Quality** and the **MAKO Overlay** controls are saved per profile and apply live.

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

# Configuration guide

MAKO Decky saves automatically. Options marked **Restart** take effect on the next game launch. Install MAKO Renderer to edit features. If Decky shows an update notice, you can keep editing. Install the bundled update before using features it adds.

**Live Status** shows the running Renderer settings. If Steam’s running game uses another profile, the card can show that game's metrics and name the active profile. Edit that profile to change the game’s settings. Without metrics, the card shows **Off** if both Frame Generation and Scaling are disabled in the editing profile and power mode. Otherwise it reports missing metrics.

## Quick start

1. Under **Usage Instructions**, [add the launch option to your game](#adding-the-launch-option-from-mako-decky) or copy the displayed command into **Steam Properties > Launch Options**. For other launchers, follow [launcher setup](LAUNCHERS.md).
2. Start the game and select **Save profile for &lt;game&gt;** after gameplay loads.
3. Use the **Frame-gen**, **Scaling**, and/or **Shaders** tabs to choose features.
4. Restart after changing a **Restart** option, then check **Live Status**.

Use **Performance** (shown as **Perf** on focus), **Advanced**, and **Tweaks** for additional controls; Tweaks contains compatibility options. **External Tools** and **Manual Overrides** are below the launch instructions.

Use Left/Right to move across tabs and Up/Down between rows. Press A to open the focused tab. MAKO remembers the last tab you opened. Options that another setting reveals are tinted, with a blue bar at the edge; a purple bar marks the options they reveal in turn.

Try one feature at a time. If it does not work, try Fullscreen, Borderless Fullscreen, and Windowed. Compare V-Sync on and off and keep the smoother option.

### Adding the launch option from MAKO Decky

Select **Add Launch Option to Games** under **Usage Instructions**, search for a game, and turn it on. Installed Steam games and non-Steam shortcuts are listed, with the running game first; each change applies the next time the game starts. Turning a game off removes only the MAKO command.

MAKO adds its wrapper just before `%command%`, after existing variables and wrappers such as `mangohud` or Gamescope. A trailing `env NAME=value` stays closest to the game. If the field contains only plain game arguments, MAKO adds the wrapper and `%command%` before them and restores the arguments when you turn the game off.

For quoted or repeated `%command%`, shell expressions, or arguments that Steam would interpret differently after adding a wrapper, edit **Steam Properties > Launch Options** manually. The dialog leaves these entries alone.

The dialog flags games that request MangoHud or vkBasalt in their launch options. Use **Enable MangoHud** or **Shaders** in the MAKO profile to enable them. If the shortcut already runs MAKO from its **Target**, edit **Steam Properties > Shortcut**.

For [Heroic](LAUNCHERS.md#heroic) and [Lutris](LAUNCHERS.md#lutris), set the wrapper in each game’s launcher settings. Prepare [Flatpak apps](LAUNCHERS.md#flatpak-setup) first, including launchers and apps started by a script. Without an installed MAKO Renderer, the dialog can only turn games off.

## Lossless Scaling availability

**MAKO FG, MAKO Scaler and Shaders work without Lossless Scaling.** Only the Lossless Scaling frame generation model and LS1 require it. Once MAKO Renderer is installed, the editor stays available without Lossless Scaling, and you can always select LSFG 3.1 Quality, LSFG 3.1 Performance, LSFG Next, LS1 Quality and LS1 Performance.

Warnings appear above each picker for the profile and power mode you're editing, even when R1 hides help text. Decky keeps your choice. If the DLL is missing or a model fails to load, the Renderer tries MAKO FG for LSFG or [MAKO Scaler for LS1](#spatial-scaling). A separate notice indicates an inconclusive check or compatible but untested shaders. If your Lossless Scaling version does not include LSFG Next, its own warning says so while MAKO FG runs instead. If MAKO recommends `lsfg-vk`, select that branch under **Lossless Scaling > Properties > Betas**. For LSFG Next, MAKO may instead suggest opting out of a beta branch there to return to the default version.

Restart the game to switch to or from MAKO FG or LSFG Next. Decky still checks the frame generation choice at `0x` when Frame Generation is enabled. Ultra Performance uses MAKO Scaler and hides the LS1 warning.

## Profiles

**Default** applies when no saved profile matches. Select **Save profile for &lt;game&gt;** once gameplay loads so MAKO captures the game’s executable after its launcher hands over. For Windows games, use the game’s `.exe` under **Matched Processes**.

Saving a new game profile during gameplay keeps shader selections and adjustments live when Shaders was enabled before launch. Options marked **Restart** still require a game restart.

Choose an editing profile while idle. Running games use their matching profile. **Create** copies the selected settings. You can **Rename** or **Delete** saved profiles while idle, except **Default**.

**Reset** restores the selected profile’s defaults, including **Default** or a running game’s profile. It removes separate power settings, turns off Shaders, restores the default sharpening and anti-aliasing, and unticks every effect. It keeps the profile name, **Matched Processes**, shared DLL and FP16 settings, custom shader registrations, and shader parameter adjustments. Restart-bound settings apply on the next launch.

**Matched Processes** accepts comma-separated executable matches for unusual games or emulators. Edit shared profiles in one UI at a time. Duplicate game labels include the saved name in brackets, for example **Dolphin (game-3172004768)**. The Renderer app and MAKO Overlay use the same names.

### AC and battery settings

Enable **Separate power settings**, then use **Settings for** to configure **Handheld (Battery)** and **Docked (AC Power)**. Connecting a charger selects AC settings, even without a dock; an external display alone does not.

**Base settings** apply if startup power detection fails or separate settings are off. Shaders, process matching, DLL path, FP16, and launcher settings stay shared. Normal live/restart rules apply; **Live Status** shows pending changes.

## Native Steam Remote Play

On the receiving device, close streams and select **Override Remote Play**. Choose a saved profile before streaming. **Remove Remote Play Override** restores Steam. See the [Remote Play guide](REMOTE-PLAY.md) for setup, profile creation, and limits.

## Frame Generation

Turn on **Enable Frame-gen (Restart)** before launching. Choose `0x` or move Partitioned's **Real FPS** slider to the far right to pause generation and its FPS caps. Choose a multiplier or Real FPS again to resume.

**MAKO’s Real FPS Limit** counts only frames the game renders. At 2×, a limit of 45 real FPS allows 45 real + 45 generated. **Steam’s frame limit** in Gaming Mode applies to the combined output in Fixed, Adaptive and Partitioned. A 90 FPS Steam limit allows up to 90 displayed FPS even on a 120 Hz screen. A counter measured before display can read higher.

| Control | What it does |
| --- | --- |
| **Frame Generation Type** | **Fixed** requests the same multiplier for every real frame. **Adaptive** varies generation toward **Target FPS**. New Adaptive profiles default to Steady. Existing Adaptive profiles keep their settings. **Partitioned** lets you choose **Real FPS** and generates the remaining frames up to the display refresh or a lower Steam limit. |
| **Fixed Multiplier** | Requests 2×–5× output. Start at 2×. |
| **Real FPS** | A new Partitioned split starts at half the available output, rounded to a whole FPS. Slide left for more generated frames or right for more real frames in 1 FPS steps. One step past the last value pauses generation. A lower **Real FPS Limit** takes precedence. [How to read the split](#reading-the-partitioned-split) |
| **Target FPS** | Adaptive varies generation toward it (30–240), up to **Maximum Adaptive Multiplier** (2x–5x). |
| **Match Display Refresh Rate** | Uses the display's refresh as the Adaptive target: Gamescope's in Gaming Mode, updated live. In Desktop Mode, X11 games use the game window's display rate, read when the game starts or rebuilds its output. **Fallback Target FPS** applies when neither is known. Turn matching off to edit the target. |
| **Steady Base Cap** | Adaptive only, and the default there. Favours even, whole-number cadence by initially capping real FPS at half the target; may reduce responsiveness. Turning on **Fractional Adaptive** turns it off and keeps more real frames through a changing mix of real and generated frames; may feel less even. |
| **Real Frame Priority** | Low–Very High select a Fractional real-FPS cap; higher priority allows more real FPS. **Automatic** adds no priority cap. |
| **Real FPS Limit** | Under **Advanced** for all three types. The slider offers **Off** (default) or 1–120 real FPS. [Qt accepts higher limits](../../engine/docs/CONFIGURATION.md#frame-generation). Partitioned uses the lower of this limit and **Real FPS**. In Fractional Adaptive, a game holding 70 real FPS can reach a 100 FPS target with 30 generated FPS. Steady Base Cap or an explicit Real Frame Priority overrides the limit, as shown beside the control. |
| **Smooth Cadence** | Favours consistent delivery; compare on and off for responsiveness. |
| **Gamescope VRR** | Follows Steam, or temporarily requests VRR on/off for a supported display during play. |
| **Auto-disable Frame Generation by Refresh Rate / Refresh Rate Threshold** | Under **Advanced**. At or below the chosen display refresh, MAKO pauses generation and releases Adaptive caps. MAKO uses Gamescope’s refresh or, for desktop X11 games, the refresh of the game window’s display. **Real FPS Limit** and Partitioned’s **Real FPS** still apply. |

Raising the Fixed multiplier or Adaptive ceiling, or lowering Partitioned’s **Real FPS**, can briefly pause the game while it rebuilds its swapchain. If a restart is needed, **Live Status** shows the pending multiplier or real FPS. To avoid the rebuild, choose the highest multiplier or lowest real FPS you expect to use before launch.

In eligible Zink games using **Fixed** with **Real FPS Limit** off, MAKO paces real frames at Gamescope’s refresh divided by the multiplier. For example, 2× on a 120 Hz display gives 60 real FPS. **Dynamic Cadence Recovery** disables this cap so it can measure the game’s native rate. Without refresh feedback, ordinary Fixed pacing applies.

Eligible Zink games use the same pacing with **Fractional Adaptive**, **Automatic** Real Frame Priority and **Smooth Cadence** once MAKO accepts a constant multiplier. The target must match display refresh, with **Real FPS Limit** and **Dynamic Cadence Recovery** off. VRR may be on or off. See [Zink FIFO pacing](../../engine/docs/ADAPTIVE-VALIDATION.md#zink-fifo-pacing) for supported presentation paths, probes and recovery.

The refresh-rate threshold reads display Hz, not the game's real FPS. A 50 Hz threshold allows generation on a 60 Hz display throughout both 30 FPS cutscenes and 60 FPS gameplay. Fractional Adaptive separately prefers native presentation near its output target.

With **Fractional Adaptive** and **Automatic** Real Frame Priority, a game that sustains the target can run faster with generation idle. For example, a 60 FPS target on a 90 Hz display allows 75 real FPS with **Real FPS Limit** off or set to 90. This works with Smooth Cadence on or off. A manual cap below target, an explicit priority, or Steady keeps its selected pacing.

If real FPS stays low after a heavy scene because MAKO’s frames are still queued, Fractional Adaptive can recover automatically. It can briefly try real frames alone or raise their share in small steps, within the selected Real Frame Priority or Real FPS Limit. This works with **Dynamic Cadence Recovery** off. [How Fractional Adaptive recovers](../../engine/docs/ADAPTIVE-VALIDATION.md#sources-held-by-mako)

For games switching between 30 FPS cutscenes and 60 FPS gameplay on a 60 Hz display, try **Fractional Adaptive**, a **2x** ceiling, and a **60 FPS** target (or **Match Display Refresh Rate**). Enable **Dynamic Cadence Recovery** under **Tweaks**. Recovery clears base caps and selects **Automatic** Real Frame Priority; keep those settings to let gameplay reach its native rate. Start with the default two-second probe interval; checks can briefly lower output FPS or hitch.

### Reading the Partitioned split

Blue shows real frames. Purple segments show generated frames. On a 120 Hz display, choosing 50 real FPS leaves room for 70 generated FPS. The ratio beside **Real FPS** is the expected output divided by real FPS, here 2.4×. MAKO saves a 3× ceiling so it can fill the display.

At the same 50 real FPS, a 90 FPS Steam limit leaves room for 40 generated FPS (1.8×). A limit of 50 FPS or less leaves no room for generation. MAKO Decky follows Steam’s limit even with Quick Access closed and VRR on. Removing the limit restores the display target without changing your saved real FPS or multiplier.

**Live Status > Factor** shows the expected ratio for the running game. If the output target is unknown, **Max factor** shows the ceiling. The MAKO Overlay rectangle shows a lower Steam limit under **Partitioned**, the refresh under **Display** and the measured ratio under **Delivery**. Actual output depends on the game’s real FPS.

Grey marks output the ceiling cannot fill. For example, a **Real FPS Limit** of 20 at 5× allows only 100 FPS on a 120 Hz display. The bar stays visible with **Hide info**.

The MAKO Decky editor reads the game's refresh from MAKO Renderer (Gamescope in Gaming Mode or the X11 window's display in Desktop Mode). Before launch or when that reading is missing, it checks Steam’s active display mode. If neither is available, it assumes 120 Hz. It checks Steam’s active frame limit separately and uses the Renderer’s detected limit when Steam’s setting is unavailable.

### Games that interpolate their own frames

Some games create their own in-between frames for the display's refresh rate. N64 recompilations that use the RT64 renderer do this when their framerate option is set to **Display**. Fixed Frame Generation holds real frames to the display refresh divided by the multiplier, such as 40 real FPS at 3x on a 120 Hz display. The game keeps rendering for the full refresh rate and discards the frames that do not fit, so motion looks choppy even though MAKO's frame timing stays steady. Set the game's frame rate to the real FPS MAKO allows instead: in an RT64 recompilation, choose **Manual** and enter the refresh divided by the multiplier, such as 40 at 3x or 60 at 2x on a 120 Hz display.

### Proton offscreen windows

MAKO's game wrapper automatically applies a Wine workaround that allows generated frames to reach the screen in affected Proton 8 and 9 games. It takes effect on the first enabled Renderer launch with the updated wrapper; restart an already running game to receive it.

If this causes display problems, set `WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK=0` before `mako-run` in the game's launch options, or in the game's environment settings in Heroic or Lutris. The wrapper preserves explicit values. Disabled Renderer launches do not add the variable.

When MAKO detects a hidden Wine window, it leaves the game on its native presentation path and pauses Scaling and Frame Generation for that window. A visible window can use both features again when the game recreates its surface.

If **Live Status** reports unavailable presentation or output looks unchanged despite a higher FPS counter, try another Proton version or window mode. Proton 7 lacks this switch, other versions can use different offscreen paths, and MAKO cannot detect every case. See [Wine offscreen windows](../../engine/docs/WSI-ISOLATION.md#wine-offscreen-windows) for version and detection limits.

## Frame Generation Model

Select **MAKO FG**, **LSFG Next**, **LSFG 3.1 Quality**, or **LSFG 3.1 Performance** under **Frame Generation Model (Restart)** on the **Frame-gen** tab. MAKO FG is the default unless the profile saves an LSFG model, including selections saved by older editors. The choice is saved per game and per power mode. Switching to or from MAKO FG or LSFG Next requires a game restart; switching between LSFG 3.1 Quality and LSFG 3.1 Performance applies live.

**LSFG Next** is the Lossless Scaling frame generation model after LSFG 3.1. It runs only when your Lossless Scaling version includes it; otherwise MAKO FG runs instead and a warning appears above the picker. Choosing LSFG Next keeps your LSFG 3.1 Quality or Performance choice for later. The name LSFG Next may change in a later release; your saved choice is kept.

**MAKO FG Mode** applies live. Start with **Balanced**. Choose **Quality** if fast turns show artifacts, or try **Performance** or **Extra Performance** to reduce GPU work. At 4× and above, savings depend on the scene. Ultra Performance offers only Performance and Extra Performance. [Mode behaviour and limits](../../engine/docs/MAKO-FG.md#mako-fg-mode)

To help Spectral Edge v2 respond to sudden changes in motion, set **Camera Control (Optional)** to the stick or mouse that turns the camera and **Movement Control (Optional)** to the stick or keys that move your character. Both apply live. The game still receives every input. If GPU cost or ghosting increases, return both to **Off** (the default). [Mapped controls](../../engine/docs/MAKO-FG.md#mapped-controls)

With **MAKO FG** selected, use the **Motion Boost** slider below the movement and camera controls. Move from **Off** (default) to **Medium**, **Strong** or **Extreme** while playing. If the game runs below 45 real FPS, try Medium first. Higher levels soften moving detail in generated frames. The effect adjusts to the frame resolution. Off preserves normal rendering at every resolution. Motion Boost works without mapped controls and does not reduce input latency. It requires a compatible runtime.

Check the installation card for **MAKO FG shaders ready** or preparation progress. If offered, choose **Update MAKO Renderer** to install the matching version and start preparation. Otherwise, choose **Prepare MAKO FG shaders** if the cache is unprepared or preparation failed. Games compile any remaining shaders at launch. Each Flatpak app has its own cache. [Automatic preparation and cache details](../../engine/docs/MAKO-FG.md#shader-preparation)

LSFG 3.1 Performance lowers GPU cost but can increase ghosting. Ultra Performance forces it for LSFG 3.1 and hides LSFG 3.1 Quality. LSFG 3.1 Quality with FP16 has an extra speed optimization on AMD GPUs using Mesa's RADV driver; other GPUs and settings use the standard path. MAKO FG supports SDR, HDR, and Flow Scale; see [MAKO FG setup](../../engine/docs/MAKO-FG.md) for package requirements and limitations.

## GPU Headroom

Under **Performance**, enable **GPU Headroom** and choose a 5%, 10%, 15% or 20% **Reserved GPU capacity**. It defaults to Off; enabling it selects 10%, targeting roughly 90% utilization of the game's GPU, including the compositor and other applications. The toggle and reserve apply live while Frame Generation is active. Off removes its additional cap and stops its utilization sampling. This is a smoothed target: brief spikes can still reach 100%, and a lower utilization percentage does not guarantee lower power consumption.

MAKO can lower real FPS to free GPU capacity. **Adaptive** can generate more frames within its multiplier ceiling and restore real FPS when load eases. **Fixed** keeps its multiplier, so output FPS can fall. Existing caps still apply. Enabling Headroom turns off **Dynamic Cadence Recovery**, and enabling Recovery clears Headroom. [FPS floors and multiplier tradeoffs](../../engine/docs/CONFIGURATION-REFERENCE.md#gpu-headroom)

Supported AMD GPU telemetry is required. Gamescope is optional, but the driver and sandbox must expose readings for the game's GPU. Unavailable readings leave normal pacing active; **Live Status** reports unavailable telemetry or a reached floor. The setting is dormant with Frame Generation off and does not independently regulate scaling or shaders. Each power profile can save its own reserve.

## Spatial Scaling

Turn on **Enable Scaling (Restart)**. Gamescope/Game Mode is recommended. Set Steam's **Game Resolution** to the display maximum, then lower the in-game resolution until **Live Status** shows **Input** smaller than **Display**.

| Method | Use it for |
| --- | --- |
| **Native Resolution** | Simple model-free reconstruction |
| **MAKO Scaler** | Open scaling with anti-ringing and sharpening |
| **LS1 Quality** | Highest-quality LS1 scaling; requires Lossless Scaling |
| **LS1 Performance** | Lower-cost LS1 scaling; requires Lossless Scaling |

- **Scale Factor:** targets 1.0x–2.0x output dimensions, within display limits.
- **Scaling Sharpness:** adjusts sharpening; hidden for Native Resolution.
- **Anti-Alias Before Scaling:** shown for MAKO Scaler. Smooths jagged edges with SMAA at the game's resolution before MAKO Scaler upscales it; suits games without their own anti-aliasing. It costs less than **Shaders** anti-aliasing, which works on the upscaled output, so use one or the other. HDR output scales without it, and **Live Status** says when it is active or why it is not.
- **Quality Supersampling:** can improve quality on supported Gamescope surfaces, with higher GPU and memory use.

Check **Live Status** for the active method. If LS1 fails to load and MAKO Scaler cannot use the requested FP16 precision, MAKO uses Native Resolution. To try MAKO Scaler at FP32, turn off **Allow FP16 (Restart)** and restart the game.

## Shaders

Turn on **Enable shaders (Restart)** to use bundled vkBasalt; no separate installation is needed.

- **Effects:** effects run in the order you select them. Uncheck and recheck one to move it last; **Clear all** removes the chain.
- **Sharpening:** Off, CAS, or DLS, with adjustable **Sharpness**. **DLS denoise**, shown for DLS, limits sharpening of grain and noise.
- **Anti-aliasing:** Off, FXAA, or SMAA.
- More effects increase GPU cost. **HDR Look (SDR)** changes appearance without enabling HDR.

Select **Customize shaders** to adjust enabled effects. For finer adjustments, type a value beneath a slider. **Reset shader to defaults** resets only the selected effect, preserving values its author marked as non-resettable. Choose which effects to enable in **Effects**.

Palettes such as Nostalgia's **Custom palette** appear as colour swatches. Select a swatch to edit its RGB channels with sliders or exact values. Only the selected colour's controls are expanded; reset still applies to the whole effect. Colour controls require metadata from the matching Renderer helper; older helpers show numeric fields instead.

Adjustments save with the selected profile and are shared across AC and battery modes. Copies retain them; deleting the profile removes them. Unchecking a custom shader retains its values, while deleting its registration removes them. Changes apply live when Shaders was enabled at game launch. Rebuilding an effect may briefly hitch, and higher quality or iteration settings can increase GPU cost.

The popup sits on the left and closes the Quick Access side menus. Its header shows **Saving...** until pending adjustments are saved. **Hide controls** collapses it for a clearer view of the game while keeping the save status visible. Closing waits for pending saves; a failed save offers retry or discarding only the unsaved edits.

If the editor requests an update, install the matching Renderer. Custom effects must be vkBasalt-compatible; compile-time macros are not editable here. Reopen the editor after changing shader source or includes. See the [shader editor contract](../../engine/docs/LAYER-CHAINING.md#shader-parameter-editor-contract) for supported parameter types and implementation details.

### Crop & Stretch

Select **Crop & Stretch** in **Effects**, then open **Customize shaders**. **Left crop (%)**, **Right crop (%)**, **Top crop (%)**, and **Bottom crop (%)** independently remove part of that edge and stretch the remaining image to fill the output. All four default to zero. For example, Top and Bottom at 5 remove 5% from each edge and stretch the remaining 90% vertically; Left and Right at zero keep the horizontal framing. **Reset shader to defaults** restores the original framing.

The controls apply live through the normal per-profile shader editor. Each edge is limited to 49% so opposing edges cannot cross. Cropping affects the whole game image, including HUD elements and subtitles, and independent horizontal/vertical stretching changes aspect ratio. It can remove bars within the game's image, but cannot remove borders added later by Gamescope or the display. Place it before other effects when those effects should use the stretched image.

### Custom shaders

**Add custom shader** registers a vkBasalt-compatible ReShade `.fx` file; enable its **Custom:** entry in **Effects**. Keep includes and textures accessible to Flatpak games.

Unchecking retains a shader for reuse. **Delete selected custom shaders** removes profile registrations and selections, preserving original files. **Refresh** reloads external edits; failed loads keep the previous chain active.

## Performance settings

The **Performance** tab lists the first six controls in this order. **Lossless.dll Path** and **GPU** are under **Manual Overrides**.

| Control | What it does |
| --- | --- |
| **Ultra Performance (Restart)** | Uses 60% Flow Scale with MAKO FG and 70% with LSFG, at least the Performance MAKO FG Mode, LSFG 3.1 Performance for LSFG 3.1, and MAKO Scaler when scaling is enabled. |
| **Flow Scale** | 25–100% motion-estimation resolution; lower saves GPU work at a quality cost. Ultra Performance locks it at 60% with MAKO FG and 70% with LSFG. For inputs with more pixels than 2560×1440, MAKO FG lowers the applied value, down to a minimum of 25%. At 3840×2160, a saved 80% becomes 53%. The overlay shows both values. |
| **Anti-Lag (Restart)** | Experimental and off by default. Reduces frame queueing in Proton games that use DXVK or VKD3D-Proton. It can reduce input lag with either Frame Generation model or with Frame Generation off. GPU-heavy games may lose FPS or show less even pacing. The setting is saved per profile and shared with [MAKO Renderer Configuration](../../engine/docs/CONFIGURATION.md). Restart the game after changing it. [Overlay status and launch-option precedence](../../engine/docs/CONFIGURATION-REFERENCE.md#anti-lag) |
| **GPU Headroom** | Live, Frame Generation-only control that reduces real FPS to target spare GPU capacity; see [GPU Headroom](#gpu-headroom). Off by default. |
| **Disable Steam Overlay (Restart)** | On by default. May reduce stutter; disables Steam's in-game overlay and FPS counter and may affect Steam Input. Gaming Mode menus and performance overlay remain available. |
| **Allow FP16 (Restart)** | Enables FP16 arithmetic for supported LSFG models and MAKO Scaler. MAKO FG uses half-precision storage and, on supported GPUs, half-precision comparisons during motion search. Turn the option off for FP32 throughout. LS1 always uses FP32. |
| **Lossless.dll Path (Restart)** | Optional global override for LSFG and LS1; leave empty for automatic detection. |
| **GPU (Restart)** | Optional GPU name, vendor:device ID, or PCI bus ID; blank selects automatically. Multi-GPU Frame Generation is unsupported. |

## MAKO Overlay

Turn on **Advanced > MAKO Overlay** and choose an **Overlay Style**. **Rectangle** (default) shows the active profile, FPS, timing and system readings. **Horizontal Bar** shows FPS and a frame-time graph in one row, with more readings when space allows. **FPS only** shows one rounded number for total output FPS, including generated frames.

The rectangle and counter share seven **Overlay Position** choices. The bar spans the game image and remembers its own **Top** or **Bottom** position. **Overlay Size** defaults to Medium, with Small and Large available. **Overlay Opacity** fades the whole overlay from 100% (default) down to 10%. All four controls apply live per profile. Shaders also affect the overlay.

Enable Frame Generation, Scaling, or HDR before launching to load the Renderer. Frame Generation can stay at `0x` if you only want the panel. If the panel stays hidden after you enable it, restart the game. If lowering **Overlay Opacity** leaves it opaque, the current swapchain or GPU may lack blend support. [Overlay readings and requirements](../../engine/docs/CONFIGURATION-REFERENCE.md#mako-overlay)

## Compatibility and external tools

Keep defaults unless a game needs a change. These controls are under **Tweaks**, except **Disable MAKO Renderer on Next Launch** under **Advanced** and the MangoHud controls under **External Tools**.

| Control | Use it for |
| --- | --- |
| **Dynamic Cadence Recovery** | Off by default. Rechecks games that change native FPS by briefly reducing generated work; these checks can lower output FPS or cause hitches under sustained GPU load. Clears base caps and GPU Headroom, resets Real Frame Priority and switches Partitioned to Fixed. Changing a cap or priority, or enabling GPU Headroom or Partitioned, turns Recovery off. |
| **Cadence Probe Interval** | 0.1–3 seconds between recovery checks; default 2 seconds. Shorter intervals react sooner but can hitch more often. |
| **Gamescope WSI (Restart)** | Coloured or pixelated motion artifacts in supported 64-bit host Gamescope games. |
| **Game Swapchain Images (Restart)** | Games that fail to start with MAKO; may reduce generated-frame availability. |
| **Extra Swapchain Image (Restart)** | Appears under Game Swapchain Images when enabled. Off by default. Try one additional image if Fixed mode skips frames. Keep Mailbox Presentation off. Use 2× with Scaling off, or set a Real FPS Limit for 2×–5× with Scaling off or set to Native Resolution. Turn it off if the game no longer starts. |
| **Mailbox Presentation (Restart)** | Games that hang or fail with Frame Generation's FIFO presentation; generated frames can be replaced before they are shown, which may reduce smoothness. |
| **Disable MAKO Renderer on Next Launch** | Temporarily bypassing the Renderer for troubleshooting. |
| **Disable Steam Deck Mode (Restart)** | Exposing settings hidden by a game's handheld mode. |
| **Enable Zink for OpenGL Games (Restart)** | Runs OpenGL through Vulkan. Disables RADV display compression and requests Gamescope composition during supported Game Mode launches to address colour speckles and tearing; see [requirements and restoration limits](../../engine/docs/WSI-ISOLATION.md#zink-launch-compatibility). |
| **Gamescope Composition (Restart)** | Shown while Zink is on, and on by default. Turn it off to let Gamescope scan the game out directly, which uses less GPU but can bring back tearing or black bands on some displays. Test per game. |
| **Force ALSA Audio (Restart)** | Audio stutter, sudden loud sounds or Zink compatibility problems. |
| **Enable MangoHud (Restart)** | Host games only; requires installed MangoHud and cannot run alongside MAKO Shaders for the same profile. |
| **Count Real Frames Only (Restart)** | Shown while MangoHud is enabled. Off normally counts all output frames. On requests real-frame counting, as does a MangoHud FPS limit detected at launch. See [MangoHud frame counting](../../engine/docs/LAYER-CHAINING.md#mangohud-frame-counting). |

For one MangoHud layout across profiles, create `~/.config/mako-render/mangohud.conf` and keep the normal `mako-run %command%` launch option. Profiles with MangoHud enabled select that file on the next supported host launch. See [shared MangoHud layouts](../../engine/docs/LAYER-CHAINING.md#shared-mangohud-layout) for an example, configuration precedence, and per-game exceptions.

## HDR

**HDR is experimental and disabled by default.** It works with Scaling, Frame Generation and Shaders in Gaming Mode on Steam Deck OLED or an HDR-capable external display, with HDR allowed in Gamescope. The Steam Deck LCD’s built-in display is SDR.

For the game's profile, open **Tweaks**, keep **Gamescope WSI** off and turn on **Enable HDR (Restart)**, restart the game, then enable HDR in its settings. Restart after changing MAKO’s HDR toggle or switching between HDR and SDR displays.

**HDR Quality** defaults to **Performance**. **Quality** retains full-precision shader/scaling buffers; **Balanced** uses compact buffers. With LSFG, both retain linear-light generation and full motion analysis; **Performance** also uses approximate HDR10 generation and coarser motion analysis. MAKO FG uses its own HDR processing and applies the same resolution-based Flow Scale adjustment as in SDR. Output resolution stays unchanged. Changes apply live with a brief hitch; lower precision may add banding or motion artifacts. See the [HDR pipeline](../../engine/docs/HDR-PIPELINE.md) for details.

## When changes apply

| Timing | Common settings |
| --- | --- |
| **Restart** | Enabling Frame Generation, Scaling, or Shaders; switching to or from MAKO FG or LSFG Next; Ultra Performance; FP16; DLL path; GPU; Anti-Lag; launcher compatibility controls |
| **Live** | Most Frame Generation controls; switching between LSFG 3.1 Quality and LSFG 3.1 Performance; scaling method, sharpness and Anti-Alias Before Scaling; Flow Scale; shader selections and adjustments; MAKO Overlay visibility, style, position, size and opacity |
| **May wait for resolution change or restart** | Scale Factor, Quality Supersampling, and changes needing more Frame Generation capacity |

## Panel helpers

MAKO Decky follows Steam's interface language. Press **R1** or **Hide info** to hide explanations and Experimental tags; repeat to show them. **Support MAKO** stays visible in both modes. Select it to show the QR code. Scan it with your device or choose **Or open Ko-fi manually**. **Advanced Details** shows installation information with copyable values.

For help, see [troubleshooting](TROUBLESHOOTING.md) or [collect diagnostics](COLLECT_DIAGNOSTICS.md). The [Renderer configuration reference](../../engine/docs/CONFIGURATION-REFERENCE.md) covers advanced settings.

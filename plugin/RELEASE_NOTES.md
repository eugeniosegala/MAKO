## What's new in MAKO Decky v5.5.0

<img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/deep-sea.png" alt="Deep Sea release artwork: the blue-and-white MAKO shark swims beside a glowing brass orrery in an ocean trench" width="100%">

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Deep Sea

> _“Where the deep has no dawn, we count the hours by the turning of the stars.”_
>
> **Sela Marrow, _Soundings of the Lower Tide_**

---

**Spectral Edge debuts in MAKO 5.5, which ships with MAKO FG V1.30.** MAKO’s proprietary GPU algorithm reduces ghosting around moving edges in generated frames. In a fast camera-turn test at 2× Balanced, large colour errors affected **50% fewer pixels on a moving character’s head** than with V1.24. V1.30 is now the default in MAKO Decky’s bundled Renderer. We plan to expand Spectral Edge in upcoming releases.

- **Less ghosting in fast turns:** The **50% reduction** above was measured at 2× Balanced. In the same test at 4× Balanced, **26% fewer pixels** on the character’s head showed large colour errors. [Benchmark results](https://github.com/eugeniosegala/MAKO/blob/render-v5.5.0/engine/docs/mako-fg/MODEL_CARD.md#evaluation)
- **Steadier repeating detail:** In a separate 2× Quality test, average track-marking placement error fell **75% on the first lap** and **50% on the second** compared with V1.24.
- **Faster first launches with MAKO FG:** Decky prepares the shared shader cache after Renderer installation and on plugin load. The install card shows progress, readiness and failure details. Start or retry with **Prepare MAKO FG shaders**. Games launched during preparation compile remaining shaders. Flatpaks fill per-app caches. [Shader preparation](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#shader-preparation)
- **Traditional Chinese (Taiwan):** The whole panel follows Steam’s language, including the new 5.5 controls. Translation by SunnyYang. [#129](https://github.com/eugeniosegala/MAKO/pull/129)
- **MAKO Overlay:** Enable **Advanced > MAKO Overlay** and choose **Rectangle**, **Horizontal Bar** or **FPS only**. The rectangle and counter share seven positions, and the bar spans the top or bottom edge. Adjust size and whole-panel opacity while playing. The bar includes a frame-time graph. The rectangle also shows the active profile and detailed FPS, timing and colour-coded system readings. [Overlay setup](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#mako-overlay)
- **Anti-Lag (experimental):** **Performance > Anti-Lag (Restart)** limits frame queueing per profile and can reduce input lag with or without Frame Generation. Off by default, it may lower FPS or disrupt pacing in GPU-heavy games. MAKO Overlay shows launch status. [Performance settings](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#performance-settings) · [#46](https://github.com/eugeniosegala/MAKO/issues/46)
- **MangoHud FPS limits:** Decky detects MangoHud caps from config files and the environment, including overrides that clear a cap. Detected caps request real-frame counting so generated output can exceed the game cap. [MangoHud limits](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/LAYER-CHAINING.md#mangohud-frame-counting) · [#114](https://github.com/eugeniosegala/MAKO/issues/114)
- **Lossless Scaling notice:** Warnings above **Image Processing** apply to the selected profile and power mode. Missing files leave your selection intact. On confirmed incompatibility, MAKO switches the affected setting to MAKO FG or MAKO Scaler and explains why.
- **Support MAKO:** The button replaces the community notice, stays visible when R1 hides explanations and opens a dialog with a Ko-fi link and QR code.
- **Recording with native Steam Input:** L3 + R3 now saves test recordings in native Steam Input games without a virtual gamepad. [Record test frames](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#record-test-frames)
- **Reset a profile:** **Reset** restores defaults for **Default** or a saved profile, even mid-game. It disables separate power settings and clears active shader effects, preserving the name, process matches, shared settings, and custom shader registrations and adjustments.
- **Game profiles:** In the profile menu, matching game names (including duplicate non-Steam shortcut titles) show their saved names in brackets. Capture skips renamed Wine threads and the MAKO FG helper. Live Status shows the applied profile if it differs from the one you’re editing.
- **Per-game launch options:** Search **Usage Instructions > Add Launch Option to Games** to toggle a game’s launch option. Decky preserves other options and shows where to edit shortcuts manually. Icons and instructions distinguish adding from copying, including **Copy MAKO + DeckyFG**. Contributed by Bruno Viana. [Launch option guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#adding-the-launch-option-from-mako-decky)
- **Clearer setup dialogs:** Hover and focus highlights distinguish game, app and runtime rows in **Add Launch Option to Games** and **Flatpak Setup**.
- **Adaptive recovery:** Real FPS recovers sooner even with Smooth Cadence. Fractional can use more real frames as games recover and smooth pacing when rendering waits for display. Fractional Automatic switches more smoothly between real-only output and frame generation in Gaming Mode. [#117](https://github.com/eugeniosegala/MAKO/issues/117)
- **Steam Remote Play:** On load, Decky can migrate enabled overrides to Steam’s newer streaming client or reapply them after updates. If the panel reports an update, close streams and select **Reapply Remote Play Override**. A verified original client can stream without MAKO if the runtime can’t start system Python. [Hugo Uchôas Borges, #124](https://github.com/eugeniosegala/MAKO/pull/124) · [Fix for #123](https://github.com/eugeniosegala/MAKO/issues/123) · [Remote Play guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/REMOTE-PLAY.md)
- **Bundled Renderer compatibility:** Frame Generation and Scaling support native Wayland Zink games using ordinary 8-bit SDR and apps with internally synchronized Vulkan queues (mpv with `vo=gpu-next`). Gamescope WSI compatibility preserves Zink game pacing. Queue fix by Guido Cella. [#113](https://github.com/eugeniosegala/MAKO/pull/113)

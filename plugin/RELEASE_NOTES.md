## What's new in MAKO Decky v5.8.0

<img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora.png" alt="Pandora release artwork: a blue-and-white mako swims toward a lantern beside an open golden amphora in a submerged shrine" width="100%">

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Pandora

> _“We marked the shrine by its lantern. On the return voyage, the lantern marked us.”_
>
> **Sela Marrow, _Soundings of the Lower Tide_**

---

Pandora brings **Spectral Edge v2** with MAKO FG V1.31 and **Partitioned frame generation**, and makes the panel easier to read. Games never share their motion vectors with MAKO, so MAKO FG now builds its own: **virtual motion vectors**, estimated from the real frames and guided by the camera's own movement, the real frame pacing and whether you're playing in first or third person. Partitioned frame generation splits your display's refresh rate between real and generated frames: choose how many real frames you want, and MAKO generates the rest.

- **Spectral Edge v2 (MAKO FG V1.31):** **Camera View** detects first or third person from the picture by default, keeping characters steady in third person and weapons and reticles sharp in first person. Road markings, HUDs and repeating structure hold steadier, cuts and fades stay clean, **Balanced**, **Performance** and **Extra Performance** are lighter, and uneven frame times need no extra motion work. Map **Camera Control** and **Movement Control** to reduce smearing on starts, stops and turns. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Partitioned frame generation:** A new **Frame Generation Type** beside **Fixed** and **Adaptive**. Set the real FPS you want in steps of 5, and MAKO generates the rest up to the refresh rate the running game reports, with the smallest multiplier that fills it. A coloured bar under the slider shows the real frames and each generated slot, and stays visible with **Hide info**. The right end pauses generation, and a lower **Game FPS Limit** applies instead. Profiles saved with Adaptive open as Adaptive, with **Fractional Adaptive** inside it. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#frame-generation)
- **Clearer panel:** Options that another setting reveals are tinted, with a blue bar at the edge, and a purple bar marks the options they reveal in turn. **Performance** now starts with Ultra Performance, Flow Scale, Anti-Lag, GPU Headroom and Disable Steam Overlay.
- **Anti-Alias Before Scaling:** MAKO Scaler adds a live SMAA toggle for SDR. **Live Status** shows whether it’s active. Thanks to LaurensBosscher for the SMAA prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits can apply during play. **Live Status** names the multiplier if a restart is needed.
- **Game FPS Limit:** Base FPS Cap has a new name and sits first under **Advanced**. With Partitioned, MAKO re-picks the multiplier when you change it.
- **Lossless Scaling:** LSFG and LS1 choices stay saved. Warnings beside each picker explain fallbacks and flag untested shaders. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Copy launch options:** Decky verifies clipboard writes when possible and retries if needed.
- **MAKO Overlay:** The detailed view shows which Camera View MAKO FG picked, and says what to change when Gaming Mode can't scale a game.
- **Bundled Renderer fixes:** Capped desktop games get steadier pacing, Desktop Mode games follow their display's own refresh rate, Smooth Cadence recovers sooner, and Game Mode VRR works for games from Flatpak launchers on Btrfs home folders. Games no longer freeze when minimized or when an overlay makes them rebuild their swapchain, seen on NVIDIA, and Chromium, Edge and Electron apps with bundled Vulkan loaders no longer crash. Diagnostics reports capture the first swapchain warning or error. [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138)

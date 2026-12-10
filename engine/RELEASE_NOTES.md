## What's new in MAKO Renderer v5.8.0

<img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora.png" alt="Pandora release artwork: a blue-and-white mako swims toward a lantern beside an open golden amphora in a submerged shrine" width="100%">

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Pandora

> _“When Pandora’s seal broke, the mako followed the one light the deep could not swallow.”_
>
> **Ondrel Vask, _Logs of the Fathom Watch_**

---

Pandora brings **MAKO FG V1.32** and **Partitioned frame generation**, and steadies pacing on the desktop. MAKO FG V1.32 keeps V1.30's picture, which holds characters steady in play, steadies repeating textures such as roof tiles, and runs on a faster runtime that cuts GPU time most where it matters on handhelds, at 4x. Partitioned frame generation splits your display's refresh rate between real and generated frames: choose how many real frames you want, and MAKO generates the rest.

- **MAKO FG V1.32:** V1.30's picture on a faster runtime, steadier on repeating textures. Roof tiles, balcony grilles and other repeating textures no longer flicker with texture copied from the real frames, and rendered scenes come out sharper with fewer ghost copies. At 4x it needs 10 to 20% less GPU time than V1.30 at 1280x800, while 2x and 3x cost about the same (2 to 4% more at 1440p). Motion follows the real frame pacing and continues smoothly into the frame's edges, so road lines and building edges near the borders break up less, and the motion search picks the fastest equivalent variant for your GPU. [Model card](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md)
- **Partitioned frame generation:** A new Frame Generation Type beside Fixed and Adaptive. Choose your real FPS and MAKO generates the rest up to the display refresh rate with the smallest multiplier that fills it, so 50 real FPS on a 120 Hz display gets 70 generated. In Qt, one slider sets it in steps of 5 FPS, a coloured bar shows the real frames and each generated slot, and the right end pauses generation. A lower Game FPS Limit still applies. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#frame-generation)
- **Desktop Mode:** The Renderer now reads the game window's display refresh (X11 games), so Partitioned, Fixed with a real-FPS limit, Match Display Refresh Rate and Auto-disable by Refresh Rate follow the actual display. A real-FPS limit also keeps its split when MAKO's own queue briefly holds the game.
- **MAKO Overlay:** The detailed view no longer repeats the real-FPS cap's owner. When Gaming Mode can't scale a game, it says what to change: turn off Gamescope WSI Compatibility or HDR, or use MAKO's launch option. [Overlay readings](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#mako-overlay)
- **Anti-Alias Before Scaling:** MAKO Scaler can smooth jagged edges with SMAA at game resolution in SDR. The toggle applies live. Thanks to LaurensBosscher for the SMAA prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits can apply during play, including in Game Mode. The MAKO Overlay names the multiplier if a restart is needed.
- **Frame pacing:** Fixed a recurring desktop hitch in games capped by MAKO. With Smooth Cadence, Adaptive can retry lower multipliers sooner. Base FPS Cap is now **Game FPS Limit**, and Qt calls Steady 2x FPS Cap **Steady Base Cap**, as MAKO Decky does.
- **Anti-Lag:** DXVK 3.2, now in Proton Experimental, removed the latency sleep that Anti-Lag turns on. With DXVK 3.2 or later, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay shows **Anti-Lag (queue cap only)**. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)
- **Clearer settings in Qt:** Options that another setting reveals sit in a tinted band under it, with a purple guide for the next level. Performance settings now start with Ultra Performance, Flow Scale, Anti-Lag, GPU Headroom and Disable Steam Overlay.
- **Lossless Scaling:** Qt keeps your LSFG and LS1 choices, explains fallbacks and flags untested shaders. `mako-cli inspect-dll` also reports which shaders were tested. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Compatibility:** Fixed a GPU process crash in Chromium, Edge and Electron apps with bundled Vulkan loaders. Games from Flatpak launchers now follow the profile’s VRR setting on Btrfs home folders. Games no longer freeze when minimizing or an overlay makes them rebuild their swapchain, seen on NVIDIA. Fixed an intermittent lock at about 17 FPS in Proton games that use VKD3D-Proton, where the game rebuilt its swapchain every frame and Frame Generation never started. [Browser setup](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/BROWSER_STREAMING_WITH_MAKO.md) · [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)
- **Diagnostics and setup:** Reports capture the first swapchain warning or error before a replacement. Source builds warn when they install no MAKO FG, thanks to DistantThunder. Qt shows the release codename and flags missing MAKO FG, and Qt and `mako-cli` now find MAKO FG in `lib64` installs. [PR #136](https://github.com/eugeniosegala/MAKO/pull/136)

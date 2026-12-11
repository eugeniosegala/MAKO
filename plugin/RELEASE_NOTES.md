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

Pandora brings **MAKO FG V1.32** and **Partitioned frame generation**, and makes the panel easier to read. MAKO FG V1.32 keeps V1.30's picture, which holds characters steady in play, steadies repeating textures such as roof tiles, and runs on a faster runtime that cuts GPU time most where it matters on handhelds, at 4x. Partitioned frame generation splits your display's refresh rate between real and generated frames: choose how many real frames you want, and MAKO generates the rest.

- **MAKO FG V1.32:** V1.30's picture on a faster runtime, steadier on repeating textures. Roof tiles, balcony grilles and other repeating textures no longer flicker with texture copied from the real frames, and rendered scenes come out sharper with fewer ghost copies. Subtitles that fade out or disappear now crossfade in place instead of tearing or doubling, for about 1% more GPU time. At 4x it needs 10 to 19% less GPU time than V1.30 at 1280x800 in Quality and Balanced and about a third less in Performance and Extra Performance, while 2x and 3x cost about the same (2 to 5% more at 1440p). Motion follows the real frame pacing, which saves GPU time when frames arrive unevenly, and continues smoothly into the frame's edges, so road lines and building edges near the borders break up less, and the motion search picks the fastest equivalent variant for your GPU. [Model card](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md)
- **Partitioned frame generation:** A new **Frame Generation Type** beside **Fixed** and **Adaptive**. Set the real FPS you want, 1 FPS at a time, and MAKO generates the rest up to the refresh rate the running game reports, with the smallest multiplier that fills it. A coloured bar under the slider shows the real frames and each generated slot, and stays visible with **Hide info**. The right end pauses generation, and a lower **Game FPS Limit** takes precedence. Profiles saved with **Adaptive Frame Generation** open as **Adaptive**, with **Fractional Adaptive** inside it. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#frame-generation)
- **Mapped controls:** Under **MAKO FG Mode**, map **Camera Control** and **Movement Control** to the stick, mouse or keys you play with, and MAKO FG restarts its motion estimate the moment you start, stop or turn, which reduces smearing for a small extra GPU cost. Both stay **Off** by default, and the game still gets every input. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Clearer panel:** Options that another setting reveals are tinted, with a blue bar at the edge, and a purple bar marks the options they reveal in turn. **Performance** now starts with Ultra Performance, Flow Scale, Anti-Lag, GPU Headroom and Disable Steam Overlay.
- **Anti-Alias Before Scaling:** MAKO Scaler adds a live SMAA toggle for SDR. **Live Status** shows whether it’s active. Thanks to LaurensBosscher for the SMAA prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits can apply during play. **Live Status** names the multiplier if a restart is needed.
- **Game FPS Limit:** Base FPS Cap has a new name and sits first under **Advanced**. With Partitioned, MAKO re-picks the multiplier when you change it. Changing it now keeps an explicit **Real Frame Priority**, as Qt does, and a Game FPS Limit or Target FPS above 240 set in Qt no longer resets the profile to its defaults.
- **Lossless Scaling:** LSFG and LS1 choices stay saved. Warnings beside each picker explain fallbacks and flag untested shaders. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Copy launch options:** Decky verifies clipboard writes when possible and retries if needed.
- **MAKO Overlay:** The detailed view says what to change when Gaming Mode can't scale a game.
- **Anti-Lag:** DXVK 3.2, now in Proton Experimental, removed the latency sleep that Anti-Lag turns on. With DXVK 3.2 or later, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay shows **Anti-Lag (queue cap only)**. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)
- **Bundled Renderer fixes:** Capped desktop games get steadier pacing, Desktop Mode X11 games follow their display's own refresh rate, Smooth Cadence recovers sooner, and Game Mode VRR works for games from Flatpak launchers on Btrfs home folders. Games no longer freeze when minimized or when an overlay makes them rebuild their swapchain, seen on NVIDIA, and Chromium, Edge and Electron apps with bundled Vulkan loaders no longer crash. VKD3D-Proton games no longer lock at about 17 FPS on some launches. Diagnostics reports capture the first swapchain warning or error. [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)

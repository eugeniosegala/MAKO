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

Pandora brings **Spectral Edge v2** with MAKO FG V1.31 and **Partitioned frame generation**, and steadies pacing on the desktop. Games never share their motion vectors with MAKO, so MAKO FG now builds its own: **virtual motion vectors**, estimated from the real frames and guided by the camera's own movement, the real frame pacing and whether you're playing in first or third person. Partitioned frame generation splits your display's refresh rate between real and generated frames: choose how many real frames you want, and MAKO generates the rest.

- **Spectral Edge v2 (MAKO FG V1.31):** Automatic Camera View tells first- and third-person games apart, keeping characters steady in third person and weapons, reticles and scenery sharp in first person. Reticles, repeating structure, road markings and HUDs hold steadier, ghost edges are softer, and cuts and fades to and from black stay clean. It scores higher than V1.30 on most rendered benchmarks. [Model card and benchmarks](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md)
- **Partitioned frame generation:** A new Frame Generation Type beside Fixed and Adaptive. Choose your real FPS and MAKO generates the rest up to the display refresh rate with the smallest multiplier that fills it, so 50 real FPS on a 120 Hz display gets 70 generated. In Qt, one slider sets it in steps of 5 FPS, a coloured bar shows the real frames and each generated slot, and the right end pauses generation. A lower Game FPS Limit still applies. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#frame-generation)
- **Lighter MAKO FG modes:** Balanced, Performance and Extra Performance build frames more lightly, and uneven frame times need no extra motion work. Balanced costs about the same as V1.30 at 2x, and every mode is cheaper than V1.30 at 3x and 4x on rendered camera paths.
- **Mapped controls:** Map Camera Control and Movement Control so MAKO FG restarts motion the moment you start, stop or turn, which reduces smearing. MAKO reads them without taking them from the game, and Qt warns when your user can't read the device. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Desktop Mode:** The Renderer now reads the game window's display refresh (X11 games), so Partitioned, Fixed with a real-FPS limit, Match Display Refresh Rate and Auto-disable by Refresh Rate follow the actual display. A real-FPS limit also keeps its split when MAKO's own queue briefly holds the game.
- **MAKO Overlay:** The detailed view shows which Camera View MAKO FG picked and no longer repeats the real-FPS cap's owner. When Gaming Mode can't scale a game, it says what to change: turn off Gamescope WSI Compatibility or HDR, or use MAKO's launch option. [Overlay readings](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#mako-overlay)
- **Anti-Alias Before Scaling:** MAKO Scaler can smooth jagged edges with SMAA at game resolution in SDR. The toggle applies live. Thanks to LaurensBosscher for the SMAA prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits can apply during play, including in Game Mode. The MAKO Overlay names the multiplier if a restart is needed.
- **Frame pacing:** Fixed a recurring desktop hitch in games capped by MAKO. With Smooth Cadence, Adaptive can retry lower multipliers sooner. Base FPS Cap is now **Game FPS Limit**, and Qt calls Steady 2x FPS Cap **Steady Base Cap**, as MAKO Decky does.
- **Clearer settings in Qt:** Options that another setting reveals sit in a tinted band under it, with a purple guide for the next level. Performance settings now start with Ultra Performance, Flow Scale, Anti-Lag, GPU Headroom and Disable Steam Overlay.
- **Lossless Scaling:** Qt keeps your LSFG and LS1 choices, explains fallbacks and flags untested shaders. `mako-cli inspect-dll` also reports which shaders were tested. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Compatibility:** Fixed a GPU process crash in Chromium, Edge and Electron apps with bundled Vulkan loaders. Games from Flatpak launchers now follow the profile’s VRR setting on Btrfs home folders. Games no longer freeze when minimizing or an overlay makes them rebuild their swapchain, seen on NVIDIA. [Browser setup](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/BROWSER_STREAMING_WITH_MAKO.md) · [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138)
- **Diagnostics and setup:** Reports capture the first swapchain warning or error before a replacement. Qt shows the release codename and flags missing MAKO FG. Qt and `mako-cli` now find MAKO FG in `lib64` installs. Thanks to DistantThunder. [PR #136](https://github.com/eugeniosegala/MAKO/pull/136)

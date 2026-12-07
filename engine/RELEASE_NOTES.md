## What's new in MAKO Renderer v5.6.0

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

Pandora sharpens camera turns and smooths pacing in capped games.

- **MAKO FG V1.31:** Automatic Camera View keeps characters steadier in third person and weapons and reticles sharper in first person. Optional input mappings reduce smearing on starts, stops and turns, and Qt warns when your user can't read the mapped device. [Model card and benchmarks](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md)
- **Anti-Alias Before Scaling:** MAKO Scaler can smooth jagged edges with SMAA at game resolution in SDR. The toggle applies live. Thanks to LaurensBosscher for the SMAA prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits can apply during play, including in Game Mode. The MAKO Overlay names the multiplier if a restart is needed.
- **Frame pacing:** Fixed a recurring desktop hitch in games capped by MAKO. With Smooth Cadence, Adaptive can retry lower multipliers sooner. Base FPS Cap is now **Game FPS Limit**, and Qt calls Steady 2x FPS Cap **Steady Base Cap**, as MAKO Decky does.
- **Lossless Scaling:** Qt keeps your LSFG and LS1 choices, explains fallbacks and flags untested shaders. `mako-cli inspect-dll` also reports which shaders were tested. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Compatibility:** Fixed a GPU process crash in Chromium, Edge and Electron apps with bundled Vulkan loaders. Games from Flatpak launchers now follow the profile’s VRR setting on Btrfs home folders. Games no longer freeze when minimizing or an overlay makes them rebuild their swapchain, seen on NVIDIA. [Browser setup](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/BROWSER_STREAMING_WITH_MAKO.md) · [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138)
- **Diagnostics and setup:** Reports capture the first swapchain warning or error before a replacement. Qt shows the release codename and flags missing MAKO FG. Qt and `mako-cli` now find MAKO FG in `lib64` installs. Thanks to DistantThunder. [PR #136](https://github.com/eugeniosegala/MAKO/pull/136)

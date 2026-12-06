## What's new in MAKO Decky v5.6.0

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

Pandora gives you more control over frame generation and scaling while you play.

- **MAKO FG V1.31:** **Camera View** detects first- or third-person views by default. Map **Camera Control** and **Movement Control** to reduce smearing on starts, stops and turns. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Anti-Alias Before Scaling:** MAKO Scaler adds a live SMAA toggle for SDR. **Live Status** shows whether it’s active. Thanks to LaurensBosscher for the SMAA prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits can apply during play. **Live Status** names the multiplier if a restart is needed.
- **Game FPS Limit:** Base FPS Cap has a new name and sits first under **Advanced**.
- **Lossless Scaling:** LSFG and LS1 choices stay saved. Warnings beside each picker explain fallbacks and flag untested shaders. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Copy launch options:** Decky verifies clipboard writes when possible and retries if needed.
- **Bundled Renderer fixes:** Capped desktop games get steadier pacing, Smooth Cadence recovers sooner, and Game Mode VRR works for games from Flatpak launchers on Btrfs home folders. [#137](https://github.com/eugeniosegala/MAKO/issues/137)

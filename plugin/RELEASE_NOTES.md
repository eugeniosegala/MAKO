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

Pandora makes game setup and troubleshooting easier from Decky.

- **Lossless Scaling:** LSFG and LS1 stay selectable without Lossless Scaling. A warning just above the Frame Generation Model or Scaling Method picker says when MAKO FG or MAKO Scaler runs instead, and your choice stays saved. Decky also flags untested LSFG and LS1 shaders and suggests `lsfg-vk` when it may help. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Game FPS Limit:** Base FPS Cap is now Game FPS Limit and sits first under **Advanced**. Its description shows how Fixed multiplies the limit and Fractional Adaptive fills the rest of Target FPS with generated frames. The MAKO Overlay uses the new name.
- **Higher multipliers apply live:** Raising the Fixed multiplier or Adaptive maximum above what the game started with now applies within a second, after one brief swapchain rebuild. If a game can't do that, Live Status names the multiplier that starts after a restart.
- **Anti-Alias Before Scaling:** With MAKO Scaler selected, a new toggle under **Scaling** smooths jagged edges with SMAA at the game's resolution before upscaling. It costs less than Shaders anti-aliasing on the upscaled output, applies while the game runs, and Live Status says when it is active or why HDR output runs without it. Thanks to [LaurensBosscher](https://github.com/LaurensBosscher), whose spatial-scaling research and SMAA prototype in [PR #131](https://github.com/eugeniosegala/MAKO/pull/131) led to it.
- **Copy launch options:** Decky verifies clipboard writes when Steam allows it and retries with another method if needed.
- **Bundled Renderer:** Smooth Cadence can retry lower Adaptive multipliers sooner. Support reports include more detail about swapchain replacements.

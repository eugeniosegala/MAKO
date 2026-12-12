## What's new in MAKO Decky v5.8.0

<img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora.png" alt="Pixel art of the blue-and-white MAKO shark chasing a golden star from Pandora’s box across a fiery eclipse" width="100%">

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Pandora

> _“‘Put the charts away,’ said the navigator. ‘The stars are still choosing their places.’”_
>
> **Sela Marrow, _Soundings of the Lower Tide_**

---

Swing the camera around your character and watch the rooftops behind them. With **Spectral Edge v2**, the tiles shimmer less and your character’s outline stays steady. Pandora bundles **MAKO FG V1.33**, which used **10.8% less GPU time** than V1.32 for 3× frame generation in **Balanced**, the default mode.

- **Cleaner motion at 2×:** Spectral Edge v2 builds **virtual motion vectors** from the game’s real frames. Road markings hold together near the screen edges and subtitles fade out in place. Compared with V1.30 from MAKO 5.5, V1.32 cut average image error by **7% to 13%** in five Balanced tests going from 30 to 60 FPS. In aiming tests, the scenery around the crosshair had **26% fewer visibly wrong pixels**.
- **From 30 to 120 FPS:** At 4×, V1.32 used **37% less GPU time** for frame generation than V1.30 in Extra Performance. Performance saved 29%, Quality 19% and Balanced 10% on the same rendered camera paths at 1280×800 on an AMD Steam Machine.
- **Savings across modes:** In separate 1280×800 tests on that machine, V1.33 cut frame-generation GPU time by **up to 11.4%** over V1.32 in Performance at 3×. Balanced also saved 8.0% at 2× and 7.0% at 4×. All 13,892 generated frames in the sequence comparison matched V1.32 pixel for pixel. [V1.33 benchmarks](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md#evaluation)
- **Mapped controls:** Under **MAKO FG Mode**, set **Camera Control** to the stick or mouse that turns the camera. In tests, reversing the camera left **up to 30% less ghosting** on characters. Set **Movement Control** to your movement stick or keys to reduce smearing when you stop or turn. Both default to **Off**. Mapping controls costs 2% to 6% more GPU time, and the game still receives every input. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Partitioned frame generation:** Choose **Partitioned** beside **Fixed** and **Adaptive**, then set **Real FPS**. The coloured bar shows how MAKO fills the display, such as 50 real and 70 generated frames per second at 120 Hz. Existing Adaptive profiles open as **Adaptive**. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#frame-generation)
- **Clearer panel:** Options that another setting reveals are tinted, and **Performance** starts with the settings you change most. Base FPS Cap is now **Game FPS Limit**, first under **Advanced**.
- **Turkish support:** Set Steam’s interface language to **Türkçe** and MAKO Decky follows automatically. Thanks to MAKHMUDuz for the Turkish translation. [PR #143](https://github.com/eugeniosegala/MAKO/pull/143)
- **Anti-Alias Before Scaling:** MAKO Scaler adds a live SMAA toggle for SDR, shown in **Live Status**. Thanks to LaurensBosscher for the prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits apply during play.
- **Lossless Scaling:** LSFG and LS1 choices stay saved, and warnings explain fallbacks and flag untested shaders. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Anti-Lag:** With DXVK 3.2 or later, now in Proton Experimental, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay says so. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)
- **Fixes:** MAKO FG no longer freezes games running near the display refresh rate. Capped desktop games pace more steadily, and Desktop Mode X11 games follow their display's refresh rate. NVIDIA games no longer freeze when minimized, Chromium, Edge and Electron apps no longer crash, VKD3D-Proton games no longer lock at about 17 FPS, and Flatpak-launched games get Game Mode VRR on Btrfs. A Game FPS Limit or Target FPS above 240 set in Qt no longer resets the profile, and **Copy launch options** retries failed clipboard writes. [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)

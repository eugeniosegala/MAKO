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

Pandora brings **Spectral Edge v2** with MAKO FG V1.33, a new **Partitioned** Frame Generation Type and a clearer panel.

- **Spectral Edge v2 (MAKO FG V1.33):** Games don't share their motion vectors, so MAKO FG now builds **virtual motion vectors** from the real frames, following the camera and the real frame pacing. Edges near the screen borders break up less, roof tiles and other repeating textures stop flickering, characters stay steady on fast camera turns, and fading subtitles crossfade cleanly. Compared with V1.32, Balanced at 1280x800 used 8.0% less GPU time at 2x, 10.8% less at 3x and 7.0% less at 4x on the test GPU. All 13,892 frames in the sequence test matched pixel for pixel. [Model card and benchmarks](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md)
- **Partitioned frame generation:** A new **Frame Generation Type** beside **Fixed** and **Adaptive**. Set your real FPS and MAKO generates the rest up to the game's refresh rate, with a coloured bar showing the real and generated frames. Profiles saved with **Adaptive Frame Generation** open as **Adaptive**. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#frame-generation)
- **Mapped controls:** Under **MAKO FG Mode**, map **Camera Control** and **Movement Control** to the stick, mouse or keys you play with, and Spectral Edge v2 reacts the moment you start, stop or turn: up to 30% less ghosting on characters when the camera reverses, for 2 to 6% more GPU time. Both are **Off** by default, and the game still gets every input. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Clearer panel:** Options that another setting reveals are tinted, and **Performance** starts with the settings you change most. Base FPS Cap is now **Game FPS Limit**, first under **Advanced**.
- MAKO Decky now follows Steam when you set its interface language to **Türkçe**. Thanks to MAKHMUDuz for the Turkish translation. [PR #143](https://github.com/eugeniosegala/MAKO/pull/143)
- **Anti-Alias Before Scaling:** MAKO Scaler adds a live SMAA toggle for SDR, shown in **Live Status**. Thanks to LaurensBosscher for the prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits apply during play.
- **Lossless Scaling:** LSFG and LS1 choices stay saved, and warnings explain fallbacks and flag untested shaders. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Anti-Lag:** With DXVK 3.2 or later, now in Proton Experimental, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay says so. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)
- **Fixes:** MAKO FG no longer freezes games running near the display refresh rate. Capped desktop games pace more steadily, and Desktop Mode X11 games follow their display's refresh rate. NVIDIA games no longer freeze when minimized, Chromium, Edge and Electron apps no longer crash, VKD3D-Proton games no longer lock at about 17 FPS, and Flatpak-launched games get Game Mode VRR on Btrfs. A Game FPS Limit or Target FPS above 240 set in Qt no longer resets the profile, and **Copy launch options** retries failed clipboard writes. [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)

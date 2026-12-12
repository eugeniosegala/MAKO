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

Swing the camera around your character. **Spectral Edge v2** keeps their outline steady as the rooftops sweep by. Steam Deck testers report **substantially better performance with MAKO FG V1.33 than with V1.30**, the model in MAKO 5.5.

- **Up to 39.1% less GPU time at 4×** in Extra Performance. On two rendered camera paths at 1280×800 on an AMD Steam Machine, V1.33 generated all three frames in 1.116 ms per pair, down from 1.833 ms with V1.30. Performance saved **30%** and Quality saved **19.1%**.
- **Cleaner motion in 20 out of 20 tests at 2×.** Going from 30 to 60 FPS, V1.33 reduced image error versus V1.30 in all five rendered sequences in every mode. Error fell by **up to 13.2%** in Balanced, the default. In separate aiming tests, the scenery around the crosshair had **26% fewer visibly wrong pixels**.
- **Less work for the GPU.** V1.33 groups pixel calculations, reuses samples and combines shader passes. On the same Steam Machine at 1280×800, 2× Quality used **14% less GPU time** for frame generation than V1.30 across four paths. With uneven input, 3× Balanced saved **12.3%** across two paths. [All modes and test results](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md#evaluation)
- **Virtual motion vectors** track the camera and moving objects using two real frames and the time between them. Roof tiles shimmer less, road markings follow the camera to the edge of the screen and subtitles fade out in place.
- **Map your controls in MAKO Decky.** Under **MAKO FG Mode**, set **Camera Control** to your camera stick or mouse and **Movement Control** to your movement stick or keys. MAKO FG checks motion again as soon as you turn, stop or change direction. In earlier camera reversal tests, mapping the camera reduced character ghosting by **up to 30%**. Mapping adds 2% to 6% to GPU time. Both controls default to **Off** and the game still receives every input. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Partitioned frame generation:** Choose **Partitioned** beside **Fixed** and **Adaptive**, then set **Real FPS**. The coloured bar shows how MAKO fills the display, such as 50 real and 70 generated frames per second at 120 Hz. Existing Adaptive profiles open as **Adaptive**. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#frame-generation)
- **Clearer panel:** Options that another setting reveals are tinted, and **Performance** starts with the settings you change most. Base FPS Cap is now **Game FPS Limit**, first under **Advanced**.
- **Turkish support:** Set Steam’s interface language to **Türkçe** and MAKO Decky follows automatically. Thanks to MAKHMUDuz for the Turkish translation. [PR #143](https://github.com/eugeniosegala/MAKO/pull/143)
- **Anti-Alias Before Scaling:** MAKO Scaler adds a live SMAA toggle for SDR, shown in **Live Status**. Thanks to LaurensBosscher for the prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits apply during play.
- **Lossless Scaling:** LSFG and LS1 choices stay saved, and warnings explain fallbacks and flag untested shaders. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Anti-Lag:** With DXVK 3.2 or later, now in Proton Experimental, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay says so. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)
- **Fixes:** MAKO FG no longer freezes games running near the display refresh rate. Capped desktop games pace more steadily, and Desktop Mode X11 games follow their display's refresh rate. NVIDIA games no longer freeze when minimized, Chromium, Edge and Electron apps no longer crash, VKD3D-Proton games no longer lock at about 17 FPS, and Flatpak-launched games get Game Mode VRR on Btrfs. A Game FPS Limit or Target FPS above 240 set in Qt no longer resets the profile, and **Copy launch options** retries failed clipboard writes. [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)

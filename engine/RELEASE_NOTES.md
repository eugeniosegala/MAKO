## What's new in MAKO Renderer v5.8.0

<img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora.png" alt="Pixel art of the blue-and-white MAKO shark chasing a golden star from Pandora’s box across a fiery eclipse" width="100%">

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Pandora

> _“Of all the stars that poured from Pandora’s box, only one swam against the tide. The mako knew its name.”_
>
> **Ondrel Vask, _Logs of the Fathom Watch_**

---

**Spectral Edge v2** keeps your character’s outline steady as the camera swings past railings, rooftops and road markings. Pandora brings that cleaner motion to MAKO Renderer with **MAKO FG V1.33**, which used **up to 11.4% less GPU time** than V1.32 for 3× frame generation in Performance mode.

- **Virtual motion vectors:** Spectral Edge v2 works out how the camera and objects move from two real frames and the time between them. Roof tiles shimmer less, road markings hold together near the screen edges and fading subtitles crossfade in place.
- **Cleaner aiming and camera turns:** In 2× aiming tests, Spectral Edge v2 in V1.32 produced **26% fewer visibly wrong pixels** in the scenery around the crosshair than V1.30 from MAKO 5.5. When generating 60 FPS from 30 FPS in Balanced, average image error fell **7% to 13%** across five sequences.
- **Up to 37% less GPU time at 4×:** On four rendered camera paths at 1280×800 on an AMD Steam Machine, V1.32 cut frame-generation time from 1.748 to 1.095 ms per real-frame pair in Extra Performance versus V1.30. Performance saved 29%, Quality 19% and Balanced 10%.
- **Same picture, lower GPU cost:** In separate 1280×800 tests on that machine, Balanced used **8.0% less GPU time at 2×, 10.8% less at 3× and 7.0% less at 4×** with V1.33 than with V1.32. All 13,892 generated frames in the sequence comparison matched V1.32 pixel for pixel. [V1.33 benchmarks](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md#evaluation)
- **Mapped controls:** Map **Camera Control** and **Movement Control** in Qt so MAKO FG can react as soon as you turn, stop or change direction. Mapping the camera reduced ghosting on characters by **up to 30%** in reversal tests. Mapped controls cost 2% to 6% more GPU time. Both are off by default, and the game still receives every input. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Partitioned frame generation:** Choose your **Real FPS** in Qt and MAKO generates the rest to fill the display. At 50 real FPS on a 120 Hz display, that means 70 generated frames per second. A coloured bar shows the split as you move the slider. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#frame-generation)
- **Desktop pacing:** X11 games follow their display's actual refresh rate, a recurring hitch in games capped by MAKO is gone, and with Smooth Cadence, Adaptive retries lower multipliers sooner.
- **Anti-Alias Before Scaling:** MAKO Scaler can smooth jagged edges with SMAA in SDR, live. Thanks to LaurensBosscher for the prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits apply during play, including in Game Mode.
- **Anti-Lag:** With DXVK 3.2 or later, now in Proton Experimental, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay says so. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)
- **Clearer settings:** In Qt, options that another setting reveals sit in a tinted band, Base FPS Cap is now **Game FPS Limit**, and LSFG and LS1 choices stay saved with fallbacks explained. The MAKO Overlay says what to change when Gaming Mode can't scale a game.
- **Turkish support:** Choose **Türkçe** in **Interface Settings > Language** or use `mako-cli --lang tr validate` for Turkish validation messages. Thanks to MAKHMUDuz for the Qt translation. [PR #143](https://github.com/eugeniosegala/MAKO/pull/143)
- **Fixes:** MAKO FG no longer freezes games running near the display refresh rate, and it restarts instead of hanging if the GPU loses its work. Chromium, Edge and Electron apps with bundled Vulkan loaders no longer crash, NVIDIA games no longer freeze when minimized, VKD3D-Proton games no longer lock at about 17 FPS, and Flatpak-launched games follow the profile's VRR setting on Btrfs. [Browser setup](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/BROWSER_STREAMING_WITH_MAKO.md) · [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)
- **Diagnostics and setup:** Reports capture the first swapchain warning or error, Qt and `mako-cli` find MAKO FG in `lib64` installs, and source builds warn when they install none, thanks to DistantThunder. Thanks to Daaboulex for fixing the DLL inspection test on bcachefs and ramfs. [PR #136](https://github.com/eugeniosegala/MAKO/pull/136) · [#142](https://github.com/eugeniosegala/MAKO/issues/142)

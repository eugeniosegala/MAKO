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

Pandora brings **Spectral Edge v2** with MAKO FG V1.33, a new **Partitioned** Frame Generation Type and steadier desktop pacing.

- **Spectral Edge v2 (MAKO FG V1.33):** Games don't share their motion vectors, so MAKO FG now builds **virtual motion vectors** from the real frames, following the camera and the real frame pacing. Edges near the screen borders break up less, roof tiles and other repeating textures stop flickering, characters stay steady on fast camera turns, and fading subtitles crossfade cleanly. Compared with V1.32, Balanced at 1280x800 used 8.0% less GPU time at 2x, 10.8% less at 3x and 7.0% less at 4x on the test GPU. All 13,892 frames in the sequence test matched pixel for pixel. [Model card and benchmarks](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md)
- **Partitioned frame generation:** Choose your real FPS and MAKO generates the rest up to the display refresh rate, so 50 real FPS on a 120 Hz display gets 70 generated. In Qt, one slider sets it and a coloured bar shows the real and generated frames. [Configuration guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#frame-generation)
- **Mapped controls:** Map **Camera Control** and **Movement Control** to the stick, mouse or keys you play with, and Spectral Edge v2 reacts the moment you start, stop or turn: up to 30% less ghosting on characters when the camera reverses, for 2 to 6% more GPU time. Both are off by default, and the game still gets every input. [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)
- **Desktop pacing:** X11 games follow their display's actual refresh rate, a recurring hitch in games capped by MAKO is gone, and with Smooth Cadence, Adaptive retries lower multipliers sooner.
- **Anti-Alias Before Scaling:** MAKO Scaler can smooth jagged edges with SMAA in SDR, live. Thanks to LaurensBosscher for the prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)
- **Live multipliers:** Higher Fixed and Adaptive limits apply during play, including in Game Mode.
- **Anti-Lag:** With DXVK 3.2 or later, now in Proton Experimental, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay says so. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)
- **Clearer settings:** In Qt, options that another setting reveals sit in a tinted band, Base FPS Cap is now **Game FPS Limit**, and LSFG and LS1 choices stay saved with fallbacks explained. The MAKO Overlay says what to change when Gaming Mode can't scale a game.
- Choose **Türkçe** in **Interface Settings > Language** or use `mako-cli --lang tr validate` for Turkish validation messages. Thanks to MAKHMUDuz for the Qt translation. [PR #143](https://github.com/eugeniosegala/MAKO/pull/143)
- **Fixes:** MAKO FG no longer freezes games running near the display refresh rate, and it restarts instead of hanging if the GPU loses its work. Chromium, Edge and Electron apps with bundled Vulkan loaders no longer crash, NVIDIA games no longer freeze when minimized, VKD3D-Proton games no longer lock at about 17 FPS, and Flatpak-launched games follow the profile's VRR setting on Btrfs. [Browser setup](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/BROWSER_STREAMING_WITH_MAKO.md) · [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)
- **Diagnostics and setup:** Reports capture the first swapchain warning or error, Qt and `mako-cli` find MAKO FG in `lib64` installs, and source builds warn when they install none, thanks to DistantThunder. Thanks to Daaboulex for fixing the DLL inspection test on bcachefs and ramfs. [PR #136](https://github.com/eugeniosegala/MAKO/pull/136) · [#142](https://github.com/eugeniosegala/MAKO/issues/142)

## What's new in MAKO Decky v5.8.0

<img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora.png" alt="Pixel art of the blue-and-white MAKO shark chasing a golden star from Pandora’s box across a fiery eclipse" width="100%">

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Pandora

> _“Pandora called the golden star in her box ‘bait’. We laughed until a fin broke the sky.”_
>
> **Sela Marrow, _Soundings of the Lower Tide_**

---

Pandora brings **Spectral Edge v2** for cleaner outlines and **Motion Boost** for smoother turns at low frame rates. In tests without Motion Boost, MAKO FG V1.33 produced **40.8% fewer pixels in ghost outlines** than V1.30 across 55 scenes in Balanced mode. With Extra Performance at 4×, it used **37% less GPU time for frame generation** in one 800p driving scene.

- **Motion Boost:** Camera turns can feel snappier on Steam Deck, especially at low frame rates. On a **60 Hz** display, **2×** takes a game from **30 to 60 FPS** by adding one frame between each pair the game renders. Motion Boost softens moving detail in those extra frames. On MAKO Decky’s **Frame-gen** tab, select **MAKO FG** and look below **Camera Control**. Move the slider from **Off** (default) to **Medium**, **Strong** or **Extreme** while playing. The effect scales with the frame resolution. Higher levels trade sharpness for smoothness.<br><br><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora-motion-boost.webp" alt="Four synchronized views of a knight during a camera turn. From Off to Mild, Strong and Extreme, the highlighted torch gets progressively softer. All four views sharpen when the camera stops." width="100%"><br>_Watch the torch in the gold brackets. This illustration exaggerates the softening so you can compare the four levels. Motion Boost changes how turns look without reducing input latency._

- **MAKO FG roadmap:** Over the coming months, we’re tuning the motion engine for sudden turns and stops, working on clearer frames at **4×, 5× and beyond**, and refining **Spectral Edge** to reduce ghost trails. A smaller update may come first. The codename for the next major release? The shark ate that corner of the map.<br><br><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora-roadmap.png" alt="MAKO FG roadmap. MAKO 5.0 introduced MAKO FG, 5.5 added Spectral Edge and 5.8 brings Spectral Edge v2. A small dot marks a possible update before the large gold question mark for the next major release. Two more question marks follow as two ghosts flee the harbour with a suitcase." width="100%">

- **Clearer outlines in motion:** **Spectral Edge v2** works in all four MAKO FG modes. Roof tiles and fences stay steadier during jumps and turns. Road markings stay clearer near the screen edges and subtitles fade out in place.<br><br><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora-quality.png" alt="In Balanced mode, MAKO FG V1.33 produced 40.8% fewer pixels in ghost outlines around characters and vehicles than V1.30. At 2×, the pixel count fell by 41.5% and the average colour error by 9.0%. At 3×, the pixel count fell by 38.7% and the average colour error by 8.6%. At 4×, the pixel count fell by 41.8% and the average colour error by 7.8%." width="100%"><br>_We tested 511 generated frames at 80% Flow Scale (V1.33 pre-release vs V1.30). Average colour error fell 8.3% overall but rose slightly on the player and HUD. Fine detail can look softer._

- **GPU time for frame generation:** Start with the default **Balanced** mode and **80% Flow Scale**. If you see trails during fast turns, try **Quality**. In one 800p scene at **4×**, **Extra Performance** saved the most GPU time compared with V1.30. **Performance** used the least GPU time in that test.<br><br><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora-benchmarks.png" alt="In one demanding scene at 800p and 4×, a pre-release build of MAKO FG V1.33 used 37% less GPU time for frame generation than V1.30 in Extra Performance, 18.9% less in Quality, 7.5% less in Balanced and 29.2% less in Performance." width="100%"><br>_We timed frame generation alone at 4× (V1.33 pre-release vs V1.30, AMD Steam Machine). In [2× tests](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md#evaluation), Extra Performance used 0.9% less GPU time at 800p and 3.5% more at 1440p._

- **Map your controls in MAKO Decky:** Try this if you see **ghost trails when you stop or turn sharply**. Under **MAKO FG Mode**, set **Camera Control** to your camera stick or mouse and **Movement Control** to your movement stick or keys. When you start, stop, reverse direction or change speed sharply, MAKO FG checks the latest frames so generated frames are less likely to follow the old direction. Mapping works in every mode at every multiplier. The game still receives every input. Mapping uses extra GPU time and can make trails worse in some games. If that happens, set both controls back to **Off** (the default). [MAKO FG guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/MAKO-FG.md#mapped-controls)<br><br><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora-controls.webp" alt="A sphere labelled “Estimated motion” follows a knight. A cyan arrow shows the left stick moving the knight and an amber ring shows the right stick turning the camera. The indicator switches from tracking motion to rechecking frames when an input changes suddenly." width="100%"><br>_The sphere illustrates estimated motion. Your controls tell MAKO FG when to check. It compares two consecutive frames to estimate what moved and how far, without access to the game’s motion vectors._

- **Partitioned frame generation:** Choose **Partitioned** beside **Fixed** and **Adaptive**, then set **Real FPS**. MAKO generates the remaining frames up to your display’s refresh rate or a lower Steam FPS limit.

- **Clearer panel:** Options that another setting reveals are tinted, and **Performance** starts with the settings you change most. Base FPS Cap is now **Real FPS Limit**, first under **Advanced**.

- **Turkish support:** Set Steam’s interface language to **Türkçe** and MAKO Decky follows automatically. Thanks to MAKHMUDuz for the Turkish translation. [PR #143](https://github.com/eugeniosegala/MAKO/pull/143)

- **Anti-Alias Before Scaling:** MAKO Scaler adds a live SMAA toggle for SDR, shown in **Live Status**. Thanks to LaurensBosscher for the prototype. [PR #131](https://github.com/eugeniosegala/MAKO/pull/131)

- **Live multipliers:** You can raise Fixed and Adaptive limits during play. If the game needs a restart, **Live Status** shows the pending setting.

- **Lossless Scaling:** LSFG and LS1 choices stay saved, and warnings explain fallbacks and flag untested shaders. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#lossless-scaling-availability)

- **Anti-Lag:** With DXVK 3.2 or later, now in Proton Experimental, or with VKD3D-Proton, Anti-Lag only caps the game's frame queue, and the MAKO Overlay says so. [Anti-Lag](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION-REFERENCE.md#anti-lag)

- **Fixes:** MAKO FG no longer freezes games running near the display refresh rate. Capped desktop games pace more steadily, and Desktop Mode X11 games follow their display's refresh rate. NVIDIA games no longer freeze when minimized, Chromium, Edge and Electron apps no longer crash, VKD3D-Proton games no longer lock at about 17 FPS, and Flatpak-launched games get Game Mode VRR on Btrfs. A Real FPS Limit or Target FPS above 240 set in Qt no longer resets the profile, and **Copy launch options** retries failed clipboard writes. [#137](https://github.com/eugeniosegala/MAKO/issues/137) · [#138](https://github.com/eugeniosegala/MAKO/issues/138) · [#141](https://github.com/eugeniosegala/MAKO/issues/141)

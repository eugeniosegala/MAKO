## What's new in MAKO Renderer v5.9.0

<p align="center">
  <img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/winter.png" alt="Pixel art of the blue-and-white MAKO shark breaking through sea ice toward a lighthouse under the northern lights" width="100%">
</p>

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Winter

> _“The first crack in the winter ice ran straight from the mako’s fin to the foot of the tower.”_
>
> **Ondrel Vask, _Logs of the Fathom Watch_**

---

**MAKO 5.9 introduces LSFG 4.0 and improves MAKO FG.** LSFG 4.0 is the newest frame generation model in Lossless Scaling, and MAKO Renderer now runs it alongside LSFG 3.1 Quality and Performance. MAKO’s support is an unofficial port, not affiliated with or endorsed by Lossless Scaling. LSFG 4.0’s image quality is excellent and matches Lossless Scaling’s own output. MAKO already runs it with optimizations, and some extra performance can still be gained. Early tests indicate that MAKO FG remains the best fit for handheld devices, where performance is more constrained. MAKO FG V1.34 reduces bright patches around moving characters, steadies backgrounds after fast camera stops and can save GPU time during steady turns.

- **Enable LSFG 4.0:** In Qt, open the **Frame Generation Model** list in the **Frame Generation** group and select **LSFG 4.0**, directly below MAKO FG. In a TOML profile, set `frame_generation_model = "lossless-scaling"` and `lsfg_model = "lsfg-4.0"`. MAKO loads LSFG 4.0 from your existing Lossless Scaling installation, just like LSFG 3.1. Restart the game when switching to or from LSFG 4.0.

<p align="center">
  <img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/winter-lsfg-4-0.png" alt="The Frame Generation Model list is open. LSFG 4.0 is highlighted directly below MAKO FG, above LSFG 3.1 Quality and LSFG 3.1 Performance." width="70%"><br>
  <em>Illustration of Qt’s Frame Generation Model list. LSFG 4.0 appears when Lossless Scaling includes it.</em>
</p>

- **LSFG performance:** With the latest Lossless Scaling, LSFG 4.0 and both LSFG 3.1 modes can run in FP16 in native and Flatpak builds. **Allow FP16 for All Profiles** is on by default, and FP16 used less GPU time than FP32 in our AMD tests. On AMD GPUs using RADV, MAKO also splits the heaviest LSFG 4.0 and LSFG 3.1 Quality stages into smaller GPU jobs, so they can use less GPU time in both FP16 and FP32.
- **Compatibility:** LSFG 4.0 needs the latest version of Lossless Scaling from Steam’s default branch. Older versions and the `lsfg-vk` branch only include LSFG 3.1, which keeps working as before. If your Lossless Scaling version or GPU doesn’t support LSFG 4.0, MAKO FG takes over when the game starts, Qt shows a warning and, if enabled, the MAKO Overlay notes the switch.
- **MAKO FG V1.34 (SDR):** At low frame rates, MAKO FG now leaves fewer bright patches around moving characters. At 2× and 3×, **Extra Performance** checks for sudden stops after fast camera pans, which reduces background wobble even without mapped controls. At 2×, **Quality** can save GPU time during steady turns with a mapped camera stick, including when going from 30 to 60 FPS. When you release the stick or reverse direction, MAKO FG estimates motion from scratch.
- **Anti-Lag:** Steadier frame pacing in **Partitioned** and capped **Fixed** modes. With a Real FPS Limit, MAKO now keeps the expected mix of generated frames for each real frame, instead of letting one long run of generated frames lead to another while Anti-Lag stops the game from queuing ahead.
- **Fractional Adaptive:** After a slowdown, Real FPS can now climb back up instead of staying at the lower rate. This works with **Smooth Cadence** on or off, on the desktop and in Gaming Mode. MAKO raises the share of real frames in small measured steps so recovery stays smooth, and games that MAKO’s own queue held at half your refresh rate recover within seconds.
- **Gamescope:** In Gaming Mode, Fractional Adaptive with **Smooth Cadence** off now follows refresh rate changes, such as a change from Steam’s Performance menu, and keeps its frame timing current.
- **Vulkan:** Fixes frame generation crashes reported on NVIDIA GPUs in some DirectX 12 games. MAKO now submits its frame generation work on the same queue the game presents from, so it no longer collides with the game’s own GPU submissions. Thanks to bannert1337 for the detailed report. [Issue #149](https://github.com/eugeniosegala/MAKO/issues/149)
- **Controls:** Clearer camera and movement setup tips in Qt. The **Camera Control** and **Movement Control** descriptions now explain in plain words which stick, mouse or keys to choose.
- **Extra Swapchain Image:** If Fixed mode skips frames, turn off Mailbox Presentation and try one extra image. Use 2× with Scaling off. With a Real FPS Limit, you can use 2×–5× with Scaling off or set to Native Resolution. Restart the game to apply the change.
- **Lossless Scaling on an SD card:** LSFG and LS1 now find Steam's shader translator in your main Steam library when Lossless Scaling is installed on an SD card or another drive.
- **Flatpak games:** LSFG with Lossless Scaling 3.3 needs read access to Steam's runtime folders. If you set up Flatpak apps manually, add them as the [Flatpak guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/FLATPAK-GUIDE.md) shows.
- **Smaller Flatpak download:** The Flatpak runtime extensions are about 75% smaller because they no longer include debugging data, so installs and updates finish sooner.

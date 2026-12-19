## What's new in MAKO Decky v5.9.0

<p align="center">
  <img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/winter.png" alt="Pixel art of the blue-and-white MAKO shark breaking through sea ice toward a lighthouse under the northern lights" width="100%">
</p>

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Winter

> _“All winter we kept the lamp lit for the ships. Only the mako came home.”_
>
> **Sela Marrow, _Soundings of the Lower Tide_**

---

**MAKO 5.9 introduces LSFG 4.0 and improves MAKO FG.**

- **LSFG 4.0:** Lossless Scaling’s newest frame generation model, with image quality that matches Lossless Scaling’s own output. It already runs with optimizations, and more performance can still be gained. MAKO’s support is an unofficial port, not affiliated with or endorsed by Lossless Scaling. Choose it per game, with separate settings for battery and plugged-in play.
- **MAKO FG V1.34:** Fewer streaks at the screen edges in fast turns, fewer bright patches around moving characters, steadier backgrounds after fast camera stops and lower GPU cost in steady turns. MAKO FG remains the best fit for handhelds, where performance is more constrained.
- **Smoother frame pacing:** Anti-Lag and Fractional Adaptive keep a steadier rhythm and recover after slowdowns.
- **Fewer crashes:** Fixes frame generation crashes reported on NVIDIA GPUs in some DirectX 12 games.

### Details

- **Enable LSFG 4.0:** On the **Frame-gen** tab, open **Frame Generation Model (Restart)** and select **LSFG 4.0**, directly below MAKO FG. MAKO loads it from your existing Lossless Scaling installation. Restart the game to apply it.

<p align="center">
  <img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/winter-lsfg-4-0.png" alt="The Frame Generation Model list is open. LSFG 4.0 is highlighted directly below MAKO FG, above LSFG 3.1 Quality and LSFG 3.1 Performance." width="70%"><br>
  <em>Illustration of the Frame Generation Model list on MAKO Decky’s Frame-gen tab.</em>
</p>

- **Older LSFG models:** LSFG 3.1 Quality and Performance are still supported. When you leave LSFG 4.0, MAKO Decky restores your previous LSFG 3.1 choice, and you can still switch between the two LSFG 3.1 modes while playing.
- **Compatibility:** LSFG 4.0 needs the latest Lossless Scaling from Steam’s default branch. Older versions and the `lsfg-vk` branch include only LSFG 3.1, which keeps working as before. If your version doesn’t include LSFG 4.0, Decky shows a warning above the picker and MAKO FG runs instead.
- **MAKO FG V1.34:** Cleaner fast turns and moving characters.
    - Fast camera turns leave fewer dark streaks along the sides of the screen, most noticeably in dark scenes.
    - In SDR games at low frame rates, MAKO FG leaves fewer bright patches around moving characters.
    - In SDR games at 2× and 3×, **Extra Performance** checks for sudden stops after fast camera pans, which reduces background wobble even without mapped controls.
    - In SDR games at 2×, **Quality** can save GPU time during steady turns when **Camera Control** is mapped to your camera stick, including when going from 30 to 60 FPS. When you release the stick or reverse direction, MAKO FG estimates motion from scratch.
- **SteamOS and Decky Loader 4.0:** MAKO Decky reads your display’s refresh rate and Steam’s frame limit more reliably on newer SteamOS versions and with Decky Loader 4.0, so Partitioned frame generation plans around the right values.
- **Anti-Lag:** Steadier frame pacing in **Partitioned** and capped **Fixed** modes. With a Real FPS Limit, MAKO now keeps the expected mix of generated frames for each real frame.
- **Fractional Adaptive:** After a slowdown, Real FPS now climbs back up instead of staying at the lower rate, with **Smooth Cadence** on or off, on the desktop and in Gaming Mode. Games that MAKO’s own queue held at half your refresh rate recover within seconds.
- **Gamescope:** In Gaming Mode, Fractional Adaptive with **Smooth Cadence** off now follows refresh rate changes, such as a change from Steam’s Performance menu.
- **Vulkan:** Fixes frame generation crashes reported on NVIDIA GPUs in some DirectX 12 games. MAKO now submits its work on the same queue the game presents from. Thanks to bannert1337 for the detailed report. [Issue #149](https://github.com/eugeniosegala/MAKO/issues/149)
- **Controls:** The **Camera Control** and **Movement Control** descriptions now say plainly which stick, mouse or keys to choose.
- **Game Swapchain Images:** If unscaled Fixed 2× or capped Fixed 2×–5× skips frames, try [Extra Swapchain Image](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#compatibility-and-external-tools) with Mailbox Presentation off. Restart the game to apply the change.
- **Lossless Scaling on an SD card:** LSFG and LS1 now find Steam’s shader translator when Lossless Scaling is installed on an SD card or another drive.
- **Flatpak games:** In **Flatpak Setup**, prepare each app again so LSFG can run with the latest Lossless Scaling. Apps without access to your Steam folder run MAKO FG instead.
- **Smaller download:** The MAKO Decky ZIP is about 70% smaller because its bundled Flatpak runtime extensions no longer include debugging data.

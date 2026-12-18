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

You can now choose LSFG 4 from Lossless Scaling 3.3 for each game and power mode.

- **LSFG 4:** Select **LSFG 4** under **Frame Generation Model** on the **Frame-gen** tab, then restart the game. If LSFG 4 is unavailable, MAKO FG takes over. Decky remembers your LSFG 3.1 Quality or Performance setting.
- **SteamOS and Decky Loader 4.0:** More reliable refresh rate and frame limit detection.
- **Anti-Lag:** Steadier frame pacing in Partitioned and capped Fixed modes.
- **Fractional Adaptive:** Real FPS can recover after slowdowns with Smooth Cadence on or off.
- **Gamescope:** Fractional Adaptive now tracks refresh rate changes with Smooth Cadence off.
- **Vulkan:** Fixed a frame generation conflict in games that use multiple queues.
- **Controls:** Clearer camera and movement setup tips.
- **Game Swapchain Images:** Try [Extra Swapchain Image](https://github.com/eugeniosegala/MAKO/blob/main/plugin/docs/CONFIGURATION.md#compatibility-and-external-tools) if unscaled Fixed 2× or capped Fixed 2×–5× skips frames.
- **MAKO FG V1.34 (SDR):** Fewer bright patches during turns. 2×–3× Extra Performance reduces wobble after stops. 2× Quality can save GPU time on steady turns with a mapped stick.

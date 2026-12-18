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

MAKO Renderer now runs both LSFG 4 and LSFG 3.1 from Lossless Scaling 3.3.

- **LSFG 4:** Choose LSFG 4 in Qt or set `lsfg_model = "lsfg-4"` in your Lossless Scaling profile. Restart the game to switch models. If the DLL or GPU lacks support, MAKO FG takes over at startup.
- **Anti-Lag:** Steadier frame pacing in Partitioned and capped Fixed modes.
- **Fractional Adaptive:** Real FPS can recover after slowdowns with Smooth Cadence on or off.
- **Gamescope:** Fractional Adaptive now tracks refresh rate changes with Smooth Cadence off.
- **Vulkan:** Fixed a frame generation conflict in games that use multiple queues.
- **Controls:** Clearer camera and movement setup tips in Qt.
- **Extra Swapchain Image:** Can reduce frame skips in unscaled Fixed 2× and capped Fixed 2×–5×. Use Off or Native Resolution for Scaling and disable Mailbox Presentation.
- **MAKO FG V1.34 (SDR):** Fewer bright patches during turns. 2×–3× Extra Performance reduces wobble after stops. 2× Quality can save GPU time on steady turns with a mapped stick.

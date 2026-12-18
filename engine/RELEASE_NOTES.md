## What's new in MAKO Renderer v5.8.1

<p align="center">
  <img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/pandora.png" alt="Pixel art of the blue-and-white MAKO shark chasing a golden star from Pandora’s box across a fiery eclipse" width="100%">
</p>

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="https://raw.githubusercontent.com/eugeniosegala/MAKO/refs/heads/main/assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

### Release codename: Pandora

> _“The star turned first. The mako turned with it.”_
>
> **Ondrel Vask, _Logs of the Fathom Watch_**

---

Includes [everything in 5.8](https://github.com/eugeniosegala/MAKO/releases/tag/render-v5.8.0).

- **Anti-Lag:** Steadier frame pacing in Partitioned and capped Fixed modes.
- **Fractional Adaptive:** Real FPS can recover after slowdowns with Smooth Cadence on or off.
- **Gamescope:** Fractional Adaptive now tracks refresh rate changes with Smooth Cadence off.
- **Vulkan:** Fixed a frame generation conflict in games that use multiple queues.
- **Controls:** Clearer camera and movement setup tips in Qt.
- **Extra Swapchain Image:** Can reduce frame skips in unscaled Fixed 2× and capped Fixed 2×–5×. Use Off or Native Resolution for Scaling and disable Mailbox Presentation.
- **MAKO FG V1.34 (SDR):** Fewer bright patches during turns. 2×–3× Extra Performance reduces wobble after stops. 2× Quality can save GPU time on steady turns with a mapped stick.

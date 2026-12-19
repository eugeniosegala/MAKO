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

**LSFG 4.0 is here.** MAKO Renderer now runs the new frame generation model from Lossless Scaling 3.3 alongside LSFG 3.1 Quality and Performance.

- **Enable LSFG 4.0:** Select **LSFG 4.0** under **Frame Generation Model** in Qt or set `frame_generation_model = "lossless-scaling"` and `lsfg_model = "lsfg-4.0"` in TOML. Restart the game when switching to or from LSFG 4.0.
- **LSFG performance:** Native and Flatpak builds now support FP16 for both models from Lossless Scaling 3.3. On AMD GPUs using RADV, LSFG 4.0 and LSFG 3.1 Quality can now use less GPU time in both FP16 and FP32.
- **Compatibility:** Use the public Lossless Scaling 3.3 release for LSFG 4.0. If your DLL or GPU doesn’t support LSFG 4.0, MAKO FG takes over at startup.
- **Anti-Lag:** Steadier frame pacing in Partitioned and capped Fixed modes.
- **Fractional Adaptive:** Real FPS can recover after slowdowns with Smooth Cadence on or off.
- **Gamescope:** Fractional Adaptive now tracks refresh rate changes with Smooth Cadence off.
- **Vulkan:** Fixed a frame generation conflict in games that use multiple queues.
- **Controls:** Clearer camera and movement setup tips in Qt.
- **Extra Swapchain Image:** If Fixed mode skips frames, turn off Mailbox Presentation and try one extra image. Use 2× with Scaling off. With a Real FPS Limit, you can use 2×–5× with Scaling off or set to Native Resolution. Restart the game to apply the change.
- **Smaller Flatpak download:** The Flatpak runtime extensions are about 75% smaller because they no longer include debugging data.
- **MAKO FG V1.34 (SDR):** Fewer bright patches around moving characters at low frame rates. At 2× and 3×, Extra Performance reduces wobble after sudden camera stops. At 2×, Quality can save GPU time during steady turns with a mapped camera stick.

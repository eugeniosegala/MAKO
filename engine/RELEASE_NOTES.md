## What's new in MAKO Renderer v5.6.0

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

Pandora improves compatibility reporting and recovery after a slowdown.

- **MAKO FG V1.31:** Automatic Camera View, the new default, tells first-person and third-person games apart from the picture, so MAKO FG keeps characters steady in third person and weapons and reticles sharp in first person. Optional Camera Control and Movement Control mapping reduces smearing and jerky motion just after the camera or character starts, stops or turns, because MAKO FG works out motion afresh at those moments. On recorded camera paths, Balanced and lower use less GPU time than V1.30. [Model card](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/mako-fg/MODEL_CARD.md)
- **Lossless Scaling:** Qt always lets you select LSFG Quality, LSFG Performance, LS1 Quality and LS1 Performance, even without Lossless Scaling. A warning beside the Frame Generation Model or Scaling Method picker says when MAKO FG or MAKO Scaler runs instead, because Lossless Scaling is missing or the model fails, and your choice stays saved. Qt also warns about untested LSFG and LS1 shaders and suggests the `lsfg-vk` Steam branch when it may help. [Compatibility guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/CONFIGURATION.md#lossless-scaling-availability)
- **Adaptive recovery:** With Smooth Cadence enabled, Steady and Fractional Adaptive can retry a lower multiplier sooner after a near miss.
- **Anti-Alias Before Scaling:** A new MAKO Scaler option smooths jagged edges with SMAA at the game's resolution before upscaling, for games without their own anti-aliasing. It costs less than Shaders anti-aliasing on the upscaled output and can be toggled while a game runs. HDR output scales without it. Thanks to [LaurensBosscher](https://github.com/LaurensBosscher), whose spatial-scaling research and SMAA prototype in [PR #131](https://github.com/eugeniosegala/MAKO/pull/131) led to it. [Scaling guide](https://github.com/eugeniosegala/MAKO/blob/main/engine/docs/SCALING.md#anti-aliasing)
- **Steadier frame limits:** A game held at its Game FPS Limit or another MAKO cap no longer loses one generated frame every 10 seconds. On the desktop this showed as a small, regular hitch, for example at 30 FPS with Fixed 2x.
- **Game FPS Limit:** Qt and the MAKO Overlay now call Base FPS Cap Game FPS Limit. Qt lists it first under **Advanced Settings** and shows how Fixed multiplies the limit and Fractional Adaptive fills the rest of Target FPS with generated frames.
- **Higher multipliers apply live:** Raising the Fixed multiplier or Adaptive maximum above what the game started with now makes the game rebuild its swapchain once, including in Game Mode, so the new multiplier starts within a second instead of after a restart. If a game can't do that, the MAKO Overlay names the multiplier that waits.
- **Swapchain diagnostics:** Reports capture the first warning or error returned to a game before it replaced a swapchain, when available.
- **Version display:** Qt shows the version and release codename above the settings. [#133](https://github.com/eugeniosegala/MAKO/issues/133)
- **Builds without MAKO FG:** A source build without the MAKO FG release warns when it is configured, and Qt grays out MAKO FG and says why instead of offering it. Builds that install libraries in `lib64` now find MAKO FG from Qt and `mako-cli`. Thanks to [DistantThunder](https://github.com/DistantThunder) for [PR #136](https://github.com/eugeniosegala/MAKO/pull/136).
- **Gamescope VRR with Flatpak games:** The profile's VRR choice now applies to games from Flatpak launchers, such as Heroic, when your home folder is on btrfs. [#137](https://github.com/eugeniosegala/MAKO/issues/137)
- **Chromium and Electron apps:** Microsoft Edge and Electron apps that bundle their own Vulkan loader no longer crash their GPU process (exit code 133) when MAKO is enabled, in Flatpak or natively.

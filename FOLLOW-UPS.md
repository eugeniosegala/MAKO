# Follow-ups

Track only confirmed work triggered by a specific SteamOS or Gamescope release. Remove each entry in the change that closes it. [Compatibility cleanup policy](CLEANUPS.md)

## Gamescope 3.17 on stable SteamOS

When stable SteamOS ships Gamescope 3.17 or later, run both checks with the Gamescope package from that image.

- **MAKO Renderer.** With present diagnostics enabled, verify that the scaling bridge reports `timing_protocol=2`, receives per-output queue-completion feedback and gets fresh limiter timing after swapchain recreation. Review whether supported systems still need v1. If v2 becomes the minimum, retire the v1 readiness estimate from `past_present_timing` and the limiter cache in `legacyRefreshCycleNs`. [Bridge implementation](engine/mako-render/src/gamescope_scaling_surface.cpp) · [Supported protocols](engine/gamescope-compatibility.json)
- **MAKO Gym.** Run `MAKO-Gym/scripts/renderer_delivery.py` with `--selection limiter` and confirm the frame-limited bridge cases pass the existing v2 requirement of zero discarded frames from warm-up through drain. When Gym retires its v1 baseline for those cases, remove `legacy_limit_discard_allowance` and update its regression test and `MAKO-Gym/docs/RENDERER-DELIVERY.md`.

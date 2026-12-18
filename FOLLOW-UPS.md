# Follow-ups

Track only confirmed technical work triggered by a specific SteamOS or Gamescope release. Each bullet names its trigger, what to check, where it lives, and what closes it. Remove each bullet in the change that closes it. [Compatibility cleanup policy](CLEANUPS.md)

<a id="gamescope-317-on-stable-steamos"></a>

## MAKO Renderer

- **Gamescope 3.17 on stable SteamOS: bridge timing v2.** With the Gamescope package from the first stable SteamOS image that ships Gamescope 3.17 or later, and present diagnostics enabled, verify that the scaling bridge reports `timing_protocol=2`, receives per-output queue-completion feedback and gets fresh limiter timing after swapchain recreation. Closes when all three are confirmed. [Bridge implementation](engine/mako-render/src/gamescope_scaling_surface.cpp) · [Supported protocols](engine/gamescope-compatibility.json)
- **Gamescope 3.17 on stable SteamOS: bridge timing v1.** After that check, review whether supported systems still need v1. If v2 becomes the minimum, retire the v1 readiness estimate from `past_present_timing` and the limiter cache in `legacyRefreshCycleNs`. Closes with the change that retires them. [Bridge implementation](engine/mako-render/src/gamescope_scaling_surface.cpp)
- **Gamescope 3.17 on stable SteamOS: work-bound games at a cap's output slot.** Cap-clock display anchoring (`anchorOutputsToDisplay`) can return a game up to a refresh past its cap deadline, so one whose work fills about half the capped interval (14 ms at a 30 FPS cap with 2x on 120 Hz) arrives after its next generated slot and relies on source-interval spacing; a 6 to 11 ms stall of its own thread then gives a few one-refresh slips, as in MAKO 5.5. Bounding that spacing by the cap deadline, shifting the cap cadence by whole refreshes and keeping planned times when anchoring each made it worse in testing on 11 Dec 2026. With the Gamescope package from the first stable SteamOS image that ships Gamescope 3.17 or later, run the Gym edge-slip check below; if those rows still slip, redesign the anchoring for work-bound games. Closes when they pass without the allowance. [Spacing policy](engine/mako-render/src/presentation_policy.hpp) · [Display anchoring](engine/mako-render/src/swapchain/present/generated_frames.cpp)

## MAKO Gym

- **Gamescope 3.17 on stable SteamOS: limiter delivery.** With the Gamescope package from the first stable SteamOS image that ships Gamescope 3.17 or later, run `MAKO-Gym/scripts/renderer_delivery.py` with `--selection limiter` and confirm the frame-limited bridge cases pass the existing v2 requirement of zero discarded frames from warm-up through drain. Closes when those cases pass.
- **Gamescope 3.17 on stable SteamOS: v1 discard allowance.** When Gym retires its v1 baseline for those cases, remove `legacy_limit_discard_allowance` and update its regression test and `MAKO-Gym/docs/RENDERER-DELIVERY.md`. Closes with that Gym change.
- **Gamescope 3.17 on stable SteamOS: edge-slip allowance.** On that image, run `steady-60-at-120-work14` and `fixed-workload-60-at-120` 16 times each with `edge_slip_environment` disabled in `MAKO-Gym/scripts/renderer_delivery.py`. If they pass, remove the allowance, its regression test and its paragraph in `MAKO-Gym/docs/RENDERER-DELIVERY.md`. Closes with that Gym change.

# MAKO - Frame Generation, Scaling, and Shaders on SteamOS/Linux

<p align="center">
  <img src="plugin/assets/mako-logo.webp" width="256" alt="MAKO logo" />
</p>

<p align="center">
  <a href="https://trendshift.io/repositories/171701?utm_source=trendshift-badge&amp;utm_medium=badge&amp;utm_campaign=badge-trendshift-171701" target="_blank" rel="noopener noreferrer"><img src="https://trendshift.io/api/badge/trendshift/repositories/171701/daily?language=C%2B%2B" alt="eugeniosegala/MAKO | Trendshift" width="250" height="55" /></a>
</p>

<p align="center">
  <a href="https://discord.gg/NAVkyCq7Rc" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/badge/Discord-join-5865F2?style=flat-square&amp;logo=discord&amp;logoColor=white" alt="Join the MAKO Discord community" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/actions/workflows/tests.yml" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/actions/workflow/status/eugeniosegala/MAKO/tests.yml?branch=main&amp;style=flat-square&amp;label=tests" alt="Tests status" /></a>
  <a href="LICENSE.md" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/badge/license-GPL--3.0--or--later-0f766e?style=flat-square" alt="GPL-3.0-or-later license" /></a>
  <br />
  <a href="https://github.com/eugeniosegala/MAKO/releases/latest" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/v/release/eugeniosegala/MAKO?filter=plugin-%2A&amp;display_name=tag&amp;sort=semver&amp;style=flat-square&amp;label=Decky&amp;color=1d4ed8" alt="Latest MAKO Decky release" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases?q=render-v" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/v/release/eugeniosegala/MAKO?filter=render-%2A&amp;display_name=tag&amp;sort=semver&amp;style=flat-square&amp;label=Renderer&amp;color=1d4ed8" alt="Latest MAKO Renderer release" /></a>
  <img src="https://img.shields.io/badge/platform-SteamOS%20%7C%20Linux-6b8e23?style=flat-square" alt="SteamOS and Linux" />
</p>

<!-- prettier-ignore -->
> **Independent project:** MAKO is not an official Lossless Scaling, Decky Loader, lsfg-vk, vkBasalt, or ReShade release. MAKO does not contain or distribute Lossless Scaling, `Lossless.dll`, or extracted proprietary model payloads. The optional Lossless Scaling frame generation model (LSFG) and LS1 scaling read selected resources at runtime from a lawful, user-supplied <a href="https://store.steampowered.com/app/993090/Lossless_Scaling/" target="_blank" rel="noopener noreferrer">Lossless Scaling</a> installation; MAKO FG, the open MAKO Scaler, and bundled shaders do not require it. MAKO does not alter the user's DLL file, and translated resources remain process-local. Users are responsible for complying with the terms applicable to their copy. See <a href="THIRD_PARTY_NOTICES.md" target="_blank" rel="noopener noreferrer">Third-party notices</a>.

## Downloads

<p align="center">
  <a href="https://ko-fi.com/F0Q429XXET"><img src="assets/kofi-button.svg" align="middle" hspace="4" alt="Support MAKO on Ko-fi" /></a>
  <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer"><img src="https://img.shields.io/github/downloads/eugeniosegala/MAKO/total?style=flat&amp;label=total%20downloads&amp;color=0f766e" width="201" align="middle" hspace="4" alt="Total downloads across all MAKO Renderer and MAKO Decky release assets" /></a>
</p>

| Component | Recommended for | Releases |
| --- | --- | --- |
| **MAKO Decky** | Steam Deck, Steam Machine, and Decky Loader users (bundles MAKO Renderer) | <a href="https://github.com/eugeniosegala/MAKO/releases/latest" target="_blank" rel="noopener noreferrer">Latest MAKO Decky release (ZIP under Assets)</a> |
| **MAKO Renderer** | Direct Vulkan-layer installation without Decky | <a href="https://github.com/eugeniosegala/MAKO/releases/tag/render-v5.8.0" target="_blank" rel="noopener noreferrer">Latest MAKO Renderer release (Linux archive under Assets)</a> |
| **MAKO FG** | Standalone frame-generation model that can be used outside MAKO | <a href="https://huggingface.co/eugeniosegala/MAKO-FG" target="_blank" rel="noopener noreferrer">MAKO FG model and runtime on Hugging Face</a> |

Published Renderer packages currently target x86_64 Linux hosts and include layers for both 64-bit and 32-bit x86 game processes. Native AArch64/Armada packages are not included in this release.

MAKO is developed and tested on AMD GPUs with Mesa's RADV driver, including the Steam Deck. NVIDIA and Intel GPUs are community-tested. Options that need AMD hardware say so in the <a href="plugin/docs/CONFIGURATION.md" target="_blank" rel="noopener noreferrer">configuration guide</a>.

## Community

Join the official <a href="https://discord.gg/NAVkyCq7Rc" target="_blank" rel="noopener noreferrer">MAKO Discord</a> for discussion, testing, development, showcases, and live troubleshooting. GitHub remains the source of truth for <a href="https://github.com/eugeniosegala/MAKO/issues/new/choose" target="_blank" rel="noopener noreferrer">bug reports and feature requests</a>.

<!-- prettier-ignore -->
> [!TIP]
> **Want update alerts?** MAKO Decky and MAKO Renderer are published independently. At the top-right of the <a href="https://github.com/eugeniosegala/MAKO" target="_blank" rel="noopener noreferrer">MAKO GitHub repository</a> page, click **Watch** > **Custom**, select **Releases**, then click **Apply**. GitHub will notify you when a new release is published, subject to your GitHub notification settings.

## ✨ Feature Highlights

<p align="center">
  <br />
  <a href="plugin/docs/CONFIGURATION.md#frame-generation"><img src="assets/features/adaptive-frame-generation.webp" width="150" align="middle" alt="Adaptive Frame Generation" /></a>
  <a href="plugin/docs/CONFIGURATION.md#spatial-scaling"><img src="assets/features/scaling.webp" width="150" align="middle" alt="Scaling" /></a>
  <a href="plugin/docs/CONFIGURATION.md#shaders"><img src="assets/features/shaders.webp" width="150" align="middle" alt="Shaders" /></a>
  <a href="plugin/docs/CONFIGURATION.md#hdr"><img src="assets/features/hdr.webp" width="150" align="middle" alt="Experimental HDR" /></a>
  <br /><br />
</p>

- **Per-game frame generation models:** MAKO FG by default, or the optional Lossless Scaling models from your licensed installation, with quality and performance controls.
- **Reduced ghosting:** MAKO FG helps keep static HUD elements steady and uses **Spectral Edge v2** to reduce ghost trails behind moving characters and vehicles. LSFG Quality can also reduce ghosting, with extra safeguards on supported AMD GPUs.
- **Spatial scaling:** The open MAKO Scaler by default, with optional SMAA anti-aliasing before scaling, Cross12 and Cross12 + SMAA for exact SDR ratios from 2× to 6:5, or optional LS1 Quality and LS1 Performance, used alone or alongside frame generation.
- **Per-game shaders:** Live sharpening, anti-aliasing, colour, cinematic, and retro effects through bundled vkBasalt.
- **Frame generation modes:** **Fixed** uses your chosen multiplier (2×–5×). **Adaptive** targets a frame rate (30–240 FPS in MAKO Decky) up to a multiplier limit you set (2×–5×). **Partitioned** lets you set the game’s real FPS and fills the gap up to your display’s refresh rate or a lower Steam limit.
- **Display-aware pacing:** Adapts frame delivery to the presentation plan and Gamescope VRR state.
- **Experimental HDR:** HDR support for Scaling, Frame Generation, and Shaders through Gamescope.
- **64-bit and 32-bit x86 support:** Matching Vulkan layers for native and Flatpak games.
- **Gamescope recovery:** Preserves real frames during presentation pressure and Steam-menu transitions.
- **Automatic profiles:** Saves per-game renderer and compatibility settings, matched by Steam app ID or process.
- **Launcher integration:** Per-game setup for Heroic, Lutris, and EmuDeck, including Steam shortcuts.
- **Native Steam Remote Play:** Opt-in frame generation, scaling, and shaders on the receiving device, controlled from MAKO Decky or the Qt UI.

## What MAKO is

MAKO (**Motion-Adaptive Kernel Orchestration**) brings frame generation, spatial scaling, and bundled shader effects to Linux gaming. **MAKO FG and MAKO Scaler are the defaults and, with Shaders, work without Lossless Scaling. Only the optional Lossless Scaling frame generation model and LS1 scaling require it.** Scaling can run alone or alongside Frame Generation.

The project consists of two closely integrated components:

- **MAKO Decky** is the Decky Loader component, providing per-game controls, installation, updates, Flatpak preparation, and game launch integration.
- **MAKO Renderer** is the Vulkan layer that provides the graphics pipeline for frame generation and spatial scaling; its packages also include optional bundled shader effects.

For LSFG or LS1, install the **default public version** of Lossless Scaling through Steam. If MAKO recommends `lsfg-vk`, select that branch under **Lossless Scaling > Properties > Betas**. [Lossless Scaling compatibility](plugin/docs/CONFIGURATION.md#lossless-scaling-availability)

## In-game considerations

<!-- prettier-ignore -->
> [!TIP]
> **Try the game's V-Sync setting both on and off.** Neither setting is universally best: the result depends on the game, its FPS cap, VRR, and the compositor. Keep whichever option feels smoother and more responsive for that game.

If Frame Generation, Scaling, or Shaders behave unexpectedly, try Fullscreen, Borderless Fullscreen, and Windowed one at a time. For Scaling, lower the in-game resolution and check that **Live Status** shows **Input** smaller than **Display**. Switching display modes can change both the input resolution and GPU cost. See the <a href="plugin/docs/CONFIGURATION.md" target="_blank" rel="noopener noreferrer">configuration guide</a> for which controls apply live and which require a restart.

## Install and use

1. **Install Decky Loader (if you haven't already).** Switch to Desktop Mode and follow the <a href="https://github.com/SteamDeckHomebrew/decky-loader#-installation" target="_blank" rel="noopener noreferrer">official Decky Loader installation guide</a>, then return to Game Mode.
2. Open the <a href="https://github.com/eugeniosegala/MAKO/releases/latest" target="_blank" rel="noopener noreferrer">latest MAKO Decky release</a> and download its ZIP under **Assets**.
3. In Decky's settings, enable **Developer mode**, then select **Developer > Install Plugin from ZIP File**.
4. Open **MAKO Decky** and select **Install MAKO Renderer**. Installing the ZIP alone does not install its bundled Renderer.
5. For a native Steam or Proton game, copy the command from **Usage Instructions** into **Steam Properties > Launch Options**. The example below uses the default Steam Deck home directory.

    ```text
    /home/deck/.local/bin/mako-run %command%
    ```

    Or select **Add Launch Option to Games** in MAKO Decky, search for the game, and turn it on. For non-Steam shortcuts or games with existing options, see [which entries MAKO can edit](plugin/docs/CONFIGURATION.md#adding-the-launch-option-from-mako-decky).

6. Start the game, then choose its settings in [MAKO Decky](plugin/docs/CONFIGURATION.md#quick-start).

<!-- prettier-ignore -->
> [!IMPORTANT]
> If Decky does not show or reload **MAKO Decky** after installing a ZIP, uninstall it, install the ZIP again, and restart your Steam Deck or Steam Machine. Then open the plugin and repeat step 4.

### Optional graphics integrations

Shaders use bundled vkBasalt; no separate installation is needed. MAKO Decky also offers host-installed MangoHud and a per-profile **Gamescope WSI** compatibility option, independent of Scaling. See <a href="engine/docs/LAYER-CHAINING.md" target="_blank" rel="noopener noreferrer">optional graphics integrations</a> for ordering and limits.

### How to configure MAKO with third-party launchers

<a id="heroic"></a> <a id="heroic-and-other-flatpak-applications"></a> <a id="emudeck"></a> <a id="manually-added-flatpak-shortcuts"></a>

- [Heroic](plugin/docs/LAUNCHERS.md#heroic)
- [Lutris](plugin/docs/LAUNCHERS.md#lutris)
- [EmuDeck](plugin/docs/LAUNCHERS.md#emudeck)
- [Other Flatpak apps](plugin/docs/LAUNCHERS.md#manually-added-flatpak-shortcuts)
- [Other non-Steam games](plugin/docs/LAUNCHERS.md#other-non-steam-games)

### Updating MAKO Decky

1. Quit the games using MAKO.
2. Uninstall MAKO Decky, then install the newer ZIP through **Developer > Install Plugin from ZIP File**.
3. Restart your Steam Deck or Steam Machine.
4. Open MAKO Decky and select **Install MAKO Renderer** or the offered **Update MAKO Renderer**, even if the version number is the same. This installs the ZIP’s bundled Renderer and MAKO FG and refreshes the MAKO Flatpak extensions you already have.

Valid profiles and Steam launch options are kept. Removing or reinstalling MAKO Decky leaves Renderer, launchers, and the Remote Play override in place. Older Decky versions may remove Renderer; step 4 restores it. Invalid or unreadable Renderer configurations reset to defaults.

To remove Renderer, use **Remove MAKO Renderer** in Decky or the desktop **Uninstall MAKO Renderer** entry, which remains available after Decky is removed.

## Use MAKO Renderer directly

Decky is optional. Desktop Linux users can install MAKO Renderer directly:

1. Download and extract `MAKO-Renderer-v<version>-linux.tar.xz` from the <a href="https://github.com/eugeniosegala/MAKO/releases/tag/render-v5.8.0" target="_blank" rel="noopener noreferrer">latest MAKO Renderer release</a>, then run **Install MAKO Renderer**. The installer opens **MAKO Renderer Configuration** and shows the launch option.
2. For native Steam and Proton games, start the game and use **Detect Running Game…** in the configuration app. Save the profile match, copy the complete `mako-launch` option from **Profile Matching Saved** into **Steam Properties > General > Launch Options** and restart the game. See [Renderer usage](engine/README.md#usage) for profile matching, shaders, and direct desktop commands.
3. For Flatpak games, launchers, and emulators, install the matching extension and prepare each app before launch. Follow the [standalone Flatpak guide](engine/docs/FLATPAK-GUIDE.md).

Run the installer again to update. See the <a href="engine/README.md#direct-linux-installation" target="_blank" rel="noopener noreferrer">MAKO Renderer guide</a> for terminal installation and removal.

<!-- prettier-ignore -->
> [!IMPORTANT]
> MAKO Decky and the standalone archive share one native Renderer. Installing either selects its version: the standalone installer warns before replacing Decky's version, while Decky adopts a valid standalone installation or offers its bundled update when payloads differ, including same-version model changes. **Uninstall MAKO Renderer** removes the shared native files but keeps MAKO Decky, and keeps your profiles unless you choose to delete them; removing MAKO Decky preserves the independent Renderer and its launchers. Shared Flatpak extensions remain installed.

## Documentation

- <a href="plugin/docs/CONFIGURATION.md" target="_blank" rel="noopener noreferrer">MAKO Decky configuration</a>: panel controls, profiles, runtime boundaries, and compatibility.
- <a href="engine/docs/CONFIGURATION.md" target="_blank" rel="noopener noreferrer">MAKO Renderer configuration</a>: Qt controls, profiles, and game launch setup.
- <a href="engine/README.md" target="_blank" rel="noopener noreferrer">MAKO Renderer</a>: direct installation, usage, builds, and architecture guides.
- <a href="plugin/docs/TROUBLESHOOTING.md" target="_blank" rel="noopener noreferrer">Troubleshooting</a> and <a href="COLLECT_DIAGNOSTICS.md" target="_blank" rel="noopener noreferrer">diagnostics</a>: activation, presentation problems, and private reports.
- <a href="TESTING.md" target="_blank" rel="noopener noreferrer">Testing</a> and <a href="HOW_TO_RELEASE.md" target="_blank" rel="noopener noreferrer">releases</a>: contributor validation and publication.
- <a href="MAINTENANCE.md" target="_blank" rel="noopener noreferrer">Ongoing maintenance</a>: dependencies, version owners, upstream review triggers, and required checks.

## Featured in

Community creators and publications have covered and tested MAKO on Steam Deck, Steam Machine, and Linux. See <a href="plugin/docs/FEATURED_IN.md" target="_blank" rel="noopener noreferrer">Featured In</a> for videos, articles, and creator coverage.

## Credits and project lineage

MAKO builds on and integrates work from these open-source projects and their communities:

- **<a href="https://github.com/xXJSONDeruloXx/decky-lsfg-vk" target="_blank" rel="noopener noreferrer">Kurt Himebauch / xXJSONDeruloXx</a>** created the original Decky LSFG-VK plugin that formed the foundation of MAKO's Decky interface, installation workflow, and per-game controls.
- **<a href="https://github.com/PancakeTAS/lsfg-vk" target="_blank" rel="noopener noreferrer">PancakeTAS</a>** and the **lsfg-vk contributors** created the GPL-3.0-or-later version 2 Vulkan layer and Linux integration from which MAKO Renderer descends. MAKO's direct upstream baseline is <a href="https://github.com/PancakeTAS/lsfg-vk/commit/8b0da2661c6f3473a7fccc8ba643880050e71642" target="_blank" rel="noopener noreferrer"><code>8b0da266</code></a>; the exact lineage and migration commits are recorded in <a href="LICENSE.md#lsfg-vk-renderer-lineage" target="_blank" rel="noopener noreferrer">LICENSE.md</a>.
- **<a href="https://github.com/DadSchoorse/vkBasalt" target="_blank" rel="noopener noreferrer">Georg Lehmann / DadSchoorse</a>** and the **vkBasalt contributors** created the Vulkan post-processing layer that MAKO bundles through its maintained fork. Selected shader effects come from <a href="https://github.com/CeeJayDK/SweetFX" target="_blank" rel="noopener noreferrer">CeeJayDK/SweetFX</a> and <a href="https://github.com/crosire/reshade-shaders" target="_blank" rel="noopener noreferrer">crosire/reshade-shaders</a>; exact source and license details are in <a href="THIRD_PARTY_NOTICES.md" target="_blank" rel="noopener noreferrer">Third-party notices</a>.
- [Pascal Gilcher's iMMERSE](https://github.com/martymcmodding/iMMERSE) inspired the fast SMAA experiments for Cross12 + SMAA. The bundled implementation derives from [reference SMAA](THIRD_PARTY_NOTICES.md#smaa-for-cross12), not iMMERSE code.

MAKO also thanks the **Lossless Scaling developers** for the LS1 and LSFG models accessed through each user's licensed installation, the **Wine/vkd3d developers** whose shader translator enables the Vulkan LS1 path, and the **Decky Loader team**, community contributors, testers, guide authors, and creators who helped make the project possible. The open MAKO Scaler is independently implemented in this repository.

The original copyright and license notices are preserved in <a href="LICENSE.md" target="_blank" rel="noopener noreferrer">LICENSE.md</a>. MAKO is an independent community project and is not affiliated with or endorsed by Lossless Scaling, Decky Loader, or the credited upstream projects.

## License

MAKO is distributed under <a href="LICENSE.md" target="_blank" rel="noopener noreferrer">GPL-3.0-or-later</a>. Required upstream notices and the user-supplied proprietary-component boundary are recorded in <a href="THIRD_PARTY_NOTICES.md" target="_blank" rel="noopener noreferrer">Third-party notices</a>, and visual sources are recorded in <a href="ASSET_PROVENANCE.md" target="_blank" rel="noopener noreferrer">Asset provenance</a>. Contributions are accepted under the policy in <a href="CONTRIBUTING.md" target="_blank" rel="noopener noreferrer">CONTRIBUTING.md</a>.

## AI-assisted development

MAKO uses coding agents as part of an evidence-driven engineering workflow while keeping architecture, review, validation, and release decisions under human ownership. See <a href="AI_USE.md" target="_blank" rel="noopener noreferrer">AI use in MAKO</a> for the full approach.

## Contributors

MAKO thanks everyone whose commits or co-authored work is in this repository. This gallery is generated from the current branch's Git history, so it can differ from GitHub's own counts. Upstream projects and other forms of help are credited above. [GitHub Contributors graph](https://github.com/eugeniosegala/MAKO/graphs/contributors)

<!-- mako-contributors:start -->

<a href="https://github.com/Bruno-Viana"><img src="https://github.com/Bruno-Viana.png?size=48&amp;v=20261004" width="48" height="48" alt="@Bruno-Viana" /></a> <a href="https://github.com/DistantThunder"><img src="https://github.com/DistantThunder.png?size=48&amp;v=20261004" width="48" height="48" alt="@DistantThunder" /></a> <a href="https://github.com/eugeniosegala"><img src="https://github.com/eugeniosegala.png?size=48&amp;v=20261004" width="48" height="48" alt="@eugeniosegala" /></a> <a href="https://github.com/guidocella"><img src="https://github.com/guidocella.png?size=48&amp;v=20261004" width="48" height="48" alt="@guidocella" /></a> <a href="https://github.com/Hu2ki3"><img src="https://github.com/Hu2ki3.png?size=48&amp;v=20261004" width="48" height="48" alt="@Hu2ki3" /></a> <a href="https://github.com/hugouchoasborges"><img src="https://github.com/hugouchoasborges.png?size=48&amp;v=20261004" width="48" height="48" alt="@hugouchoasborges" /></a> <a href="https://github.com/LaurensBosscher"><img src="https://github.com/LaurensBosscher.png?size=48&amp;v=20261004" width="48" height="48" alt="@LaurensBosscher" /></a> <a href="https://github.com/lordkaus"><img src="https://github.com/lordkaus.png?size=48&amp;v=20261004" width="48" height="48" alt="@lordkaus" /></a> <a href="https://github.com/MAKHMUDuz"><img src="https://github.com/MAKHMUDuz.png?size=48&amp;v=20261004" width="48" height="48" alt="@MAKHMUDuz" /></a> <a href="https://github.com/PJ-568"><img src="https://github.com/PJ-568.png?size=48&amp;v=20261004" width="48" height="48" alt="@PJ-568" /></a> <a href="https://github.com/rosakodu"><img src="https://github.com/rosakodu.png?size=48&amp;v=20261004" width="48" height="48" alt="@rosakodu" /></a> <a href="https://github.com/Tak-attack"><img src="https://github.com/Tak-attack.png?size=48&amp;v=20261004" width="48" height="48" alt="@Tak-attack" /></a> <a href="https://github.com/w169q169"><img src="https://github.com/w169q169.png?size=48&amp;v=20261004" width="48" height="48" alt="@w169q169" /></a> <a href="https://github.com/WowOne987"><img src="https://github.com/WowOne987.png?size=48&amp;v=20261004" width="48" height="48" alt="@WowOne987" /></a> <a href="https://github.com/yangyws"><img src="https://github.com/yangyws.png?size=48&amp;v=20261004" width="48" height="48" alt="@yangyws" /></a>
<!-- mako-contributors:end -->

See <a href="CONTRIBUTING.md">Contributing</a> to get involved.

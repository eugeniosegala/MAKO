# MAKO Decky

<p align="center">
  <img src="assets/mako-logo.webp" width="256" alt="MAKO Decky logo" />
</p>

MAKO Decky installs and updates MAKO Renderer through Decky Loader. It manages per-game controls and launch setup for frame generation, scaling, and shaders, including supported Flatpak games.

## Download

**MAKO FG, MAKO Scaler, and Shaders work without Lossless Scaling.** See [optional Lossless Scaling setup](../README.md#what-mako-is) for LSFG and LS1 requirements.

Open the <a href="https://github.com/eugeniosegala/MAKO/releases/latest" target="_blank" rel="noopener noreferrer">latest MAKO Decky release</a> and download the ZIP under **Assets**. Previous Decky releases are available on the <a href="https://github.com/eugeniosegala/MAKO/releases" target="_blank" rel="noopener noreferrer">MAKO releases page</a>.

For direct Vulkan-layer installation without Decky, open the <a href="https://github.com/eugeniosegala/MAKO/releases/tag/render-v5.9.0" target="_blank" rel="noopener noreferrer">latest MAKO Renderer release</a> and download the Linux archive under **Assets**.

Published MAKO Renderer packages target x86_64 Linux hosts, with 64-bit and 32-bit x86 game-process layers. MAKO Decky safely refuses incompatible native AArch64/Armada installation; see <a href="docs/ARMADA.md" target="_blank" rel="noopener noreferrer">Armada and native AArch64 support</a> for that boundary. A source-built DroidDeck/AArch64 ZIP is documented in <a href="docs/DROIDDECK.md" target="_blank" rel="noopener noreferrer">MAKO Decky on DroidDeck and AArch64</a>.

## What it manages

- Installs and updates the per-user MAKO Renderer Vulkan layer and common `mako-run` wrapper.
- Saves per-game and per-process profiles, then selects them automatically by Steam application ID or process name.
- Offers Frame Generation, Scaling, Shaders, performance, and compatibility controls. **Live Status** shows active features and pending changes.
- Bundles vkBasalt shader effects and supports optional host-installed MangoHud and Gamescope WSI compatibility. See [graphics integrations](../engine/docs/LAYER-CHAINING.md) for limits.
- Offers an opt-in [native Steam Remote Play override](docs/CONFIGURATION.md#native-steam-remote-play) using ordinary saved profiles and verified original-client restoration.
- Prepares matching Vulkan runtime extensions and application access for supported Flatpak workflows.
- Shares the native Renderer with the standalone installer. Removing Decky keeps Renderer, its launchers, the Remote Play override, and your profiles. To remove the native Renderer itself, select **Remove MAKO Renderer** in Decky or **Uninstall MAKO Renderer** on the desktop. From a terminal, run `~/.local/bin/mako-installer --uninstall`. These removal options keep your Flatpak extensions. Decky keeps your profiles; the desktop and terminal uninstaller asks before deleting them.

Close games using MAKO before installing or updating the Renderer. Installation keeps valid profiles, resets unreadable or invalid configuration to defaults, and stops if the configuration is read-only. See [updates and recovery](docs/TROUBLESHOOTING.md#updates-and-flatpak-runtimes).

## Install and use

Follow the [installation guide](../README.md#install-and-use) to install Decky Loader, the MAKO Decky ZIP and the bundled MAKO Renderer. The ZIP alone leaves the Renderer uninstalled.

For native Steam or Proton games, select [Add Launch Option to Games](docs/CONFIGURATION.md#adding-the-launch-option-from-mako-decky) under **Usage Instructions** or copy the displayed command into **Steam Properties > Launch Options**. Start the game and [save its profile](docs/CONFIGURATION.md#quick-start). MAKO uses **Default** until a saved profile matches.

For Heroic, Lutris, EmuDeck, Flatpak applications, and [other non-Steam games](docs/LAUNCHERS.md#other-non-steam-games), follow the [launcher setup guide](docs/LAUNCHERS.md).

Follow the [update guide](../README.md#updating-mako-decky) to update MAKO Decky, its bundled Renderer, and installed Flatpak extensions. After replacing the ZIP, apply the Renderer update offered in Decky, even when the version number is unchanged.

If you installed Renderer with pacman, Decky's **Install MAKO Renderer** creates a separate user-local copy. Pacman keeps ownership of its package; keep Renderer versions aligned when they share profiles.

## MAKO FG

MAKO FG is bundled with MAKO Renderer. Choose MAKO FG or an optional Lossless Scaling model per game, then restart the game. See [MAKO FG setup](../engine/docs/MAKO-FG.md) for model details and limitations.

## Panel display

MAKO Decky follows Steam's interface language and falls back to English. Press **R1** to hide or restore explanations and Experimental tags. Warnings, status and recovery errors stay visible. This preference is independent of profiles and collapsed sections.

See the [configuration guide](docs/CONFIGURATION.md) for settings and profiles, [troubleshooting](docs/TROUBLESHOOTING.md) for common problems, and [Collect MAKO Decky Diagnostics](docs/COLLECT_DIAGNOSTICS.md) to create a report.

## Development

To build MAKO Decky from source or create a local test ZIP, follow the [packaging guide](docs/PACKAGING.md). Contributors should also follow the [testing guide](../TESTING.md).

Find panel controls in the [frontend code map](docs/FRONTEND-ARCHITECTURE.md) and installation, wrappers, and runtime status in the [backend code map](docs/BACKEND-ARCHITECTURE.md).

# MAKO Renderer

<p align="center">
  <img src="assets/mako-render-logo.webp" width="256" alt="MAKO Renderer logo" />
</p>

MAKO Renderer is a Vulkan layer for Frame Generation, spatial scaling, and optional shader effects on SteamOS and Linux. It supports Fixed and Adaptive Frame Generation with MAKO FG by default or the optional Lossless Scaling model, and spatial scaling with the open MAKO Scaler by default or optional LS1. **MAKO FG, MAKO Scaler, and Shaders work without Lossless Scaling.**

Only the optional Lossless Scaling frame generation model (LSFG) and LS1 scaling require a lawful, user-supplied <a href="https://store.steampowered.com/app/993090/Lossless_Scaling/" target="_blank" rel="noopener noreferrer">Lossless Scaling</a> installation. MAKO does not distribute or modify `Lossless.dll`. MAKO Renderer descends from the GPL-3.0-or-later lsfg-vk version 2 tree. See the <a href="../THIRD_PARTY_NOTICES.md" target="_blank" rel="noopener noreferrer">third-party notices</a> and <a href="../LICENSE.md#lsfg-vk-renderer-lineage" target="_blank" rel="noopener noreferrer">Renderer lineage</a>.

## Downloads

Download packages from the <a href="https://github.com/eugeniosegala/MAKO/releases/tag/render-v5.5.0" target="_blank" rel="noopener noreferrer">latest MAKO Renderer release</a>:

| Release file | Use it for |
| --- | --- |
| `MAKO-Renderer-v<version>-linux.tar.xz` | Direct Linux or SteamOS installation, with the Qt configuration UI and 64-bit/32-bit layers |
| `mako-renderer-bin-<version>-<pkgrel>-x86_64.pkg.tar.zst` | A system-wide installation on writable Arch Linux systems; see the [Arch guide](dist/arch/README.md#install-the-release-package) |
| `MAKO-Renderer-v<version>-flatpaks.tar.xz` | Vulkan runtime extensions for Flatpak games, launchers, and emulators |

GitHub's automatic **Source code** archives are not installable Renderer packages. Steam Deck and Steam Machine users who want a managed setup should use <a href="https://github.com/eugeniosegala/MAKO/releases/latest" target="_blank" rel="noopener noreferrer">MAKO Decky</a>.

## Installation

For LSFG or LS1, follow [optional Lossless Scaling setup](../README.md#what-mako-is).

### Steam Deck or Steam Machine

MAKO Decky is the recommended SteamOS path. Install its ZIP, open **MAKO Decky**, and select **Install MAKO Renderer**. Follow the <a href="../README.md#install-and-use" target="_blank" rel="noopener noreferrer">main installation guide</a> for game and launcher setup.

### Arch Linux package

On writable x86_64 Arch Linux with multilib enabled, install the unextracted `.pkg.tar.zst` release asset with pacman. Follow the [Arch guide](dist/arch/README.md#install-the-release-package) for the command, launch options, and coexistence with user-local installs.

### Direct Linux installation

Close games using MAKO, extract `MAKO-Renderer-v<version>-linux.tar.xz` into its own folder, and open **Install MAKO Renderer**. You can also run it from a terminal in the extracted folder.

```bash
"./Install MAKO Renderer" --install
```

The installer places MAKO under `~/.local` and keeps your profiles. It shows the launch option and opens **MAKO Renderer Configuration**. Run it again to update. MAKO Decky and the standalone archive share this installation, so installing either selects the active Renderer. To remove it, open **Uninstall MAKO Renderer** or run `~/.local/bin/mako-installer --uninstall`.

**MAKO Renderer Configuration** uses your system's Qt 6.2 or newer. Arch Linux and SteamOS include its Qt Quick modules in `qt6-declarative`. Debian and Ubuntu package each module separately; without them the configuration window cannot open and `mako-ui` exits with an error naming this section. Install the runtime modules with this command:

```bash
sudo apt-get install qml6-module-qtqml qml6-module-qtqml-models qml6-module-qtqml-workerscript \
    qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-dialogs \
    qml6-module-qtquick-layouts qml6-module-qtquick-templates qml6-module-qtquick-window
```

Flatpak applications require a matching runtime extension and per-application sandbox preparation. Follow the [Flatpak guide](docs/FLATPAK-GUIDE.md); a host `mako-launch` command cannot replace that setup.

## Usage

**A profile does not activate MAKO. Every standalone native Steam or Proton game must start through `mako-launch`.** Set the launch option once for each game, then use Steam normally.

### Native Steam or Proton game

1. Open **MAKO Renderer Configuration** from the application launcher, or run `~/.local/bin/mako-ui`.
2. Create or select a profile for the game. Add its executable under **Profile Matching > Matched Processes**, or start the game normally, select **Detect Running Game…**, save the match, and close the game. This first run is only for detection; MAKO cannot attach to a game that is already running.
3. Enable Frame Generation, scaling, and/or shader effects. Changes save automatically. Options labelled **Restart** take effect the next time the game starts.
4. Copy the launch option shown by the configuration window into **Steam Properties > General > Launch Options**. Without shaders or an explicit profile override, it is:

    ```text
    ~/.local/bin/mako-launch %command%
    ```

5. Start the game with Steam's **Play** button. The configuration window can be closed during play.

When shaders are enabled, use the complete launch option shown by the UI; it includes the selected profile and its isolated shader configuration. Selecting a profile in the UI chooses what you edit, while **Matched Processes** determines which program receives those settings. If no profile matches, MAKO stays inactive.

### Other launch types

For native Steam Remote Play, close streams and select **Override Remote Play** in the configuration app on the receiving x86_64 Linux device. Streams use the saved ordinary profile and normal live/restart rules. **Restore Steam Client** removes the override while retaining profiles; restore before removing a system package or manually deleting Renderer files. Requires system Python 3.11 or newer. See [Remote Play](../plugin/docs/REMOTE-PLAY.md) for setup and recovery.

| Game or application | How to start it |
| --- | --- |
| Direct desktop command | `~/.local/bin/mako-launch "/path/to/program"` |
| Native Heroic or Lutris game | Use the absolute `mako-launch` path as its Wrapper or Command prefix; see [launcher setup](../plugin/docs/LAUNCHERS.md) |
| Flatpak game, launcher, or emulator | Complete the [Flatpak setup](docs/FLATPAK-GUIDE.md), then launch it normally |
| Game managed by MAKO Decky | Use Decky's generated `mako-run` integration |

`%command%` is a Steam placeholder and must not be typed into a terminal. MAKO operates on Vulkan; Proton games work through DXVK or VKD3D-Proton, while OpenGL applications require the optional Zink setting.

For manual profile editing and the full setting reference, see [Advanced configuration](docs/CONFIGURATION-REFERENCE.md). To validate a configuration or collect a focused report, run:

```bash
~/.local/bin/mako-cli validate
~/.local/bin/mako-diagnostics
```

## In-game considerations

- Try the game's V-Sync setting both on and off and keep the smoother option for that game.
- For scaling, try different in-game resolutions and display modes. Check that the game presents a smaller input than the output; Fullscreen, Borderless Fullscreen, and Windowed can differ by game.
- Change Frame Generation, scaling, and shader effects one at a time when checking image quality or performance.

See [Scaling](docs/SCALING.md) for resolution and presentation details, or [Troubleshooting](docs/TROUBLESHOOTING.md) when MAKO does not activate or present correctly.

## Frame Generation profiling

Use `mako-cli benchmark --profile` for opt-in CPU submission/wait timings and GPU preprocessing/output timestamp spans. See [Frame Generation profiling](docs/FRAME-PROFILING.md) for arguments, warm-up guidance, output records and measurement limits.

## Build from source

The [build guide](docs/BUILDING-FROM-SOURCE.md#choose-the-right-build-path) covers CMake prerequisites, SteamOS development builds, and local host, Flatpak, and Arch packages. The optional Qt interface requires Qt 6.2 or newer.

## More documentation

- [Graphics stack overview](docs/GRAPHICS-STACK.md): where Linux, SteamOS, X11, Wayland, Gamescope, Proton, Vulkan, and MAKO fit together.
- [Renderer code map](docs/RENDERER-ARCHITECTURE.md): component owners and presentation file boundaries.
- [Configuration](docs/CONFIGURATION.md): Qt controls, profiles, and game launch setup.
- [Advanced configuration](docs/CONFIGURATION-REFERENCE.md): TOML fields, defaults, and environment variables.
- [Runtime transitions](docs/RUNTIME-TRANSITIONS.md): live, deferred, and restart-required changes.
- [Scaling](docs/SCALING.md): spatial scaling setup, behavior, and limitations.
- [Adaptive validation](docs/ADAPTIVE-VALIDATION.md): Adaptive scheduling and validation.
- [Optional graphics integrations](docs/LAYER-CHAINING.md): bundled vkBasalt chaining and isolation.
- [Flatpak guide](docs/FLATPAK-GUIDE.md): runtime extensions and application preparation.
- [Videos with MAKO](docs/VIDEOS_WITH_MAKO.md): Frame Generation and scaling with mpv.
- [Browser streaming with MAKO](docs/BROWSER_STREAMING_WITH_MAKO.md) covers Frame Generation for game streams and web video in Chromium and Google Chrome.
- [Troubleshooting](docs/TROUBLESHOOTING.md): activation, presentation, and diagnostics.
- [Collect diagnostics](docs/COLLECT_DIAGNOSTICS.md): create a standalone support report.
- [Building from source](docs/BUILDING-FROM-SOURCE.md): development and packaging requirements.

## MAKO FG

MAKO FG is bundled with MAKO Renderer. Choose MAKO FG or an optional Lossless Scaling model per game, then restart the game. See [MAKO FG setup](docs/MAKO-FG.md) for model details and limitations.

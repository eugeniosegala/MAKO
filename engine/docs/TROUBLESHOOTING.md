# Troubleshooting

## MAKO does not load

1. Use Vulkan, including DXVK/VKD3D-Proton for Windows games. Select Vulkan in emulators; OpenGL games may need [Zink](CONFIGURATION.md#launch-settings).
2. Check the [launch option](CONFIGURATION.md#native-launch-options) in Steam and restart the game. If it contains `MAKO_PROFILE`, verify the profile name. For automatic matching without Shaders or MangoHud, use this command with a user-local installation.

    ```text
    ~/.local/bin/mako-launch %command%
    ```

3. For terminal launches, replace `%command%` with the executable and arguments. Flatpak apps need [Flatpak preparation](FLATPAK-GUIDE.md).
4. For automatic matching, check **Matched Processes** against the executable that renders the game.

For native loader problems, run:

```bash
~/.local/bin/mako-launch vulkaninfo | grep -i VK_LAYER_MAKO_render
```

Install Vulkan-tools if `vulkaninfo` is missing. If no layer appears, check the installation and launch environment. For 32-bit games, ensure the matching 32-bit layer and manifest are installed.

## The layer loads but a feature does not start

- Enable the feature before launching and restart for options marked **Restart**.
- If LSFG or LS1 fails, check the warning beside its picker and confirm **Lossless.dll Path**. MAKO FG and MAKO Scaler work without Lossless Scaling. [Lossless Scaling compatibility](CONFIGURATION.md#lossless-scaling-availability)
- Clear an unnecessary **GPU** override; Frame Generation must use the game's GPU.
- For scaling, lower the in-game resolution and check the input/output sizes in diagnostics.
- Compare V-Sync on/off and test features separately.

To check configuration errors:

```bash
mako-cli validate --config ~/.config/mako-render/conf.toml
```

## Gamescope WSI, overlays, and HDR

Use [supported graphics integrations](LAYER-CHAINING.md). HDR is experimental and disabled by default. To use it on a supported Gamescope display, turn on **Enable HDR (Restart)**, restart the game, then enable HDR in the game. Keep full Gamescope WSI off; see [HDR setup](CONFIGURATION.md#hdr).

## Collect diagnostics

If the problem remains, [collect a diagnostics report](COLLECT_DIAGNOSTICS.md) and submit it privately through the linked form. Include the game, runtime, settings, and what went wrong; keep logs out of public issues.

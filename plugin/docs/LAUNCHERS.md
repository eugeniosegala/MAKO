# Third-party launcher setup

Install MAKO Renderer through MAKO Decky first. The examples use `/home/deck/.local/bin/mako-run`; if yours differs, use the path shown under **Wrapper installed on this device** in **Flatpak Setup**. MAKO needs Vulkan, including DXVK/VKD3D for compatible Windows games.

- [Heroic](#heroic)
- [Lutris](#lutris)
- [EmuDeck](#emudeck)
- [Manually added Flatpak shortcuts](#manually-added-flatpak-shortcuts)
- [Other non-Steam games](#other-non-steam-games)

For standalone MAKO Renderer, native launchers use `mako-launch`; Flatpak apps follow the [standalone guide](../../engine/docs/FLATPAK-GUIDE.md).

## Heroic

1. For Flatpak Heroic, prepare **Heroic** in **Flatpak Setup** and install the matching extension. Native Heroic skips this step.
2. Open the game's **Settings > Advanced** and set the first **Wrapper** field to:

    ```text
    /home/deck/.local/bin/mako-run
    ```

    Leave **Arguments** empty; do not add `%command%`.

3. Launch from Heroic or its Steam shortcut.

Remove the game's Wrapper to disable MAKO for that game.

## Lutris

1. For Flatpak Lutris, prepare **Lutris** in **Flatpak Setup** and install the matching extension.
2. Right-click the game and open **Configure > System options**. Enable **Advanced** if needed, then set **Command prefix** to:

    ```text
    /home/deck/.local/bin/mako-run
    ```

    Quote paths containing spaces. Set this per game, not globally; do not add `%command%` or use **Pre-launch script**.

3. Save and launch from Lutris or its existing Steam shortcut.

Remove the prefix to disable MAKO. Games launched through an already-running Steam client need the [Steam launch option](../../README.md#install-and-use).

## EmuDeck

1. Prepare each Flatpak emulator in **Flatpak Setup** and install its matching extension.
2. Select **Vulkan** in the emulator's graphics settings.
3. In Desktop Mode, edit each game's Steam **Properties > Shortcut**:

    | Field | Value |
    | --- | --- |
    | **Target** | `/home/deck/.local/bin/mako-run` (or your displayed wrapper path) |
    | **Start In** | `/usr/bin` |
    | **Launch Options** | Keep the EmuDeck-generated value, including the ROM path and flags. |

Disable the emulator in **Flatpak Setup** to remove app-wide preparation. Native/AppImage emulators use `/home/deck/.local/bin/mako-run %command%` in Launch Options instead.

## Manually added Flatpak shortcuts

For shortcuts whose original **Target** is `/usr/bin/flatpak`:

1. Prepare the app and install its extension in **Flatpak Setup**.
2. Replace **Target** with the following, using your displayed wrapper path:

    ```text
    "/home/deck/.local/bin/mako-run" "/usr/bin/flatpak"
    ```

3. Keep **Start In** and **Launch Options** unchanged. Steam shortcut fields must be edited manually.

## Other non-Steam games

For native Linux or Proton shortcuts, keep **Target** and **Start In** and set **Launch Options** to:

```text
/home/deck/.local/bin/mako-run %command%
```

MAKO Decky's **Add Launch Option to Games** can add this for you; see [adding the launch option from MAKO Decky](CONFIGURATION.md#adding-the-launch-option-from-mako-decky).

Launch, configure the game profile, and restart after enabling features. For OpenGL games, try **Zink**.

## Updates and help

Installing or updating MAKO Renderer through Decky also refreshes installed MAKO Flatpak extensions. Restart the app and its games afterward. If an extension update fails, retry it through **Flatpak Setup > Update**.

If an app update changes its runtime, reopen **Flatpak Setup**. If the matching extension is missing, select **Install VERSION extension** beside the app (the button names the runtime version), then restart the app and its games. You do not need to re-prepare an app whose ID and overrides are unchanged. If MAKO cannot identify a supported runtime, follow the displayed warning rather than guessing a branch.

MAKO FG, MAKO Scaler, and Shaders work without Lossless Scaling. The matching Flatpak extension includes MAKO FG; only the optional Lossless Scaling frame generation model and LS1 require Lossless Scaling. See [MAKO FG](../../engine/docs/MAKO-FG.md). For problems, [collect diagnostics](COLLECT_DIAGNOSTICS.md).

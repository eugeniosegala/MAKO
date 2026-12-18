# Third-party launcher setup

Install MAKO Renderer through MAKO Decky first. The examples use `/home/deck/.local/bin/mako-run`; if yours differs, use the path shown under **Wrapper installed on this device** in **Flatpak Setup**. MAKO needs Vulkan, including DXVK/VKD3D for compatible Windows games.

- [Flatpak setup](#flatpak-setup)
- [Heroic](#heroic)
- [Lutris](#lutris)
- [EmuDeck](#emudeck)
- [Manually added Flatpak shortcuts](#manually-added-flatpak-shortcuts)
- [Other non-Steam games](#other-non-steam-games)

For standalone MAKO Renderer, native launchers use `mako-launch`; Flatpak apps follow the [standalone guide](../../engine/docs/FLATPAK-GUIDE.md).

## Flatpak setup

For a Flatpak launcher, emulator or game, install its matching MAKO runtime extension and prepare the app once. Skip this step for native installs and AppImages.

1. In Game Mode, open **MAKO Decky > Flatpak Setup**, just above **Advanced Details**.
2. Under **Flatpak Applications**, turn on the app.
3. If the app reports a missing extension, find the version named in the error under **Runtime Extension Installer** and select **Install**. Return to **Flatpak Applications** and turn on the app again.
4. Check that the app shows **Prepared** and lists the installed MAKO extension version. Quit the app completely if it’s running.

## Heroic

On Steam Deck, install the [recommended Heroic Games Launcher Flatpak](https://github.com/Heroic-Games-Launcher/HeroicGamesLauncher/wiki/Steam-Deck) from **Discover** in Desktop Mode, then [prepare Heroic in MAKO Decky](#flatpak-setup). For all Heroic installs, set the wrapper separately for each game.

1. In Desktop Mode, open Heroic and go to the game's **Settings > Advanced**. Enter this path in the first **Wrapper** field.

    ```text
    /home/deck/.local/bin/mako-run
    ```

    Leave **Arguments** empty and omit `%command%`.

2. Launch the game from Heroic in Desktop Mode or use the game’s Steam shortcut in Game Mode.

Remove the game's Wrapper to disable MAKO for that game.

## Lutris

1. For Flatpak Lutris, [prepare Lutris in MAKO Decky](#flatpak-setup).
2. Right-click the game and open **Configure > System options**. Enable **Advanced** if needed, then set **Command prefix** to:

    ```text
    /home/deck/.local/bin/mako-run
    ```

    Quote paths containing spaces. Set this per game, not globally; do not add `%command%` or use **Pre-launch script**.

3. Save and launch from Lutris or its existing Steam shortcut.

Remove the prefix to disable MAKO. Games launched through an already-running Steam client need the [Steam launch option](../../README.md#install-and-use).

## EmuDeck

1. [Prepare each Flatpak emulator](#flatpak-setup).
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

1. [Prepare the Flatpak app](#flatpak-setup).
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

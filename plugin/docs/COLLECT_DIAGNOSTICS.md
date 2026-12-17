# Collect MAKO Decky Diagnostics

Use this guide when MAKO Decky opens and games use `mako-run`. For `mako-launch`, use the [standalone guide](../../engine/docs/COLLECT_DIAGNOSTICS.md).

## 1. Enable logs

Confirm MAKO Decky shows **MAKO Renderer installed**. Fully close the game and save its current launch settings so you can restore them afterward.

**Steam or Proton:** prepend the two diagnostics variables to your existing Launch Options, preserving any other settings. For a basic launch, the result is:

```text
MAKO_PRESENT_DIAGNOSTICS=1 MAKO_PRESENT_DIAGNOSTICS_THRESHOLD_MS=25 /home/deck/.local/bin/mako-run %command%
```

**Heroic or Lutris:** keep the working Wrapper or Command prefix and add these per-game environment variables:

```text
MAKO_PRESENT_DIAGNOSTICS=1
MAKO_PRESENT_DIAGNOSTICS_THRESHOLD_MS=25
```

For an [EmuDeck Flatpak shortcut](LAUNCHERS.md#emudeck) with `mako-run` as **Target**, save the original **Target** and **Launch Options**. Set **Target** to `/usr/bin/env`, leave **Start In** as `/usr/bin` and prepend the following line and a space to **Launch Options**.

```text
MAKO_PRESENT_DIAGNOSTICS=1 MAKO_PRESENT_DIAGNOSTICS_THRESHOLD_MS=25 /home/deck/.local/bin/mako-run
```

Keep all original emulator arguments and the ROM path. Do not add `%command%` here. Native emulators and AppImages use the Steam method above.

If the launch option under MAKO Decky's **Usage Instructions** uses another home directory, replace `/home/deck` in all commands in this guide with that directory.

## 2. Reproduce the problem

Start the game, reproduce the issue once and note what happened. Fully exit the game and wait a few seconds.

## 3. Save the report

Switch to **Desktop Mode**, open **Konsole** and run the following command.

```bash
"$HOME/.local/bin/mako-diagnostics" --lines 5000 all > "$HOME/Desktop/MAKO-diagnostics.txt" 2>&1
```

Open `MAKO-diagnostics.txt` on your Desktop. If the command is missing, install or update MAKO Renderer in MAKO Decky and retry. If the helper finds no log, check the temporary launch settings and reproduce the issue again.

The report uses the latest diagnostics-enabled launch by default. Add `--session previous` for the preceding launch, `--session previous-two` for the two before the latest, or `--session all` for all retained launches (up to ten). For a slowdown late in a session, use `--lines 200000`.

If the report shows `proton log:`, add `--log` before `--lines` and give it the named `steam-<game ID>.log`, or remove `PROTON_LOG` and reproduce the issue. Always collect from the original log for that run.

For a refused rolling save, settings comparisons, Zink, model startup, or a Vulkan loader trace, see [extra evidence for specific problems](../../engine/docs/COLLECT_DIAGNOSTICS.md#extra-evidence-for-specific-problems).

## 4. Restore your settings

Restore the saved Launch Options and any changed Target. In Heroic or Lutris, restore the per-game environment variables you changed.

## 5. Send the report

Review the report and any attachments for personal information. Choose **MAKO Decky (Decky Loader plugin)** on the private form and answer **Unknown** when unsure. Keep the log private and exclude `Lossless.dll`. [Diagnostic form](https://docs.google.com/forms/d/e/1FAIpQLScSd9qgkYCq3Kbbc3_52k4_82iTmEqt3_FxOqGuxQ6FsjutgA/viewform)

A short video or photo can show a visual problem. Record raw game frames only if support requests them. [Record test frames](../../engine/docs/MAKO-FG.md#record-test-frames)

## Game Swapchain Images

For skipped frames, compare the same scene with Extra Swapchain Image off and on. Restart the game after each change and keep the startup log for both runs. See the [swapchain image counts in MAKO Renderer diagnostics](../../engine/docs/COLLECT_DIAGNOSTICS.md#extra-evidence-for-specific-problems).

## GPU Headroom evidence

Save separate reports with GPU Headroom Off and On in the same scene. Include the settings listed under [GPU Headroom evidence](../../engine/docs/COLLECT_DIAGNOSTICS.md#gpu-headroom-evidence).

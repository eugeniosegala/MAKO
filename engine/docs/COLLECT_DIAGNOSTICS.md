# Collect MAKO Renderer Diagnostics

For standalone installations using `mako-launch`. If you use `mako-run`, follow the [MAKO Decky guide](../../plugin/docs/COLLECT_DIAGNOSTICS.md).

## 1. Enable logs

Fully close the game and save its current launch settings so you can restore them afterward.

**Steam or Proton:** prepend the two diagnostics variables to your existing Launch Options, preserving any profile, shader, or other settings. For a basic launch, the result is:

```text
MAKO_PRESENT_DIAGNOSTICS=1 MAKO_PRESENT_DIAGNOSTICS_THRESHOLD_MS=25 ~/.local/bin/mako-launch %command%
```

For a system installation, use your normal `mako-launch` path.

**Heroic, Lutris or Flatpak:** keep your working setup and add these per-game environment variables:

```text
MAKO_PRESENT_DIAGNOSTICS=1
MAKO_PRESENT_DIAGNOSTICS_THRESHOLD_MS=25
```

**Terminal launch:** capture the game output:

```bash
MAKO_PRESENT_DIAGNOSTICS=1 MAKO_PRESENT_DIAGNOSTICS_THRESHOLD_MS=25 \
    mako-launch your-game-command 2>&1 | tee "$HOME/Desktop/MAKO-renderer-session.log"
```

Replace `your-game-command` with your normal game command.

## 2. Reproduce the problem

Start the game, reproduce the issue once, note what happened and fully exit. Collect the report before another test run.

## 3. Save the report

Open a terminal, such as Konsole in SteamOS Desktop Mode, and run:

```bash
mako-diagnostics --lines 5000 all > "$HOME/Desktop/MAKO-diagnostics.txt" 2>&1
```

If the terminal cannot find the helper, repeat the command with `~/.local/bin/mako-diagnostics`. Open `MAKO-diagnostics.txt` on your Desktop and check the `MAKO Renderer diagnostics source:` line. A saved MAKO Decky log takes priority over Steam logs, even if you just ran a standalone game.

If the source belongs to another session or you launched outside Steam, select this run’s log with `--log`. For the terminal launch in step 1, use the saved session log.

```bash
mako-diagnostics --log "$HOME/Desktop/MAKO-renderer-session.log" --lines 5000 all > "$HOME/Desktop/MAKO-diagnostics.txt" 2>&1
```

| Launch method | Source to pass with `--log` |
| --- | --- |
| Native Steam | `"$HOME/.steam/steam/logs/console-linux.txt"` |
| Flatpak Steam | `"$HOME/.var/app/com.valvesoftware.Steam/.steam/steam/logs/console-linux.txt"` |
| Terminal example above | `"$HOME/Desktop/MAKO-renderer-session.log"` |
| Heroic or Lutris | Save the launcher's game output and pass its path. |

If the report shows `proton log:`, Proton redirected the game output. Use `--log` with the named `steam-<game ID>.log`, or remove `PROTON_LOG` and reproduce the issue. Proton saves this log in your home directory unless you set `PROTON_LOG_DIR`.

For a slowdown after a long session, change `--lines 5000` to `--lines 200000`. If there are still no game records, check the launch settings and repeat the test.

## 4. Restore your settings

Restore the launch settings you saved in step 1, including any environment variables you changed.

## 5. Send the report

Review the report and any attachments for personal information. Choose **MAKO Renderer (standalone/direct installation)** on the private form and answer **Unknown** when unsure. Keep the log private and exclude `Lossless.dll`. [Diagnostic form](https://docs.google.com/forms/d/e/1FAIpQLScSd9qgkYCq3Kbbc3_52k4_82iTmEqt3_FxOqGuxQ6FsjutgA/viewform)

A short video or photo can show a visual problem. Record raw game frames only if support requests them. [Record test frames](MAKO-FG.md#record-test-frames)

## Extra evidence for specific problems

- **Game Swapchain Images.** Include the startup log after each restart. The compatibility line records the Extra Swapchain Image preference in `generated-headroom`. Compare `requested_min_images`, `provisioned_min_images` and `images` in `operation=swapchain-context-create` to see the game's minimum, MAKO's final request and the actual image count. Include the frame generation mode, scaling, Mailbox Presentation and any FPS limits.
- **Comparing settings.** Use the same scene and game settings. Save one report per run and note what changed. For HDR sharpening, include the game and display resolutions. For VRR, include its setting, display refresh rate, Desktop or Gaming Mode, and Gamescope version when applicable.
- **Partitioned frame generation.** Include **Real FPS**, **Real FPS Limit**, the display refresh and Steam’s frame limit. Note whether VRR was active. Compare the expected split with **Delivery** in the [MAKO Overlay](CONFIGURATION-REFERENCE.md#mako-overlay) and Steam’s displayed FPS.
- **Zink colour or pacing.** Include the original launch log so support can see the startup colour record. For pacing, also note the Frame Generation Type (and Fractional Adaptive if on), Smooth Cadence, Real Frame Priority, Real FPS Limit and any other FPS caps. [Presentation records](WSI-ISOLATION.md#interpreting-presentation-records) and [Zink FIFO pacing](ADAPTIVE-VALIDATION.md#zink-fifo-pacing)
- **Model startup.** If MAKO FG asks for the game’s GPU, clear the profile’s **GPU** override and restart. Include the original startup log if the selected Lossless Scaling model falls back to MAKO FG. [Model selection and fallback](MAKO-FG.md)
- **Rolling recording.** Include the Decky notification if a save was refused. The `errors` preset picks up recorder startup failures and out-of-memory stops. Use `all` and include the start of the run for the ring’s memory budget and frame capacity.
- **Loader or compositor.** If support requests Vulkan loader details, prepend `VK_LOADER_DEBUG=error,warn,layer` to the launch options and use `--lines 200000` to include startup. Support may also request the separate Gamescope system journal.

## GPU Headroom evidence

Collect the same scene with GPU Headroom Off and On. Include the reserve, Frame Generation Type, multiplier or ceiling, Real FPS Limit and any in-game FPS cap. Utilization covers the whole GPU, so brief readings can still reach 100%. [GPU Headroom fields and controller states](WSI-ISOLATION.md#interpreting-presentation-records)

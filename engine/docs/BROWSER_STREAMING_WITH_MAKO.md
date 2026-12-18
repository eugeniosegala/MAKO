# Browser streaming with MAKO

Use MAKO Renderer to generate frames locally for game streams and web video on Linux. Community members reported Frame Generation working in Chromium over XWayland with Amazon Luna and YouTube. For local video files, see [Videos with MAKO](VIDEOS_WITH_MAKO.md).

## Setup

1. Use a native Chromium or Google Chrome installation and [install MAKO Renderer](../README.md#direct-linux-installation) on the receiving device. Flatpak browsers require [Flatpak preparation](FLATPAK-GUIDE.md).
2. In **MAKO Renderer Configuration**, create a `Browser` profile. Turn on **Enable Frame-gen (Restart)**, select **MAKO FG**, and set **Frame Generation Type** to **Fixed** and **Fixed Multiplier** to **2x**. Leave scaling off and enable **Advanced Settings > MAKO Overlay** in **Rectangle** style.

## Launch Chromium

Run this in a desktop terminal.

```bash
MAKO_PROFILE=Browser ~/.local/bin/mako-launch chromium \
  --use-vulkan --enable-features=Vulkan \
  --ozone-platform=x11 \
  --user-data-dir="$HOME/.config/chromium-mako" \
  "https://www.youtube.com/"
```

For Google Chrome, replace `chromium` with `google-chrome` and use `$HOME/.config/google-chrome-mako` as the data directory. Replace the YouTube URL with your streaming page to try another service, such as [Xbox Remote Play](https://www.xbox.com/remoteplay).

`MAKO_PROFILE=Browser` selects your MAKO settings. `--user-data-dir` gives Chromium a separate browser profile on first launch. Quit that browser session before relaunching to apply new flags. [Chromium user data directories](https://chromium.googlesource.com/chromium/src/+/main/docs/user_data_dir.md)

`--ozone-platform=x11` uses XWayland in a Wayland session. Native Wayland failed to create a Vulkan swapchain in the community test. [Chromium Ozone documentation](https://chromium.googlesource.com/chromium/src/+/main/docs/ozone_overview.md)

## Verify Frame Generation

1. In the launched browser, open `chrome://gpu` and look for **Vulkan: Enabled** under **Graphics Feature Status**. If off, check graphics acceleration at `chrome://settings/system` and Vulkan at `chrome://flags/#enable-vulkan`. If blocklisted, add `--ignore-gpu-blocklist` before the URL. Relaunch after changes.
2. Play the stream fullscreen. Look for generated FPS above zero in the MAKO Overlay's **FPS** row. Fixed 2x can turn 60 real FPS into 120 output FPS when the GPU and display can keep up.

To use the fullscreen app window from the community test, replace the URL with `--app="https://www.youtube.com/" --start-fullscreen`.

If the overlay is missing or generated FPS stays at zero, use the terminal steps in [Collect MAKO Renderer Diagnostics](COLLECT_DIAGNOSTICS.md#1-enable-logs).

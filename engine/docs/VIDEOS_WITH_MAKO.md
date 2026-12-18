# Videos with MAKO

Use mpv's Vulkan renderer for video Frame Generation. MAKO changes displayed frames, not the video file, playback speed, or audio timing.

For game streams and video in Chromium or Google Chrome, see [Browser streaming with MAKO](BROWSER_STREAMING_WITH_MAKO.md).

## Setup

1. Install mpv. For Flatpak:

    ```bash
    flatpak install --user flathub io.mpv.Mpv
    ```

2. For Flatpak, follow [Flatpak preparation](FLATPAK-GUIDE.md) with `appid=io.mpv.Mpv` and its matching runtime extension. Native mpv skips this step.
3. In **MAKO Renderer Configuration**, create a `Video` profile, enable Frame Generation, and start with Fixed 2x. Leave scaling off initially.

MAKO FG and MAKO Scaler work without Lossless Scaling; the matching Flatpak extension includes MAKO FG (see [MAKO FG](MAKO-FG.md)). Only the optional Lossless Scaling frame generation model and LS1 need Lossless Scaling's default Steam version and a valid DLL path.

The Flatpak examples below select mpv’s `waylandvk` context and require a Wayland session, including Gamescope. On X11, omit `gpu-context=waylandvk` or `--gpu-context=waylandvk` and let mpv select its Vulkan context automatically. See [mpv’s context options](https://mpv.io/manual/stable/#options-gpu-context).

## Open videos normally

For Flathub mpv, add `mpv` under **Profile Matching > Matched Processes**, or use **Detect Running Game…** while mpv plays a video. Add these settings to `~/.var/app/io.mpv.Mpv/config/mpv/mpv.conf`:

```ini
vo=gpu-next
gpu-api=vulkan
gpu-context=waylandvk
target-colorspace-hint=no
target-prim=bt.709
target-trc=srgb
dither-depth=8
```

Fully quit mpv, then open a local DRM-free video from the file manager or mpv. These settings apply to all videos; remove them to restore previous defaults.

## Command-line playback

Use the saved `Video` profile and replace the final path below. These commands select the profile explicitly, so no process match or persistent mpv settings are needed. Press `q` to quit.

**Flatpak:**

```bash
flatpak run \
  --env=MAKO_PROFILE=Video \
  io.mpv.Mpv \
  --no-config \
  --vo=gpu-next \
  --gpu-api=vulkan \
  --gpu-context=waylandvk \
  --target-colorspace-hint=no \
  --target-prim=bt.709 \
  --target-trc=srgb \
  --dither-depth=8 \
  /absolute/path/to/video.mp4
```

**Native mpv:**

```bash
MAKO_PROFILE=Video ~/.local/bin/mako-launch mpv \
  --no-config \
  --vo=gpu-next \
  --gpu-api=vulkan \
  --target-colorspace-hint=no \
  --target-prim=bt.709 \
  --target-trc=srgb \
  --dither-depth=8 \
  /absolute/path/to/video.mp4
```

For native mpv in a Wayland session, add `--gpu-context=waylandvk` only if `mpv --gpu-context=help` lists it.

## Scaling and limitations

- Leave scaling off for ordinary playback: mpv usually already scales video to the window or display.
- For a scaling test, use a smaller window, start at 1.5x with Quality Supersampling off, restart mpv, and check diagnostics for `spatial scaling active`.
- Higher output FPS depends on the video cadence, display refresh, and GPU capacity. Interpolation can make grain, compression artifacts, cuts, and subtitles more noticeable.
- FFplay may use an unsupported colour format; use mpv with the SDR settings above.

If MAKO does not activate, check the profile and Flatpak runtime branch, plus DLL access if using Lossless Scaling, then [collect diagnostics](COLLECT_DIAGNOSTICS.md).

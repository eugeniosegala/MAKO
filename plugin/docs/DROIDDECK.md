# MAKO Decky on DroidDeck and AArch64

Published MAKO Decky releases ship an x86_64 Renderer and turn themselves off on native AArch64 hosts. That is why the stock plugin can install on an Odin 3 and then do nothing useful: Decky can load, but the Vulkan layer cannot. Published packages remain fail-closed as documented in [Armada and native AArch64 support](ARMADA.md).

This tree adds a source-built DroidDeck/AArch64 path. It does not change the published x86_64 package metadata, and it does not enable Armada.

- The Decky plugin accepts a bundled Renderer whose `host_architectures` include `aarch64`.
- The launch wrapper no longer forces every AArch64 game into passthrough when that package is installed.
- On DroidDeck the wrapper leaves Gamescope WSI off and keeps DroidDeck's own presentation layers.
- The Renderer is built natively for AArch64. Proton ARM64 games and native ARM64 games can load it because their Vulkan stack is AArch64.
- MAKO FG still uses the published x86-64 `mako-fg-host`. On AArch64 the Renderer starts that program through FEX with Vulkan thunks enabled.
- The pinned vkBasalt release is x86-only, so this AArch64 package omits Shaders. Frame Generation and MAKO Scaler do not need it. Optional vkBasalt files are payload, not management tools; an AArch64 package that omits them must still install.

## Build the local package

Build the AArch64 Renderer archive, build the Decky frontend, then assemble the ZIP:

```bash
engine/scripts/package-aarch64.sh engine/out/MAKO-Renderer-vX.Y.Z-linux.tar.xz
pnpm --dir plugin run build
python3 plugin/scripts/package-droiddeck.py
```

`package-aarch64.sh` runs on a native AArch64 host, or on x86_64 with `aarch64-linux-gnu-g++`. It writes `engine/out/MAKO-Renderer-vX.Y.Z-linux.tar.xz`. `package-droiddeck.py` writes `plugin/out/MAKO-Decky-droiddeck-aarch64.zip` with `host_architectures: ["aarch64"]`, 64-bit game-process layers, and no remote download URL. These local artifacts are not publication inputs.

## Install on an Odin 3 running DroidDeck

1. Copy `MAKO-Decky-droiddeck-aarch64.zip` to the device. Use internal storage or another folder Decky can read; an SD card labelled like the handheld is a different volume.
2. In DroidDeck, open Decky Loader, enable Developer mode, and install the ZIP.
3. Open **MAKO Decky** and select **Install MAKO Renderer**.
4. Turn **off** DroidDeck's own Frame Generation for that game (DD-FG, LSFG, or ZeroFG). Two frame generators on the same swapchain will fight.
5. Add the launch option shown by the plugin. On DroidDeck the home directory is usually `/root`, so the command is:

```text
/root/.local/bin/mako-run %command%
```

6. Use an ARM64 Proton such as DroidDeck-Proton. Start with Fixed 2x and MAKO FG. If MAKO FG cannot start, the game keeps its real frames; LSFG can be selected if you own Lossless Scaling and the device has an AArch64 `libvkd3d-shader`.

## Evidence and limits

- On 25 December 2026, an AYN Odin 3 running DroidDeck installed the local AArch64 ZIP and then installed the bundled Renderer. The earlier install failure was the management-tool check treating omitted vkBasalt files as required.
- Game presentation, MAKO FG through FEX, LSFG, image quality, and the wider title matrix still need per-game qualification on the device.
- x86 Linux games that run entirely under FEX keep an x86 Vulkan stack and will not load the AArch64 layer.
- MAKO FG depends on FEX plus host Vulkan thunks. If the game log says the host cannot start, leave MAKO FG and use LSFG or Scaling alone.
- Shaders, Flatpak extensions, 32-bit layers, Steam Remote Play, and Armada remain out of scope for this AArch64 package.
- Published MAKO Decky and Renderer releases stay x86_64 until a release candidate passes the Armada gates in [ARMADA.md](ARMADA.md).

# Building MAKO Renderer from source

This guide covers local development, source installation, and distributable Renderer packages.

Once cloned, run build and packaging commands from `engine/` unless a section says otherwise. Paths in the build-path table are relative to the repository root.

<!-- prettier-ignore -->
> [!IMPORTANT]
> To compile MAKO Renderer on SteamOS, check the direct-build prerequisites from the repository root, then run the installer if anything is missing:
>
> ```bash
> ./engine/scripts/install-steamos-build-tools.sh --check
> ./engine/scripts/install-steamos-build-tools.sh --install
> ```
>
> The installer restores the original SteamOS read-only state, initializes the official Arch and Holo keyrings, and reinstalls the native build packages without `--needed`. Some SteamOS images preserve Pacman's installed-package records while removing development files or the local keyring. The script prompts before the Pacman transaction and does not build or deploy MAKO.

SteamOS image updates can also leave X11, XCB, Wayland, Vulkan loader, and Qt packages registered with Pacman while their development headers or metadata are absent. The installer restores these alongside the compiler, 32-bit headers, shader tools, and Flatpak development tools; its `--check` mode reports missing commands and headers without changing the host.

Already writable roots remain writable. Initially read-only roots are restored after the package transaction, including when it fails. SteamOS 3.9 provides `steamos-readonly` through its `steamos-alias` package, forwarding to `holo-readonly`; the installer accepts the command's `disabled` result with exit status 1.

## Prerequisites

Install:

- Build tools such as `git` and `curl`
- A C++ compiler that supports C++20 or later
- CMake 3.15 or newer for the commands below, which use [`cmake --install`](https://cmake.org/cmake/help/v3.15/release/3.15.html#command-line); installing a staged [MAKO FG](#mako-fg) release requires 3.19 or newer, and the default [LSFG FP16 conversion](#lsfg-fp16-conversion) requires 3.22.1 or newer
- Ninja (recommended; other CMake generators may work)
- Vulkan headers and loader development files
- X11 and XCB headers (`libx11`, `libxcb`, and `xorgproto` on Arch/SteamOS)
- Python 3 when building the registered tests
- A multilib C++ toolchain and an SSE2-capable x86 CPU when building the 32-bit Vulkan layer. CMake selects SSE2 floating-point arithmetic for GCC/Clang x86 builds so timing and image calculations use the same precision as x86-64; x87 excess precision can change truncation at nanosecond boundaries.
- Qt 6.2 or newer and Qt6Quick (only needed when building `mako-ui`)

Package names vary by distribution. These commands cover common Debian/Ubuntu and Arch installations:

```bash
# On Debian/Ubuntu, use:
sudo apt-get install -y \
    git curl python3 \
    llvm clang clang-tools clang-tidy \
    cmake ninja-build pkg-config g++-multilib \
    libvulkan-dev libx11-dev libxcb1-dev \
    mesa-common-dev \
    qt6-base-dev qt6-base-dev-tools \
    qt6-tools-dev qt6-tools-dev-tools \
    qt6-declarative-dev qt6-declarative-dev-tools \
    qml6-module-qtqml qml6-module-qtqml-models qml6-module-qtqml-workerscript \
    qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-dialogs \
    qml6-module-qtquick-layouts qml6-module-qtquick-templates qml6-module-qtquick-window

# On writable Arch Linux, use (SteamOS users should run the installer above):
sudo pacman -S --needed \
    git curl python \
    llvm clang ccache lib32-glibc \
    cmake ninja \
    vulkan-headers vulkan-icd-loader libx11 libxcb xorgproto \
    qt6-base qt6-declarative
```

The release packager builds the 64-bit CLI, UI, launcher, and both Renderer roles, then builds both roles again with `-m32`. It installs the libraries in `lib` and `lib32` with architecture-tagged manifests. A direct CMake build targets only the selected compiler architecture.

## Choose the right build path

| Need | Entry point | Result |
| --- | --- | --- |
| Incremental native Renderer work on SteamOS | `engine/scripts/build-steamos-dev.sh` | Reuses a development tree and builds both 64-bit Renderer roles and the CLI; no distributable archive |
| Standalone Renderer archive | `engine/scripts/package-local.sh` | Tests and packages the host Renderer payload; does not build MAKO Decky or publish |
| Local AArch64 Renderer archive | `engine/scripts/package-aarch64.sh` | Cross-builds or natively builds an AArch64 host archive for the DroidDeck package; does not publish |
| Complete local Renderer release-shaped set | `engine/scripts/package-local-release.sh` | Builds the portable host archive, Flatpak archive, verified Arch package, and `SHA256SUMS` without changing release pins or publishing |
| Complete MAKO Decky tester package from current Renderer source | `pnpm --dir plugin run package:local-engine` from the repository root | Builds and embeds the native and Flatpak Renderer payloads in a self-contained local ZIP |
| Complete local release candidate | `MAKO_PORTABLE_PACKAGE=1 pnpm --dir plugin run package:local-engine`, then `scripts/check-release-candidate.sh PATH-TO-ZIP` from the repository root | Builds once from a clean pushed commit and checks the existing complete Decky ZIP without a CI rebuild or installation |
| Matched public release | `scripts/publish-release.sh X.Y.Z` from the repository root | Publishes MAKO Renderer first, pins it by checksum, then publishes MAKO Decky |

`package-local-release.sh` writes under `engine/out/` and synchronizes a disposable Arch recipe. Complete Decky ZIPs serve as local candidates; publication separately applies version/pin commits and rebuilds public assets. [How to release MAKO](../../HOW_TO_RELEASE.md) owns qualification, build alignment, and publication.

For an explicitly requested maintainer exception, `MAKO_RELEASE_SKIP_TESTS=1` omits test compilation, CTest, and launcher tests while retaining build, ABI, archive, and checksum verification. See the [hotfix exception](../../HOW_TO_RELEASE.md#maintainer-directed-hotfix-without-automated-validation). Publication always uses the portable builders: Ubuntu 22.04, Clang 14, Qt 6.2, and the pinned Vulkan headers for the native archive, plus Ubuntu 24.04 driving each declared Flatpak runtime SDK. Use `MAKO_PORTABLE_PACKAGE=1` for complete tester packages too; the scripts select Docker or Podman automatically. Without that flag, Flatpak packaging uses host `flatpak-builder` when available and falls back to the container builder when it is absent. Follow the [build-alignment and evidence requirements](../../HOW_TO_RELEASE.md#keep-tester-and-release-builds-aligned) when comparing tester and release artifacts.

Distributable archives and Flatpak extensions include the project license, third-party notices, and asset-provenance record. Packaging fails if those files or another required payload entry is missing. The standalone installer also rewrites its desktop entries to the selected installation prefix.

## Package dependency pins

### Vulkan-Headers

Native and Flatpak archive builds and `scripts/build-steamos-dev.sh` enable `MAKO_REQUIRE_NATIVE_PACKAGE_HEADERS=ON` for both applicable architectures; the option retains its historical name for compatibility. CMake compiles the actual presentation-filter header and rejects headers older than the pinned revision or missing `VK_KHR_present_id2` or `VK_EXT_present_timing`, including when automated tests are disabled. The timing-node ABI checks therefore compile against the official `VkPresentTimingsInfoEXT` declaration. This prevents SDK selection from silently removing presentation compatibility. It is a build-time requirement, not a higher Vulkan driver/API requirement. Manual CMake builds retain their default host-header compatibility unless this option is enabled. Flatpak builds use the shared pinned headers with each runtime's existing compiler and libraries and still need runtime-specific evidence.

[`engine/vulkan-headers-revision.txt`](../vulkan-headers-revision.txt) is the single owner of the native and Flatpak Vulkan-Headers build pin and minimum header version. It contains one upstream SDK branch (`vulkan-sdk-X.Y.Z`) or release tag (`vX.Y.Z`). The portable packager, fast SteamOS development builder, and main Renderer CI builds fetch that ref, and CMake derives its minimum version from the same file.

The fast builder caches a release tag under `engine/build/cache/vulkan-headers/`, resolves a movable SDK branch on each run, and logs the selected commit. `scripts/generate-flatpak-vulkan-headers.py` derives the shared Flatpak module from the pin; regenerate it with `just generate-flatpak-headers` after pin changes, then run the read-only `just check-flatpak-headers` gate. Every generated Flatpak manifest includes that generated module before its two Renderer builds. The headers are removed during Flatpak cleanup and are not a runtime dependency. An SDK branch can advance, so retain the resolved header commit with the build evidence. MAKO Decky delegates native source builds to the owning Renderer builder and has no separate header pin.

The sanitizer CI job also fetches this pin and compiles its policy tests against the same headers; manual portable-policy runs can still exercise distribution headers for compatibility coverage. To update the baseline, change this file and qualify the resulting packages under the tester/release build-alignment requirements above.

The Vulkan layer manifests' `api_version` describes the layer's supported API and is maintained separately; it must not automatically follow header updates. MAKO’s pinned [vkBasalt](#vkbasalt) release records its Vulkan-Headers revision and resolved commit; its header revision must match the Renderer pin, and its reviewed API declaration must match both Renderer layer manifests. `manage-vkbasalt-release.py` rejects drift and verifies archive provenance.

### vkBasalt

[`engine/vkbasalt-release.json`](../vkbasalt-release.json) owns MAKO's runtime vkBasalt dependency. The pin identifies an immutable tag and source commit in MAKO's maintained fork, the exact dual-architecture release asset, its upstream baseline, and its SHA-256. `scripts/manage-vkbasalt-release.py` validates the pin, release provenance, internal checksums, both ELF classes, Vulkan layer entry points, manifests, and activation gates. Native packaging stages the verified libraries under `lib/vkbasalt` and `lib32/vkbasalt`; the generated Flatpak module stages the same release inside each runtime extension. Neither path installs vkBasalt system-wide. The cached download lives under `build/cache/vkbasalt` and can be relocated with `MAKO_BUILD_CACHE_ROOT` through the package scripts.

To update vkBasalt, merge the intended upstream baseline into the maintained fork, increment the fork release revision, run its dual-architecture release workflow, and retain the successful workflow and artifact attestations. Then download and verify the new public asset and, from the repository root, rewrite `vkbasalt-release.json` from it with `python3 engine/scripts/manage-vkbasalt-release.py --update-from-archive /path/to/asset.tar.xz`. Run `just generate-vkbasalt-release` to regenerate `dist/flatpak/mako-render/vkbasalt-module.json` and both architecture manifests from the verified pin, then `just check-vkbasalt-release`. Never retag or replace a pinned asset: publish a new fork tag and change the MAKO pin. A released MAKO Renderer archive contains the verified libraries, manifests, licenses, source record, and pin, so an installed or downloaded MAKO release does not depend on the upstream vkBasalt repository remaining available. Rebuilding the same MAKO source from an empty cache still requires the pinned fork release asset.

### MAKO FG

MAKO FG runs as a separate 64-bit program, `mako-fg-host`, for both x86 game-process architectures on native and Flatpak installs. Its Ubuntu 22.04 build requires glibc 2.35, the portable Renderer baseline. [MAKO FG](MAKO-FG.md#installed-release) describes the installed release and how to select it.

Source builds can omit the bundle or set `-DMAKO_FG=OFF` to omit the client. A 64-bit build without a staged release in `engine/models/mako-fg/` warns at CMake configuration, and Qt [grays out MAKO FG](CONFIGURATION.md#mako-fg-availability) when the host is missing. Packagers set `-DMAKO_REQUIRE_FG=ON`, which rejects a missing or altered release or a manifest lacking `public_release_cleared`. The SteamOS development builder enables the check when it finds `engine/models/mako-fg/versions.json`.

After building, the SteamOS development builder and each packager check that no frame generation layer (`libmako-render.so`, 64-bit and 32-bit, before and after Flatpak deployment) contains any release's weights. Packagers also check that each layer can find the active release's unmodified program and model files, and the native packager runs the installed program to check that its protocol matches the Renderer's. Each native or Flatpak archive also gets an adjacent `.mako-fg.json` verification receipt containing its SHA-256 and the active release version and model hash. Decky's local-source packager reuses an archive only when that receipt matches both the archive and the current active release; missing or stale receipts trigger a rebuild. Keep receipts with cached archives. Without the program, profiles that select MAKO FG report an error and keep presenting real frames.

## Reusable SteamOS release-build SDK

`scripts/package-local.sh` normally uses the host Qt development installation. On Pacman-based SteamOS, if the Qt headers or CMake files are unavailable, it caches an isolated SDK under `build/cache/native-sdk/`. The first fallback build needs network access; later builds reuse the cache without changing the host installation.

This fallback applies only to `scripts/package-local.sh`. Manual CMake builds still use the system development packages. Set `MAKO_NATIVE_SDK_DIR` to place that SDK somewhere else, or set `MAKO_BUILD_CACHE_ROOT` to relocate all MAKO build caches together.

Local native Linux packaging can use the host SDK when it passes the Vulkan header check and Qt ABI guard. The package check rejects a UI that needs symbols newer than Qt 6.4. If either check fails, set `MAKO_PORTABLE_PACKAGE=1` to use the portable baseline with Docker or Podman. Non-Linux packaging and all public native releases require one of those runtimes.

The Ubuntu 22.04 portable builder installs the Qt QML runtime modules required by offscreen UI tests alongside the Qt development packages. Debian and Ubuntu ship each module separately, and `ui-main-window` loads the production main window to prove the set is complete on the oldest supported Qt. Qt 6.2's offscreen platform returns no image from a window grab, so `ui-shader-window` checks pixels only where a grab works and checks the same geometry everywhere. Its system Python 3.10 exercises disabled Remote Play status and refusal to activate on an unsupported interpreter; stream activation still requires system Python 3.11 or newer.

## Fast SteamOS development build

For native Steam-game iteration, use the persistent incremental build instead of the release packager:

```bash
./scripts/build-steamos-dev.sh
```

This native host build uses the shared Vulkan-Headers pin and package presentation check while retaining its incremental CMake tree. When a local [MAKO FG](#mako-fg) release is present, the build verifies it and checks that every requested Frame Generation layer is free of its weights. Its first run needs network access to cache the pinned headers; later runs reuse a pinned release tag offline. It still needs the host C++ toolchain and X11/XCB development headers. Use the portable package builder when the output itself must match the release toolchain and packaging checks.

It builds both 64-bit Renderer roles, the CLI and the Remote Play SDR helper, retaining `build/steamos-dev` between runs. For real AMD validation with a sibling MAKO Gym checkout, run `./scripts/run-mako-gym.sh --suite quality --cli build/steamos-dev/mako-cli/mako-cli`. To retain a second tree for genuine 32-bit games, run:

```bash
./scripts/build-steamos-dev.sh --with-32-bit
```

The 32-bit tree defaults to the 64-bit tree's path with `-32` appended, normally `build/steamos-dev-32`; `--32-bit-only` builds only that tree. Add `--with-ui` to build the native 64-bit Qt app. The builder configures every tree with `MAKO_UI_LOCAL_RELEASE_BUILD=ON`, so that app names the release in progress: the version and codename in `engine/RELEASE_NOTES.md`, even when they are newer than `engine/VERSION`. This development path skips Flatpak extensions, the general test suite, archives, Decky ZIP, and hardware QA. It uses `ccache` under `build/cache/ccache` when available.

Set `MAKO_BUILD_JOBS=4` to limit parallelism on a memory-constrained Deck, `MAKO_BUILD_DIR=/path/to/build` to relocate the incremental development tree, or `CXX` to choose another compiler than `clang++`. `--help` lists every option.

### LSFG FP16 conversion

Every Renderer build converts LSFG models that ship without native FP16 shaders, as Lossless Scaling 3.3 does, when the FP16 setting is on. CMake builds the optimizer from checksum-pinned official SPIRV-Tools `33e02568181e3312f49a3cf33df470bf96ef293a` and its matching SPIRV-Headers `2a611a970fdbc41ac2e3e328802aed9985352dca`, which `scripts/prepare-lsfg-fp16-tools.sh` downloads into `build/cache/lsfg-fp16-tools/` unless `MAKO_LSFG_FP16_TOOLS_SOURCE` names a prepared source directory. The Flatpak manifests carry the same archives as offline sources, and `scripts/check-lsfg-fp16-tools-pins.py` keeps them equal to the script's pins. The optimizer is linked statically for each architecture, with no additional runtime library or executable requirement, and requires CMake 3.22.1 or newer. `-DMAKO_LSFG_FP16_CONVERSION=OFF` builds without it; an FP16 request then needs native FP16 shaders.

There is no additional UI or runtime toggle. With FP16 on, native FP16 takes priority; otherwise a supported native FP32 or translated DirectX graph is converted once and cached in memory, and the Renderer logs `LSFG fp16=converted` with the number of converted stages. With FP16 off, the ordinary FP32 path remains selected. Conversion requires valid SPIR-V, preserved descriptor contracts, and actual half arithmetic. It cannot manufacture support for an unknown model layout or an unsupported GPU. Shader inputs, converted modules, and model resources never leave process memory.

Translated shaders keep their registers in `Private` variables that are copied with `OpCopyMemory` and in-bounds access chains. The converter first rewrites those into plain loads, stores and access chains, moves the registers to function scope and promotes them to SSA values; without that step every half operation is wrapped in FP32 conversions and FP16 runs no faster than FP32. Conversion keeps shared mipmap preparation (logical stage 255) and final image reconstruction (logical stage 256) at FP32 and converts the remaining arithmetic to FP16. Sampling coordinates, LODs, offsets, and bit-pattern calculations retain FP32, including dependencies passed through shader memory; rounding them before expanding back to FP32 corrupts motion estimates. Do not hide a conversion error with a brightness multiplier.

On Navi 33 at the default benchmark, LSFG 3.1 converted from Lossless Scaling 3.3 takes about 1.40 ms per 2x batch, the same as the native FP16 shaders of 3.2.2, once its four-output stages run as [split pipelines](MEMORY-MANAGEMENT.md); MAKO Gym render quality stays within about 3% of native FP16 on every case. LSFG 4.0 keeps image preparation (401), synthesis (404) and its shared upsampling stage (432) at FP32, as Lossless Scaling marks no reduced precision there, and converts its other 29 stages. Its cost sits in the per-frame motion stages: about 1.83 ms per real frame at FP16 against 2.30 ms at FP32 on RADV, plus about 0.25 ms per generated frame, so it overtakes LSFG 3.1 from 3x. Converting 401 or 404 as well measured no faster. Its two motion directions and its feature levels run as independent dispatch batches, with no change to the output. Re-measure both models after changing the conversion rules: stage counts alone do not establish performance or quality.

## Flatpak extension builds

From the monorepo root:

```bash
cd engine
./scripts/package-flatpaks.sh
```

The script verifies both Renderer roles for 64-bit and 32-bit processes and the installed [MAKO FG](#mako-fg) release on every supported runtime, and writes the archive under `engine/out/`. Builds share downloaded SDKs. Each build installs its test bundles in a separate temporary Flatpak directory so simultaneous Decky and standalone builds can verify their own files until the archive checksum is recorded.

[`runtime-versions.json`](../dist/flatpak/mako-render/runtime-versions.json) owns the ordered Freedesktop branches and LLVM SDK versions; the adjacent `org.freedesktop.Platform.VulkanLayer.makorender.yml.in` owns the common manifest. After adding or retiring a branch, run from the monorepo root:

```bash
just generate-flatpak-runtimes
just check-flatpak-runtimes
```

Without `just`, run `python3 scripts/generate-flatpak-runtimes.py`, then `python3 plugin/scripts/generate_ts_schema.py`; validate with `python3 scripts/generate-flatpak-runtimes.py --check` and `python3 plugin/scripts/check_generated_config.py`.

Generation updates Renderer manifests and the shell matrix, removes retired generated manifests, and updates Decky's self-contained Python list and TypeScript descriptors. Never edit generated outputs independently. Packaging, Renderer CTest, and Decky's freshness gate reject stale outputs without rewriting them.

The same catalogue drives bundles, ZIP validation, extension refresh, RPC status, and Flatpak Setup rows. When it changes, build a complete current-source Flatpak archive and Decky ZIP; older archives may lack new branches. Installed components share no source-checkout dependency. Builds use the shared [Vulkan-Headers pin](#vulkan-headers) with each runtime SDK's compiler and libraries.

## Package compiler caches

Flatpak builds and portable native packages (`MAKO_PORTABLE_PACKAGE=1`, which tester ZIPs and publication use) reuse compiled objects through ccache. ccache compiles again whenever a source file, header, flag or compiler differs. Only compilation is cached: configuring, linking, stripping, tests, bundling and verification run on every build.

Each cache belongs to one exact toolchain. The native key covers the version of every package installed in the portable container; each Flatpak runtime's key covers the commits of its SDK, Platform and SDK extensions, which the build log records. A toolchain update therefore starts an empty cache, and compilers are identified by their contents rather than their timestamps. Caches of earlier toolchains and retired runtimes are removed after a day without use, so a simultaneous build never loses the cache it is using. Native objects live in `build/cache/package-ccache/`, apart from the SteamOS development builder's `build/cache/ccache/`. Flatpak objects live in the `ccache/` directory of the Flatpak cache: the `mako-flatpak-cache` container volume for portable builds, otherwise `build/cache/flatpak/`. Each cache is capped at 2 GB.

On a 12-thread x86-64 host, warm caches cut the four Flatpak runtimes from 22 minutes to under 6 and the portable native package from about 10 minutes to about 4. Cached, uncached and cache-off builds produced byte-identical files.

Set `MAKO_NATIVE_CCACHE=0` or `MAKO_FLATPAK_CCACHE=0` to build without them. Host builds outside the portable container never use the native cache.

## SteamOS Flatpak development cache

Reusable package data lives under `build/cache`; disposable staging lives under `build/work`. Inspect both without deleting anything:

```bash
./scripts/prune-build-cache.sh
```

Add `--confirm` to remove those two trees. Native incremental builds, release artifacts, installed MAKO files, and profiles are not removed.

To inspect only the Flatpak cache and staging area, run:

```bash
./scripts/prune-steamos-flatpak-cache.sh
```

Add `--confirm` to remove only those Flatpak directories:

```bash
./scripts/prune-steamos-flatpak-cache.sh --confirm
```

Both pruners target only the default repository-local paths. They do not remove custom locations selected through environment overrides.

## Build and install MAKO Renderer

1. **Clone the repository**

Clone the MAKO monorepo and enter the engine package:

```bash
git clone https://github.com/eugeniosegala/MAKO.git
cd MAKO/engine
```

To build a specific Renderer release, check out its tag:

```bash
git checkout tags/render-vX.Y.Z
```

2. **Configure with CMake**

```bash
cmake -B build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr/local \
    -DCMAKE_CXX_COMPILER=clang++ \
    -DMAKO_BUILD_UI=On \
    -DMAKO_INSTALL_XDG_FILES=On
```

Useful CMake options:

- `CMAKE_BUILD_TYPE`: Set to `Release` for optimized builds or `Debug` for debugging builds.
- `CMAKE_INSTALL_PREFIX`: Specify the installation directory (default is `/usr/local`).
- `MAKO_BUILD_VK_LAYER`: Set to `On` to build the Vulkan layer (default is `On`).
- `MAKO_BUILD_UI`: Set to `On` to build the user interface (default is `Off`).
- `MAKO_BUILD_CLI`: Set to `On` to build the command-line interface (default is `On`).
- `MAKO_INSTALL_DEVELOP`: Set to `On` to install development files like headers and libraries (default is `Off`).
- `MAKO_INSTALL_XDG_FILES`: Set to `On` to install XDG desktop files and icons (default is `Off`).
- `MAKO_UI_LOCAL_RELEASE_BUILD`: Set to `On` to make the Qt app name the version and codename in `engine/RELEASE_NOTES.md` even when they are newer than `engine/VERSION` (default is `Off`, so release builds name only their own version; the fast SteamOS builder sets it to `On`, and `scripts/package-local.sh` sets it from `MAKO_LOCAL_RELEASE_BUILD=1`, which MAKO Decky's local engine packages pass).
- `MAKO_FG` and `MAKO_REQUIRE_FG`: Build the MAKO FG client (default is `On`) and require a verified, publicly cleared release (default is `Off`); see [MAKO FG](#mako-fg).
- `MAKO_REQUIRE_NATIVE_PACKAGE_HEADERS`: Require the shared native/Flatpak Vulkan header baseline (default is `Off` for direct CMake builds; all package builds set it to `On`).
- `MAKO_VULKAN_HEADERS_INCLUDE_DIR`: Prefer an explicit Vulkan-Headers `include/` directory for compilation and the required-header check; the fast SteamOS builder sets this to its cache of the shared pin.
- `MAKO_LAYER_LIBRARY_PATH`: Override the frame-generation role library path stored in its manifest.
- `MAKO_SCALING_LAYER_LIBRARY_PATH`: Override the spatial role library path stored in its manifest.
- `MAKO_LAYER_MANIFEST_SUFFIX`: Add a suffix to the installed manifest filename when packaging multiple architectures.

For a non-system prefix, set both paths relative to their installed manifests, for example `../../../lib/libmako-render.so` and `../../../lib/libmako-render-scaling.so`.

3. **Build**

```bash
cmake --build build
```

The default build produces both split-chain Vulkan DSOs. A targeted `--target mako-render` build also refreshes `mako-render-scaling`, because the upper and lower roles share one versioned runtime contract and must never be staged from different source generations.

The default and Vulkan-layer builds check `mako-render/src/**/*.cpp` against the explicit production source lists in `mako-render/CMakeLists.txt`. When adding or moving an implementation file, assign it to its owning target there. The inventory check runs on incremental builds too, so an unlisted new file fails the build instead of silently disappearing from the host, 32-bit, Flatpak, and Arch artifacts. CTest runs the same check as `renderer-source-inventory` in the portable policy set.

4. **Install**

```bash
sudo cmake --install build
```

Start a native game with `mako-launch <command>`. The helper selects the install prefix's private manifests, activates MAKO for that child, excludes competing frame generation and Gamescope WSI, and defaults to SDR. Enable HDR through the [HDR configuration controls](CONFIGURATION.md) when needed. A directly installed CMake build does not fetch the optional vkBasalt payload; use `scripts/package-local.sh` for the complete archive that supports `ENABLE_VKBASALT=1 mako-launch <command>`. Read [WSI isolation](WSI-ISOLATION.md) and [Optional graphics integrations](LAYER-CHAINING.md#standalone-mako-renderer-with-vkbasalt) before changing manifests or launch variables.

### Local vkBasalt candidates

Build and verify both architectures with the sibling vkBasalt fork’s `scripts/package-mako-release.sh`, then place the archive under ignored `engine/out/`. Set `MAKO_VKBASALT_LOCAL_ARCHIVE=engine/out/vkBasalt-hdr-local.tar.xz` for tester builds or native development deployment. Paths must be repository-relative without `..`. Native and Flatpak builds validate checksums, architecture, provenance, headers and layer entrypoints; cache identity includes the archive checksum. Local manifests and metadata identify the candidate without changing tracked pins. Publication rejects the override; unset it to use the public dependency.

## Arch package maintenance

User installation, updates and removal are in the [Arch guide](../dist/arch/README.md). `engine/dist/arch/PKGBUILD` repackages the verified host archive; it provides and conflicts with `mako-renderer`, the identity reserved for a source-built alternative. Run recipe scripts from `engine/dist/arch/` unless a command specifies the repository root.

### Payload layout

The package installs:

- `mako-cli`, `mako-launch`, `mako-ui`, `mako-diagnostics`, `mako-shader-tool`, `mako-remote-play`, and `mako-vrr-lease` into `/usr/bin`.
- the separate MAKO FG host and model into `/usr/lib/mako-fg`, with its licence, notices and model card under `/usr/share/doc/mako-renderer-bin/mako-fg`, and the native Remote Play modules and SDR helper into `/usr/share/mako-render/mako_remote_play`.
- the 64-bit Vulkan layers into `/usr/lib` and the 32-bit layers into `/usr/lib32`.
- the public implicit-layer manifests into `/usr/share/vulkan/implicit_layer.d`, gated by `ENABLE_MAKO` and `ENABLE_MAKO_SPATIAL_SCALING`.
- the private manifests used by `mako-launch` into `/usr/share/mako-render/vulkan/implicit_layer.d` and `/usr/share/mako-render/vulkan/spatial_scaling.d`.
- any checksum-manifested private integration shipped by the pinned archive, including MAKO's private 64-bit and 32-bit vkBasalt libraries, manifests, licences, and provenance when present in that Renderer release.
- the configuration desktop entry and its seven hicolor icons.
- license texts into `/usr/share/licenses/mako-renderer-bin`.
- `ASSET_PROVENANCE.md`, the version file, and the upstream checksum manifest into `/usr/share/doc/mako-renderer-bin`.

The package deliberately excludes:

- `bin/mako-installer` and the `Install MAKO Renderer` launcher, which form the user-local installer and target `~/.local`.
- `share/applications/io.github.eugeniosegala.mako.uninstaller.desktop`, whose `Exec` calls `mako-installer --uninstall` and would target the user-local install.
- the archive's `README.txt`, which documents the user-local installer flow that this package does not provide.

Two details differ from the archive layout: the archived `share/doc/mako-render/*` files are installed under `/usr/share/licenses/mako-renderer-bin/` and `/usr/share/doc/mako-renderer-bin/`, and shared libraries are installed as mode `0755` instead of the archive's `0644`, following Arch convention. Content hashes are unaffected, so the checksum manifest still matches.

### Release pins

The publisher pins the verified host archive in `plugin/package.json`, runs `sync-release-pin.py` (resetting `pkgrel` to 1 for a new version), and checks it with `check-release-pin.sh`. `verify-release-package.sh` packages that exact local archive and retains the verified `.pkg.tar.zst` for publication and checksum recording. The archive manifest owns payload membership; do not maintain a second list.

The verifier checks every ELF's architecture and direct `DT_NEEDED` dependencies against `.PKGINFO`; a new shared-library dependency requires a reviewed package dependency and soname mapping. The separate 64-bit MAKO FG host uses `libmvec.so.1`, provided by the already-required `glibc` package; this mapping is not admitted for 32-bit payloads. Dynamically opened libraries still need Arch launch testing.

`mako-remote-play` and `mako-vrr-lease` are Python 3 scripts. The verifier audits only ELF files, so their interpreter is the reviewed optional `python` dependency rather than a required one: without it, native Remote Play and the per-game Gamescope VRR and Zink composition overrides are unavailable, and games still launch.

For a packaging-only fix, leave `pkgver` and `sha256sums` unchanged and increment `pkgrel`. Run `just check-arch-package` from the repository root before committing. `check-release-pin.sh` also runs in portable Renderer CTest and fails when `pkgver`, the source URL, or `sha256sums` drifts from `plugin/package.json`.

### AUR publication

This repository owns the reviewed `PKGBUILD` and publishes its verified binary package on GitHub, but the release publisher does not push to the AUR. An AUR package needs its own package repository, generated `.SRCINFO`, and maintainer credentials; those are separate publication and trust boundaries. If it is published later, generate `.SRCINFO` from this exact recipe after each synchronized Renderer release instead of maintaining a second independent pin.

### Verification

- `makepkg` verifies the release archive against `sha256sums` before packaging.
- Renderer publication runs `verify-release-package.sh` after synchronizing the recipe, uploads that exact verified package, records its checksum in release metadata, and refuses to consider the release complete if the asset is missing or differs from the recorded checksum.
- The build wrapper rejects a stale or renamed package unless its filename, `.PKGINFO` name/version/architecture, embedded `MAKO-Renderer-version.txt`, synchronized recipe, and source archive checksum all agree.
- The build wrapper audits every packaged ELF, as described under [Release pins](#release-pins): it rejects a new or undeclared `DT_NEEDED` dependency, the wrong 32-bit or 64-bit class for its package path, and an ELF outside `/usr/bin`, `/usr/lib` and `/usr/lib32` other than the reviewed Remote Play SDR helper.
- Every payload file this package installs has the same SHA-256 as its entry in `MAKO-Renderer-install-manifest.txt`. The recipe verifies the complete archive manifest, packages every supported entry instead of maintaining a second payload allowlist, and fails on unsafe or unsupported paths. The manifest is installed unchanged at `/usr/share/doc/mako-renderer-bin/MAKO-Renderer-install-manifest.txt` so the claim can be re-checked. The only manifest entries without a matching installed file are `bin/mako-installer` and `share/applications/io.github.eugeniosegala.mako.uninstaller.desktop`, both excluded by design.
- `./check-release-pin.sh` also rejects `PKGBUILD` and `mako-renderer-bin.install` syntax errors through `bash -n` and `sh -n`.
- Two checks were run by hand when the recipe was introduced and are not repeated by the scripts: `desktop-file-validate` accepted the installed desktop entry, and a Vulkan loader run with `VK_IMPLICIT_LAYER_PATH` pointed at each packaged manifest directory discovered and activated `VK_LAYER_MAKO_render` and `VK_LAYER_MAKO_spatial_scaling` for the public set, and the matching layer for each private directory, with the relative `library_path` values resolving to `/usr/lib` and `/usr/lib32`.

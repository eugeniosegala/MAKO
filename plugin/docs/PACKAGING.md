# MAKO Decky packaging

Run plugin commands from `plugin/`; run the release-candidate check and publisher from the repository root.

| Need | Command | Result |
| --- | --- | --- |
| Frontend/backend/Renderer iteration | `pnpm run dev:frontend`, `dev:backend`, `dev:engine`, or another `dev:*` scope | Mutates only the local development installation; no ZIP |
| Decky-only tester ZIP | `scripts/package-local.sh --local-plugin` | Self-contained ZIP using the pinned released Renderer; no native rebuild |
| Fast native tester ZIP | `pnpm run package:local-engine-fast` | Verified native 64-bit package without 32-bit or Flatpak payloads; never publish, and it cannot become a release candidate |
| Complete tester ZIP | `pnpm run package:local-engine` | Self-contained native 64/32-bit and Flatpak package |
| Release candidate | `MAKO_PORTABLE_PACKAGE=1 pnpm run package:local-engine`, then `cd .. && ./scripts/check-release-candidate.sh PATH-TO-ZIP` | One complete portable ZIP from the clean pushed commit, checked without a second build |
| Release | Follow the [publication procedure](../../HOW_TO_RELEASE.md#publish) from the repository root | MAKO FG publication, then Renderer publication and checksum pin, then Decky publication |

The local candidate ZIP is not a publication input; the publisher applies release-owned metadata commits and rebuilds. MAKO Gym suites and local deployment are selected ad hoc for affected changes. After publishing, download and install the public Decky asset once. [Testing](../../TESTING.md) defines the evidence for each cycle; [How to release MAKO](../../HOW_TO_RELEASE.md) owns publication.

## Build a tester ZIP

Install dependencies once, then build the sibling `../engine` and create a complete self-contained ZIP:

```bash
pnpm install --frozen-lockfile
pnpm run package:local-engine
```

The complete command writes under `out/`, regenerates bindings, builds the frontend, creates the native host and Flatpak Renderer payloads, verifies them, and packages the result without tagging or publishing. `package:local` is an exact alias for `package:local-engine`.

For testing intended to qualify a public release, use `MAKO_PORTABLE_PACKAGE=1 pnpm run package:local-engine`. This uses the publication container builders for both the native Renderer and Flatpak bundles, selecting Docker or Podman automatically. Without that flag, Flatpak packaging uses host `flatpak-builder` when available and falls back to the same container path when it is absent. Portable and default builds use separate local archive names; retain build identity and artifact hashes, and invalidate an archive if its external SDK or container toolchain changes without a source change. See [tester/release build alignment](../../HOW_TO_RELEASE.md#keep-tester-and-release-builds-aligned).

The [Renderer source-build guide](../../engine/docs/BUILDING-FROM-SOURCE.md#package-dependency-pins) owns the shared Vulkan-Headers/vkBasalt pins and required presentation-header checks. SteamOS and portable native builders use the shared header revision; default host builds use installed headers with the same minimum check. Flatpak builds retain their runtime SDK compilers and libraries. Keep build identities distinct from release-owned archive pins.

Every Renderer payload built from local source carries MAKO FG, the default frame generation model, as a separate program from the ignored `engine/models/mako-fg`; the source-build guide explains [how packages install and verify it](../../engine/docs/BUILDING-FROM-SOURCE.md#mako-fg). The active entry in `engine/models/mako-fg/versions.json` selects the model, with no version hardcoded in the workflow. Cached native and Flatpak archives require matching `.mako-fg.json` verification receipts; missing, altered or outdated receipts cause the owning builder to rebuild them. The ZIP assembler repeats the check that no native Frame Generation layer embeds MAKO FG weights. The archive builders verify the separate program and model files. A Decky-only ZIP contains only what its pinned released Renderer contains.

Native Remote Play is owned by [`engine/scripts/mako_remote_play/`](../../engine/scripts/mako_remote_play/), bundled byte-identically into Decky and checked by `check:generated-config`. Components have no runtime import between them. Changes to Qt controls or `mako-remote-play` require a matching Renderer build; a Decky-only ZIP uses the pinned release and cannot include newer Renderer changes.

For a frontend, backend, or wrapper change that does not need a new Renderer build, use the pinned released payloads:

```bash
scripts/package-local.sh --local-plugin
```

For another Renderer checkout or output path:

```bash
scripts/package-local.sh --local-engine-repo /path/to/MAKO/engine
pnpm run package:local -- /path/to/MAKO-Decky.zip
```

To package already-downloaded assets, replace `X.Y.Z` with the Renderer version pinned in `package.json`. The filenames and checksums must match that pin.

```bash
scripts/package-local.sh \
  --engine-archive /path/to/MAKO-Renderer-vX.Y.Z-linux.tar.xz \
  --flatpak-archive /path/to/MAKO-Renderer-vX.Y.Z-flatpaks.tar.xz \
  /path/to/MAKO-Decky-local-test.zip
```

Local packages embed the Renderer archive under `bundled_renderer` and omit Decky's download metadata, so Decky cannot silently fetch another build. Packaging records `payload_sha256hash`, the hash of the native archive's install manifest, for cross-installer comparison of same-version rebuilds and bundled MAKO FG changes. Current native removal scripts are also copied from Renderer-owned sources into `bin/renderer-management/`, so plugin-only packages can repair legacy removal tools without replacing the selected layer or bundled model. Package validation checks that management bundle, fingerprint, payloads, checksums, metadata, legal notices, dependency licences, and the frontend source map. The stable install slug remains `Mako/`, and the immutable Decky listing identity remains **MAKO - Frame Generation** so new packages replace existing installations.

Artifacts are keyed by the Renderer commit, dirty-worktree fingerprint, and portable/default builder mode, allowing UI-only rebuilds to reuse a verified engine without crossing build paths. Local packages record the complete repository commit and dirty state as well as Renderer source identity, checksums, host ISA, and Vulkan process bitness; the release-candidate check uses that repository commit to reject an older ZIP. `host_architectures` currently declares x86_64; `architectures` declares 64/32-bit game-process layers. These are different contracts. Incompatible AArch64/Armada hosts fail closed as documented in [Armada support](ARMADA.md).

## Build a DroidDeck AArch64 ZIP

Published packages stay x86_64. For an Odin 3 or other DroidDeck host, build the native AArch64 Renderer with `engine/scripts/package-aarch64.sh`, build the frontend, then run `python3 plugin/scripts/package-droiddeck.py`. The resulting `plugin/out/MAKO-Decky-droiddeck-aarch64.zip` declares `host_architectures: ["aarch64"]` and 64-bit layers only. Follow [DROIDDECK.md](DROIDDECK.md) for install steps and remaining device limits. Do not publish that local ZIP through the release workflow.

Local package identity comes from the current component release notes without changing the tracked release pin. Package tests remain necessary because unit tests do not prove archive layout, manifest activation, permissions, or embedded checksums.

`MAKO_RELEASE_SKIP_TESTS=1` omits automated Decky and native Renderer tests only for an explicitly requested maintainer exception. It retains build freshness and package verification. See [the hotfix exception](../../HOW_TO_RELEASE.md#maintainer-directed-hotfix-without-automated-validation) for publication and evidence requirements.

## Direct SteamOS iteration

Install a package and select **Install MAKO Renderer** once, then use the narrowest scope:

```bash
pnpm run dev:frontend  # TypeScript/React
pnpm run dev:backend   # Python/backend
pnpm run dev:engine    # Native 64-bit Renderer
pnpm run dev:all       # Frontend, backend, native 64-bit Renderer
pnpm run dev:host      # Decky plus native 64-bit and 32-bit Renderer
pnpm run dev:flatpaks  # Decky plus all supported Flatpak bundles
pnpm run dev:e2e       # Decky, both host layers, and Flatpak bundles
pnpm run dev:reload    # Reload only MAKO Decky
```

Quit games before replacing the Renderer. Deployments update `~/homebrew/plugins/Mako` and tell you when to reload. `dev:reload` only reloads the existing plugin.

- Backend and native Renderer deployments refresh the standalone and profile-managed shader catalogues.
- Native deployments stage the pinned private vkBasalt build for the requested architectures. A 64-bit deployment updates `mako-cli` and the VRR helper for the active Renderer. It installs the shader tool when available and removes any stale copy otherwise. A 32-bit-only deployment preserves the installed CLI.
- Choose `dev:host` for both native architectures, `dev:flatpaks` for sandbox work and `dev:e2e` for both. These commands skip package verification.

To deploy a [local vkBasalt candidate](../../engine/docs/BUILDING-FROM-SOURCE.md#local-vkbasalt-candidates), set `MAKO_VKBASALT_LOCAL_ARCHIVE=engine/out/vkBasalt-hdr-local.tar.xz` when running `dev:all`. Validation failures stop deployment without falling back to the public pin; the printed active hash identifies the installed candidate.

For each requested native architecture, `deploy-dev.sh` resolves the active Frame Generation manifest through `dev-renderer-selection.py` and the installation service's shared manifest resolver. It updates that owner's libraries: Decky's `~/.local/share/mako-render/lib{,32}/` or the default standalone `~/.local/lib{,32}/`. Private and registered Frame Generation manifests are refreshed from the build to match its binary and extension declarations. Spatial scaling and private vkBasalt manifests are refreshed to select the same owner. An unknown selection, missing active library, or disagreement between private and registered Frame Generation manifests stops deployment before installed files are changed. Custom standalone prefixes require their own installation workflow.

Before testing, require a successful reload and check the deployment output. The script resolves the installed manifests again, checks both Frame Generation manifests against the build and active library, and prints verified SHA-256 hashes for the active Renderer, spatial scaling and vkBasalt libraries. A 64-bit deployment also reports the CLI, VRR helper and shader tool when available.

The installed package keeps its release identity and ownership records. After verification, the script atomically records the copied libraries and MAKO FG checksums in the plugin’s `bin/development-renderer.json`. A development backend accepts those copies only while the package and active native identity match the receipt. Successive architecture deployments retain verified entries. Frontend and backend updates leave them intact.

Published builds ignore the receipt. Unrecorded differences, damage, package or owner changes and stale Flatpak runtimes still trigger the normal update checks. Direct deployment provides no full installation rollback.

Run native development builds on the SteamOS host with CMake, Ninja, a C++ compiler, and X11/XCB development headers available there. A SteamOS system-image update can remove locally installed build packages and headers while leaving Pacman's package records intact; use the [SteamOS build-tool installer](../../engine/docs/BUILDING-FROM-SOURCE.md#building-mako-renderer-from-source) to check and restore them. `dev:all` fetches MAKO's shared Vulkan-Headers pin into a repository-local cache and enforces the same presentation header check as packages; it does not use the portable release container.

Every Renderer deployment includes the [LSFG FP16 conversion](../../engine/docs/BUILDING-FROM-SOURCE.md#lsfg-fp16-conversion); there is no separate flag.

Flatpak development commands place verified bundles in the installed plugin. In **Flatpak Setup**, use **Update** on the matching runtime extension, then restart its apps. The [shared Flatpak catalogue](../../engine/docs/BUILDING-FROM-SOURCE.md#flatpak-extension-builds) generates the Renderer matrix and Decky's `shared_flatpak_runtimes.py`, which is shipped beside `shared_config.py` in ZIPs and backend deployments. Regenerate with `just generate-flatpak-runtimes` after adding or retiring a branch; the same list drives UI rows, RPC status fields, bundle validation, and installed-extension refresh.

Complete direct SteamOS host builds require `lib32-glibc`. Direct Flatpak deployment requires host `flatpak-builder`; `deploy-dev.sh` checks for it before invoking the packager. For archive builds with automatic Docker/Podman fallback, use the [Renderer packager](../../engine/docs/BUILDING-FROM-SOURCE.md#flatpak-extension-builds).

Set `DECKY_PLUGIN_DIR` or pass `--plugin-dir PATH` for another installed path, or pass `--engine-repo PATH` to `scripts/deploy-dev.sh` for another Renderer checkout. Every direct deployment updates the plugin's development status box with source identity, scopes, and available artifact hashes. If the installed Decky manifest is protected, deployment leaves it unchanged and prints a warning; reinstall a verified ZIP to apply listing-name or manifest changes.

### Native model and Qt iteration

From `plugin/`, `pnpm run dev:host --ui --reload` includes the Qt app alongside Decky and both native Renderer architectures. `--ui` is opt-in; ordinary `dev:all` remains a 64-bit Renderer and Decky deployment. The Qt app goes to `~/.local/bin/mako-ui` and prefers the tools in the same folder. When MAKO Decky owns the active Renderer, `--ui` links `mako-cli`, `mako-shader-tool` and `mako-vrr-lease` there to the active copies, so `mako-cli` finds `mako-fg-host` and the links follow later Renderer updates. It copies `mako-launch` from source. No Flatpak extensions change.

Check the version of MAKO FG before testing a direct deployment. `deploy_mako_fg` in [deploy-dev.sh](../scripts/deploy-dev.sh) copies the first `engine/models/mako-fg/V*/` directory with a `runtime/x64/bin/mako-fg-host`. If several releases are present, it can differ from the `active` entry in `versions.json` used for [packaging](../../engine/docs/BUILDING-FROM-SOURCE.md#mako-fg). When the index is present, the pre-installation check scans the layers for embedded weights from the listed releases. It does not compare the copied host and model with the active release. Confirm the running version in the [Renderer log](../../engine/docs/MAKO-FG.md#test-a-game).

## Build cache

Reusable compiler, SDK, dependency, and Flatpak data lives under `engine/build/cache`; staging lives under `engine/build/work`. Override both with `MAKO_BUILD_CACHE_ROOT` and `MAKO_BUILD_WORK_ROOT`.

Inspect cache use without deleting anything:

```bash
pnpm run dev:prune-flatpak-cache
pnpm run dev:prune-build-cache
```

Add `-- --confirm` only when intentionally removing the corresponding repository-local cache and work directories. This never removes the installed plugin, installed Flatpak extensions, or normal user Flatpak data.

## Publish

Follow [How to release MAKO](../../HOW_TO_RELEASE.md) for candidate qualification, MAKO FG publication and the paired release. Run the publisher from the repository root only after those prerequisites are met.

#!/usr/bin/env bash
# Build self-contained Flatpak bundles for MAKO Renderer.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
monorepo_root="$(cd "$repo_root/.." && pwd)"
build_cache_root="${MAKO_BUILD_CACHE_ROOT:-$repo_root/build/cache}"
build_work_root="${MAKO_BUILD_WORK_ROOT:-$repo_root/build/work}"
if [[ "$build_cache_root" != /* ]]; then
    build_cache_root="$repo_root/$build_cache_root"
fi
if [[ "$build_work_root" != /* ]]; then
    build_work_root="$repo_root/$build_work_root"
fi
local_vkbasalt_archive="${MAKO_VKBASALT_LOCAL_ARCHIVE:-}"
if [[ -n "$local_vkbasalt_archive" ]]; then
    if [[ "$local_vkbasalt_archive" == /* || "$local_vkbasalt_archive" == *..* || ! -f "$monorepo_root/$local_vkbasalt_archive" ]]; then
        echo "MAKO_VKBASALT_LOCAL_ARCHIVE must be an existing repository-relative archive." >&2
        exit 1
    fi
fi
version="$(tr -d '[:space:]' < "$repo_root/VERSION")"
default_output="$repo_root/out/MAKO-Renderer-v$version-flatpaks.tar.xz"
output_path="${1:-$default_output}"

if [[ "$output_path" != /* ]]; then
    output_path="$PWD/$output_path"
fi

if [[ -z "$version" ]]; then
    echo "VERSION must contain a release version." >&2
    exit 1
fi

portable_container="${MAKO_PORTABLE_PACKAGE:-0}"
containerized_build="${MAKO_FLATPAK_CONTAINERIZED:-0}"
needs_container=false
if [[ "$(uname -s)" != "Linux" || "$portable_container" == "1" ]] ||
        ! command -v flatpak >/dev/null 2>&1 ||
        ! command -v flatpak-builder >/dev/null 2>&1; then
    needs_container=true
fi

if [[ "$containerized_build" != "1" && "$needs_container" == true ]]; then
    container_runtime=""
    if command -v docker >/dev/null 2>&1; then
        container_runtime="docker"
    elif command -v podman >/dev/null 2>&1; then
        container_runtime="podman"
    else
        echo "Flatpak packaging needs flatpak-builder or Docker/Podman." >&2
        echo "Install one of those supported build paths and try again." >&2
        exit 1
    fi

    case "$output_path" in
        "$repo_root"/*) output_relative="${output_path#"$repo_root"/}" ;;
        *)
            echo "For a containerized Flatpak build, the output path must be inside this repository." >&2
            exit 1
            ;;
    esac

    echo "Using local linux/amd64 $container_runtime Flatpak packaging environment..."
    # flatpak-builder starts a nested Bubblewrap sandbox. Container runtimes'
    # default seccomp profiles can block the filter setup needed by that sandbox.
    exec "$container_runtime" run --rm --privileged --security-opt seccomp=unconfined --platform linux/amd64 \
        -v "mako-flatpak-cache:/cache" \
        -e MAKO_DISABLE_BWRAP_SECCOMP=1 \
        -e MAKO_FLATPAK_CONTAINERIZED=1 \
        -e MAKO_FLATPAK_CACHE_ROOT=/cache \
        -e MAKO_FLATPAK_CCACHE="${MAKO_FLATPAK_CCACHE:-1}" \
        -e MAKO_FLATPAK_WORK_ROOT=/cache \
        -e MAKO_VKBASALT_LOCAL_ARCHIVE="$local_vkbasalt_archive" \
        -v "$monorepo_root:/workspace" \
        -w /workspace/engine \
        ubuntu:24.04 \
        bash -lc '
            set -euo pipefail
            export DEBIAN_FRONTEND=noninteractive
            sed -i "s|http://|https://|g" /etc/apt/sources.list.d/ubuntu.sources
            # Minimal Ubuntu images do not contain a CA bundle. APT still
            # verifies signed Ubuntu repository metadata during this one-time
            # TLS bootstrap; subsequent downloads use normal certificate checks.
            if [[ ! -s /etc/ssl/certs/ca-certificates.crt ]]; then
                apt-get -o Acquire::https::Verify-Peer=false update -qq
                apt-get -o Acquire::https::Verify-Peer=false install -y -qq ca-certificates
            fi
            apt-get update -qq
            apt-get install -y -qq ca-certificates flatpak flatpak-builder python3 xz-utils
            scripts/package-flatpaks.sh "/workspace/engine/'"$output_relative"'"
        '
fi

for command in flatpak flatpak-builder nm python3 strings tar; do
    if ! command -v "$command" >/dev/null 2>&1; then
        echo "Required command not found: $command" >&2
        exit 1
    fi
done

python3 "$monorepo_root/scripts/generate-flatpak-runtimes.py" --check
python3 "$repo_root/scripts/generate-flatpak-vulkan-headers.py" --check
python3 "$repo_root/scripts/manage-vkbasalt-release.py" \
    --check \
    --check-flatpak-module \
    "$repo_root/dist/flatpak/mako-render/vkbasalt-module.json"

verify_elf_class() {
    local path="$1"
    local expected="$2"
    local actual
    actual="$(od -An -t u1 -j 4 -N 1 "$path" | tr -d '[:space:]')"
    if [[ "$actual" != "$expected" ]]; then
        echo "Flatpak packaging failed: $path has unexpected ELF class byte $actual" >&2
        exit 1
    fi
}

# SDK downloads can be shared. Keep the installed extensions local to this
# build until record-artifact has checked every runtime's deployed layers.
verification_flatpak() {
    FLATPAK_USER_DIR="$build_root/verification" flatpak "$@"
}

verify_relay_contract() {
    local layer_binary="$1"
    local relay_contract_symbol="makoSpatialScalingLookupFixedContract"
    local exported_symbols
    exported_symbols="$(nm -D --defined-only "$layer_binary" | awk '{print $3}')"
    if [[ "$layer_binary" == *libmako-render-scaling.so ]]; then
        if ! grep -Fxq "$relay_contract_symbol" <<< "$exported_symbols"; then
            echo "Flatpak packaging failed: spatial capability relay entrypoint is missing from $layer_binary" >&2
            exit 1
        fi
    elif grep -Fxq "$relay_contract_symbol" <<< "$exported_symbols"; then
        echo "Flatpak packaging failed: spatial capability relay entrypoint leaked into $layer_binary" >&2
        exit 1
    fi
}

# The 64-bit and 32-bit frame generation layers sit beside only the active MAKO FG release.
verify_mako_fg() {
    local extension_dir="$1"
    local runtime_version="$2"
    if ! python3 "$repo_root/scripts/mako-fg-package.py" verify \
            "$extension_dir/files/lib64/libmako-render.so" \
            "$extension_dir/files/lib/i386-linux-gnu/libmako-render.so"; then
        echo "Flatpak packaging failed: MAKO FG is not installed correctly for $runtime_version" >&2
        exit 1
    fi
}

# Docker Desktop's Linux VM may not expose CONFIG_SECCOMP_FILTER to nested
# Bubblewrap instances. This is only set by the privileged local Docker build
# above; normal Linux builds retain Flatpak's default sandboxing.
if [[ "${MAKO_DISABLE_BWRAP_SECCOMP:-0}" == "1" ]]; then
    export FLATPAK_BWRAP="$repo_root/scripts/bwrap-no-seccomp.sh"
fi

work_root="${MAKO_FLATPAK_WORK_ROOT:-${MAKO_FLATPAK_TMP_ROOT:-$build_work_root/flatpak}}"
if [[ "$work_root" != /* ]]; then
    work_root="$repo_root/$work_root"
fi
mkdir -p "$work_root"
build_root="$(mktemp -d "$work_root/mako-flatpak-package.XXXXXX")"
cleanup() {
    rm -rf "$build_root"
}
trap cleanup EXIT

# Keep downloaded SDKs outside the disposable staging tree.  This directory is
# ignored by Git and makes repeated native Linux release builds incremental;
# Docker builds continue to use the explicitly configured /cache volume.
cache_root="${MAKO_FLATPAK_CACHE_ROOT:-$build_cache_root/flatpak}"
if [[ "$cache_root" != /* ]]; then
    cache_root="$repo_root/$cache_root"
fi
export HOME="$cache_root/home"
export XDG_CACHE_HOME="$cache_root/cache"
export XDG_CONFIG_HOME="$cache_root/config"
export XDG_DATA_HOME="$cache_root/data"

mkdir -p "$HOME" "$XDG_CACHE_HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$(dirname "$output_path")"
flatpak remote-add --user --if-not-exists flathub https://dl.flathub.org/repo/flathub.flatpakrepo

# Compiler cache: repeated packages reuse compiled objects through ccache,
# which compiles again whenever a source, header, flag or compiler differs.
# Only compilation is cached; every module is still configured, linked,
# installed, stripped, bundled and verified from scratch. Each runtime has its
# own cache, keyed on the commits of the SDK and the SDK extensions it builds
# with, so an SDK update starts an empty cache instead of trusting objects from
# another toolchain. MAKO_FLATPAK_CCACHE=0 builds without it.
flatpak_ccache="${MAKO_FLATPAK_CCACHE:-1}"
if [[ "$flatpak_ccache" != "0" && "$flatpak_ccache" != "1" ]]; then
    echo "MAKO_FLATPAK_CCACHE must be 0 or 1." >&2
    exit 1
fi
ccache_root="$cache_root/ccache"

# A simultaneous Decky or standalone build may still be using another cache
# when an SDK update lands between their starts, so a cache is removed only
# after a day without use. Every build marks its own cache as used.
ccache_idle_for_a_day() {
    [[ -z "$(find "$1/last-used" -mmin -1440 2>/dev/null)" ]]
}

# Set flatpak_ccache_dir to one runtime's cache and link it into the
# builder's state directory, or fail if any toolchain commit is unknown.
prepare_flatpak_ccache() {
    local manifest="$1"
    local runtime_version="$2"
    local state_dir="$3"
    local refs=(org.freedesktop.Sdk org.freedesktop.Platform)
    local extensions=()
    local ref commit key_input key stale
    mapfile -t extensions < <(
        awk '/^sdk-extensions:/ { listed = 1; next }
            listed && /^  - / { print $2; next }
            listed { exit }' "$manifest"
    )
    if ((${#extensions[@]} == 0)); then
        echo "Flatpak packaging failed: no SDK extensions found in $manifest" >&2
        return 1
    fi
    refs+=("${extensions[@]}")
    key_input="mako-flatpak-ccache-v1 $runtime_version"
    for ref in "${refs[@]}"; do
        # Builds use the user installation first, then a system one.
        if ! commit="$(flatpak info --user --show-commit "$ref//$runtime_version" 2>/dev/null ||
                    flatpak info --system --show-commit "$ref//$runtime_version")" ||
                [[ ! "$commit" =~ ^[0-9a-f]{64}$ ]]; then
            echo "Flatpak packaging failed: cannot identify $ref//$runtime_version for the compiler cache" >&2
            return 1
        fi
        key_input+=$'\n'"$ref $commit"
    done
    key="$(printf '%s\n' "$key_input" | sha256sum | cut -c1-16)"
    flatpak_ccache_dir="$ccache_root/$runtime_version-$key"
    mkdir -p "$flatpak_ccache_dir/bin" "$state_dir"
    touch "$flatpak_ccache_dir/last-used"
    # Caches from this runtime's earlier toolchains can never be hit again.
    for stale in "$ccache_root/$runtime_version"-*; do
        if [[ -d "$stale" && "$stale" != "$flatpak_ccache_dir" ]] && ccache_idle_for_a_day "$stale"; then
            rm -rf -- "$stale"
        fi
    done
    printf '%s\n' "$key_input" >"$flatpak_ccache_dir/toolchain.txt"
    # Record the resolved toolchain in the build log.
    printf 'Flatpak toolchain: %s\n' "${key_input//$'\n'/; }"
    # Hash each compiler's bytes rather than trusting its timestamp, which
    # OSTree sets to the epoch for every SDK file.
    printf '%s\n' "max_size = 2G" "compiler_check = content" >"$flatpak_ccache_dir/ccache.conf"
    # flatpak-builder puts /run/ccache/bin first in PATH and wraps cc, c++,
    # gcc and g++ there. Wrap the compilers the manifests name as well;
    # ccache then runs the next compiler of that name in PATH, the same one
    # CMake finds without the cache.
    local compiler
    for compiler in cc c++ gcc g++ clang++ \
            i686-unknown-linux-gnu-gcc i686-unknown-linux-gnu-g++; do
        ln -sfn /usr/bin/ccache "$flatpak_ccache_dir/bin/$compiler"
    done
    # The dependency step already created the builder's own empty ccache
    # directory; replace it, or the link would land inside it.
    rm -rf -- "$state_dir/ccache"
    ln -s "$flatpak_ccache_dir" "$state_dir/ccache"
    echo "Compiler cache: $flatpak_ccache_dir"
}

bundle_dir="$build_root/bundles"
repo_dir="$build_root/repo"
mkdir -p "$bundle_dir" "$repo_dir"

manifest_root="$repo_root/dist/flatpak/mako-render"
if [[ -n "$local_vkbasalt_archive" ]]; then
    manifest_root="$build_root/local-manifests"
    python3 "$repo_root/scripts/manage-vkbasalt-release.py" \
        --local-archive "$monorepo_root/$local_vkbasalt_archive" \
        --prepare-local-flatpak "$manifest_root"
fi
extension_id="org.freedesktop.Platform.VulkanLayer.makorender"
runtime_versions_file="$repo_root/dist/flatpak/mako-render/runtime-versions.txt"
runtime_count=0
verified_fg_layers=()
while IFS= read -r runtime_version || [[ -n "$runtime_version" ]]; do
    if [[ -z "$runtime_version" || "$runtime_version" == \#* ]]; then
        continue
    fi
    runtime_count=$((runtime_count + 1))
    manifest="$manifest_root/$extension_id"_"$runtime_version.yml"
    build_dir="$build_root/build-$runtime_version"
    bundle="$bundle_dir/$extension_id-$runtime_version.flatpak"

    if [[ ! -f "$manifest" ]]; then
        echo "Missing Flatpak manifest: $manifest" >&2
        exit 1
    fi

    echo "Building MAKO Renderer Flatpak runtime extension $runtime_version..."
    state_dir="$build_root/state-$runtime_version"
    builder_args=(--force-clean --user --state-dir="$state_dir" --repo="$repo_dir")
    if [[ "$flatpak_ccache" == "1" ]]; then
        # Install or update the SDKs first so the key names the exact
        # toolchain; the build itself then installs nothing.
        flatpak-builder --user --install-deps-from=flathub --install-deps-only \
            --state-dir="$state_dir" "$build_dir" "$manifest"
        prepare_flatpak_ccache "$manifest" "$runtime_version" "$state_dir"
        builder_args+=(--ccache)
    else
        builder_args+=(--install-deps-from=flathub)
    fi
    flatpak-builder "${builder_args[@]}" "$build_dir" "$manifest"

    # Verify both layer architectures before bundling. Flatpak applications may
    # launch either a 64-bit or genuine 32-bit Vulkan process, and each process
    # must find a manifest and library with matching bitness.
    for required_path in \
        "files/share/vulkan/implicit_layer.d/VkLayer_MAKO_render.json" \
        "files/share/vulkan/implicit_layer.d/VkLayer_MAKO_render.x86.json" \
        "files/share/vulkan/implicit_layer.d/VkLayer_MAKO_spatial_scaling.json" \
        "files/share/vulkan/implicit_layer.d/VkLayer_MAKO_spatial_scaling.x86.json" \
        "files/share/mako-render/vulkan/implicit_layer.d/VkLayer_MAKO_render.json" \
        "files/share/mako-render/vulkan/implicit_layer.d/VkLayer_MAKO_render.x86.json" \
        "files/share/mako-render/vulkan/spatial_scaling.d/VkLayer_MAKO_spatial_scaling.json" \
        "files/share/mako-render/vulkan/spatial_scaling.d/VkLayer_MAKO_spatial_scaling.x86.json" \
        "files/share/vulkan/implicit_layer.d/vkBasalt.json" \
        "files/share/vulkan/implicit_layer.d/vkBasalt.x86.json" \
        "files/share/doc/mako-render/ASSET_PROVENANCE.md" \
        "files/share/doc/mako-render/LICENSE.md" \
        "files/share/doc/mako-render/THIRD_PARTY_NOTICES.md" \
        "files/lib64/mako-fg/mako-fg-host" \
        "files/share/doc/mako-render/mako-fg/LICENSE" \
        "files/share/doc/mako-render/mako-fg/THIRD_PARTY_NOTICES" \
        "files/share/doc/mako-render/vkbasalt/LICENSE" \
        "files/share/doc/mako-render/vkbasalt/RESHade-LICENSE.md" \
        "files/share/doc/mako-render/vkbasalt/SOURCE" \
        "files/share/doc/mako-render/vkbasalt/MAKO-PIN.json" \
        "files/lib64/libmako-render.so" \
        "files/lib64/libmako-render-scaling.so" \
        "files/lib64/vkbasalt/libvkbasalt.so" \
        "files/lib/i386-linux-gnu/libmako-render.so" \
        "files/lib/i386-linux-gnu/libmako-render-scaling.so" \
        "files/lib/i386-linux-gnu/vkbasalt/libvkbasalt.so"; do
        if [[ ! -f "$build_dir/$required_path" ]]; then
            echo "Flatpak packaging failed: missing $required_path for $runtime_version" >&2
            exit 1
        fi
    done

    verify_mako_fg "$build_dir" "$runtime_version"
    verify_elf_class "$build_dir/files/lib64/libmako-render.so" 2
    verify_elf_class "$build_dir/files/lib64/libmako-render-scaling.so" 2
    verify_elf_class "$build_dir/files/lib64/vkbasalt/libvkbasalt.so" 2
    verify_elf_class "$build_dir/files/lib/i386-linux-gnu/libmako-render.so" 1
    verify_elf_class "$build_dir/files/lib/i386-linux-gnu/libmako-render-scaling.so" 1
    verify_elf_class "$build_dir/files/lib/i386-linux-gnu/vkbasalt/libvkbasalt.so" 1
    for vkbasalt_library in \
            "$build_dir/files/lib64/vkbasalt/libvkbasalt.so" \
            "$build_dir/files/lib/i386-linux-gnu/vkbasalt/libvkbasalt.so"; do
        if ! strings "$vkbasalt_library" |
                grep -Fx "vkBasalt_GetInstanceProcAddr" >/dev/null ||
                ! strings "$vkbasalt_library" |
                    grep -Fx "vkBasalt_GetDeviceProcAddr" >/dev/null; then
            echo "Flatpak packaging failed: invalid vkBasalt entry point in $vkbasalt_library" >&2
            exit 1
        fi
    done

    for layer_binary in \
            "$build_dir/files/lib64/libmako-render.so" \
            "$build_dir/files/lib64/libmako-render-scaling.so" \
            "$build_dir/files/lib/i386-linux-gnu/libmako-render.so" \
            "$build_dir/files/lib/i386-linux-gnu/libmako-render-scaling.so"; do
        verify_relay_contract "$layer_binary"
        expected_identity="VK_LAYER_MAKO_render"
        if [[ "$layer_binary" == *libmako-render-scaling.so ]]; then
            expected_identity="VK_LAYER_MAKO_spatial_scaling"
        fi
        if ! strings "$layer_binary" |
                grep -F "MAKO Renderer: render layer active; identity=$expected_identity; build=$version" >/dev/null; then
            echo "Flatpak packaging failed: layer build identity is missing for $runtime_version" >&2
            exit 1
        fi
        if ! strings "$layer_binary" | grep -F "MAKO_PROFILE_FALLBACK" >/dev/null; then
            echo "Flatpak packaging failed: profile-fallback wrapper protocol is missing for $runtime_version" >&2
            exit 1
        fi
    done

    manifest64="$build_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_render.json"
    manifest32="$build_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_render.x86.json"
    scaling_manifest64="$build_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_spatial_scaling.json"
    scaling_manifest32="$build_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_spatial_scaling.x86.json"
    vkbasalt_manifest64="$build_dir/files/share/vulkan/implicit_layer.d/vkBasalt.json"
    vkbasalt_manifest32="$build_dir/files/share/vulkan/implicit_layer.d/vkBasalt.x86.json"

    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib64/libmako-render.so" \
        "$manifest64"; then
        echo "Flatpak packaging failed: 64-bit manifest path is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq '"library_arch": "64"' \
        "$manifest64"; then
        echo "Flatpak packaging failed: 64-bit manifest architecture is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib/i386-linux-gnu/libmako-render.so" \
        "$manifest32"; then
        echo "Flatpak packaging failed: 32-bit manifest path is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq '"library_arch": "32"' \
        "$manifest32"; then
        echo "Flatpak packaging failed: 32-bit manifest architecture is incorrect for $runtime_version" >&2
        exit 1
    fi
    for manifest in "$manifest64" "$manifest32"; do
        if ! grep -Fq '"name": "VK_LAYER_MAKO_render"' "$manifest" ||
                ! grep -Fq '"ENABLE_MAKO": "1"' "$manifest" ||
                ! grep -Fq '"DISABLE_MAKO": "1"' "$manifest"; then
            echo "Flatpak packaging failed: MAKO Renderer layer gating is incorrect for $runtime_version" >&2
            exit 1
        fi
    done
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib64/libmako-render-scaling.so" \
            "$scaling_manifest64" ||
            ! grep -Fq '"library_arch": "64"' "$scaling_manifest64"; then
        echo "Flatpak packaging failed: 64-bit spatial manifest is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib/i386-linux-gnu/libmako-render-scaling.so" \
            "$scaling_manifest32" ||
            ! grep -Fq '"library_arch": "32"' "$scaling_manifest32"; then
        echo "Flatpak packaging failed: 32-bit spatial manifest is incorrect for $runtime_version" >&2
        exit 1
    fi
    for manifest in "$scaling_manifest64" "$scaling_manifest32"; do
        if ! grep -Fq '"name": "VK_LAYER_MAKO_spatial_scaling"' "$manifest" ||
                ! grep -Fq '"ENABLE_MAKO_SPATIAL_SCALING": "1"' "$manifest" ||
                ! grep -Fq '"DISABLE_MAKO_SPATIAL_SCALING": "1"' "$manifest"; then
            echo "Flatpak packaging failed: spatial-layer gating is incorrect for $runtime_version" >&2
            exit 1
        fi
    done
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib64/vkbasalt/libvkbasalt.so" \
            "$vkbasalt_manifest64" ||
            ! grep -Fq '"library_arch": "64"' "$vkbasalt_manifest64"; then
        echo "Flatpak packaging failed: 64-bit vkBasalt manifest is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib/i386-linux-gnu/vkbasalt/libvkbasalt.so" \
            "$vkbasalt_manifest32" ||
            ! grep -Fq '"library_arch": "32"' "$vkbasalt_manifest32"; then
        echo "Flatpak packaging failed: 32-bit vkBasalt manifest is incorrect for $runtime_version" >&2
        exit 1
    fi
    for manifest in "$vkbasalt_manifest64" "$vkbasalt_manifest32"; do
        if ! grep -Fq '"name": "VK_LAYER_VKBASALT_post_processing"' "$manifest" ||
                ! grep -Fq '"ENABLE_VKBASALT": "1"' "$manifest" ||
                ! grep -Fq '"DISABLE_VKBASALT": "1"' "$manifest"; then
            echo "Flatpak packaging failed: vkBasalt gating is incorrect for $runtime_version" >&2
            exit 1
        fi
    done

    flatpak build-bundle "$repo_dir" "$bundle" "$extension_id" "$runtime_version" --runtime

    if [[ ! -s "$bundle" ]]; then
        echo "Flatpak packaging failed: missing $bundle" >&2
        exit 1
    fi

    # A runtime extension is normalized from `lib` to `lib64` when Flatpak
    # deploys it. Verify the *installed bundle*, not only the build staging
    # directory, so the manifest cannot point at a path that is absent at run
    # time.
    verification_flatpak install --user --noninteractive --no-deps --no-related "$bundle" >/dev/null
    deployed_dir="$(verification_flatpak info --user --show-location "$extension_id//$runtime_version")"
    deployed_manifest64="$deployed_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_render.json"
    deployed_manifest32="$deployed_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_render.x86.json"
    deployed_scaling_manifest64="$deployed_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_spatial_scaling.json"
    deployed_scaling_manifest32="$deployed_dir/files/share/vulkan/implicit_layer.d/VkLayer_MAKO_spatial_scaling.x86.json"

    if [[ ! -f "$deployed_dir/files/lib64/libmako-render.so" ]]; then
        echo "Flatpak packaging failed: deployed 64-bit library is missing for $runtime_version" >&2
        exit 1
    fi
    if [[ ! -f "$deployed_dir/files/lib/i386-linux-gnu/libmako-render.so" ]]; then
        echo "Flatpak packaging failed: deployed 32-bit library is missing for $runtime_version" >&2
        exit 1
    fi
    if [[ ! -f "$deployed_dir/files/lib64/libmako-render-scaling.so" ||
          ! -f "$deployed_dir/files/lib/i386-linux-gnu/libmako-render-scaling.so" ]]; then
        echo "Flatpak packaging failed: deployed spatial-layer library is missing for $runtime_version" >&2
        exit 1
    fi
    if [[ ! -f "$deployed_dir/files/lib64/vkbasalt/libvkbasalt.so" ||
          ! -f "$deployed_dir/files/lib/i386-linux-gnu/vkbasalt/libvkbasalt.so" ]]; then
        echo "Flatpak packaging failed: deployed vkBasalt libraries are missing for $runtime_version" >&2
        exit 1
    fi
    for deployed_vkbasalt_file in \
            "share/vulkan/implicit_layer.d/vkBasalt.json" \
            "share/vulkan/implicit_layer.d/vkBasalt.x86.json" \
            "share/doc/mako-render/vkbasalt/LICENSE" \
            "share/doc/mako-render/vkbasalt/RESHade-LICENSE.md" \
            "share/doc/mako-render/vkbasalt/SOURCE" \
            "share/doc/mako-render/vkbasalt/MAKO-PIN.json"; do
        if [[ ! -f "$deployed_dir/files/$deployed_vkbasalt_file" ]]; then
            echo "Flatpak packaging failed: deployed vkBasalt file is missing: $deployed_vkbasalt_file" >&2
            exit 1
        fi
    done
    for legal_file in ASSET_PROVENANCE.md LICENSE.md THIRD_PARTY_NOTICES.md mako-fg/LICENSE mako-fg/THIRD_PARTY_NOTICES; do
        if [[ ! -f "$deployed_dir/files/share/doc/mako-render/$legal_file" ]]; then
            echo "Flatpak packaging failed: deployed legal file $legal_file is missing for $runtime_version" >&2
            exit 1
        fi
    done

    verify_mako_fg "$deployed_dir" "$runtime_version"
    verified_fg_layers+=("$deployed_dir/files/lib64/libmako-render.so"
        "$deployed_dir/files/lib/i386-linux-gnu/libmako-render.so")
    verify_elf_class "$deployed_dir/files/lib64/libmako-render.so" 2
    verify_elf_class "$deployed_dir/files/lib64/libmako-render-scaling.so" 2
    verify_elf_class "$deployed_dir/files/lib64/vkbasalt/libvkbasalt.so" 2
    verify_elf_class "$deployed_dir/files/lib/i386-linux-gnu/libmako-render.so" 1
    verify_elf_class "$deployed_dir/files/lib/i386-linux-gnu/libmako-render-scaling.so" 1
    verify_elf_class "$deployed_dir/files/lib/i386-linux-gnu/vkbasalt/libvkbasalt.so" 1
    for vkbasalt_library in \
            "$deployed_dir/files/lib64/vkbasalt/libvkbasalt.so" \
            "$deployed_dir/files/lib/i386-linux-gnu/vkbasalt/libvkbasalt.so"; do
        if ! strings "$vkbasalt_library" |
                grep -Fx "vkBasalt_GetInstanceProcAddr" >/dev/null ||
                ! strings "$vkbasalt_library" |
                    grep -Fx "vkBasalt_GetDeviceProcAddr" >/dev/null; then
            echo "Flatpak packaging failed: invalid deployed vkBasalt entry point in $vkbasalt_library" >&2
            exit 1
        fi
    done

    for layer_binary in \
            "$deployed_dir/files/lib64/libmako-render.so" \
            "$deployed_dir/files/lib64/libmako-render-scaling.so" \
            "$deployed_dir/files/lib/i386-linux-gnu/libmako-render.so" \
            "$deployed_dir/files/lib/i386-linux-gnu/libmako-render-scaling.so"; do
        verify_relay_contract "$layer_binary"
        expected_identity="VK_LAYER_MAKO_render"
        if [[ "$layer_binary" == *libmako-render-scaling.so ]]; then
            expected_identity="VK_LAYER_MAKO_spatial_scaling"
        fi
        if ! strings "$layer_binary" |
                grep -F "MAKO Renderer: render layer active; identity=$expected_identity; build=$version" >/dev/null; then
            echo "Flatpak packaging failed: deployed layer build identity is missing for $runtime_version" >&2
            exit 1
        fi
        if ! strings "$layer_binary" | grep -F "MAKO_PROFILE_FALLBACK" >/dev/null; then
            echo "Flatpak packaging failed: deployed profile-fallback wrapper protocol is missing for $runtime_version" >&2
            exit 1
        fi
    done

    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib64/libmako-render.so" \
        "$deployed_manifest64"; then
        echo "Flatpak packaging failed: deployed 64-bit manifest path is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq '"library_arch": "64"' "$deployed_manifest64"; then
        echo "Flatpak packaging failed: deployed 64-bit manifest architecture is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib/i386-linux-gnu/libmako-render.so" \
        "$deployed_manifest32"; then
        echo "Flatpak packaging failed: deployed 32-bit manifest path is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq '"library_arch": "32"' "$deployed_manifest32"; then
        echo "Flatpak packaging failed: deployed 32-bit manifest architecture is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib64/libmako-render-scaling.so" \
            "$deployed_scaling_manifest64" ||
            ! grep -Fq '"library_arch": "64"' "$deployed_scaling_manifest64" ||
            ! grep -Fq '"name": "VK_LAYER_MAKO_spatial_scaling"' "$deployed_scaling_manifest64"; then
        echo "Flatpak packaging failed: deployed 64-bit spatial manifest is incorrect for $runtime_version" >&2
        exit 1
    fi
    if ! grep -Fq "/usr/lib/extensions/vulkan/makorender/lib/i386-linux-gnu/libmako-render-scaling.so" \
            "$deployed_scaling_manifest32" ||
            ! grep -Fq '"library_arch": "32"' "$deployed_scaling_manifest32" ||
            ! grep -Fq '"name": "VK_LAYER_MAKO_spatial_scaling"' "$deployed_scaling_manifest32"; then
        echo "Flatpak packaging failed: deployed 32-bit spatial manifest is incorrect for $runtime_version" >&2
        exit 1
    fi
done < "$runtime_versions_file"

if ((runtime_count == 0)); then
    echo "Flatpak runtime matrix is empty: $runtime_versions_file" >&2
    exit 1
fi

# Remove idle caches of runtimes the catalogue no longer builds.
if [[ "$flatpak_ccache" == "1" && -d "$ccache_root" ]]; then
    for cache in "$ccache_root"/*-*; do
        cached_runtime="${cache##*/}"
        cached_runtime="${cached_runtime%%-*}"
        if [[ -d "$cache" ]] && ! grep -Fxq "$cached_runtime" "$runtime_versions_file" &&
                ccache_idle_for_a_day "$cache"; then
            rm -rf -- "$cache"
        fi
    done
fi

# Keep the Flatpak bundles self-contained for users who prefer a graphical
# installation. The script selects one matching runtime and performs the
# normal user-scoped Flatpak installation; per-application access remains a
# separate explicit configuration step.
cp "$repo_root/scripts/mako-install-flatpaks" "$bundle_dir/Install MAKO Flatpak Extensions"
chmod 0755 "$bundle_dir/Install MAKO Flatpak Extensions"
if ! bash -n "$bundle_dir/Install MAKO Flatpak Extensions"; then
    echo "Flatpak packaging failed: graphical installer has invalid shell syntax" >&2
    exit 1
fi

# The source directory is mounted into Flatpak-builder as a local source. Some
# builder versions remove ignored output directories while cleaning the source
# staging area, so recreate the destination immediately before writing it.
mkdir -p "$(dirname "$output_path")"
tar -C "$bundle_dir" -cJf "$output_path" .
python3 "$repo_root/scripts/mako-fg-package.py" record-artifact \
    "$output_path" "${verified_fg_layers[@]}"
echo "Created and verified: $output_path"
echo "Version: $version"

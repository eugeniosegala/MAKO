#!/usr/bin/env bash
# Build a native AArch64 MAKO Renderer archive for Armada and DroidDeck.
# The published MAKO FG host remains the x86-64 program; the Renderer starts
# it through FEX on AArch64. vkBasalt shaders are omitted because the pinned
# vkBasalt release is x86-only.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
version="$(tr -d '[:space:]' < "$repo_root/VERSION")"
output_path="${1:-$repo_root/out/MAKO-Renderer-v$version-linux.tar.xz}"
if [[ "$output_path" != /* ]]; then
    output_path="$PWD/$output_path"
fi

if [[ "$(uname -s)" != "Linux" ]]; then
    echo "package-aarch64.sh must run on Linux." >&2
    exit 1
fi

cross_compile=false
cxx_compiler=clang++
c_compiler=clang
cmake_arch_args=()
if [[ "$(uname -m)" == "aarch64" ]]; then
    :
elif [[ "$(uname -m)" == "x86_64" ]] && command -v aarch64-linux-gnu-g++ >/dev/null 2>&1; then
    # Docker Desktop often has too little RAM for a QEMU AArch64 Clang build.
    # A native cross compiler produces the same AArch64 Renderer.
    cross_compile=true
    cxx_compiler=aarch64-linux-gnu-g++
    c_compiler=aarch64-linux-gnu-gcc
    cmake_arch_args=(
        -DCMAKE_SYSTEM_NAME=Linux
        -DCMAKE_SYSTEM_PROCESSOR=aarch64
        -DCMAKE_C_COMPILER="$c_compiler"
        -DCMAKE_CXX_COMPILER="$cxx_compiler"
    )
else
    echo "package-aarch64.sh needs a native AArch64 host or an x86_64 host with aarch64-linux-gnu-g++." >&2
    exit 1
fi

for command in cmake ninja "$cxx_compiler" python3 tar sha256sum curl xz git; do
    if ! command -v "$command" >/dev/null 2>&1; then
        echo "Required command not found: $command" >&2
        exit 1
    fi
done

headers_revision="$(tr -d '[:space:]' < "$repo_root/vulkan-headers-revision.txt")"
headers_dir="${MAKO_VULKAN_HEADERS_INCLUDE_DIR:-}"
if [[ -z "$headers_dir" ]]; then
    headers_cache="$repo_root/build/cache/vulkan-headers-$headers_revision"
    if [[ ! -f "$headers_cache/include/vulkan/vulkan_core.h" ]]; then
        rm -rf "$headers_cache"
        git clone --depth 1 --branch "$headers_revision" \
            https://github.com/KhronosGroup/Vulkan-Headers "$headers_cache"
    fi
    headers_dir="$headers_cache/include"
fi

# Stage the active public MAKO FG release. Hugging Face stores the current
# files at the repository root; the local tree still uses the version folder.
python3 - "$repo_root" <<'PY'
import hashlib, json, pathlib, sys, urllib.request

engine = pathlib.Path(sys.argv[1])
releases = engine / "models" / "mako-fg"
releases.mkdir(parents=True, exist_ok=True)
base = "https://huggingface.co/eugeniosegala/MAKO-FG/resolve/main"
skip = {
    "runtime/macos-arm64/MAKO-FG-macos-arm64.zip",
}

def fetch(url: str, dest: pathlib.Path) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.is_file() and dest.stat().st_size:
        return
    tmp = dest.with_suffix(dest.suffix + ".part")
    with urllib.request.urlopen(url) as response, tmp.open("wb") as output:
        output.write(response.read())
    tmp.replace(dest)

version = json.loads(urllib.request.urlopen(f"{base}/version.json").read())
folder = version["folder"]
release = releases / folder
release.mkdir(parents=True, exist_ok=True)
manifest_path = release / "MANIFEST.json"
fetch(f"{base}/MANIFEST.json", manifest_path)
manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
if manifest.get("format") != 2:
    raise SystemExit("MAKO FG release is not an open-weight release")
cleared = manifest.get("public_release_cleared")
if cleared not in (True, "ON", "true", "TRUE"):
    raise SystemExit("MAKO FG release is not cleared for public distribution")
# CMake's package check requires the local release-command spelling.
if cleared != "ON":
    manifest["public_release_cleared"] = "ON"
    manifest_path.write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")
for item in manifest["files"]:
    name = item["name"]
    if name in skip:
        continue
    dest = release / name
    fetch(f"{base}/{name}", dest)
    digest = hashlib.sha256(dest.read_bytes()).hexdigest()
    if digest != item["sha256"]:
        dest.unlink()
        raise SystemExit(f"MAKO FG file hash mismatch: {name}")
fetch(f"{base}/version.json", release / "version.json")
index = {
    "active": version["version"],
    "versions": [{"version": version["version"], "folder": folder}],
}
(releases / "versions.json").write_text(json.dumps(index, indent=2) + "\n", encoding="utf-8")
print(f"Staged MAKO FG {version['version']}")
PY

lsfg_fp16_tools_source="$("$repo_root/scripts/prepare-lsfg-fp16-tools.sh")"
read -r optimizer_project optimizer_commit < "$lsfg_fp16_tools_source/.mako-source-pin"
export FORCED_BUILD_VERSION_DESCRIPTION="$optimizer_commit"

build_dir="$repo_root/build/aarch64"
install_dir="$repo_root/build/aarch64-install"
rm -rf "$install_dir"
mkdir -p "$install_dir" "$(dirname "$output_path")"

cmake -S "$repo_root" -B "$build_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_COMPILER="$cxx_compiler" \
    "${cmake_arch_args[@]}" \
    -DCMAKE_INSTALL_PREFIX="$install_dir" \
    -DCMAKE_INSTALL_LIBDIR=lib \
    -DBUILD_TESTING=OFF \
    -DMAKO_REQUIRE_NATIVE_PACKAGE_HEADERS=ON \
    -DMAKO_LSFG_FP16_TOOLS_SOURCE="$lsfg_fp16_tools_source" \
    -DMAKO_REQUIRE_FG=ON \
    -DMAKO_BUILD_VK_LAYER=ON \
    -DMAKO_BUILD_UI=OFF \
    -DMAKO_BUILD_CLI=ON \
    -DMAKO_INSTALL_XDG_FILES=OFF \
    -DMAKO_VULKAN_HEADERS_INCLUDE_DIR="$headers_dir" \
    -DMAKO_LAYER_LIBRARY_PATH="../../../lib/libmako-render.so" \
    -DMAKO_SCALING_LAYER_LIBRARY_PATH="../../../lib/libmako-render-scaling.so"
build_jobs="${MAKO_BUILD_JOBS:-$(nproc)}"
if [[ "$cross_compile" == true && -z "${MAKO_BUILD_JOBS:-}" ]]; then
    build_jobs=2
fi
cmake --build "$build_dir" --parallel "$build_jobs"
cmake --install "$build_dir" --strip

required=(
    bin/mako-vrr-lease
    bin/mako-cli
    lib/libmako-render.so
    lib/libmako-render-scaling.so
    share/vulkan/implicit_layer.d/VkLayer_MAKO_render.json
    share/vulkan/implicit_layer.d/VkLayer_MAKO_spatial_scaling.json
    lib/mako-fg/mako-fg-host
    lib/mako-fg/version.json
    lib/mako-fg/model/weights.bin
    lib/mako-fg/model/ops.spv
    lib/mako-fg/model/transport.spv
)
for path in "${required[@]}"; do
    if [[ ! -e "$install_dir/$path" ]]; then
        echo "Packaging failed: missing $path" >&2
        exit 1
    fi
done

python3 - "$install_dir" "$version" <<'PY'
import pathlib, sys
root = pathlib.Path(sys.argv[1])
version = sys.argv[2]
for relative in ("lib/libmako-render.so", "lib/libmako-render-scaling.so", "bin/mako-cli"):
    data = (root / relative).read_bytes()
    if data[:4] != b"\x7fELF" or int.from_bytes(data[18:20], "little") != 183:
        raise SystemExit(f"{relative} is not an AArch64 ELF")
host = (root / "lib/mako-fg/mako-fg-host").read_bytes()
if host[:4] != b"\x7fELF" or int.from_bytes(host[18:20], "little") != 62:
    raise SystemExit("mako-fg-host is not the published x86-64 program")
for relative, identity in (
    ("lib/libmako-render.so", "VK_LAYER_MAKO_render"),
    ("lib/libmako-render-scaling.so", "VK_LAYER_MAKO_spatial_scaling"),
):
    text = (root / relative).read_bytes()
    marker = f"MAKO Renderer: render layer active; identity={identity}; build={version}".encode()
    if marker not in text:
        raise SystemExit(f"{relative} is missing the Renderer build marker")
    if b"MAKO_PROFILE_FALLBACK" not in text:
        raise SystemExit(f"{relative} is missing the profile-fallback protocol marker")
print("Verified AArch64 Renderer libraries and x86-64 MAKO FG host")
PY

(
    cd "$install_dir"
    find bin lib share -type f -print | LC_ALL=C sort | while IFS= read -r file; do
        sha256sum "$file"
    done
) > "$install_dir/MAKO-Renderer-install-manifest.txt"
printf '%s\n' "$version" > "$install_dir/MAKO-Renderer-version.txt"

tar -C "$install_dir" -cJf "$output_path" .
echo "Wrote $output_path"
sha256sum "$output_path"

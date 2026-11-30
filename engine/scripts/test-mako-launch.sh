#!/usr/bin/env bash
# Deterministic contract tests for the standalone MAKO Renderer launcher.
set -euo pipefail

launcher="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/mako-launch}"

fail() {
    echo "mako-launch test failed: $*" >&2
    exit 1
}

if [[ ! -f "$launcher" ]]; then
    fail "launcher does not exist: $launcher"
fi

launcher_dir="$(cd -- "$(dirname -- "$launcher")" && pwd -P)"
install_prefix="$(cd -- "$launcher_dir/.." && pwd -P)"
test_root="$(mktemp -d /tmp/mako-launch-contract.XXXXXX)"
trap 'rm -rf -- "$test_root"' EXIT
test_data_home="$test_root/data"
test_config_home="$test_root/config"
mkdir -p "$test_data_home" "$test_config_home"
export XDG_CONFIG_HOME="$test_config_home"
overlay_enabled_config="$test_root/overlay-enabled.conf"
printf '%s\n' 'version=1' 'disable_steam_overlay=0' > "$overlay_enabled_config"
# The fake Gamescope names below must not resolve to a live compositor socket
# when this portable test runs alongside a real Gym session.
export XDG_RUNTIME_DIR="$test_root/runtime"
mkdir -m 700 "$XDG_RUNTIME_DIR"
expected_layer_path="$install_prefix/share/mako-render/vulkan/implicit_layer.d"
if [[ ! -d "$expected_layer_path" && -d "$test_data_home/mako-render/vulkan/implicit_layer.d" ]]; then
    expected_layer_path="$test_data_home/mako-render/vulkan/implicit_layer.d"
elif [[ ! -d "$expected_layer_path" ]]; then
    expected_layer_path="$install_prefix/share/vulkan/implicit_layer.d"
fi

default_output="$({
    env -u ENABLE_MAKO -u DISABLE_MAKO \
        -u ENABLE_VKBASALT -u DISABLE_VKBASALT -u VKBASALT_CONFIG_FILE -u VKBASALT_CONFIG_RELOAD \
        -u ENABLE_GAMESCOPE_WSI -u DISABLE_GAMESCOPE_WSI \
        -u MAKO_DISABLE_HDR_EXPOSURE -u DXVK_HDR \
        -u DISABLE_LSFG -u DISABLE_LSFGVK \
        -u MAKO_ALLOW_COMPETING_LAYERS \
        XDG_DATA_HOME="$test_data_home" \
        VK_IMPLICIT_LAYER_PATH="/caller/override" \
        VK_ADD_IMPLICIT_LAYER_PATH="/caller/additional" \
        VK_INSTANCE_LAYERS="VK_LAYER_existing:VK_LAYER_VKBASALT_post_processing" \
        MAKO_PROFILE="profile with spaces" \
        "$launcher" bash -c '
            printf "%s\n" \
                "${ENABLE_MAKO:-unset}" \
                "${DISABLE_LSFG:-unset}" \
                "${DISABLE_LSFGVK:-unset}" \
                "${DISABLE_GAMESCOPE_WSI:-unset}" \
                "${ENABLE_GAMESCOPE_WSI:-unset}" \
                "${MAKO_DISABLE_HDR_EXPOSURE:-unset}" \
                "${DXVK_HDR:-unset}" \
                "${VK_IMPLICIT_LAYER_PATH:-unset}" \
                "${VK_ADD_IMPLICIT_LAYER_PATH:-unset}" \
                "${VK_INSTANCE_LAYERS:-unset}" \
                "${ENABLE_VKBASALT:-unset}" \
                "${DISABLE_VKBASALT:-unset}" \
                "${VKBASALT_CONFIG_FILE:-unset}" \
                "${VKBASALT_CONFIG_RELOAD:-unset}" \
                "${MAKO_PROFILE:-unset}" \
                "$1" "$2"
        ' _ "argument with spaces" '$literal'
} 2>&1)" || fail "default launch failed: $default_output"

expected_default="$(printf '1\n1\n1\n1\nunset\n1\nunset\n%s\nunset\nVK_LAYER_existing\nunset\n1\nunset\nunset\nprofile with spaces\nargument with spaces\n$literal' "$expected_layer_path")"
if [[ "$default_output" != "$expected_default" ]]; then
    fail "default environment or argument forwarding changed:\n$default_output"
fi

# The switch is available on the first launch and preserves explicit overrides.
for wine_value in unset 0 1 empty; do
    wine_environment=(-u WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK)
    wine_expected=1
    if [[ "$wine_value" != unset ]]; then
        wine_expected="$wine_value"
        [[ "$wine_value" != empty ]] || wine_expected=""
        wine_environment+=("WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK=$wine_expected")
    fi
    wine_output="$(env -u DISABLE_MAKO "${wine_environment[@]}" \
        "$launcher" bash -c 'printf "%s" "${WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK-unset}"')"
    [[ "$wine_output" == "$wine_expected" ]] || fail "Wine override was not preserved: $wine_value"
done
wine_disabled="$(env -u WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK DISABLE_MAKO=1 \
    "$launcher" bash -c 'printf "%s" "${WINE_DISABLE_VK_CHILD_WINDOW_RENDERING_HACK-unset}"')"
[[ "$wine_disabled" == unset ]] || fail "disabled Renderer changed Wine presentation"

steam_overlay_dir="$test_data_home/vulkan/implicit_layer.d"
mkdir -p "$steam_overlay_dir"
touch "$steam_overlay_dir/steamoverlay_x86_64.json"
touch "$steam_overlay_dir/steamoverlay_i386.json"
desktop_overlay_output="$({
    MAKO_LAUNCH_CONFIG="$overlay_enabled_config" \
    ENABLE_VK_LAYER_VALVE_steam_overlay_1=1 \
        XDG_DATA_HOME="$test_data_home" \
        VK_LAYER_PATH="/caller/explicit" \
        VK_ADD_LAYER_PATH="/caller/additional-explicit" \
        VK_INSTANCE_LAYERS="VK_LAYER_existing:VK_LAYER_VALVE_steam_overlay_64" \
        "$launcher" bash -c '
            printf "%s\n" \
                "${ENABLE_MAKO:-unset}" \
                "${VK_INSTANCE_LAYERS:-unset}" \
                "${VK_LAYER_PATH:-unset}" \
                "${VK_ADD_LAYER_PATH:-unset}"
        '
} 2>&1)" || fail "Desktop Steam overlay preservation failed: $desktop_overlay_output"
expected_desktop_overlay="$(printf 'unset\nVK_LAYER_MAKO_render:VK_LAYER_VALVE_steam_overlay_64:VK_LAYER_VALVE_steam_overlay_32:VK_LAYER_existing\n%s:/caller/explicit\n/caller/additional-explicit' "$steam_overlay_dir")"
if [[ "$desktop_overlay_output" != "$expected_desktop_overlay" ]]; then
    fail "Desktop Steam overlay was not ordered after MAKO:\n$desktop_overlay_output"
fi

gaming_overlay_output="$({
    MAKO_LAUNCH_CONFIG="$overlay_enabled_config" \
    ENABLE_VK_LAYER_VALVE_steam_overlay_1=1 \
        GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 \
        WAYLAND_DISPLAY=gamescope-0 \
        XDG_DATA_HOME="$test_data_home" \
        "$launcher" bash -c '
            printf "%s\n" \
                "${ENABLE_MAKO:-unset}" \
                "${VK_INSTANCE_LAYERS:-unset}" \
                "${VK_LAYER_PATH:-unset}"
        '
} 2>&1)" || fail "Gaming Mode overlay boundary failed: $gaming_overlay_output"
if [[ "$gaming_overlay_output" != $'1\nunset\nunset' ]]; then
    fail "Gaming Mode unexpectedly used Desktop Steam overlay preservation:\n$gaming_overlay_output"
fi

fake_flatpak="$test_root/flatpak"
printf '%s\n' '#!/usr/bin/env bash' \
    'printf "%s\n" "${VK_INSTANCE_LAYERS:-unset}" "${VK_LAYER_PATH:-unset}"' > "$fake_flatpak"
chmod +x "$fake_flatpak"
flatpak_overlay_output="$({
    MAKO_LAUNCH_CONFIG="$overlay_enabled_config" \
    ENABLE_VK_LAYER_VALVE_steam_overlay_1=1 \
        XDG_DATA_HOME="$test_data_home" \
        "$launcher" "$fake_flatpak" run example.App
} 2>&1)" || fail "Flatpak overlay boundary failed: $flatpak_overlay_output"
if [[ "$flatpak_overlay_output" != $'unset\nunset' ]]; then
    fail "Flatpak unexpectedly used Desktop Steam overlay preservation:\n$flatpak_overlay_output"
fi
rm -f "$steam_overlay_dir/steamoverlay_x86_64.json"
rm -f "$steam_overlay_dir/steamoverlay_i386.json"

# Load synthetic hooks through the actual dynamic linker, then check symbol
# visibility in the final application rather than just printing LD_PRELOAD.
preload_fixture="$(dirname -- "${BASH_SOURCE[0]}")/test-launch-preload.cpp"
preload_compiler="${CXX:-c++}"
mkdir -p "$test_root/preload/64" "$test_root/preload/32"
"$preload_compiler" -shared -fPIC -DMAKO_TEST_OVERLAY "$preload_fixture" \
    -o "$test_root/preload/64/gameoverlayrenderer.so"
cp "$test_root/preload/64/gameoverlayrenderer.so" "$test_root/preload/32/gameoverlayrenderer.so"
"$preload_compiler" -shared -fPIC -DMAKO_TEST_RETAINED "$preload_fixture" \
    -o "$test_root/preload/retained.so"
"$preload_compiler" "$preload_fixture" -ldl -o "$test_root/preload/probe"
for separator in ':' ' ' $'\t' $'\n' $'\r' $'\v' $'\f'; do
    preload_output="$(
        GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 \
        XDG_DATA_HOME="$test_data_home" \
        LD_PRELOAD="$test_root/preload/64/gameoverlayrenderer.so${separator}$test_root/preload/retained.so${separator}$test_root/preload/32/gameoverlayrenderer.so" \
        "$launcher" "$test_root/preload/probe" 2> "$test_root/preload/stderr"
    )" || fail "isolated preload launch failed"
    [[ "$preload_output" == 'overlay=0 retained=1' ]] ||
        fail "isolated launch retained an orphaned hook or lost another preload: $preload_output"
done
preload_output="$(
    GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 \
    XDG_DATA_HOME="$test_data_home" \
    MAKO_PRESENT_DIAGNOSTICS=1 \
    LD_PRELOAD="$test_root/preload/64/gameoverlayrenderer.so" \
    "$launcher" "$test_root/preload/probe" 2> "$test_root/preload/stderr"
)" || fail "overlay-only preload launch failed"
[[ "$preload_output" == 'overlay=0 retained=0' ]] || fail "overlay-only hooks survived exec"
[[ "$(cat "$test_root/preload/stderr")" == *'operation=launch-environment'*'steam_overlay_preload_removed=1 mangohud_position=off mangohud_fps_limit=0 proton_log=0'* ]] ||
    fail "launch diagnostics did not report removal"
# Proton sends the game's output to its own log; the record names that file.
PROTON_LOG=1 SteamGameId=42 PROTON_LOG_DIR="$test_root/proton logs" \
    GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 \
    XDG_DATA_HOME="$test_data_home" \
    MAKO_PRESENT_DIAGNOSTICS=1 \
    "$launcher" "$test_root/preload/probe" > /dev/null 2> "$test_root/preload/stderr" ||
    fail "Proton log launch failed"
[[ "$(cat "$test_root/preload/stderr")" == *"proton_log=1 proton_log_file=$test_root/proton logs/steam-42.log"* ]] ||
    fail "launch diagnostics did not name the Proton log"
preload_output="$(
    GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 \
    XDG_DATA_HOME="$test_data_home" \
    LD_PRELOAD="$test_root/preload/64/gameoverlayrenderer.so:$test_root/preload/retained.so" \
    "$launcher" "$test_root/preload/probe" 2> "$test_root/preload/stderr"
)" || fail "default Steam preload removal failed"
[[ "$preload_output" == 'overlay=0 retained=1' ]] || fail "default launch retained Steam input hooks"
touch "$steam_overlay_dir/steamoverlay_x86_64.json"
preload_output="$(
    env -u GAMESCOPE_WAYLAND_DISPLAY \
    MAKO_LAUNCH_CONFIG="$overlay_enabled_config" \
    ENABLE_VK_LAYER_VALVE_steam_overlay_1=1 \
    XDG_DATA_HOME="$test_data_home" \
    LD_PRELOAD="$test_root/preload/64/gameoverlayrenderer.so:$test_root/preload/retained.so" \
    "$launcher" "$test_root/preload/probe" 2> "$test_root/preload/stderr"
)" || fail "paired Desktop overlay preload launch failed"
[[ "$preload_output" == 'overlay=1 retained=1' ]] || fail "paired Desktop overlay hooks were removed"
desktop_disabled_output="$(
    env -u GAMESCOPE_WAYLAND_DISPLAY \
    ENABLE_VK_LAYER_VALVE_steam_overlay_1=1 \
    XDG_DATA_HOME="$test_data_home" \
    VK_INSTANCE_LAYERS="VK_LAYER_existing:VK_LAYER_VALVE_steam_overlay_64:VK_LAYER_VALVE_steam_overlay_32" \
    LD_PRELOAD="$test_root/preload/64/gameoverlayrenderer.so:$test_root/preload/retained.so" \
    "$launcher" bash -c 'printf "%s\n" "${VK_INSTANCE_LAYERS:-unset}" "${DISABLE_VK_LAYER_VALVE_steam_overlay_1:-unset}"; exec "$1"' _ "$test_root/preload/probe" 2> "$test_root/preload/stderr"
)" || fail "Desktop overlay disable setting failed"
[[ "$desktop_disabled_output" == $'VK_LAYER_existing\n1\noverlay=0 retained=1' ]] || fail "Desktop overlay request bypassed the default Performance setting"
rm -f "$steam_overlay_dir/steamoverlay_x86_64.json"

allow_output="$({
    DISABLE_LSFG=1 DISABLE_LSFGVK=1 ENABLE_GAMESCOPE_WSI=1 \
        MAKO_DISABLE_HDR_EXPOSURE=0 DXVK_HDR=1 \
        XDG_DATA_HOME="$test_data_home" \
        VK_IMPLICIT_LAYER_PATH="/caller/override" \
        VK_ADD_IMPLICIT_LAYER_PATH="/caller/additional" \
        MAKO_ALLOW_COMPETING_LAYERS=1 \
        "$launcher" bash -c '
            printf "%s\n" \
                "${ENABLE_MAKO:-unset}" \
                "${DISABLE_LSFG:-unset}" \
                "${DISABLE_LSFGVK:-unset}" \
                "${DISABLE_GAMESCOPE_WSI:-unset}" \
                "${ENABLE_GAMESCOPE_WSI:-unset}" \
                "${MAKO_DISABLE_HDR_EXPOSURE:-unset}" \
                "${DXVK_HDR:-unset}" \
                "${VK_IMPLICIT_LAYER_PATH:-unset}" \
                "${VK_ADD_IMPLICIT_LAYER_PATH:-unset}" \
                "${MAKO_ALLOW_COMPETING_LAYERS:-unset}"
        '
} 2>&1)" || fail "advanced opt-out launch failed: $allow_output"

expected_allow="$(printf '1\nunset\nunset\n1\nunset\n1\nunset\n%s\nunset\nunset' "$expected_layer_path")"
if [[ "$allow_output" != "$expected_allow" ]]; then
    fail "advanced opt-out did not remove only the conflict guards:\n$allow_output"
fi

disable_output="$({
    DISABLE_MAKO=1 "$launcher" bash -c \
        'printf "%s\n" "${ENABLE_MAKO:-unset}" "${DISABLE_MAKO:-unset}"'
} 2>&1)" || fail "MAKO disable-gate forwarding failed: $disable_output"
if [[ "$disable_output" != $'1\n1' ]]; then
    fail "DISABLE_MAKO was not preserved:\n$disable_output"
fi

private_prefix="$test_root/private-prefix"
private_launcher="$private_prefix/bin/mako-launch"
private_mako_layer_dir="$private_prefix/share/mako-render/vulkan/implicit_layer.d"
private_vkbasalt_layer_dir="$private_prefix/share/mako-render/vulkan/vkbasalt.d"
private_vkbasalt_library64="$private_prefix/lib/vkbasalt/libvkbasalt.so"
private_vkbasalt_library32="$private_prefix/lib32/vkbasalt/libvkbasalt.so"
mkdir -p "$private_prefix/bin" "$private_mako_layer_dir" "$private_vkbasalt_layer_dir" \
    "$(dirname -- "$private_vkbasalt_library64")" \
    "$(dirname -- "$private_vkbasalt_library32")"
cp -- "$launcher" "$private_launcher"
chmod +x "$private_launcher"
touch "$private_mako_layer_dir/VkLayer_MAKO_render.json"
touch "$private_mako_layer_dir/VkLayer_MAKO_render.x86.json"
touch "$private_vkbasalt_layer_dir/vkBasalt.json"
touch "$private_vkbasalt_layer_dir/vkBasalt.x86.json"
touch "$private_vkbasalt_library64"
touch "$private_vkbasalt_library32"
vkbasalt_config="$test_root/vkBasalt.conf"
printf '%s\n' 'effects = cas' > "$vkbasalt_config"
touch "$steam_overlay_dir/steamoverlay_x86_64.json"
touch "$steam_overlay_dir/steamoverlay_i386.json"

vkbasalt_output="$({
    MAKO_LAUNCH_CONFIG="$overlay_enabled_config" \
    ENABLE_VK_LAYER_VALVE_steam_overlay_1=1 \
        ENABLE_VKBASALT=1 \
        DISABLE_VKBASALT=1 \
        VKBASALT_CONFIG_FILE="$vkbasalt_config" \
        VK_INSTANCE_LAYERS="VK_LAYER_existing:VK_LAYER_VKBASALT_post_processing:VK_LAYER_MAKO_render" \
        VK_IMPLICIT_LAYER_PATH="/caller/override" \
        VK_ADD_IMPLICIT_LAYER_PATH="/caller/additional" \
        XDG_DATA_HOME="$test_data_home" \
        "$private_launcher" bash -c '
            printf "%s\n" \
                "${ENABLE_MAKO:-unset}" \
                "${ENABLE_VKBASALT:-unset}" \
                "${DISABLE_VKBASALT:-unset}" \
                "${VKBASALT_CONFIG_FILE:-unset}" \
                "${VKBASALT_CONFIG_RELOAD:-unset}" \
                "${VK_INSTANCE_LAYERS:-unset}" \
                "${VK_IMPLICIT_LAYER_PATH:-unset}" \
                "${VK_ADD_IMPLICIT_LAYER_PATH:-unset}"
        '
} 2>&1)" || fail "private vkBasalt launch failed: $vkbasalt_output"
expected_vkbasalt="$(printf 'unset\nunset\nunset\n%s\n1\nVK_LAYER_MAKO_render:VK_LAYER_VKBASALT_post_processing:VK_LAYER_VALVE_steam_overlay_64:VK_LAYER_VALVE_steam_overlay_32:VK_LAYER_existing\n%s:%s\nunset' \
    "$vkbasalt_config" "$private_mako_layer_dir" "$private_vkbasalt_layer_dir")"
if [[ "$vkbasalt_output" != "$expected_vkbasalt" ]]; then
    fail "private vkBasalt order or isolation changed:\n$vkbasalt_output"
fi
rm -f "$steam_overlay_dir/steamoverlay_x86_64.json"
rm -f "$steam_overlay_dir/steamoverlay_i386.json"

rm -f -- "$private_vkbasalt_library32"
missing_vkbasalt_output="$({
    ENABLE_VKBASALT=1 \
        VKBASALT_CONFIG_FILE="$vkbasalt_config" \
        XDG_DATA_HOME="$test_data_home" \
        "$private_launcher" bash -c '
            printf "MAKO=%s VKBASALT=%s CONFIG=%s INSTANCE=%s\n" \
                "${ENABLE_MAKO:-unset}" \
                "${DISABLE_VKBASALT:-unset}" \
                "${VKBASALT_CONFIG_FILE:-unset}" \
                "${VK_INSTANCE_LAYERS:-unset}"
        '
} 2>&1)" || fail "missing private vkBasalt did not continue with MAKO"
if [[ "$missing_vkbasalt_output" != *"private 64-bit/32-bit vkBasalt payload is unavailable"* ||
        "$missing_vkbasalt_output" != *"MAKO=1 VKBASALT=1 CONFIG=unset INSTANCE=unset"* ]]; then
    fail "missing private vkBasalt did not fail closed:\n$missing_vkbasalt_output"
fi

touch "$private_vkbasalt_library32"
unreadable_vkbasalt_output="$({
    ENABLE_VKBASALT=1 \
        VKBASALT_CONFIG_FILE="$test_root/missing-vkBasalt.conf" \
        XDG_DATA_HOME="$test_data_home" \
        "$private_launcher" bash -c '
            printf "MAKO=%s VKBASALT=%s CONFIG=%s INSTANCE=%s\n" \
                "${ENABLE_MAKO:-unset}" \
                "${DISABLE_VKBASALT:-unset}" \
                "${VKBASALT_CONFIG_FILE:-unset}" \
                "${VK_INSTANCE_LAYERS:-unset}"
        '
} 2>&1)" || fail "unreadable vkBasalt config did not continue with MAKO"
if [[ "$unreadable_vkbasalt_output" != *"vkBasalt config is not readable"* ||
        "$unreadable_vkbasalt_output" != *"MAKO=1 VKBASALT=1 CONFIG=unset INSTANCE=unset"* ]]; then
    fail "unreadable vkBasalt config did not fail closed:\n$unreadable_vkbasalt_output"
fi

launch_config="$test_config_home/mako-render/launcher.conf"
mkdir -p "$(dirname -- "$launch_config")"
printf '%s\n' \
    'version=1' \
    'enable_zink=1' \
    'force_alsa_audio=1' > "$launch_config"
compatibility_output="$({
    WINEDLLOVERRIDES='d3d11=n' RADV_DEBUG='nohiz' \
        MAKO_LAUNCH_CONFIG="$launch_config" \
        "$launcher" bash -c '
            printf "%s\n" \
                "${__GLX_VENDOR_LIBRARY_NAME:-unset}" \
                "${MESA_LOADER_DRIVER_OVERRIDE:-unset}" \
                "${GALLIUM_DRIVER:-unset}" \
                "${RADV_DEBUG:-unset}" \
                "${MAKO_GAMESCOPE_COMPOSITE_FORCE:-unset}" \
                "${SDL_AUDIODRIVER:-unset}" \
                "${WINEDLLOVERRIDES:-unset}" \
                "${MAKO_LAUNCH_CONFIG:-unset}"
        '
} 2>&1)" || fail "standalone compatibility launch failed: $compatibility_output"
expected_compatibility=$'mesa\nzink\nzink\nnohiz,nodisplaydcc\n1\nalsa\nd3d11=n;winepulse.drv=d;winealsa.drv=b\nunset'
if [[ "$compatibility_output" != "$expected_compatibility" ]]; then
    fail "standalone compatibility settings were not applied safely:\n$compatibility_output"
fi
repeated_zink_output="$(RADV_DEBUG='nodisplaydcc' MAKO_LAUNCH_CONFIG="$launch_config" \
    "$launcher" bash -c 'printf "%s" "${RADV_DEBUG:-unset}"')"
[[ "$repeated_zink_output" == "nodisplaydcc" ]] ||
    fail "Zink repeated the RADV display-compression switch: $repeated_zink_output"
scanout_config="$test_config_home/mako-render/launcher-scanout.conf"
printf '%s\n' \
    'version=1' \
    'enable_zink=1' \
    'zink_gamescope_composition=0' > "$scanout_config"
scanout_output="$(MAKO_GAMESCOPE_COMPOSITE_FORCE=1 MAKO_LAUNCH_CONFIG="$scanout_config" \
    "$launcher" bash -c 'printf "%s %s" "${GALLIUM_DRIVER:-unset}" "${MAKO_GAMESCOPE_COMPOSITE_FORCE:-unset}"')"
[[ "$scanout_output" == "zink unset" ]] ||
    fail "Zink direct scanout did not drop the composition request: $scanout_output"

# Anti-Lag follows the profile the Renderer's matcher predicts for the command.
anti_lag_bin="$test_root/anti-lag-bin"
mkdir -p "$anti_lag_bin"
cp -- "$launcher" "$anti_lag_bin/mako-launch"
cat > "$anti_lag_bin/mako-cli" <<'STUB'
#!/usr/bin/env bash
[[ $1 == launch-profile && $2 == -- ]] || exit 2
shift 2
printf '%s\n' "$@" > "${MAKO_TEST_ANTI_LAG_COMMAND:?}"
[[ -z "${MAKO_TEST_ANTI_LAG_FAIL:-}" ]] || { echo anti_lag=1; exit 1; }
case "$*" in
    *CoolGame.exe*) printf '%s\n' anti_lag=1 ;;
    *) printf '%s\n' anti_lag=0 ;;
esac
STUB
chmod +x "$anti_lag_bin/mako-cli"
export MAKO_TEST_ANTI_LAG_COMMAND="$test_root/anti-lag-command"
anti_lag_options='dxgi.maxFrameLatency = 1; d3d9.maxFrameLatency = 1; dxvk.latencySleep = True; dxvk.disableNvLowLatency2 = True; dxvk.enableNvLowLatency2 = False'
anti_lag_report='printf "%s|%s|%s" "${DXVK_CONFIG:-unset}" "${VKD3D_SWAPCHAIN_LATENCY_FRAMES:-unset}" "${MAKO_ANTI_LAG:-unset}"'
anti_lag_output="$(env -u DXVK_CONFIG -u VKD3D_SWAPCHAIN_LATENCY_FRAMES -u MAKO_ANTI_LAG \
    "$anti_lag_bin/mako-launch" bash -c "$anti_lag_report" /games/CoolGame.exe -dx11)"
[[ "$anti_lag_output" == "$anti_lag_options|1|1" ]] ||
    fail "Anti-Lag did not export its DXVK and VKD3D-Proton settings: $anti_lag_output"
[[ "$(cat "$MAKO_TEST_ANTI_LAG_COMMAND")" == "bash"$'\n'"-c"$'\n'"$anti_lag_report"$'\n'"/games/CoolGame.exe"$'\n'"-dx11" ]] ||
    fail "Anti-Lag did not resolve the exact launch command"
caller_anti_lag_output="$(DXVK_CONFIG='dxgi.maxFrameLatency = 2' VKD3D_SWAPCHAIN_LATENCY_FRAMES=2 \
    "$anti_lag_bin/mako-launch" bash -c "$anti_lag_report" /games/CoolGame.exe)"
[[ "$caller_anti_lag_output" == "$anti_lag_options; dxgi.maxFrameLatency = 2|2|1" ]] ||
    fail "Anti-Lag overrode caller latency settings: $caller_anti_lag_output"
for anti_lag_off_output in \
        "$(env -u DXVK_CONFIG -u VKD3D_SWAPCHAIN_LATENCY_FRAMES -u MAKO_ANTI_LAG \
            "$anti_lag_bin/mako-launch" bash -c "$anti_lag_report" /games/OtherGame.exe)" \
        "$(env -u DXVK_CONFIG -u VKD3D_SWAPCHAIN_LATENCY_FRAMES -u MAKO_ANTI_LAG \
            MAKO_TEST_ANTI_LAG_FAIL=1 \
            "$anti_lag_bin/mako-launch" bash -c "$anti_lag_report" /games/CoolGame.exe)" \
        "$(env -u DXVK_CONFIG -u VKD3D_SWAPCHAIN_LATENCY_FRAMES -u MAKO_ANTI_LAG \
            "$launcher" bash -c "$anti_lag_report" /games/CoolGame.exe)"; do
    [[ "$anti_lag_off_output" == "unset|unset|unset" ]] ||
        fail "an unmatched, failed or missing profile lookup changed the game environment: $anti_lag_off_output"
done
unset MAKO_TEST_ANTI_LAG_COMMAND

for disable_hdr in 0 1; do
    printf '%s\n' 'version=1' "disable_hdr_exposure=$disable_hdr" > "$launch_config"
    hdr_output="$(MAKO_LAUNCH_CONFIG="$launch_config" DXVK_HDR=1 "$launcher" bash -c \
        'printf "%s %s %s" "$MAKO_DISABLE_HDR_EXPOSURE" "${DXVK_HDR:-unset}" "$DISABLE_GAMESCOPE_WSI"')"
    expected_hdr="$disable_hdr unset 1"
    [[ "$disable_hdr" == 0 ]] && expected_hdr="0 1 1"
    [[ "$hdr_output" == "$expected_hdr" ]] || fail "HDR toggle changed WSI ownership: $hdr_output"
done

printf '%s\n' 'version=1' 'unknown_setting=1' > "$launch_config"
invalid_config_output="$({
    MAKO_LAUNCH_CONFIG="$launch_config" \
        "$launcher" bash -c \
        'printf "ZINK=%s ALSA=%s\n" "${GALLIUM_DRIVER:-unset}" "${SDL_AUDIODRIVER:-unset}"'
} 2>&1)" || fail "invalid launcher configuration did not fail closed"
if [[ "$invalid_config_output" != *"ignoring invalid launcher configuration"* ||
        "$invalid_config_output" != *"ZINK=unset ALSA=unset"* ]]; then
    fail "invalid launcher configuration was not rejected safely:\n$invalid_config_output"
fi
rm -f -- "$launch_config"

set +e
no_command_output="$({ "$launcher"; } 2>&1)"
no_command_status=$?
invalid_flag_output="$({ MAKO_ALLOW_COMPETING_LAYERS=yes "$launcher" true; } 2>&1)"
invalid_flag_status=$?
invalid_vkbasalt_output="$({ ENABLE_VKBASALT=yes "$launcher" true; } 2>&1)"
invalid_vkbasalt_status=$?
"$launcher" bash -c 'exit 23'
forwarded_status=$?
set -e

if [[ $no_command_status -ne 2 || "$no_command_output" != *"requires a command"* ]]; then
    fail "missing-command validation changed"
fi
if [[ $invalid_flag_status -ne 2 || "$invalid_flag_output" != *"must be 0 or 1"* ]]; then
    fail "invalid escape-hatch validation changed"
fi
if [[ $invalid_vkbasalt_status -ne 2 || "$invalid_vkbasalt_output" != *"ENABLE_VKBASALT must be 0 or 1"* ]]; then
    fail "invalid vkBasalt activation was not rejected"
fi
if [[ $forwarded_status -ne 23 ]]; then
    fail "child exit status was not forwarded: $forwarded_status"
fi

help_output="$("$launcher" --help)" || fail "--help failed"
if [[ "$help_output" != *"Usage: mako-launch"* ]]; then
    fail "--help output is incomplete"
fi

echo "mako-launch contract: PASS"

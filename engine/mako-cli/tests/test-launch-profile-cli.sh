#!/usr/bin/env bash
# Contract for the launch-profile command that mako-launch and MAKO Decky's
# wrapper run before the game starts.
set -euo pipefail

cli=${1:?mako-cli path is required}
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT

fail() {
    printf 'mako-cli launch-profile contract failed: %s\n' "$*" >&2
    exit 1
}

cat > "$work/conf.toml" <<'TOML'
version = 2

[[profile]]
name = "mako"

[[profile]]
name = "cool-game"
active_in = "CoolGame.exe"
anti_lag = true

[[profile]]
name = "other-game"
active_in = "OtherGame.exe"
anti_lag = false
TOML

expect_output() {
    local expected=$1
    shift
    local output
    output=$(env -u MAKO_PROFILE -u MAKO_PROFILE_FALLBACK -u MAKO_ENV \
        -u MAKO_FOLLOW_CURRENT_PROFILE "$@") || fail "command failed: $*"
    [[ $output == "$expected" ]] || fail "expected '$expected' from $*, got '$output'"
}

expect_output anti_lag=1 "$cli" launch-profile --config "$work/conf.toml" -- \
    /steam/proton waitforexitandrun "/games/Cool Game/CoolGame.exe" -dx11
expect_output anti_lag=1 "$cli" launch-profile -c "$work/conf.toml" \
    /steam/proton waitforexitandrun "/games/Cool Game/CoolGame.exe" --config other
expect_output anti_lag=0 "$cli" launch-profile --config "$work/conf.toml" -- \
    /steam/proton waitforexitandrun /games/OtherGame.exe
expect_output anti_lag=0 "$cli" launch-profile --config "$work/conf.toml" -- \
    /games/Unknown.exe
expect_output anti_lag=1 MAKO_PROFILE=cool-game "$cli" launch-profile \
    --config "$work/conf.toml" -- /games/Unknown.exe
expect_output anti_lag=1 MAKO_PROFILE_FALLBACK=cool-game "$cli" launch-profile \
    --config "$work/conf.toml" -- /games/Unknown.exe
expect_output anti_lag=0 MAKO_PROFILE_FALLBACK=cool-game "$cli" launch-profile \
    --config "$work/conf.toml" -- /games/OtherGame.exe
expect_output anti_lag=0 MAKO_ENV=1 MAKO_PROFILE=cool-game "$cli" launch-profile \
    --config "$work/conf.toml" -- /games/CoolGame.exe
expect_output anti_lag=0 "$cli" launch-profile --config "$work/missing.toml" -- \
    /games/CoolGame.exe

printf 'version = 2\n[[profile]]\nname = "bad"\nanti_lag = "yes"\n' > "$work/invalid.toml"
set +e
output=$("$cli" launch-profile --config "$work/invalid.toml" -- /games/CoolGame.exe 2>/dev/null)
status=$?
set -e
[[ $status -eq 1 && -z $output ]] || fail "an invalid configuration must print nothing and fail"

set +e
"$cli" launch-profile --config "$work/conf.toml" >/dev/null 2>&1
status=$?
set -e
[[ $status -ne 0 ]] || fail "a missing launch command must be rejected"

#!/usr/bin/env bash
# Run inside a scratch sandbox without input devices and with the data tree read-only.
set -euo pipefail
exe=$(realpath "${1:?expected path to gta_sa}")
game=$(realpath "${2:?expected path to a PC data directory}")
work=$(mktemp -d)
export HOME="$work" GTASA_USER_DIR="$work/user" SDL_VIDEODRIVER=offscreen
export XDG_DATA_HOME="$work/data" XDG_CONFIG_HOME="$work/config" XDG_CACHE_HOME="$work/cache"
"$exe" --data "$game" --librw-check >"$work/ok.log" 2>&1 || { tail -40 "$work/ok.log"; exit 1; }
grep -F 'librw: Im2D ' "$work/ok.log"
grep -F 'textured materials=11/11' "$work/ok.log"
grep -F 'librw: Clump ' "$work/ok.log"
grep -F 'librw: renderer check ok' "$work/ok.log"

fixture="$work/fixture"
mkdir -p "$fixture/models/txd" "$fixture/data"
touch "$fixture/data/gta.dat"
printf VER2 >"$fixture/models/gta3.img"
expect_error() {
    local status=0
    "$exe" --data "$fixture" --librw-check >"$work/$1.log" 2>&1 || status=$?
    test "$status" = 1
    grep -F "$2" "$work/$1.log"
}
expect_error missing 'librw: cannot open'
splash=$(find "$game" -ipath '*/models/txd/loadscs.txd' -print -quit)
ln -s "${splash:?missing splash dictionary}" "$fixture/models/txd/loadscs.txd"
expect_error truncated 'librw: missing or invalid DFF/TXD pair'

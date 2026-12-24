#!/usr/bin/env bash
set -euo pipefail
umask 077
cd -- "$(dirname -- "$0")"
here=$PWD
# A registry-on build draws with Vulkan only: use vk-full. The other modes are for registry-off builds.
mode=${1:-vk-full}
export GTASA_LIBRW_UI=0 GTASA_LIBRW_VK=0 GTASA_LIBRW_WORLD=0 GTASA_RENDERER=gles2
export GTASA_LIBRW_GRAPHICS=0 GTASA_LIBRW_SCENE=0 GTASA_LIBRW_RIG=0
case "$mode" in
    original) ;;
    deck) export GTASA_LIBRW_UI=1 ;;
    vk-original) export GTASA_RENDERER=vulkan ;;
    vk) export GTASA_LIBRW_UI=1 GTASA_LIBRW_VK=1 GTASA_LIBRW_WORLD=1 GTASA_RENDERER=vulkan ;;
    vk-full)
        export GTASA_LIBRW_UI=1 GTASA_LIBRW_VK=1 GTASA_LIBRW_WORLD=1 GTASA_RENDERER=vulkan
        export GTASA_LIBRW_GRAPHICS=1 GTASA_LIBRW_SCENE=1 GTASA_LIBRW_RIG=1
        export GTASA_LIBRW_OBJECTS=${GTASA_LIBRW_OBJECTS:-1} GTASA_LIBRW_WORKER=${GTASA_LIBRW_WORKER:-1} ;;
    vk-im2d) export GTASA_LIBRW_UI=1 GTASA_LIBRW_VK=1 GTASA_RENDERER=vulkan ;;
    *) echo 'Usage: ./run.sh [original|deck|vk-original|vk-im2d|vk|vk-full]' >&2; exit 2 ;;
esac
if [[ ! -x gta_sa || ! -r game/models/gta3.img || ! -r game/data/gta.dat ]]; then
    echo 'Expected gta_sa and game/ beside run.sh.' >&2
    exit 1
fi
unset GTASA_PORT_PLAY GTASA_PORT_RENDER_CHECK GTASA_PORT_TEST_PAD GTASA_PORT_CRASH_TEST
export GTASA_USER_DIR="$here/profiles/$mode"
export GTASA_PORT_SELECT=skip GTASA_PORT_WINDOWED=1 GTASA_PORT_TRACE=1
mkdir -p profiles logs
# Seed a new portable profile only. Never replace a player's settings or bypass legacy import.
if [[ ! -d $GTASA_USER_DIR ]]; then
    mkdir -- "$GTASA_USER_DIR"
    if [[ $mode != original ]]; then
        printf '[Display]\nHudWidescreen=1\n[Controls]\nControlMethod=1\n' > "$GTASA_USER_DIR/sa.ini"
    fi
fi
log=$(mktemp "$here/logs/$mode-XXXXXX.log")
printf 'Mode: %s (%s)\nProfile: %s\nLog: %s\n' "$mode" "$GTASA_RENDERER" "$GTASA_USER_DIR" "$log"
exec "$here/gta_sa" --data "$here/game" >>"$log" 2>&1

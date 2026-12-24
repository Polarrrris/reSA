#!/usr/bin/env bash
# Compare fixed swaps under Xvfb. The first menu and loading frames should
# be identical when only Im2D changes. No real home, input devices or saves.
set -euo pipefail
[[ ! -e /dev/input && ! -e /run/udev && -n ${DISPLAY:-} ]] || exit 2
exe=$(realpath "$1")
data=$(realpath "$2")
work=$(mktemp -d)
export HOME="$work" XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export GTASA_USER_DIR="$work/user" GTASA_PORT_TEST_PAD="$work/pad" GTASA_PORT_TRACE=1
export GTASA_RENDERER=vulkan GTASA_LIBRW_UI=1 GTASA_LIBRW_VK=1
export GTASA_PORT_SCREENSHOT="5,35,90,160,240:$work/frame%d.ppm"
mkdir "$GTASA_USER_DIR"
printf '[Display]\nHudWidescreen=1\n[Controls]\nControlMethod=1\n' > "$GTASA_USER_DIR/sa.ini"
touch "$work/pad"
"$exe" --data "$data" > "$work/game.log" 2>&1 &
pid=$!
trap 'tail -35 "$work/game.log" >&2' ERR
for _ in {1..400}; do
    grep -q 'frame 240.*written to' "$work/game.log" && break
    kill -0 "$pid"
    sleep .1
done
kill -TERM "$pid"
wait "$pid"
grep -E '^(game state|rwvk:|renderer: frame .* written to)' "$work/game.log"
cd "$work"
python - <<'PY'
import hashlib
from pathlib import Path
for frame in (5, 35, 90, 160, 240):
    name = 'frame%d.ppm' % frame
    header, size, depth, pixels = Path(name).read_bytes().split(b'\n', 3)
    w, h = map(int, size.split())
    assert header == b'P6' and depth == b'255' and len(pixels) == w*h*3
    print(name, w, h, len(set(pixels)), hashlib.sha256(pixels).hexdigest())
PY

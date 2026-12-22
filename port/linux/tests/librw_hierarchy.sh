#!/usr/bin/env bash
# Run in vk-isolated. Exercise multi-atomic streaming with the stock street
# tree near the opening locations, rather than depending on the camera path.
set -euo pipefail
[[ ! -e /dev/input && ! -e /run/udev && $HOME == /tmp/test ]] || exit 2
work=$(mktemp -d)
python - "$2" "$work/game" <<'PY'
from pathlib import Path
import sys

# Build an overlay of symlinks with just one private IPL file. Append at the
# end of the instance list so that the original LOD indices do not move.
src, dst = map(Path, sys.argv[1:])
src = src.resolve()
for part in ('data', 'maps', 'LA', 'LAe2.ipl'):
    dst.mkdir()
    for item in src.iterdir():
        if item.name != part:
            (dst / item.name).symlink_to(item)
    src, dst = src / part, dst / part
lines = src.read_bytes().splitlines(keepends=True)
stop = next(i for i, line in enumerate(lines) if line.strip() == b'end')
if not any(line.strip() == b'inst' for line in lines[:stop]):
    raise ValueError('Expected LAe2 instance section')
points = [(2490, -1665, 13), (2230, -1150, 25), (1680, -2325, 13)]
lines[stop:stop] = [f'792, aw_streettree1, 0, {x}, {y}, {z}, 0, 0, 0, 1, -1\r\n'.encode() for x, y, z in points]
with dst.open('xb') as output:
    output.writelines(lines)
PY
bash "$(dirname "$0")/librw_vk.sh" "$1" "$work/game" 1 1 | tee "$work/check.log"
grep -q '^librw-scene: imported hierarchy' "$work/check.log"
grep -q '^librw-scene: imported multi-atomic' "$work/check.log"

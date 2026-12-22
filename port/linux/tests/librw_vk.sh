#!/usr/bin/env bash
# Run only in the VM sandbox (private /tmp, hidden input devices, Xvfb).
set -euo pipefail
exe=$(realpath "${1:?expected gta_sa}")
data=$(realpath "${2:?expected game directory}")
mode=${3:?expected 0 or 1}
scene=${4:-0}
rig=${5:-0}
probe=${6:-normal}
case "$probe" in
    normal) ;;
    handoff) [[ $mode == 1 && ${GTASA_LIBRW_GRAPHICS:-0} == 1 && ${GTASA_LIBRW_WORKER:-1} == 1 && -z ${GTASA_PORT_RATE+x} ]] || exit 2 ;;
    *) echo 'Expected normal or handoff probe' >&2; exit 2 ;;
esac
[[ $rig =~ ^[01]$ && ( $rig == 0 || $scene == 1 ) ]] || exit 2
[[ ! -e /dev/input && ! -e /run/udev && $mode =~ ^[01]$ && $scene =~ ^[01]$ && $scene -le $mode ]] || exit 2
work=$(mktemp -d)
export HOME="$work" XDG_CONFIG_HOME="$work/config" XDG_DATA_HOME="$work/data" XDG_CACHE_HOME="$work/cache"
export GTASA_USER_DIR="$work/user" GTASA_PORT_TEST_PAD="$work/input" GTASA_PORT_TEST_PAD_FAMILY=xbox360
export GTASA_PORT_PLAY=1 GTASA_PORT_TRACE=1 GTASA_RENDERER=vulkan GTASA_LIBRW_VK=$mode GTASA_LIBRW_UI=$mode GTASA_LIBRW_WORLD=$mode GTASA_LIBRW_SCENE=$scene GTASA_LIBRW_RIG=$rig
mkdir "$GTASA_USER_DIR"
smooth=${GTASA_TEST_SMOOTH:-1}
[[ $smooth =~ ^[01]$ ]] || exit 2
printf '[Display]\nHudAspect=1\nSmoothGradients=%s\n[Controls]\nControlMethod=1\n' "$smooth" > "$GTASA_USER_DIR/sa.ini"
touch "$work/input"
if [[ $scene == 1 ]]; then
    export GTASA_PORT_TEST_LIFECYCLE=1 GTASA_LIBRW_OBJECTS=${GTASA_LIBRW_OBJECTS:-1}
    [[ $GTASA_LIBRW_OBJECTS =~ ^[01]$ ]] || exit 2
fi
if [[ $mode == 1 && ${GTASA_LIBRW_GRAPHICS:-0} == 1 ]]; then
    export GTASA_LIBRW_WORKER=${GTASA_LIBRW_WORKER:-1}
    [[ $GTASA_LIBRW_WORKER =~ ^[01]$ ]] || exit 2
fi
log="$work/game.log"
"$exe" --data "$data" >"$log" 2>&1 &
pid=$!
# The sandbox disappears on exit. Preserve the faulting thread, not just the
# last sleeping worker threads from the end of a crash report.
report_failure() {
    local report
    for report in "$GTASA_USER_DIR"/crash-*.txt; do
        [[ ! -f $report ]] || head -160 "$report" >&2
    done
    tail -50 "$log" >&2
}
trap report_failure ERR
for _ in {1..500}; do
    grep -q '^game state 9$' "$log" && break
    kill -0 "$pid"
    sleep .1
done
grep -q '^game state 9$' "$log"
for event in 'axis 0 25000' 'axis 0 0' 'key Q 1' 'key Q 0' 'button 9 1' 'button 9 0'; do
    echo "$event" >> "$work/input"
    sleep .25
done
# Let the opening transition advance until world geometry reaches the queue.
for _ in {1..12}; do
    sleep .8
    echo 'key Return 1' >> "$work/input"
    sleep .2
    echo 'key Return 0' >> "$work/input"
done
sleep 5
echo "screenshot $work/frame.ppm" >> "$work/input"
for _ in {1..50}; do
    grep -Eq '(back buffer|window) written to' "$log" && break
    sleep .1
done
kill -TERM "$pid"
wait "$pid"
grep -E 'renderer: (frame .* written to|back buffer |smooth gradients (off:|on:)|antialiasing: FXAA)' "$log"
if [[ -n ${GTASA_PORT_SCREENSHOT_WINDOW+x} ]]; then
    grep -q 'window written to' "$log"
else
    grep -q 'back buffer written to' "$log"
fi
grep -Fx 'ControlMethod=1' "$GTASA_USER_DIR/sa.ini"
grep -Fx 'HudAspect=1' "$GTASA_USER_DIR/sa.ini"
grep -F 'pad glyphs: prompts for the pad' "$log"
grep -F 'pad glyphs: prompts for the keyboard and mouse' "$log"
grep -F 'Shutdown pool done' "$log"
grep -E '^renderer: Vulkan [0-9]+\.' "$log"
if grep -E 'fallback|pass can.t be made|doesn.t build|crash:|buffer overflow|VK_ERROR_|rwvk: (invalid|rejected)|librw-world: invalid|librw-scene: invalid' "$log"; then exit 1; fi
if [[ $scene == 1 ]]; then
    grep -Fx 'librw-runtime: 128 live plugin clones passed' "$log"
    if [[ ${GTASA_TEST_RECORDS:-0} == 1 ]]; then
        grep -Fx 'librw-runtime: car materials, geometry plugin replacement and texture references passed' "$log"
    fi
    grep -Fx 'librw-scene: CPU clump graph assembled' "$log"
    grep -E '^librw-scene: ' "$log"
    grep -q '^librw-scene: loaded 64 model clumps' "$log"
    if [[ $rig == 1 ]]; then
        grep -q '^librw-scene: skin ' "$log"
        grep -q '^librw-scene: HAnim ' "$log"
        grep -q '^librw-scene: vehicle ' "$log"
        grep -q '^librw-scene: NodeName ' "$log"
        grep -q '^librw-scene: PipelineID ' "$log"
    elif grep -E '^librw-scene: (skin|HAnim|vehicle) ' "$log"; then
        exit 1
    fi
elif grep -F 'librw-scene:' "$log"; then
    exit 1
fi
if [[ $scene == 1 && ${GTASA_LIBRW_OBJECTS:-0} == 1 ]]; then
    # Pages returned at close are not evidence of object destruction.
    grep -E '^librw-pools: pages=([1-9][0-9]*) released=\1 allocated=([1-9][0-9]*) freed=\2 discarded=0$' "$log"
    [[ $(grep -c '^librw-pools:' "$log") == 1 ]]
    if grep '^librw-pool-end:' "$log"; then exit 1; fi
    # Counts alone can hide leaked references if the store reclaimed them at close.
    awk '
        /^librw-objects:/ {
            print
            split($3, a, "="); split($4, f, "=")
            if (NF != 5 || a[1] != "allocated" || f[1] != "freed" || a[2] < 1 || a[2] != f[2] || $5 != "pending=0") exit 1
            if (++seen[$2] != 1) exit 1
            if ($2 ~ /^(clump|atomic|geometry|morph|material|frame)$/) order = order " " $2
        }
        END {
            if (order != " clump atomic geometry morph material frame") exit 1
            if (length(seen) != 13 || !seen["image"] || !seen["world"] || !seen["camera"] || !seen["light"] ||
                !seen["texture"] || !seen["dictionary"] || !seen["raster"]) exit 1
        }
    ' "$log"
elif grep -F 'librw-objects:' "$log"; then
    exit 1
fi
if [[ $mode == 1 ]]; then
    for mark in 'librw Im2D draw (non-indexed)' 'librw Im2D draw (indexed)' 'librw Vulkan pipeline'; do
        grep -F "$mark" "$log"
    done
    grep -F 'librw-ui: hud.txd' "$log"
    grep -E '^librw-world: streamed .*\(single,' "$log"
    grep -E '^librw-world: streamed .*\(mip chain,' "$log"
elif grep -E '^(rwvk:|librw-ui:|librw-world:)' "$log"; then
    exit 1
fi
if [[ ${GTASA_TEST_CLIP:-0} == 1 ]]; then
    [[ $(grep -Fxc 'probe: clipped camera and raster clears passed' "$log") == 1 ]]
    grep -E '^probe: (camera|reset|raster) pixels=' "$log"
fi
if [[ $mode == 1 && ${GTASA_LIBRW_GRAPHICS:-0} == 1 ]]; then
    [[ $(grep -Fxc 'rwvk: device and instance released' "$log") == 1 ]]
    if [[ ${GTASA_LIBRW_WORKER:-0} == 1 && -z ${GTASA_PORT_RATE+x} ]]; then
        [[ $(grep -Ec '^rwvk: worker joined batches=[1-9][0-9]* finishes=[1-9][0-9]* flushes=[1-9][0-9]*$' "$log") == 1 ]]
        grep '^rwvk: worker joined ' "$log"
        [[ $(grep -c '^rwvk: worker host bytes=' "$log") == 1 ]]
        grep -Fx 'rwvk: worker host bytes=0' "$log"
    elif grep -E '^rwvk: worker (joined |host bytes=)' "$log"; then
        exit 1
    fi
    grep -Fx 'rwvk: failed builds=0' "$log"
    python - "$log" "${GTASA_PORT_VULKAN_STAGING:-auto}" "$probe" <<'STATS'
from pathlib import Path
import sys
log = Path(sys.argv[1]).read_text(errors='replace').splitlines()
# Stream counters exclude synchronous calls after the worker joins. Only the
# dedicated renderer-reopen probe has this known, exact off-stream workload.
handoff = sys.argv[3] == 'handoff'
if handoff:
    for marker in ('probe: typed samplers and shared depth passed',
                   'probe: synchronous sampler handoff, release and 32 reopens passed'):
        if log.count(marker) != 1:
            raise SystemExit('Missing or repeated handoff marker: ' + marker)
    # One retained texture and two shared-depth targets, then 32 fresh textures.
    synchronous = {'program': (0, 0), 'texture': (32, 33), 'target': (0, 2)}
lines = [s for s in log if s.startswith('rwvk: world released ')]
gpu = [s for s in log if s.startswith('rwvk: gpu released ')]
streams = [s for s in log if s.startswith('rwvk: stream released ')]
dispatch = [s for s in log if s.startswith('rwvk: dispatch released ')]
if len(dispatch) != 1:
    raise SystemExit('Expected exactly one dispatch release')
print(dispatch[0])
d = {k: int(v) for k, v in (field.split('=') for field in dispatch[0].split()[3:])}
meshes = [s for s in log if s.startswith('rwvk: meshes released ')]
if len(meshes) != 1:
    raise SystemExit('Expected exactly one mesh release')
print(meshes[0])
m = {k: int(v) for k, v in (field.split('=') for field in meshes[0].split()[3:])}
resources = [s for s in log if s.startswith('rwvk: resources released ')]
if len(resources) != 1:
    raise SystemExit('Expected exactly one resource release')
print(resources[0])
r = {k: int(v) for k, v in (field.split('=') for field in resources[0].split()[3:])}
lifetime = [s for s in log if s.startswith('rwvk: lifetime ')]
if len(lifetime) != 3:
    raise SystemExit('Missing stream ownership summary')
for line, (kind, created, deleted) in zip(lifetime, [('program', 'builds', 'shaderReleases'),
                                                  ('texture', 'textureCreates', 'textureReleases'),
                                                  ('target', 'targetCreates', 'targetReleases')]):
    print(line)
    values = {k: int(v) for k, v in (field.split('=') for field in line.split()[3:])}
    if handoff and (values['adopted'] - r[created], values['released'] - r[deleted]) != synchronous[kind]:
        raise SystemExit('Unexpected synchronous lifetime delta: ' + kind)
    if (line.split()[2] != kind or values['adopted'] < r[created] or values['released'] < r[deleted] or
            values['adopted'] != values['released'] + values['retired'] or values['pending'] or
            (kind in ('texture', 'target') and values['retired'])):
        raise SystemExit('Unexpected wrapper lifetime: ' + kind)
emulator = [d[k] for k in ('layouts', 'draws', 'indexed', 'shaders', 'bindings', 'releases', 'vertexUploads', 'indexUploads')]
emulator.append(r['builds'])
own = m['draws'] > 0
# A build draws either through the old emulator or without any of it.
if not all(m.values() if own else emulator) or any(emulator if own else m.values()) or m['geometries'] < m['releases']:
    raise SystemExit('Missing draws, or draws through both paths')
ops = [d[k] for k in ('textures', 'states')]
ops += [d['screens']] + [m[k] for k in ('draws', 'prepares', 'geometries', 'releases')] if own else emulator
ops += [r[k] for k in ('textureCreates', 'textureReleases', 'samplers', 'mips', 'targetCreates',
                       'targetReleases', 'targetBinds', 'copies', 'views', 'clears', 'starts', 'swaps')]
if not handoff and r['targetCreates'] != r['targetReleases']:
    raise SystemExit('Unbalanced stream target commands')
if r['starts'] != 1 or r['borrowedMips'] > r['mips'] or not r['mipBytes']:
    raise SystemExit('Unexpected resource lifetime or mip transfer')
if min(ops) <= 0 or sum(ops) + r['shaderReleases'] + r['readbacks'] != d['queued']:
    raise SystemExit('Missing or unbalanced typed dispatch')
if len(streams) != 1:
    raise SystemExit('Expected exactly one stream release')
print(streams[0])
stream = {k: int(v) for k, v in (field.split('=') for field in streams[0].split()[3:])}
if not all(stream[k] > 0 for k in ('resets', 'peak')) or stream['peak'] > 4 * 1024**2:
    raise SystemExit('Incomplete or unbalanced stream transfer')
if len(gpu) != 1:
    raise SystemExit('Expected exactly one GPU release')
print(gpu[0])
g = {k: int(v) for k, v in (field.split('=') for field in gpu[0].split()[3:])}
if not all(g[k] > 0 for k in ('buffers','images','samplers','slices','submits','waits','uploads','posts','passes','swapchains','presents')):
    raise SystemExit('Missing GPU ownership coverage')
if g['presents'] > g['submits']:
    raise SystemExit('More presents than GPU submissions')
if g['buffers'] != g['freedBuffers'] or g['images'] != g['freedImages']:
    raise SystemExit('Unbalanced GPU resources')
if len(lines) != 1:
    raise SystemExit('Expected exactly one world release')
print(lines[0])
s = dict(field.split('=') for field in lines[0].split()[3:])
s = {k: int(v) for k, v in s.items()}
if not all(s[k] > 0 for k in ('modules', 'programs', 'pipelines', 'indexed', 'descriptors', 'hits', 'vertices', 'bytes')):
    raise SystemExit('Missing Vulkan world coverage')
if (m['geometries'] or d['vertexUploads'], d['indexUploads'], d['uploadBytes']) != (s['vertices'], s['indices'], s['bytes']):
    raise SystemExit('Static stream uploads disagree with Vulkan world allocations')
total = s['vertices'] + s['indices']
if s['indexed'] > s['draws'] or s['staged'] > total or s['staged'] != {'0': 0, '1': total}.get(sys.argv[2], s['staged']):
    raise SystemExit('Inconsistent world statistics or wrong upload path')
STATS
elif grep -E 'rwvk: (gpu|world|stream|dispatch|resources) released' "$log"; then
    exit 1
fi
python - "$work/frame.ppm" <<'PY'
from pathlib import Path
import sys
header, size, depth, pixels = Path(sys.argv[1]).read_bytes().split(b'\n', 3)
w, h = map(int, size.split())
if header != b'P6' or depth != b'255' or len(pixels) != 3*w*h or len(set(pixels)) < 64:
    raise SystemExit('Missing, truncated or blank screenshot')
print('World frame:', w, h)
PY

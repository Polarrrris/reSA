#!/usr/bin/env python3
"""List RenderWare C ABI dependencies in an existing Linux CMake build.

Run after building gta_sa (GNU nm; non-LTO objects). Count distinct symbols,
not calls. This cannot see inline access, macros, callbacks or unused plugins.
"""
import argparse
from collections import Counter, defaultdict
import json
import os
from pathlib import Path
import re
import subprocess


def inventory(build):
    groups = {'platform': 'platform', 'game': 'game', 'renderware': 'core', 'renderer': 'renderer',
              'rq_dispatch': 'renderer', 'rq_vulkan': 'renderer', 'rq_gles2': 'renderer'}
    groups['registry'] = 'reader'
    objects = {}
    build = build.resolve()
    for unit in json.loads((build / 'compile_commands.json').read_text()):
        path = Path(unit['directory']) / unit['output']
        target = re.search(r'/CMakeFiles/gtasa_(\w+)\.dir/', path.as_posix())
        if target and target[1] in groups:
            if not path.is_file():
                raise SystemExit(f'Missing {path}; build gta_sa first')
            objects[str(path)] = (groups[target[1]], Path(unit['file']))
    counts = Counter(group for group, _ in objects.values())
    if not {'game', 'platform', 'renderer'} <= counts.keys() or not ({'core', 'reader'} & counts.keys()):
        raise SystemExit('Expected game, platform, renderer and a RenderWare provider')
    if 'core' not in counts:
        # Never report zero for a partially built or incomplete reader.
        reader = {source.name for group, source in objects.values() if group == 'reader'}
        required = {'world_abi.c', 'world_stream.c', 'world_links.c', 'geometry_abi.c', 'clumps_abi.c',
                    'mesh_abi.c', 'mesh_topology.c', 'skin_abi.c', 'fx_stream.c'}
        if required - reader:
            raise SystemExit(f'Missing reader modules: {sorted(required - reader)}')
        counts['core'] = 0

    users = defaultdict(lambda: defaultdict(set))
    owners = defaultdict(set)
    paths = sorted(objects)
    for start in range(0, len(paths), 64):
        output = subprocess.check_output(['nm', '-A', '-g', '-P', *paths[start:start + 64]], text=True)
        for line in output.splitlines():
            obj, _, fields = line.rpartition(': ')
            name, kind, *_ = fields.split()
            if not re.fullmatch(r'_?[Rr][wptx][A-Z_]\w*', name):
                continue
            group, source = objects[obj]
            if kind in ('U', 'w', 'v'):
                users[group][name].add(source)
            else:
                owners[name].add(group)
    if not users['game']:
        raise SystemExit('Missing game references; check the build and nm format')
    return counts, users, owners


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('--details', action='store_true', help='Print symbols and referring sources as TSV')
    args = parser.parse_args()
    counts, users, owners = inventory(args.build)
    if args.details:
        print('consumer\tprovider\tsymbol\tsources')
    for group in sorted(counts):
        totals = Counter()
        for name, sources in sorted(users[group].items()):
            if group in owners[name]:
                continue
            provider = '+'.join(sorted(owners[name])) or 'outside-scan'
            totals[provider] += 1
            if args.details:
                paths = [os.path.relpath(p, Path(__file__).resolve().parents[3]) for p in sorted(sources)]
                print(group, provider, name, ';'.join(paths), sep='\t')
        if not args.details:
            print(f'{group}: {counts[group]} objects, {sum(totals.values())} external names: {dict(sorted(totals.items()))}')


if __name__ == '__main__':
    main()

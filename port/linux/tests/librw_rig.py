"""Independently check every PC hierarchy, skin and vehicle attachment."""
from pathlib import Path
import ctypes as c
import struct
import sys
from librw_scene import Scene, models, layout, word, end, compare


class Hierarchy(c.Structure):
    _fields_ = [(k, c.c_uint32) for k in ('offset', 'size', 'frame')] + [
        (k, c.c_int32) for k in ('id', 'count', 'flags', 'key')] + [('nodes', c.c_void_p)]


class Skin(c.Structure):
    _fields_ = [(k, c.c_uint32) for k in ('offset', 'size', 'geometry', 'vertices', 'bones', 'used', 'weights')] + [
        (k, c.c_void_p) for k in ('list', 'indices', 'values', 'inverse')]


class NodeName(c.Structure):
    _fields_ = [('offset', c.c_uint32), ('size', c.c_uint32), ('value', c.c_void_p)]


class PipelineID(c.Structure):
    _fields_ = [(k, c.c_uint32) for k in ('offset', 'atomic', 'value')]


class Extended(Scene):
    _fields_ = [('nh', c.c_uint32), ('ns', c.c_uint32), ('collision', c.c_uint32),
                ('h', c.POINTER(Hierarchy)), ('s', c.POINTER(Skin)),
                ('nn', c.c_uint32), ('np', c.c_uint32),
                ('names', c.POINTER(NodeName)), ('pipelines', c.POINTER(PipelineID))]


def payload(data, extension, target):
    pos = extension + 12
    while pos < end(data, extension):
        if word(data, pos) == target:
            return pos + 12
        pos = end(data, pos)
    return 0


def plugins(data, info):
    _, start, count, geos, atoms = info
    pos = start + 56 * count
    frames, skins, names, pipelines = [], [], [], []
    for i in range(count):
        name = payload(data, pos, 0x253f2fe)
        if name:
            names.append(name)
        off = payload(data, pos, 0x11e)
        if off:
            frames.append((i, off))
        pos = end(data, pos)
    for i, geo in enumerate(geos):
        off = payload(data, end(data, end(data, geo + 12)), 0x116)
        if off:
            skins.append((i, off, word(data, geo + 32)))
    for i, atom in enumerate(atoms):
        off = payload(data, atom + 16, 0x253f2f3)
        if off:
            pipelines.append((i, off))
    pos = end(data, atoms[-1] - 24)
    for _ in range(word(data, 28) + word(data, 32)):
        pos = end(data, end(data, pos))
    return frames, skins, payload(data, pos, 0x253f2fa), names, pipelines


def verify(data, view, expected):
    frames, skins, collision, names, pipelines = expected
    if (view.nn, view.np) != (len(names), len(pipelines)):
        raise ValueError('Wrong NodeName or PipelineID count')
    for j, off in enumerate(names):
        name, size = view.names[j], word(data, off-8)
        if (name.offset, name.size) != (off, size) or not name.value or (
                c.string_at(name.value, size+1) != data[off:off+size] + b'\0'):
            raise ValueError('Frame name payload or cursor')
    for j, (index, off) in enumerate(pipelines):
        pid = view.pipelines[j]
        if (pid.offset, pid.atomic, pid.value) != (off, index, word(data, off)):
            raise ValueError('Atomic pipeline ID or cursor')
    if (view.nh, view.ns, view.collision) != (len(frames), len(skins), collision):
        raise ValueError('Wrong plugin counts or collision cursor')
    for j, (index, off) in enumerate(frames):
        h = view.h[j]
        version, ident, n = struct.unpack_from('<Iii', data, off)
        if version != 256 or (h.offset, h.size, h.frame, h.id, h.count) != (off, word(data, off-8), index, ident, n):
            raise ValueError('HAnim frame metadata')
        if n:
            if (h.flags, h.key) != struct.unpack_from('<ii', data, off+12) or not h.nodes:
                raise ValueError('Hierarchy flags, key or nodes')
            if c.string_at(h.nodes, 12*n) != data[off+20:off+h.size]:
                raise ValueError('Node IDs, indices or flags')
        elif h.nodes:
            raise ValueError('Unexpected node list')
    for j, (index, off, nv) in enumerate(skins):
        skin = view.s[j]
        bones, used, weights = data[off:off+3]
        if (skin.offset, skin.size, skin.geometry, skin.vertices, skin.bones, skin.used, skin.weights) != (
                off, word(data, off-8), index, nv, bones, used, weights):
            raise ValueError('Skin metadata')
        pos = off+4
        for ptr, size, label in [(skin.list, used, 'bone list'), (skin.indices, 4*nv, 'indices'),
                                 (skin.values, 16*nv, 'weights'), (skin.inverse, 64*bones, 'inverse binds')]:
            if not ptr or c.string_at(ptr, size) != data[pos:pos+size]:
                raise ValueError(label)
            pos += size
        if data[pos:off+skin.size] != bytes(12):
            raise ValueError('Unexpected palette split')


def main(library, game):
    callback = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.POINTER(Extended))
    reader = c.CDLL(str(library.resolve())).LibrwReadClumpPlugins
    reader.argtypes = (c.c_char_p, c.c_uint32, c.c_void_p, callback, c.c_bool)
    reader.restype = c.c_int

    def read(data, size, context, upload):
        return reader(data, size, context, upload, True)

    sample = None
    events = []

    @callback
    def collect(_, ref):
        try:
            compare(data, info, ref.contents)
            verify(data, ref.contents, expected)
            events.append('ok')
            return True
        except Exception as error:
            events.append(str(error))
            return False

    for archive in ('gta3.img', 'gta_int.img'):
        total = animated = skinned = vehicles = nodes = vertices = named = ids = 0
        with (game/'models'/archive).open('rb') as handle:
            for name, data in models(handle):
                info = layout(data)
                expected = plugins(data, info)
                events.clear()
                if read(data, len(data), None, collect) != 1 or events != ['ok']:
                    raise ValueError((name, events))
                frames, skins, collision, names, pipelines = expected
                named += len(names)
                ids += len(pipelines)
                animated += bool(frames)
                skinned += bool(skins)
                vehicles += bool(collision)
                nodes += sum(word(data, p+8) for _, p in frames)
                vertices += sum(nv for _, _, nv in skins)
                total += 1
                if not sample and skins:
                    sample = data[:end(data, 0)]
        print(archive, total, 'matched;', animated, 'HAnim;', skinned, 'skin;', vehicles,
              'collision offsets;', nodes, 'nodes;', vertices, 'weighted vertices;', named, 'names;', ids, 'pipeline IDs')
    if not sample:
        raise ValueError('Missing rig fixture')
    data = sample
    info = layout(data)
    expected = plugins(data, info)
    h = next(p for _, p in expected[0] if word(data, p+8))
    _, s, nv = expected[1][0]
    used = data[s+1]
    reject = callback(lambda *_: events.append('unexpected callback') or False)
    for pos, v, code in [(h, b'\0'*4, -1), (h+8, b'\xff'*4, -1), (h+24, b'\xff'*4, -1),
                         (s, b'\xff', -1), (s+2, b'\x05', -1), (s+4, b'\xff', -1),
                         (s+4+used+4*nv-1, b'\xff', -1), (s+word(data, s-8)-8, b'\x01', 0)]:
        bad = data[:pos] + v + data[pos+len(v):]
        events.clear()
        if read(bad, len(bad), None, reject) != code or events:
            raise ValueError(('Unexpected malformed/unsupported handling', pos))
    if read(data, len(data), None, reject) != -1 or len(events) != 1:
        raise ValueError('Rejected upload not propagated')
    events.clear()
    if read(data, len(data), None, collect) != 1 or events != ['ok']:
        raise ValueError('Did not recover')
    print('Malformed nodes, skin counts, indices, split fallback and recovery OK')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))

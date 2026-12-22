"""Compare borrowed CPU clumps to independent PC DFF reads, without a GPU."""
import ctypes as c
from pathlib import Path
import struct
import sys


class Geometry(c.Structure):
    _fields_ = [(name, c.c_uint32) for name in
                ('start', 'end', 'nv', 'nt', 'sets')] + [
                    ('colors', c.c_void_p), ('uv', c.c_void_p * 8), ('faces', c.c_void_p),
                    ('sphere', c.c_void_p), ('positions', c.c_void_p), ('normals', c.c_void_p)]


class Atomic(c.Structure):
    _fields_ = [(name, c.c_uint32) for name in ('offset', 'frame', 'geometry', 'flags')]


class Scene(c.Structure):
    _fields_ = [(name, c.c_uint32) for name in ('start', 'nf', 'ng', 'na')] + [
        ('frames', c.c_void_p), ('geometries', c.POINTER(Geometry)), ('atomics', c.POINTER(Atomic))]


def word(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def end(data, offset):
    return offset + 12 + word(data, offset + 4)


def models(file):
    magic, count = struct.unpack('<4sI', file.read(8))
    if magic != b'VER2':
        raise ValueError('Expected PC IMG v2')
    for sector, blocks, _, entry in struct.iter_unpack('<IHH24s', file.read(count * 32)):
        name = entry.split(b'\0')[0].lower()
        if not name.endswith(b'.dff'):
            continue
        file.seek(sector * 2048)
        data = file.read(blocks * 2048)
        if word(data, 0) == 43:  # UV animation dictionary before the clump
            data = data[end(data, 0):]
        if word(data, 0) != 16 or end(data, 0) > len(data):
            raise ValueError(name)
        yield name, data


def layout(data):
    # Read file offsets independently, including the PC-only light tail.
    def plugins(pos):
        if word(data, pos) != 3:
            raise ValueError('Expected extension')
        p = pos + 12
        while p < end(data, pos):
            yield word(data, p)
            p = end(data, p)

    fr = end(data, 12)
    nf = word(data, fr + 24)
    gl = end(data, fr)
    p = end(data, fr + 12)
    ids = set()
    for _ in range(nf):
        ids.update(plugins(p))
        p = end(data, p)
    geometries = []
    p = end(data, gl + 12)
    for _ in range(word(data, gl + 24)):
        geometries.append(p)
        ids.update(plugins(end(data, end(data, p + 12))))
        p = end(data, p)
    atoms = []
    for _ in range(word(data, 24)):
        atoms.append(p + 24)
        p = end(data, p)
    for _ in range(word(data, 28) + word(data, 32)):
        p = end(data, end(data, p))
    ids.update(plugins(p))
    native = bool(ids & {0x116, 0x11e, 0x253f2fa})
    return native, fr + 28, nf, geometries, atoms


def compare_geometry(data, geo, scene):
    fmt, nt, nv, morphs = struct.unpack_from('<4I', data, geo + 24)
    uv = (fmt >> 16) & 255
    if (scene.start, scene.end, scene.nv, scene.nt, scene.sets) != (
            geo + 40, end(data, geo + 12), nv, nt, uv) or morphs != 1:
        raise ValueError('Geometry metadata or cursor mismatch')
    pos = scene.start

    def match(ptr, length, label):
        nonlocal pos
        if bool(ptr) != bool(length) or (length and c.string_at(ptr, length) != data[pos:pos + length]):
            raise ValueError(label)
        pos += length

    match(scene.colors, nv * 4 if fmt & 8 else 0, 'Prelight')
    for i, ptr in enumerate(scene.uv):
        match(ptr, nv * 8 if i < uv else 0, 'UV')
    # PC stores (v1,v0,material,v2); both host and CPU arrays use (v0,v1,v2,material).
    raw = data[pos:pos + nt * 8]
    expected = bytearray(len(raw))
    for i in range(4):
        expected[i::4] = raw[i ^ 2::4]
    if not scene.faces or c.string_at(scene.faces, len(raw)) != expected:
        raise ValueError('Triangles')
    pos += len(raw)
    match(scene.sphere, 16, 'Bounding sphere')
    vertices, normals = struct.unpack_from('<II', data, pos)
    pos += 8
    match(scene.positions, nv * 12 if vertices else 0, 'Positions')
    match(scene.normals, nv * 12 if normals else 0, 'Normals')
    if pos != scene.end:
        raise ValueError('Unexpected tail')
    return nv, nt, uv


def compare(data, expected, scene):
    _, start, nf, geometries, atoms = expected
    if (scene.start, scene.nf, scene.ng, scene.na) != (start, nf, len(geometries), len(atoms)):
        raise ValueError('Clump metadata')
    if not scene.frames or c.string_at(scene.frames, 56 * nf) != data[start:start + 56 * nf]:
        raise ValueError('Matrix, frame order or parent mismatch')
    for i, offset in enumerate(atoms):
        a = scene.atomics[i]
        if a.offset != offset or (a.frame, a.geometry, a.flags) != struct.unpack_from('<III', data, offset):
            raise ValueError('Atomic order, flags or attachment mismatch')
    return [compare_geometry(data, geo, scene.geometries[i]) for i, geo in enumerate(geometries)]


def main(library, game):
    callback = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.POINTER(Scene))
    read = c.CDLL(str(library.resolve())).LibrwReadStaticClump
    read.argtypes = c.c_char_p, c.c_uint32, c.c_void_p, callback
    read.restype = c.c_int
    sample = multi = light = None

    def check(name, data):
        expected = layout(data)
        calls = []

        @callback
        def collect(_, ref):
            try:
                calls.append(compare(data, expected, ref.contents))
                return True
            except Exception as error:
                calls.append(str(error))
                return False

        result = read(data, len(data), None, collect)
        if expected[0]:
            if result != 0 or calls:
                raise ValueError((name, 'Expected native route', result, calls))
            return None
        if result != 1 or len(calls) != 1:
            raise ValueError((name, result, calls))
        return calls[0]

    for archive in ('gta3.img', 'gta_int.img'):
        supported = skipped = vertices = triangles = 0
        frames = geometries = atomics = hierarchies = multiple = lit = 0
        sets = set()
        with (game / 'models' / archive).open('rb') as file:
            for name, data in models(file):
                results = check(name, data)
                if results is None:
                    skipped += 1
                    continue
                nf = word(data, end(data, 12) + 24)
                na = word(data, 24)
                supported += 1
                frames += nf
                atomics += na
                geometries += len(results)
                hierarchies += nf > 1
                multiple += na > 1
                lit += word(data, 28) > 0
                for nv, nt, uv in results:
                    vertices += nv
                    triangles += nt
                    sets.add(uv)
                if sample is None and nf == na == 1 and results[0][2] == 1:
                    sample = data[:end(data, 0)]
                if multi is None and na == 2 and len(results) == 2 and nf == 3:
                    multi = data[:end(data, 0)]
                if light is None and word(data, 28):
                    light = data[:end(data, 0)]
        if not supported or not skipped or not hierarchies:
            raise ValueError('Expected both static hierarchy and native routes')
        print(archive, supported, 'matched,', skipped, 'native,', vertices, 'vertices,',
              triangles, 'triangles, UV counts', sorted(sets))
        print(frames, 'frames,', geometries, 'geometries,', atomics, 'atomics,',
              hierarchies, 'hierarchies,', multiple, 'multi-atomic,', lit, 'with PC lights')

    if None in (sample, multi, light):
        raise ValueError('Missing single, multi-atomic or light fixture')
    events = []
    reject = callback(lambda *_: events.append('reject') or False)

    def change(data, pos, value):
        return data[:pos] + struct.pack('<I', value) + data[pos + 4:]

    def malformed(data, pos, value=0xffffffff):
        bad = change(data, pos, value)
        if read(bad, len(bad), None, reject) != -1 or events:
            raise ValueError(('Invalid field reached callback or was not rejected', pos))

    _, start, _, (geom,), (atomic,) = layout(sample)
    fmt, _, nv = struct.unpack_from('<III', sample, geom + 24)
    faces = geom + 40 + nv * (8 + (4 if fmt & 8 else 0))
    for pos in [4, 16, geom + 16, geom + 28, geom + 32, faces, faces + 4, atomic, atomic + 4]:
        malformed(sample, pos)
    malformed(sample, start + 48, 0)
    _, start, nf, geos, atoms = layout(multi)
    malformed(multi, start + 56 + 48, 1)  # Self-parent.
    malformed(multi, start + 56 + 48, 2)  # Forward parent.
    malformed(multi, geos[1] + 16)
    malformed(multi, atoms[1], nf)
    malformed(multi, atoms[1] + 4, len(geos))
    malformed(light, end(light, layout(light)[4][-1] - 24) + 12)
    # Geometry list order is independent of atomic order. Distinct flags make
    # an accidental reversal detectable even for otherwise identical objects.
    swapped = change(change(multi, atoms[0] + 4, 1), atoms[1] + 4, 0)
    check('permuted', change(swapped, atoms[1] + 8, 4))
    # Share the first geometry and shorten both enclosing chunks accordingly.
    gl = end(multi, end(multi, 12))
    shared = change(multi, atoms[1] + 4, 0)
    removed = end(shared, geos[1]) - geos[1]
    shared = shared[:geos[1]] + shared[geos[1] + removed:]
    for pos in [4, gl + 4]:
        shared = change(shared, pos, word(shared, pos) - removed)
    check('shared', change(shared, gl + 24, 1))
    for size in (0, 11, len(multi) - 1):
        if read(multi, size, None, reject) != -1 or events:
            raise ValueError('Truncation reached callback')
    if read(multi, len(multi), None, reject) != -1 or events != ['reject']:
        raise ValueError('Callback failure not propagated')
    check('recovery', multi)

    # The host can re-enter the reader from material callbacks. A failed inner
    # import must not release or overwrite the outer clump's borrowed arrays.
    expected = layout(multi)
    errors = []

    @callback
    def reenter(_, ref):
        try:
            compare(multi, expected, ref.contents)
            if read(sample, len(sample), None, reject) != -1:
                raise ValueError('Nested failure not propagated')
            compare(multi, expected, ref.contents)
            return True
        except Exception as error:
            errors.append(str(error))
            return False

    events.clear()
    if read(multi, len(multi), None, reenter) != 1 or events != ['reject'] or errors:
        raise ValueError(('Nested lifetime failure', events, errors))
    check('post-nested recovery', sample)
    print('Malformed fields, truncation, shared/permuted geometry, nested rejection and recovery OK')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))

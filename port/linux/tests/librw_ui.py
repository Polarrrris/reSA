"""Check CPU-only import against raw PC UI mip data, without creating a window."""
import ctypes as c
import struct
import sys
import tempfile
from pathlib import Path


class Mip(c.Structure):
    _fields_ = [('name', c.c_char_p), ('mask', c.c_char_p), ('pixels', c.c_void_p),
                ('size', c.c_uint32), ('format', c.c_uint32), ('sampling', c.c_uint32),
                ('width', c.c_int), ('height', c.c_int), ('alpha', c.c_int)]


def expected(data):
    offset = 28
    for _ in range(struct.unpack_from('<H', data, 24)[0]):
        p = offset + 24
        _, sampling, name, mask, _, fmt, w, h, _, _, _, flags, size = struct.unpack_from(
            '<II32s32sIIHHBBBBI', data, p)
        yield (name.split(b'\0')[0], mask.split(b'\0')[0], fmt, sampling, w, h,
               flags & 1, data[p + 92:p + 92 + size])
        offset += 12 + struct.unpack_from('<I', data, offset + 4)[0]


def main(library, game):
    callback = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.POINTER(Mip))
    read = c.CDLL(str(library.resolve())).LibrwReadUi
    read.argtypes = (c.c_char_p, c.c_void_p, callback)
    read.restype = c.c_int
    got = []

    @callback
    def collect(_, ref):
        m = ref.contents
        got.append((m.name, m.mask, m.format, m.sampling, m.width, m.height,
                    m.alpha, c.string_at(m.pixels, m.size)))
        return True

    models = game / 'models'
    files = ['fonts', 'hud', 'pcbtns', 'txd/loadscs', 'fronten1', 'fronten2', 'fronten3', 'fronten_pc']
    paths = {str(p.relative_to(models)).lower(): p for p in models.rglob('*')}
    total = 0
    for stem in files:
        path = paths[stem + '.txd']
        data = path.read_bytes()
        got.clear()
        count = read(bytes(path), None, collect)
        if not count or count != len(got) or got != list(expected(data)):
            raise RuntimeError('Mip mismatch: ' + stem)
        total += count
    print(f'{len(files)} dictionaries, {total} textures: metadata and compressed bytes match')
    if read(bytes(path), None, callback(lambda *_: False)):
        raise RuntimeError('Upload failure not propagated')
    with tempfile.TemporaryDirectory() as tmp:
        fixture = Path(tmp) / 'bad.txd'
        for index, blob in enumerate([data[:30], data[:-1], data[:140] + b'\xff' * 4 + data[144:],
                                      data[:56] + b'\x03' + data[57:]]):
            candidate = fixture.with_suffix(f'.{index}.txd')
            candidate.write_bytes(blob)
            got.clear()
            if read(bytes(candidate), None, collect) or got:
                raise RuntimeError('Invalid dictionary reached upload')
    got.clear()
    if read(bytes(path), None, collect) != len(list(expected(data))) or got != list(expected(data)):
        raise RuntimeError('Failed to recover after rejected input')
    print('Rejected malformed data and failed upload; subsequent import OK')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))

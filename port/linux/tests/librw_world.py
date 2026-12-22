"""Compare streamed D3D9 metadata and every admitted mip against the PC archive."""
import ctypes as c
from pathlib import Path
import struct
import sys
from librw_ui import Mip


def chunks(archive):
    magic, count = struct.unpack('<4sI', archive.read(8))
    if magic != b'VER2':
        raise ValueError('Expected PC IMG v2')
    for sector, blocks, _, entry in struct.iter_unpack('<IHH24s', archive.read(count * 32)):
        name = entry.split(b'\0')[0].lower()
        if not name.endswith(b'.txd'):
            continue
        archive.seek(sector * 2048)
        data = archive.read(blocks * 2048)
        pos = 28
        for _ in range(struct.unpack_from('<H', data, 24)[0]):
            tag, size, _, subtype, length = struct.unpack_from('<5I', data, pos)
            if tag != 21 or subtype != 1 or 12 + length > size or pos + 12 + size > len(data):
                raise ValueError(name)
            yield name, data[pos + 12:pos + 24 + length]
            pos += size + 12


def main(library, game):
    callback = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.POINTER(Mip), c.c_uint, c.c_uint)
    read = c.CDLL(str(library.resolve())).LibrwReadWorld
    read.argtypes = (c.c_char_p, c.c_uint, c.c_void_p, callback)
    read.restype = c.c_int
    got = []

    @callback
    def collect(_, ref, level, total):
        m = ref.contents
        got.append((level, total, m.name, m.mask, m.format, m.sampling, m.width, m.height,
                    m.alpha, c.string_at(m.pixels, m.size)))
        return True

    textures = levels = chains = skipped = 0
    sample = None
    with (game / 'models/gta3.img').open('rb') as archive:
        for txd, data in chunks(archive):
            got.clear()
            n = read(data, len(data), None, collect)
            if n == 0 and not got:
                skipped += 1
                continue
            _, sampling, name, mask, _, fmt, w, h, _, count, _, flags = struct.unpack_from(
                '<II32s32sIIHHBBBB', data, 12)
            if n != count or len(got) != count:
                raise ValueError((txd, name, n, count, len(got)))
            pos = 100
            payload = b''
            for i in range(count):
                size, = struct.unpack_from('<I', data, pos)
                pos += 4
                if size:
                    payload = data[pos:pos + size]
                expected_size = (w * h * 4 if fmt in (21, 22) else
                                 max(w, 4) * max(h, 4) // (2 if fmt == 0x31545844 else 1))
                if got[i] != (i, count, name.split(b'\0')[0], mask.split(b'\0')[0], fmt, sampling,
                              w, h, flags & 1, payload[:expected_size]):
                    raise ValueError((txd, name, i))
                w, h, pos = max(1, w // 2), max(1, h // 2), pos + size
            if pos != len(data):
                raise ValueError('Unconsumed bytes')
            textures += 1
            levels += n
            if n > 1:
                chains += 1
                sample = data
    if not sample or not textures or skipped:
        raise ValueError(f'Missing mip chain or {skipped} uncovered stock textures')
    print(f'{textures} textures, {chains} mip chains, {levels} levels matched; {skipped} native-only')
    for data in [sample[:-1], sample[:100] + b'\xff' * 4 + sample[104:],
                 sample[:97] + b'\xff' + sample[98:], sample[:20] + b'X' * 32 + sample[52:]]:
        got.clear()
        if read(data, len(data), None, collect) >= 0 or got:
            raise ValueError('Bad texture reached upload')
    if read(sample, len(sample), None, callback(lambda _, m, i, n: i < 1)) != -1:
        raise ValueError('Failed upload not propagated')
    if read(sample, len(sample), None, collect) < 2:
        raise ValueError('Could not recover after upload failure')
    print('Malformed inputs rejected before upload; mid-chain failure and recovery OK')


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))

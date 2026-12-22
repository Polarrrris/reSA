"""Exercise NodeName, HAnim and Atomic Pipeline ID through the real CPU scene reader."""
import ctypes as c
import struct
import sys


def words(*values):
    return struct.pack('<' + 'I' * len(values), *values)


def chunk(tag, payload, version=0x1803ffff):
    return words(tag, len(payload), version) + payload


def model(plugins, *extensions):
    frame = bytes(48) + words(0xffffffff, 0)
    frames = chunk(14, chunk(1, words(1) + frame) + chunk(3, plugins))
    geo = words(0, 1, 3, 1) + bytes(8) + bytes(16) + words(1, 0) + bytes(36)
    materials = chunk(8, chunk(1, words(1, 0xffffffff)))
    geometry = chunk(15, chunk(1, geo) + materials + chunk(3, b''))
    geometries = chunk(26, chunk(1, words(1)) + geometry)
    extensions = extensions or (b'',)
    atomics = b''.join(chunk(20, chunk(1, words(0, 0, 4, 0)) + chunk(3, ext)) for ext in extensions)
    return chunk(16, chunk(1, words(len(extensions), 0, 0)) + frames + geometries + atomics + chunk(3, b''))


lib = c.CDLL(sys.argv[1])
callback_type = c.CFUNCTYPE(c.c_bool, c.c_void_p, c.c_void_p)
calls = 0


@callback_type
def upload(context, scene):
    global calls
    calls += 1
    return True


hanim = chunk(0x11e, words(0x100, 7, 0))
for symbol in ('LibrwReadClump', 'LibrwReadStaticClump'):
    read = getattr(lib, symbol)
    read.argtypes = [c.c_void_p, c.c_uint32, c.c_void_p, callback_type]
    read.restype = c.c_int
    rig = hanim if symbol == 'LibrwReadClump' else b''
    for payload in (b'', b'a', b'x' * 23, b'a\0b'):
        data = model(rig + chunk(0x253f2fe, payload))
        for _ in range(10):
            assert read(data, len(data), None, upload) == 1, (symbol, payload)
    valid = chunk(0x253f2fe, b'root')
    for plugin in (chunk(0x253f2fe, b'x' * 24), valid + valid,
                   chunk(0x253f2fe, b'root', 0), valid[:-1]):
        before = calls
        data = model(rig + plugin)
        assert read(data, len(data), None, upload) == -1
        assert calls == before
print('NodeName/HAnim scene projection: 80 imports and 8 malformed rejections passed')

data = model(hanim + chunk(0x253f2fe, b'root'))
assert lib.LibrwReadStaticClump(data, len(data), None, upload) == 0
print('Static HAnim PC fallback preserved')

pipeline_id = 0x0253f2f3
valid = chunk(pipeline_id, words(7))
for symbol in ('LibrwReadClump', 'LibrwReadStaticClump'):
    read = getattr(lib, symbol)
    before = calls
    for value in (0, 1, 0x80000000, 0xffffffff):
        data = model(chunk(0x253f2fe, b'root'), chunk(pipeline_id, words(value)))
        assert read(data, len(data), None, upload) == 1
    data = model(b'')
    assert read(data, len(data), None, upload) == 1
    data = model(b'', valid, b'', chunk(pipeline_id, words(42)))
    assert read(data, len(data), None, upload) == 1
    assert calls == before + 6
    for plugin in (chunk(pipeline_id, b''), chunk(pipeline_id, b'x' * 3),
                   chunk(pipeline_id, b'x' * 5), valid + valid,
                   chunk(pipeline_id, words(7), 0), valid[:-1],
                   words(pipeline_id, 0xffffffff, 0x1803ffff),
                   words(pipeline_id, 0x80000000, 0x1803ffff)):
        before = calls
        data = model(b'', plugin)
        assert read(data, len(data), None, upload) == -1
        assert calls == before
print('Atomic PipelineID: 12 imports and 16 malformed rejections passed')

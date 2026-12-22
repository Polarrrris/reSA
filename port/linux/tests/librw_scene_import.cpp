// Exercise the host side independently of the CPU reader and PC plugin registry.
#include "../librw/scene.h"
#include <rwcore.h>
#include <rpworld.h>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

RpClump *PortLibrwClump(RwStream *, bool);
extern "C" int PortLibrwFrame(RwStream *, void *, RwUInt32);
extern "C" int PortLibrwAtomic(RwStream *, RwUInt32, RwInt32 *, RwInt32 *, RwInt32 *);
int PortLibrwNodeName(RwStream *, RwInt32, char *, RwInt32);
int PortLibrwPipelineID(RwStream *, RwInt32, char *, RwInt32);

namespace {
constexpr unsigned base = 7;
RwUInt8 raw[base + 216] = {};
RpClump clump;
int destroyed;
enum Mode { Outer, Inner, Incomplete, Failed, Normal } mode;

RwStream memory()
{
    RwStream s = {};
    s.type = rwSTREAMMEMORY;
    s.Type.memory = {base + 12, sizeof(raw), raw};
    return s;
}
}

// The source stream contains only zeroes. A second PC read cannot produce the test values.
int LibrwReadClumpPlugins(const uint8_t *data, uint32_t size, void *context, SceneUpload upload, bool extended)
{
    assert(data == raw + base && size == 216 && !extended);
    const LibrwFrame frames[2] = {};
    const LibrwNodeName names[] = {{124, 0, ""}, {136, 23, "abcdefghijklmnopqrstu\0w"}};
    const LibrwAtomic atoms[] = {{160, 0, 0, 4}, {176, 0, 0, 4}};
    const LibrwPipelineID pipeline = {204, 1, mode == Inner ? 0u : 0x80000001u};
    LibrwScene scene = {};
    scene.frameData = 12;
    scene.frameCount = 2;
    scene.frames = frames;
    scene.nameCount = 2;
    scene.names = names;
    scene.atomicCount = 2;
    scene.atomics = atoms;
    scene.pipelineCount = 1;
    scene.pipelines = &pipeline;
    return upload(context, scene) ? 1 : -1;
}

RwStream *RwStreamSkip(RwStream *s, RwUInt32 n)
{
    auto &m = s->Type.memory;
    if (n > m.nSize - m.position)
        return nullptr;
    m.position += n;
    return s;
}

RwBool RpClumpDestroy(RpClump *p)
{
    assert(p == &clump);
    ++destroyed;
    return 1;
}

RpClump *RpClumpStreamRead(RwStream *)
{
    assert(false && "A decoded graph must not re-enter the PC reader");
    return nullptr;
}

RpClump *PortLibrwAssemble(RwStream *s, const LibrwScene &)
{
    auto &pos = s->Type.memory.position;
    LibrwFrame frame;
    for (int i = 0; i < 2; ++i)
        assert(PortLibrwFrame(s, &frame, sizeof(frame)) == 1);
    char name[24] = {'!'};
    assert(PortLibrwNodeName(s, 0, name, 24) == 1 && name[0] == 0);
    assert(PortLibrwNodeName(s, 23, name, 24) == -1 && pos == base + 124);
    pos = base + 136;
    if (mode == Outer) {
        RwStream other = *s;
        assert(PortLibrwNodeName(&other, 23, name, 24) == 0);
        for (Mode m : {Inner, Failed, Incomplete}) {
            mode = m;
            auto nested = memory();
            assert(PortLibrwClump(&nested, true) == (m == Inner ? &clump : nullptr));
        }
        mode = Outer;
    }
    assert(PortLibrwNodeName(s, -1, name, 24) == -1);
    assert(PortLibrwNodeName(s, 23, name, 23) == -1 && pos == base + 136);
    assert(PortLibrwNodeName(s, 23, name, 24) == 1 && pos == base + 159);
    assert(!memcmp(name, "abcdefghijklmnopqrstu\0w", 24));
    if (mode == Failed)
        return nullptr;
    RwInt32 a, b, flags;
    char bytes[4];
    pos = base + 160;
    assert(PortLibrwAtomic(s, 16, &a, &b, &flags) == 1);
    pos = base + 204;
    assert(PortLibrwPipelineID(s, 4, bytes, 4) == -1);
    pos = base + 176;
    assert(PortLibrwAtomic(s, 16, &a, &b, &flags) == 1);
    if (mode == Incomplete)
        return &clump;
    assert(PortLibrwPipelineID(s, 4, bytes, 4) == -1);
    pos = base + 204;
    assert(PortLibrwPipelineID(s, 3, bytes, 4) == -1);
    assert(PortLibrwPipelineID(s, 4, bytes, 3) == -1);
    assert(PortLibrwPipelineID(s, 4, bytes, 4) == 1 && pos == base + 208);
    uint32_t id;
    memcpy(&id, bytes, sizeof(id));
    assert(id == (mode == Inner ? 0u : 0x80000001u));
    assert(PortLibrwPipelineID(s, 4, bytes, 4) == -1);
    return &clump;
}

int main()
{
    setenv("GTASA_LIBRW_SCENE", "1", 1);
    setenv("GTASA_LIBRW_RIG", "0", 1);
    for (Mode m : {Outer, Normal}) {
        mode = m;
        auto s = memory();
        assert(PortLibrwClump(&s, true) == &clump);
        assert(destroyed == 1);
        char dst[24];
        assert(PortLibrwNodeName(&s, 0, dst, 24) == 0);
        assert(PortLibrwPipelineID(&s, 4, dst, 4) == 0);
    }
}

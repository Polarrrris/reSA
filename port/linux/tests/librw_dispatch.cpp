#include "vkstream.h"
#include <cassert>
#include <cstring>
#include <vector>

namespace {
int resource;
RwvkRenderState state;
unsigned dynamicUpdates, pipelineUpdates, textures;
RwvkRenderState *stateTarget(bool dynamic)
{
    if (dynamic) ++dynamicUpdates;
    else ++pipelineUpdates;
    return &state;
}

unsigned screens;
void screen(const RwvkScreen *d)
{
    // Padding after an odd index count is not part of the draw.
    assert(d->primitive == 5 && d->flags == 3 && d->vertexCount == 3 && d->block.alphaRef == .5f);
    assert(d->block.scale[0] == 1 && d->block.offset[3] == 8 && d->block.fog[3] == 12);
    const auto *v = static_cast<const unsigned char *>(d->vertices);
    for (unsigned i = 0; i < 3 * RWVK_SCREEN_VERTEX; ++i) assert(v[i] == i);
    assert(d->indexCount == (screens ? 0u : 3u) && !d->indices == !d->indexCount);
    const uint16_t expected[] = {2, 0, 1};
    if (d->indices) assert(!std::memcmp(d->indices, expected, sizeof(expected)));
    ++screens;
}

void testScreen()
{
    RwvkDispatch target = {};
    unsigned char vertices[3 * RWVK_SCREEN_VERTEX];
    for (unsigned i = 0; i < sizeof(vertices); ++i) vertices[i] = (unsigned char)i;
    uint16_t indices[] = {2, 0, 1};
    RwvkScreen draw = {5, 3, 3, 3, vertices, indices, {}};
    float *f = draw.block.scale;
    for (unsigned i = 0; i < 12; ++i) f[i] = float(i + 1);
    draw.block.alphaRef = .5f;
    RwvkStream *s = rwvkStreamOpen(192);
    RwvkStreamRef a, b;
    auto put = [&](RwvkScreen v, RwvkStreamRef *ref) { return rwvkStreamEnqueue(s, RWVK_SCREEN, &v, sizeof(v), ref); };
    auto bad = [&](void (*change)(RwvkScreen &)) {
        RwvkScreen v = draw;
        change(v);
        assert(put(v, &b) == RWVK_STREAM_INVALID);
    };
    bad([](RwvkScreen &v) { v.primitive = 0; });
    bad([](RwvkScreen &v) { v.primitive = 6; });
    bad([](RwvkScreen &v) { v.flags = RWVK_SCREEN_VARIANTS; });
    bad([](RwvkScreen &v) { v.vertices = nullptr; });
    bad([](RwvkScreen &v) { v.vertexCount = 0; });
    bad([](RwvkScreen &v) { v.indices = nullptr; });
    bad([](RwvkScreen &v) { v.indexCount = 0; });
    bad([](RwvkScreen &v) { v.vertexCount = 100; });
    bad([](RwvkScreen &v) { v.vertexCount = UINT32_MAX; });
    bad([](RwvkScreen &v) { v.indexCount = UINT32_MAX; });
    assert(!rwvkStreamPending(s));
    assert(put(draw, &a) == RWVK_STREAM_OK && put(draw, &b) == RWVK_STREAM_FULL);
    std::memset(vertices, 0, sizeof(vertices));
    std::memset(indices, 0, sizeof(indices));
    assert(!rwvkStreamDispatch(s, a, &target));
    target.screen = screen;
    assert(rwvkStreamDispatch(s, a, &target) && !rwvkStreamDispatch(s, a, &target) && rwvkStreamReset(s));
    for (unsigned i = 0; i < sizeof(vertices); ++i) vertices[i] = (unsigned char)i;
    draw.indices = nullptr;
    draw.indexCount = 0;
    assert(put(draw, &a) == RWVK_STREAM_OK && rwvkStreamDrain(s, &target));
    RwvkStreamStats stats = {};
    rwvkStreamClose(s, &stats);
    assert(screens == 2 && stats.screens == 2 && stats.queued == 2);
    assert(stats.screenBytes == 2 * (80 + 84) + 6);
}

// The mesh stream: what the consumer sees of each draw, and what was sent for it.
struct Seen { RwvkMesh mesh; RwvkMeshBlock block; float bones[RWVK_MESH_BONE_ROWS * 4]; std::vector<unsigned char> data; uint32_t changed; };
std::vector<Seen> meshes;
std::vector<unsigned> prepared;
int geometries;
bool refuse;
void testMesh()
{
    RwvkDispatch target = {};
    target.mesh = [](const RwvkMesh *m, uint32_t changed) {
        Seen s = {};
        s.mesh = *m;
        s.block = *m->block;
        // The palette follows the block, so a skinned draw uploads both in one copy.
        std::memcpy(s.bones, m->block + 1, sizeof(s.bones));
        s.changed = changed;
        if (!m->geometry) {
            const auto *v = static_cast<const unsigned char *>(m->vertices), *i = reinterpret_cast<const unsigned char *>(m->indices);
            s.data.assign(v, v + m->vertexCount * m->layout.stride);
            if (m->indexCount) s.data.insert(s.data.end(), i, i + m->indexCount * 2);
        }
        meshes.push_back(s);
    };
    target.prepareMesh = [](uint32_t flags) { prepared.push_back(flags); };
    target.geometry = [](const RwvkGeometry *g) -> bool {
        if (refuse) return false;
        assert(g->handle == &resource && g->vertexBytes == 48 && g->indexBytes == 6);
        assert(static_cast<const unsigned char *>(g->vertices)[47] == 47 && static_cast<const uint16_t *>(g->indices)[1] == 1);
        ++geometries;
        return true;
    };
    target.releaseGeometry = [](void *h) { assert(h == &resource); --geometries; };
    unsigned char vertices[48];
    for (unsigned i = 0; i < sizeof(vertices); ++i) vertices[i] = (unsigned char)i;
    uint16_t indices[] = {2, 1, 0};
    static RwvkMeshBlock block;
    static float bones[RWVK_MESH_BONE_ROWS * 4];
    for (unsigned i = 0; i < RWVK_MESH_BONE_ROWS * 4; ++i) bones[i] = float(i);
    RwvkMesh m = {};
    m.primitive = 3;
    m.vertexCount = m.indexCount = 3;
    m.vertices = vertices;
    m.indices = indices;
    m.layout.stride = 16;
    m.layout.mask = 9;
    m.layout.inputs[0].format = 106;
    m.layout.inputs[3] = {37, 12};
    m.block = &block;
    m.bones = bones;
    block.view[0] = 5;
    RwvkStream *s = rwvkStreamOpen(32768);
    RwvkStreamRef r;
    auto put = [&](const RwvkMesh &v) { return rwvkStreamEnqueue(s, RWVK_MESH, &v, sizeof(v), &r); };
    auto bad = [&](void (*change)(RwvkMesh &)) {
        RwvkMesh v = m;
        change(v);
        assert(put(v) == RWVK_STREAM_INVALID);
    };
    bad([](RwvkMesh &v) { v.primitive = 0; });
    bad([](RwvkMesh &v) { v.primitive = 6; });
    bad([](RwvkMesh &v) { v.flags = RWVK_MESH_FLAGS + 1; });
    bad([](RwvkMesh &v) { v.flags = RWVK_MESH_SKIN3 | RWVK_MESH_SKIN4; });
    bad([](RwvkMesh &v) { v.flags = RWVK_MESH_SKIN3; v.boneRows = 3; v.paletteSerial = 1; }); // No weights.
    bad([](RwvkMesh &v) { v.vertexCount = 0; });
    bad([](RwvkMesh &v) { v.vertices = nullptr; });
    bad([](RwvkMesh &v) { v.indices = nullptr; });
    bad([](RwvkMesh &v) { v.block = nullptr; });
    bad([](RwvkMesh &v) { v.layout.stride = 0; });
    bad([](RwvkMesh &v) { v.layout.mask = 0; });
    bad([](RwvkMesh &v) { v.flags = RWVK_MESH_SKIN3; v.layout.mask |= 48; v.layout.inputs[4] = v.layout.inputs[5] = {37, 0};
                           v.boneRows = RWVK_MESH_BONE_ROWS + 3; v.paletteSerial = 1; });
    bad([](RwvkMesh &v) { v.vertexCount = v.indexCount = UINT32_MAX; });
    assert(!rwvkStreamPending(s));

    // A change after each draw reaches only the later ones, whatever order the threads run in.
    assert(put(m) == RWVK_STREAM_OK);
    block.view[0] = 6;
    vertices[0] = 99;
    assert(put(m) == RWVK_STREAM_OK && put(m) == RWVK_STREAM_OK);
    m.flags = RWVK_MESH_SKIN3 | RWVK_MESH_LIT;
    m.layout.mask |= 1u << RWVK_IN_WEIGHTS | 1u << RWVK_IN_BONES;
    m.layout.inputs[4] = {37, 0};
    m.layout.inputs[5] = {41, 4};
    m.boneRows = 6;
    m.paletteSerial = 7;
    assert(put(m) == RWVK_STREAM_OK);
    bones[0] = 50; // Unannounced: the serial says when it's read.
    assert(put(m) == RWVK_STREAM_OK);
    m.paletteSerial = 8;
    m.geometry = &resource;
    m.vertices = nullptr;
    m.indices = nullptr;
    assert(put(m) == RWVK_STREAM_OK && rwvkStreamDrain(s, &target) && meshes.size() == 6);
    const uint32_t changed[] = {1, 1, 0, 2, 0, 2};
    for (unsigned i = 0; i < 6; ++i) assert(meshes[i].changed == changed[i] && meshes[i].block.view[0] == (i ? 6 : 5));
    assert(!meshes[0].data[0] && meshes[1].data[0] == 99 && meshes[0].data.size() == 54 && meshes[0].data[48] == 2);
    assert(meshes[3].bones[23] == 23 && !meshes[3].bones[0] && !meshes[4].bones[0] && meshes[5].bones[0] == 50);
    assert(meshes[5].mesh.geometry == &resource && meshes[5].mesh.vertexCount == 3);

    // The difference survives a reset, and a draw that didn't fit sends it again.
    assert(rwvkStreamReset(s));
    block.projection[3] = 4;
    while (put(m) == RWVK_STREAM_OK) {}
    block.world[5] = 9;
    assert(put(m) == RWVK_STREAM_FULL && rwvkStreamDrain(s, &target) && rwvkStreamReset(s));
    assert(meshes.back().block.projection[3] == 4 && !meshes.back().block.world[5]);
    assert(put(m) == RWVK_STREAM_OK && rwvkStreamDrain(s, &target) && meshes.back().block.world[5] == 9);

    uint32_t flags = RWVK_MESH_FLAGS + 1;
    vertices[0] = 0;
    RwvkGeometry g = {&resource, vertices, indices, sizeof(vertices), sizeof(indices)};
    void *handle = &resource;
    assert(rwvkStreamEnqueue(s, RWVK_PREPARE_MESH, &flags, sizeof(flags), &r) == RWVK_STREAM_INVALID);
    flags = 5;
    assert(rwvkStreamEnqueue(s, RWVK_PREPARE_MESH, &flags, sizeof(flags), &r) == RWVK_STREAM_OK);
    RwvkGeometry broken = g;
    broken.handle = nullptr;
    assert(rwvkStreamEnqueue(s, RWVK_GEOMETRY, &broken, sizeof(g), &r) == RWVK_STREAM_INVALID);
    broken = g;
    broken.vertexBytes = 0;
    assert(rwvkStreamEnqueue(s, RWVK_GEOMETRY, &broken, sizeof(g), &r) == RWVK_STREAM_INVALID);
    assert(rwvkStreamEnqueue(s, RWVK_GEOMETRY, &g, sizeof(g), &r) == RWVK_STREAM_OK);
    std::memset(vertices, 0, sizeof(vertices));
    refuse = true;
    assert(!rwvkStreamDrain(s, &target) && rwvkStreamPending(s) && !geometries);
    refuse = false;
    assert(rwvkStreamDrain(s, &target) && geometries == 1);
    assert(rwvkStreamEnqueue(s, RWVK_RELEASE_GEOMETRY, &handle, sizeof(handle), &r) == RWVK_STREAM_OK);
    assert(rwvkStreamDrain(s, &target) && !geometries && prepared.size() == 1 && prepared[0] == 5);
    RwvkStreamStats stats = {};
    rwvkStreamClose(s, &stats);
    assert(stats.meshes == meshes.size() && stats.palettes == 2 && stats.meshRows == 1 + 1 + 1 + 1);
    assert(stats.geometries == 1 && stats.geometryReleases == 1 && stats.prepares == 1);
}
}

// The PlayStation 2's passes: a copy of the record, and only what the shader's arrays hold.
RwvkConsolePass received;
void testConsolePass()
{
    RwvkDispatch target = {};
    RwvkStream *s = rwvkStreamOpen(8192);
    RwvkStreamRef r;
    RwvkConsolePass p = {};
    auto put = [&] { return rwvkStreamEnqueue(s, RWVK_CONSOLE_PASS, &p, sizeof(p), &r); };
    p.kind = RWVK_CONSOLE_KINDS;
    assert(put() == RWVK_STREAM_INVALID);
    p.kind = RWVK_CONSOLE_HAZE;
    p.count = 1;
    assert(put() == RWVK_STREAM_INVALID); // Sprites without a size.
    p.size[0] = p.size[1] = 50;
    p.count = RWVK_CONSOLE_SPRITES + 1;
    assert(put() == RWVK_STREAM_INVALID);
    p.count = RWVK_CONSOLE_SPRITES;
    p.sprites[RWVK_CONSOLE_SPRITES - 1][3] = -7;
    assert(put() == RWVK_STREAM_OK);
    p.sprites[RWVK_CONSOLE_SPRITES - 1][3] = 0;
    assert(!rwvkStreamDrain(s, &target));
    target.consolePass = [](const RwvkConsolePass *pass) { received = *pass; };
    assert(rwvkStreamDrain(s, &target) && received.count == RWVK_CONSOLE_SPRITES && received.size[0] == 50 &&
           received.sprites[RWVK_CONSOLE_SPRITES - 1][3] == -7);
    RwvkStreamStats stats = {};
    rwvkStreamClose(s, &stats);
}

int main()
{
    testScreen();
    testMesh();
    testConsolePass();
    RwvkDispatch target = {};
    target.state = stateTarget;
    target.texture = [](const RwvkTextureBinding *t) { assert(t->texture == &resource && t->slot == 2); ++textures; };
    const RwvkDispatch missing = {};
    RwvkStreamRef a, b;
    RwvkStreamStats stats = {};
    RwvkStream *s = rwvkStreamOpen(64);
    RwvkTextureBinding t = {&resource, 2};
    assert(rwvkStreamEnqueue(s, RWVK_TEXTURE, &t, sizeof(t), &a) == RWVK_STREAM_OK);
    t.texture = nullptr;
    assert(!rwvkStreamDispatch(s, a, &missing) && rwvkStreamDispatch(s, a, &target) && textures == 1);
    rwvkStreamClose(s, &stats);
    assert(stats.textures == 1 && stats.queued == 1);

    // Only one state change fits. Retry must preserve the host state and
    // reject stale references even when the next record has the same offset.
    s = rwvkStreamOpen(24);
    assert(s);
    RwvkStateChange change = {RwvkStateKey(99), 0, 0, 0};
    assert(rwvkStreamEnqueue(s, RWVK_STATE, &change, sizeof(change), &a) == RWVK_STREAM_INVALID);
    auto update = [&](RwvkStateKey key, uint32_t x, uint32_t y, uint32_t z) {
        change = {key, x, y, z};
        assert(rwvkStreamEnqueue(s, RWVK_STATE, &change, sizeof(change), &a) == RWVK_STREAM_OK);
        change.a = 99;
        assert(rwvkStreamEnqueue(s, RWVK_STATE, &change, sizeof(change), &b) == RWVK_STREAM_FULL);
        assert(!rwvkStreamDispatch(s, a, &missing) && !rwvkStreamReset(s));
        assert(rwvkStreamDispatch(s, a, &target) && rwvkStreamReset(s));
        assert(!rwvkStreamDispatch(s, a, &target));
    };
    update(RWVK_DEPTH_TEST, 1, 0, 0);
    update(RWVK_DEPTH_WRITE, 0, 0, 0);
    update(RWVK_DEPTH_FUNC, 3, 0, 0);
    update(RWVK_DEPTH_BIAS, 1, 0, 0);
    update(RWVK_BLEND, 1, 0, 0);
    update(RWVK_BLEND_FUNC, 0, 3, 0);
    assert(state.src == VK_BLEND_FACTOR_ZERO && state.dst == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR);
    assert(state.srcAlpha == VK_BLEND_FACTOR_ONE && state.dstAlpha == VK_BLEND_FACTOR_ONE);
    update(RWVK_BLEND_FUNC, 4, 9, 0);
    assert(state.srcAlpha == VK_BLEND_FACTOR_SRC_ALPHA && state.dstAlpha == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR);
    update(RWVK_STENCIL, 1, 0, 0);
    update(RWVK_STENCIL_FUNC, 6, 7, 0xf0);
    update(RWVK_STENCIL_OP, 3, 5, 7);
    update(RWVK_STENCIL_WRITE_MASK, 0x1234, 0, 0);
    update(RWVK_CULL, 2, 0, 0);
    update(RWVK_DISABLE_CULL, 1, 0, 0);
    update(RWVK_WINDING, 1, 0, 0);
    update(RWVK_COLOR_MASK, 0xf5, 0, 0);
    update(RWVK_ALPHA_TEST, 0, 0, 0);
    assert(state.depthTest && !state.depthWrite && state.depthBias && state.depthOp == VK_COMPARE_OP_LESS_OR_EQUAL);
    assert(state.stencil && state.stencilOp == VK_COMPARE_OP_GREATER_OR_EQUAL && state.stencilRef == 7);
    assert(state.stencilMask == 0xf0 && state.stencilWriteMask == 0x1234);
    assert(state.fail == VK_STENCIL_OP_INCREMENT_AND_CLAMP && state.depthFail == VK_STENCIL_OP_INVERT);
    assert(state.pass == VK_STENCIL_OP_DECREMENT_AND_WRAP && state.blend && state.colorWriteMask == 5);
    assert(state.cullMode == 2 && state.cullDisabled && state.winding == 1);
    assert(dynamicUpdates == 11 && pipelineUpdates == 4);
    rwvkStreamClose(s, &stats);
    assert(stats.states == 16 && stats.resets == 16 && stats.queued == 16);
}

#include "vkstream.h"
#include <cassert>
#include <cstring>

namespace {
unsigned layouts, draws, textures;
uint32_t lastChanged;
int resource;
float block[40], color[4];
bool dirty;
unsigned selections;
RwvkRenderState state;
unsigned dynamicUpdates, pipelineUpdates, steps;
RwvkRenderState *stateTarget(bool dynamic)
{
    if (dynamic) ++dynamicUpdates;
    else ++pipelineUpdates;
    return &state;
}
void client(const void *data, uint32_t bytes, bool index)
{
    assert(index == (steps == 1) && bytes == 3 && !std::memcmp(data, "abc", 3));
    assert(static_cast<const unsigned char *>(data)[3] == 0);
    ++steps;
}
void bind(void *handle, bool index)
{
    assert(index == (steps >= 4) && handle == (steps % 2 ? nullptr : &resource));
    ++steps;
}
void release(void *handle, bool index)
{
    assert(steps == (index ? 7u : 6u) && handle == &resource);
    ++steps;
}
unsigned uploads;
bool upload(void *handle, const void *data, uint32_t bytes, bool index)
{
    assert(handle == &resource && index == (uploads == 1));
    assert(bytes == (index ? 8u : 6u) && !std::memcmp(data, "abcdef", 6));
    if (index) {
        const auto *p = static_cast<const unsigned char *>(data);
        assert(!p[6] && !p[7]);
    }
    ++uploads;
    return true;
}
void selectShader(void *handle, RwvkBlock *out)
{
    assert(handle == &resource);
    static const int vo[] = {0, -1}, vs[] = {3, 4};
    static const int mo[] = {16, 64}, ms[] = {9, 16};
    *out = {reinterpret_cast<unsigned char *>(block), sizeof(block), &dirty, color,
            {vo, vs, 2}, {mo, ms, 2}, 128, 1};
    ++selections;
}
void layout(const RwvkLayout *next, uint32_t changed)
{
    assert(next->attributes[0].stride == 28);
    lastChanged = changed;
    ++layouts;
}
void draw(const RwvkDraw *d, bool indexed)
{
    assert(textures == 1 && layouts == 1 && d->count == 6);
    if (!draws) assert(indexed && d->mode == 0 && d->offset == 0x100000002ull);
    else assert(!indexed && d->mode == 10 && d->offset == 9);
    ++draws;
}
void texture(const RwvkTextureBinding *t)
{
    assert(!draws && layouts == 1 && t->texture == &resource && t->slot == 2);
    ++textures;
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
    bad([](RwvkScreen &v) { v.flags = 4; });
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
    assert(screens == 2 && stats.screens == 2 && stats.queued == 2 && stats.consumed == 0);
    assert(stats.screenBytes == 2 * (80 + 84) + 6 && !stats.draws && !stats.indexed && !stats.vertices);
}
}

int main()
{
    testScreen();
    const RwvkDispatch target = {layout, draw, texture, selectShader, stateTarget, client, bind, release, upload, nullptr};
    const RwvkDispatch missing = {};
    RwvkStream *s = rwvkStreamOpen(512);
    assert(s);
    RwvkLayout l = {};
    l.enabled = 9;
    l.attributes[0] = {0, 3, 28, 0, 0};
    l.attributes[3] = {2, 4, 28, 16, 1};
    RwvkStreamRef v, a, b, c, d, extra;
    unsigned char data[3] = {1, 2, 3};
    assert(rwvkStreamWrite(s, false, data, sizeof(data), &v) == RWVK_STREAM_OK);
    assert(rwvkStreamEnqueue(s, RWVK_LAYOUT, &l, sizeof(l) - 1, &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamEnqueue(s, RWVK_LAYOUT, &l, sizeof(l), &a) == RWVK_STREAM_OK);
    l.attributes[0].stride = 32;
    RwvkTextureBinding t = {&resource, 2};
    assert(rwvkStreamEnqueue(s, RWVK_TEXTURE, &t, sizeof(t), &b) == RWVK_STREAM_OK);
    t.texture = nullptr;
    RwvkDraw cmd = {0x100000002ull, 6, 0};
    assert(rwvkStreamEnqueue(s, RWVK_DRAW, &cmd, sizeof(cmd), &c) == RWVK_STREAM_INVALID);
    assert(rwvkStreamEnqueue(s, RWVK_INDEXED, &cmd, sizeof(cmd), &c) == RWVK_STREAM_OK);
    cmd = {9, 6, 10};
    assert(rwvkStreamEnqueue(s, RWVK_DRAW, &cmd, sizeof(cmd), &d) == RWVK_STREAM_OK);
    assert(!rwvkStreamDispatch(s, v, &missing));
    assert(!rwvkStreamDispatch(s, a, &target));
    uint32_t bytes;
    const auto *ptr = rwvkStreamRead(s, false, v, &bytes);
    assert(ptr && bytes == 3 && !std::memcmp(ptr, data, 3));
    assert(!rwvkStreamRead(s, false, a, &bytes));
    assert(!rwvkStreamDispatch(s, a, &missing));
    assert(rwvkStreamDispatch(s, a, &target) && lastChanged == 9);
    assert(!rwvkStreamDispatch(s, c, &target) && !rwvkStreamReset(s));
    assert(rwvkStreamDispatch(s, b, &target));
    assert(rwvkStreamDispatch(s, c, &target));
    assert(!rwvkStreamDispatch(s, c, &target));
    assert(rwvkStreamDispatch(s, d, &target));
    assert(!std::memcmp(ptr, data, 3) && rwvkStreamReset(s));
    l.attributes[0].stride = 28;
    auto send = [&](uint32_t expected) {
        assert(rwvkStreamEnqueue(s, RWVK_LAYOUT, &l, sizeof(l), &extra) == RWVK_STREAM_OK);
        assert(!rwvkStreamDispatch(s, a, &target));
        assert(rwvkStreamDispatch(s, extra, &target) && lastChanged == expected);
        assert(rwvkStreamReset(s));
    };
    send(0);
    l.attributes[3].offset = 20;
    send(8);
    l.enabled = 1;
    send(0);
    l.enabled = 9;
    send(8);
    l.force = 1;
    send(9);
    RwvkStreamStats stats = {};
    rwvkStreamClose(s, &stats);
    assert(stats.consumed == 1 && stats.bytes == 3 && stats.queued == 9);
    assert(layouts == 6 && stats.layouts == layouts && stats.textures == textures);
    assert(draws == 2 && stats.indexed == 1 && stats.draws == 1);

    s = rwvkStreamOpen(320);
    assert(s);
    float values[16];
    for (unsigned i = 0; i < 16; ++i) values[i] = float(i + 1);
    RwvkChange changes[] = {{0, 3, values}, {1, 4, values}, {0, 9, values}, {1, 16, values}, {0, 0, values}};
    RwvkSelection sel = {&resource, changes, 5, 2, values};
    changes[0].shape = 5;
    assert(rwvkStreamEnqueue(s, RWVK_SHADER, &sel, sizeof(sel), &a) == RWVK_STREAM_INVALID);
    changes[0].shape = 3;
    assert(rwvkStreamEnqueue(s, RWVK_SHADER, &sel, sizeof(sel), &a) == RWVK_STREAM_OK);
    assert(rwvkStreamEnqueue(s, RWVK_SHADER, &sel, sizeof(sel), &b) == RWVK_STREAM_FULL);
    std::memset(values, 0, sizeof(values));
    assert(!rwvkStreamDispatch(s, a, &missing));
    assert(rwvkStreamDispatch(s, a, &target));
    assert(dirty && block[0] == 1 && block[2] == 3 && block[3] == 0);
    for (unsigned i = 0; i < 12; ++i) assert(block[4+i] == (i % 4 == 3 ? 0 : float(i+1)));
    for (unsigned i = 0; i < 16; ++i) assert(block[16+i] == float(i+1));
    for (unsigned i = 0; i < 4; ++i) {
        assert(block[32+i] == float(i+1) && block[36+i] == 0);
        assert(color[i] == float(i+1));
    }
    assert(rwvkStreamReset(s));
    dirty = false;
    sel = {&resource, nullptr, 0, 0, nullptr};
    assert(rwvkStreamEnqueue(s, RWVK_SHADER, &sel, sizeof(sel), &b) == RWVK_STREAM_OK);
    assert(rwvkStreamDispatch(s, b, &target) && !dirty);
    changes[0] = {0, 4, values};  // wrong shape, no write
    changes[1] = {0, 3, block};   // same vector, no dirty transition
    sel = {&resource, changes, 2, 0, nullptr};
    assert(rwvkStreamEnqueue(s, RWVK_SHADER, &sel, sizeof(sel), &c) == RWVK_STREAM_OK);
    assert(rwvkStreamDispatch(s, c, &target) && !dirty);
    rwvkStreamClose(s, &stats);
    assert(selections == 3 && stats.shaders == 3 && stats.boneSets == 1 && stats.queued == 3);
    assert(stats.packed == 0 && stats.consumed == 0 && stats.bytes == 0);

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

    s = rwvkStreamOpen(32);
    assert(s && rwvkStreamWrite(s, false, "abc", 3, &a) == RWVK_STREAM_OK);
    assert(rwvkStreamWrite(s, true, "abc", 3, &b) == RWVK_STREAM_OK);
    assert(!rwvkStreamDispatch(s, b, &target) && !rwvkStreamDispatch(s, a, &missing));
    assert(rwvkStreamDispatch(s, a, &target) && rwvkStreamDispatch(s, b, &target));
    void *handle = nullptr;
    assert(rwvkStreamEnqueue(s, RWVK_RELEASE_VERTEX, &handle, sizeof(handle), &c) == RWVK_STREAM_INVALID);
    RwvkOp ops[] = {RWVK_BIND_VERTEX, RWVK_BIND_VERTEX, RWVK_BIND_INDEX, RWVK_BIND_INDEX,
                    RWVK_RELEASE_VERTEX, RWVK_RELEASE_INDEX};
    for (unsigned i = 0; i < 6; ++i) {
        handle = i == 1 || i == 3 ? nullptr : &resource;
        if (!(i % 2)) {
            assert(rwvkStreamEnqueue(s, ops[i], &handle, sizeof(handle), &c) == RWVK_STREAM_FULL);
            assert(rwvkStreamReset(s));
        }
        assert(rwvkStreamEnqueue(s, ops[i], &handle, sizeof(handle), &c) == RWVK_STREAM_OK);
        handle = nullptr;
        assert(!rwvkStreamDispatch(s, a, &target) && !rwvkStreamDispatch(s, c, &missing));
        assert(rwvkStreamDispatch(s, c, &target) && !rwvkStreamDispatch(s, c, &target));
    }
    rwvkStreamClose(s, &stats);
    assert(steps == 8 && stats.consumed == 2 && stats.bindings == 4 && stats.releases == 2 && stats.queued == 6);

    // Exactly one update fits. An odd count of 16-bit indices must neither
    // borrow the input nor read a fourth index past the caller's allocation.
    s = rwvkStreamOpen(24);
    unsigned char source[6];
    RwvkUpload item = {nullptr, source, sizeof(source)};
    auto put = [&](RwvkOp op, RwvkStreamRef *ref) {
        return rwvkStreamEnqueue(s, op, &item, sizeof(item), ref);
    };
    assert(put(RWVK_UPLOAD_VERTEX, &a) == RWVK_STREAM_INVALID);
    item = {&resource, nullptr, 6};
    assert(put(RWVK_UPLOAD_INDEX, &a) == RWVK_STREAM_INVALID);
    item = {&resource, source, 0};
    assert(put(RWVK_UPLOAD_VERTEX, &a) == RWVK_STREAM_INVALID);
    item.bytes = UINT32_MAX;
    assert(put(RWVK_UPLOAD_INDEX, &a) == RWVK_STREAM_INVALID);
    RwvkDispatch failing = target;
    failing.upload = [](void *, const void *, uint32_t, bool) { return false; };
    for (int i = 0; i < 2; ++i) {
        std::memcpy(source, "abcdef", 6);
        item = {&resource, source, sizeof(source)};
        assert(put(i ? RWVK_UPLOAD_INDEX : RWVK_UPLOAD_VERTEX, &b) == RWVK_STREAM_OK);
        assert(put(RWVK_UPLOAD_INDEX, &c) == RWVK_STREAM_FULL);
        item.handle = nullptr;
        std::memset(source, 0, sizeof(source));
        if (i) assert(!rwvkStreamDispatch(s, a, &target));
        assert(!rwvkStreamDispatch(s, b, &missing) && !rwvkStreamDispatch(s, b, &failing));
        assert(!rwvkStreamReset(s) && rwvkStreamDispatch(s, b, &target));
        assert(!rwvkStreamDispatch(s, b, &target) && rwvkStreamReset(s));
        a = b;
    }
    rwvkStreamClose(s, &stats);
    assert(uploads == 2 && stats.queued == 2 && stats.vertexUploads == 1 && stats.indexUploads == 1);
    assert(stats.uploadBytes == 14 && stats.consumed == 0 && stats.packed == 0 && stats.resets == 2);
}

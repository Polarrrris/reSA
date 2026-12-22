#include "vkstream.h"
#include <atomic>
#include <cassert>
#include <cstring>
#include <thread>

namespace {
int handle, program, targetHandle, colour, output, step;
RwvkStream *s;
const void *borrowed;
void check(void *object, int n)
{
    assert(object == &handle && step == n);
    ++step;
}
}

int main()
{
    RwvkResourceDispatch ops = {};
    ops.start = [] { assert(step++ == 0); };
    ops.build = [](const RwvkBuild *b) {
        assert(b->program == &program && step++ == 1);
        assert(rwvkStreamAdopt(s, RWVK_PROGRAM, b->program, [](void *p) { assert(p == &program && step++ == 15); }));
        assert(b->flags == 77 && !std::strcmp(b->pixel, "frag") && !std::strcmp(b->vertex, "vert"));
    };
    ops.initTexture = [](void *h) {
        check(h, 2);
        assert(rwvkStreamAdopt(s, RWVK_IMAGE, h, [](void *p) { check(p, 14); }));
    };
    ops.mip = [](const RwvkMip *m) {
        if (step == 3) {
            uint32_t key;
            VkSamplerCreateInfo info;
            assert(rwvkStreamSamplerInfo(s, m->texture, false, 0, &key, &info));
            assert(key == 1 && info.addressModeU == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
            assert(info.addressModeV == VK_SAMPLER_ADDRESS_MODE_REPEAT && !info.anisotropyEnable);
            ++step;
        }
        assert(m->level == 1 && m->bytes == 3 && !std::memcmp(m->data, "abc", 3));
        check(m->texture, m->data == borrowed ? 5 : 4);
    };
    ops.createTarget = [](void *h) {
        assert(h == &targetHandle && step++ == 6);
        assert(rwvkStreamAdopt(s, RWVK_TARGET, h, [](void *p) { assert(p == &targetHandle && step++ == 13); }, &colour));
    };
    ops.selectTarget = [](void *h) { if (h) assert(h == &targetHandle && step++ == 7); else assert(step++ == 12); };
    ops.viewport = [](const RwvkViewport *v) { assert(step++ == 8 && v->x == -1 && v->height == 5); };
    ops.clear = [](const RwvkClear *c) {
        assert(step++ == 9 && c->color[2] == .5f && c->stencil == 31);
        assert(c->rect[0] == 2 && c->rect[1] == 6 && c->rect[2] == 5 && c->rect[3] == 3);
    };
    ops.copyBack = [](const RwvkBlitRect *b) { check(b->texture, 10); assert(b->rect[7] == -4); };
    ops.readback = [](const RwvkReadback *r) { assert(step++ == 11); *static_cast<int *>(r->pixels) = 42; };
    ops.present = [] { ++step; };
    RwvkDispatch target = {};
    s = rwvkStreamOpen(512);
    assert(s && !rwvkStreamPending(s));
    RwvkStreamRef ref;
    auto send = [&](RwvkOp op, const void *value, unsigned size) {
        assert(rwvkStreamEnqueue(s, op, value, size, &ref) == RWVK_STREAM_OK);
    };
    unsigned token = 0;
    void *object = nullptr;
    assert(rwvkStreamEnqueue(s, RWVK_INIT_TEXTURE, &object, sizeof(object), &ref) == RWVK_STREAM_INVALID);
    object = &handle;
    char code[] = "frag", data[] = "abc";
    void *shader = &program, *rt = &targetHandle;
    RwvkBuild build = {shader, code, "vert", 77};
    send(RWVK_START, &token, sizeof(token));
    send(RWVK_BUILD, &build, sizeof(build));
    code[1] = 0;
    send(RWVK_INIT_TEXTURE, &object, sizeof(object));
    RwvkSampling sampler = {object, RWVK_WRAP, 1, 2};
    assert(rwvkStreamEnqueue(s, RWVK_SET_SAMPLER, &sampler, sizeof(sampler), &ref) == RWVK_STREAM_INVALID);
    sampler.b = 0;
    send(RWVK_SET_SAMPLER, &sampler, sizeof(sampler));
    RwvkMip mip = {object, data, 1, UINT32_MAX};
    assert(rwvkStreamEnqueue(s, RWVK_MIP, &mip, sizeof(mip), &ref) == RWVK_STREAM_INVALID);
    mip.bytes = 3;
    send(RWVK_MIP, &mip, sizeof(mip));
    data[0] = 0;
    mip.data = borrowed = "abc";
    send(RWVK_BORROW_MIP, &mip, sizeof(mip));
    assert(rwvkStreamPending(s) && !rwvkStreamDrain(s, &target) && !rwvkStreamReset(s));
    target.resources = &ops;
    assert(rwvkStreamDrain(s, &target) && !rwvkStreamPending(s) && rwvkStreamReset(s));
    assert(!rwvkStreamDispatch(s, ref, &target));
    send(RWVK_CREATE_TARGET, &rt, sizeof(rt));
    send(RWVK_SELECT_TARGET, &rt, sizeof(rt));
    RwvkViewport viewport = {-1, 0, 3, 5};
    send(RWVK_VIEWPORT, &viewport, sizeof(viewport));
    RwvkClear clear = {7, {0, 0, .5f, 1}, 1, 31, {2, 6, 5, 0}};
    assert(rwvkStreamEnqueue(s, RWVK_CLEAR, &clear, sizeof(clear), &ref) == RWVK_STREAM_INVALID);
    clear.rect[3] = 3;
    assert(rwvkStreamEnqueue(s, RWVK_CLEAR, &clear, offsetof(RwvkClear, rect), &ref) == RWVK_STREAM_INVALID);
    send(RWVK_CLEAR, &clear, sizeof(clear));
    clear.rect[1] = 0;
    RwvkBlitRect rect = {object, {0, 0, 8, 4, 0, 0, 8, -4}};
    send(RWVK_COPY_BACK, &rect, sizeof(rect));
    RwvkReadback read = {&output, 0, 0, 1, 1};
    send(RWVK_READBACK, &read, sizeof(read));
    void *back = nullptr;
    send(RWVK_SELECT_TARGET, &back, sizeof(back));
    send(RWVK_DELETE_TARGET, &rt, sizeof(rt));
    send(RWVK_DELETE_TEXTURE, &object, sizeof(object));
    send(RWVK_DELETE_PROGRAM, &shader, sizeof(shader));
    assert(!rwvkStreamRetire(s, nullptr));
    assert(rwvkStreamDrain(s, &target) && output == 42 && step == 16);
    // A failed build still needs a destructor. Targets own, rather than
    // borrow, their colour wrappers; aliases cannot be adopted independently.
    static unsigned closed;
    auto destroy = [](void *p) {
        void *order[] = {&targetHandle, &handle, &program};
        assert(closed < 3 && order[closed++] == p);
    };
    assert(!rwvkStreamRelease(s, RWVK_IMAGE, object));
    assert(rwvkStreamAdopt(s, RWVK_PROGRAM, shader, destroy, nullptr, false));
    assert(rwvkStreamAdopt(s, RWVK_TARGET, rt, destroy, &colour));
    assert(!rwvkStreamAdopt(s, RWVK_IMAGE, &colour, destroy));
    assert(!rwvkStreamRelease(s, RWVK_IMAGE, &colour));
    assert(!rwvkStreamRelease(s, RWVK_IMAGE, rt));
    assert(rwvkStreamAdopt(s, RWVK_IMAGE, object, destroy));
    assert(!rwvkStreamAdopt(s, RWVK_IMAGE, object, destroy));
    RwvkSampling filter = {&colour, RWVK_FILTER, 2, 0}, aniso = {&colour, RWVK_ANISO, 1, 0};
    assert(rwvkStreamSampling(s, &filter) && rwvkStreamSampling(s, &aniso));
    uint32_t key;
    VkSamplerCreateInfo info;
    assert(rwvkStreamSamplerInfo(s, &colour, true, 3, &key, &info));
    assert(key == 27 && info.mipmapMode == VK_SAMPLER_MIPMAP_MODE_LINEAR && info.maxAnisotropy == 3);
    assert(rwvkStreamSamplerInfo(s, object, true, 4, &key, &info));
    assert(key == 3 && info.maxLod == 0 && info.maxAnisotropy == 2);
    aniso.a = 2;
    assert(rwvkStreamSampling(s, &aniso));
    assert(rwvkStreamSamplerInfo(s, &colour, true, 4, &key, &info));
    assert(key == 43 && !info.anisotropyEnable);
    aniso.a = 3;
    assert(!rwvkStreamSampling(s, &aniso));
    RwvkLifetimeStats life;
    assert(rwvkStreamRetire(s, &life) && rwvkStreamRetire(s, nullptr));
    assert(closed == 3 && !rwvkStreamSampling(s, &filter) && life.failedBuilds == 1);
    assert(rwvkStreamWrite(s, false, &token, sizeof(token), &ref) == RWVK_STREAM_INVALID);
    for (auto &kind : life.kind)
        assert(kind.adopted == 2 && kind.released == 1 && kind.retired == 1 && !kind.pending);
    RwvkStreamStats stats = {};
    rwvkStreamClose(s, &stats);
    assert(stats.queued == 16 && stats.mips == 2 && stats.borrowedMips == 1 && stats.mipBytes == 6);
    assert(stats.targetBinds == 2 && stats.shaderReleases == 1 && stats.targetReleases == 1);

    // Reformat visits live targets in creation order, including after a
    // worker handoff. Removal must precede the concrete destructor.
    s = rwvkStreamOpen(64);
    void *const *targets = nullptr;
    assert(rwvkStreamTargets(s, &targets) == 0 && !targets);
    int other, alias;
    assert(rwvkStreamAdopt(s, RWVK_TARGET, rt, [](void *p) {
        void *const *view;
        assert(rwvkStreamTargets(s, &view) == 1 && view[0] != p);
    }, &colour));
    assert(rwvkStreamAdopt(s, RWVK_IMAGE, object, [](void *) {}));
    assert(rwvkStreamAdopt(s, RWVK_TARGET, &other, [](void *) {
        assert(!rwvkStreamTargets(s, nullptr));
    }, &alias));
    assert(!rwvkStreamAdopt(s, RWVK_TARGET, rt, destroy, &alias));
    assert(!rwvkStreamRelease(s, RWVK_IMAGE, rt));
    assert(!rwvkStreamSelectTexture(s, 3, object));
    assert(rwvkStreamSelectTexture(s, 0, &colour) && rwvkStreamSelectTexture(s, 2, &colour));
    assert(rwvkStreamSelectTexture(s, 1, object));
    assert(!rwvkStreamSelectTexture(s, 0, rt));
    assert(rwvkStreamReset(s) && rwvkStreamTargets(s, &targets) == 2);
    assert(rwvkStreamTexture(s, 0) == &colour && rwvkStreamTexture(s, 2) == &colour);
    assert(targets[0] == rt && targets[1] == &other);
    assert(rwvkStreamRelease(s, RWVK_TARGET, rt));
    assert(!rwvkStreamTexture(s, 0) && !rwvkStreamTexture(s, 2) && rwvkStreamTexture(s, 1) == object);
    assert(!rwvkStreamSelectTexture(s, 0, &colour));
    assert(rwvkStreamSelectTexture(s, 1, nullptr) && !rwvkStreamTexture(s, 1));
    assert(rwvkStreamTargets(s, &targets) == 1 && targets[0] == &other);
    assert(rwvkStreamRetire(s, &life) && !rwvkStreamTargets(s, &targets) && !targets);
    assert(life.kind[RWVK_TARGET].released == 1 && life.kind[RWVK_TARGET].retired == 1);
    rwvkStreamClose(s, nullptr);

    // A target destructor can release an additional wrapper. Its removal
    // must not invalidate the retirement pass or destroy the wrapper twice.
    s = rwvkStreamOpen(64);
    assert(rwvkStreamAdopt(s, RWVK_IMAGE, object, [](void *) { ++closed; }));
    assert(rwvkStreamAdopt(s, RWVK_TARGET, rt, [](void *) {
        assert(rwvkStreamRelease(s, RWVK_IMAGE, &handle));
    }, &colour));
    assert(rwvkStreamRetire(s, &life) && closed == 4 && life.kind[RWVK_IMAGE].retired == 1);
    rwvkStreamClose(s, nullptr);

    // Exercise the direct FIFO without a reference array, with resets only
    // while the producer is blocked waiting for the consumer's acknowledgement.
    s = rwvkStreamOpen(512);
    std::atomic<unsigned> requested{0}, done{0};
    std::thread worker([&] {
        for (unsigned epoch = 1; epoch <= 1024; ++epoch) {
            while (requested.load(std::memory_order_acquire) < epoch)
                assert(rwvkStreamDrain(s, &target));
            assert(rwvkStreamDrain(s, &target) && rwvkStreamReset(s));
            done.store(epoch, std::memory_order_release);
        }
    });
    for (unsigned epoch = 1; epoch <= 1024; ++epoch) {
        for (unsigned j = 0; j < 32; ++j) send(RWVK_PRESENT, &token, sizeof(token));
        assert(rwvkStreamEnqueue(s, RWVK_PRESENT, &token, sizeof(token), &ref) == RWVK_STREAM_FULL);
        requested.store(epoch, std::memory_order_release);
        while (done.load(std::memory_order_acquire) < epoch) std::this_thread::yield();
    }
    worker.join();
    rwvkStreamClose(s, &stats);
    assert(step == 16 + 32768 && stats.swaps == 32768 && stats.resets == 1024);
}

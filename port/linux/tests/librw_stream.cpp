// The stream's records, bounds, epochs and publication between two threads.
#include "vkstream.h"
#include <atomic>
#include <cassert>
#include <cstring>
#include <thread>
#include <vector>

static RwvkRenderState state;
static int texture;
static uint32_t mips;
int main()
{
    assert(!rwvkStreamOpen(15) && !rwvkStreamOpen(UINT32_MAX));
    RwvkDispatch target = {};
    target.state = [](bool) { return &state; };
    target.mip = [](const RwvkMip *m) {
        assert(m->texture == &texture && m->level == 2 && m->bytes == 9 && !(uintptr_t(m->data) & 7));
        const auto *p = static_cast<const unsigned char *>(m->data);
        for (int i = 0; i < 9; ++i) assert(p[i] == 9 - i);
        ++mips;
    };
    // One level fits: a header, its fields and nine bytes padded to sixteen.
    const uint32_t record = 8 + 32;
    auto *s = rwvkStreamOpen(record);
    unsigned char pixels[9] = {9, 8, 7, 6, 5, 4, 3, 2, 1};
    RwvkMip mip = {&texture, pixels, 2, sizeof(pixels)};
    RwvkStreamRef a, b;
    auto put = [&](RwvkStreamRef *ref) { return rwvkStreamEnqueue(s, RWVK_MIP, &mip, sizeof(mip), ref); };
    assert(rwvkStreamEnqueue(s, RWVK_MIP, &mip, sizeof(mip) - 1, &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamEnqueue(s, RwvkOp(0), &mip, sizeof(mip), &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamEnqueue(s, RwvkOp(99), &mip, sizeof(mip), &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamEnqueue(s, RWVK_MIP, nullptr, sizeof(mip), &a) == RWVK_STREAM_INVALID);
    mip.bytes = 25;
    assert(put(&a) == RWVK_STREAM_INVALID); // Never fits.
    mip.bytes = sizeof(pixels);
    assert(put(&a) == RWVK_STREAM_OK && put(&b) == RWVK_STREAM_FULL);
    std::memset(pixels, 0, sizeof(pixels)); // The record is a copy.
    assert(rwvkStreamPending(s) && !rwvkStreamReset(s) && !rwvkStreamDrain(s, nullptr));
    assert(rwvkStreamDispatch(s, a, &target) && !rwvkStreamDispatch(s, a, &target) && rwvkStreamReset(s));
    for (int i = 0; i < 9; ++i) pixels[i] = (unsigned char)(9 - i);
    assert(put(&b) == RWVK_STREAM_OK && a.offset == b.offset && a.epoch != b.epoch);
    assert(!rwvkStreamDispatch(s, a, &target) && rwvkStreamDrain(s, &target) && mips == 2);
    RwvkStreamStats stats = {};
    rwvkStreamClose(s, &stats);
    assert(stats.queued == 2 && stats.resets == 1 && stats.peak == record && stats.mips == 2 && stats.mipBytes == 18);

    // Each value is seen once and in order while the producer keeps writing.
    constexpr unsigned count = 65536;
    s = rwvkStreamOpen(count * 24);
    std::vector<RwvkStreamRef> refs(count);
    std::atomic<unsigned> ready{0};
    std::thread consumer([&] {
        for (unsigned j = 0; j < count; ++j) {
            while (ready.load(std::memory_order_acquire) <= j) std::this_thread::yield();
            assert(state.stencilWriteMask == j - 1u && rwvkStreamDispatch(s, refs[j], &target));
            assert(state.stencilWriteMask == j);
        }
    });
    for (unsigned j = 0; j < count; ++j) {
        const RwvkStateChange change = {RWVK_STENCIL_WRITE_MASK, j, 0, 0};
        assert(rwvkStreamEnqueue(s, RWVK_STATE, &change, sizeof(change), &refs[j]) == RWVK_STREAM_OK);
        ready.store(j + 1, std::memory_order_release);
    }
    consumer.join();
    assert(rwvkStreamReset(s));
    rwvkStreamClose(s, &stats);
    assert(stats.queued == count && stats.states == count && stats.peak == count * 24);
}

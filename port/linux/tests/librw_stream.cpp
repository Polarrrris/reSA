#include "vkstream.h"
#include <atomic>
#include <cassert>
#include <cstring>
#include <thread>
#include <vector>

int main()
{
    assert(!rwvkStreamOpen(15) && !rwvkStreamOpen(UINT32_MAX));
    auto *s = rwvkStreamOpen(40);
    assert(s);
    unsigned char vertex[9] = {9, 8, 7, 6, 5, 4, 3, 2, 1};
    const unsigned char indices[6] = {1, 0, 2, 0, 3, 0};
    RwvkStreamRef a, b, c;
    assert(rwvkStreamWrite(s, false, vertex, UINT32_MAX, &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamWrite(s, false, nullptr, 4, &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamWrite(s, false, vertex, 0, &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamWrite(s, false, vertex, sizeof(vertex), &a) == RWVK_STREAM_OK);
    std::memset(vertex, 0, sizeof(vertex));
    assert(rwvkStreamWrite(s, true, indices, sizeof(indices), &b) == RWVK_STREAM_OK);
    assert(rwvkStreamWrite(s, true, indices, sizeof(indices), &c) == RWVK_STREAM_FULL);
    uint32_t n = 0;
    assert(!rwvkStreamReset(s));
    assert(!rwvkStreamRead(s, true, b, &n));
    assert(!rwvkStreamRead(s, true, a, &n));
    const auto *v = static_cast<const unsigned char *>(rwvkStreamRead(s, false, a, &n));
    assert(v && n == 9 && v[0] == 9 && v[8] == 1 && !(uintptr_t(v) & 7));
    assert(!rwvkStreamRead(s, false, a, &n));
    assert(!rwvkStreamReset(s));
    const auto *i = static_cast<const unsigned char *>(rwvkStreamRead(s, true, b, &n));
    assert(i && n == 6 && !std::memcmp(indices, i, n) && i[6] == 0 && i[7] == 0);
    assert(v[0] == 9 && v[8] == 1);
    assert(rwvkStreamReset(s));
    assert(rwvkStreamWrite(s, false, vertex, sizeof(vertex), &c) == RWVK_STREAM_OK);
    assert(a.offset == c.offset && a.epoch != c.epoch);
    assert(!rwvkStreamRead(s, false, a, &n));
    assert(rwvkStreamRead(s, false, c, &n));
    RwvkStreamStats stats = {};
    rwvkStreamClose(s, &stats);
    assert(stats.vertices == 2 && stats.indices == 1 && stats.bytes == 24 && stats.consumed == 3);
    assert(stats.resets == 1 && stats.peak == 40);

    s = rwvkStreamOpen(32);
    assert(s);
    RwvkStreamPart parts[] = {{"abcd", 4}, {"efgh", 4}, {"ijkl", 4}, {"mn", 2}};
    assert(rwvkStreamWriteParts(s, false, parts, 5, &a) == RWVK_STREAM_INVALID);
    parts[2].bytes = UINT32_MAX;
    assert(rwvkStreamWriteParts(s, false, parts, 4, &a) == RWVK_STREAM_INVALID);
    parts[2].bytes = 4;
    assert(rwvkStreamWriteParts(s, false, parts, 4, &a) == RWVK_STREAM_OK);
    auto *packed = static_cast<const unsigned char *>(rwvkStreamRead(s, false, a, &n));
    assert(packed && n == 14 && !std::memcmp(packed, "abcdefghijklmn", n));
    assert(packed[14] == 0 && packed[15] == 0);
    rwvkStreamClose(s, &stats);
    assert(stats.packed == 1 && stats.bytes == 14 && stats.vertices == 1 && stats.indices == 0);

    // A zero-part snapshot is a binding, not a skipped Set. Even at the
    // end of storage its marker remains valid after a flush and reuse.
    s = rwvkStreamOpen(32);
    assert(s);
    RwvkStreamPart odd[] = {{"abc", 3}, {"d", 1}, {"ef", 2}};
    assert(rwvkStreamWriteParts(s, false, odd, 0, &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamWriteParts(s, false, nullptr, 1, &a) == RWVK_STREAM_INVALID);
    assert(rwvkStreamWriteParts(s, false, odd, 3, &a) == RWVK_STREAM_OK);
    assert(rwvkStreamWriteParts(s, false, nullptr, 0, &b) == RWVK_STREAM_OK);
    assert(rwvkStreamWriteParts(s, true, nullptr, 0, &c) == RWVK_STREAM_OK);
    RwvkStreamRef full;
    assert(rwvkStreamWriteParts(s, true, nullptr, 0, &full) == RWVK_STREAM_FULL);
    packed = static_cast<const unsigned char *>(rwvkStreamRead(s, false, a, &n));
    assert(packed && n == 6 && !std::memcmp(packed, "abcdef", n));
    assert(!rwvkStreamRead(s, true, b, &n));
    assert(rwvkStreamRead(s, false, b, &n) && n == 0);
    assert(!rwvkStreamReset(s));
    const void *empty = rwvkStreamRead(s, true, c, &n);
    assert(empty && n == 0 && rwvkStreamReset(s));
    assert(!rwvkStreamRead(s, true, c, &n));
    static unsigned emptyViews;
    RwvkDispatch check = {};
    check.client = [](const void *ptr, uint32_t bytes, bool index) {
        assert(ptr && !bytes && index == (emptyViews == 1));
        ++emptyViews;
    };
    assert(rwvkStreamWriteParts(s, false, nullptr, 0, &a) == RWVK_STREAM_OK);
    assert(rwvkStreamWriteParts(s, true, nullptr, 0, &b) == RWVK_STREAM_OK);
    assert(rwvkStreamDrain(s, &check) && emptyViews == 2);
    rwvkStreamClose(s, &stats);
    assert(stats.vertices == 3 && stats.indices == 2 && stats.consumed == 5 && stats.bytes == 6);
    assert(stats.peak == 32 && stats.packed == 1 && stats.queued == 0);

    // Match the host's publication and join boundaries without a graphics device.
    constexpr unsigned count = 32768;
    // Alternate client records with state changes. Only the consumer may
    // inspect the state; it must see the preceding value on every iteration.
    s = rwvkStreamOpen(count * (16 + 24));
    static RwvkRenderState state;
    RwvkDispatch target = {};
    target.state = [](bool dynamic) {
        assert(dynamic);
        return &state;
    };
    assert(s);
    std::vector<RwvkStreamRef> refs(count), stateRefs(count);
    std::atomic<unsigned> ready{0};
    std::thread consumer([&] {
        for (unsigned j = 0; j < count; ++j) {
            while (ready.load(std::memory_order_acquire) <= j) std::this_thread::yield();
            unsigned value = 0;
            const void *ptr = rwvkStreamRead(s, j & 1, refs[j], &n);
            assert(ptr && n == sizeof(value));
            std::memcpy(&value, ptr, n);
            assert(value == j && state.stencilWriteMask == j - 1u);
            assert(rwvkStreamDispatch(s, stateRefs[j], &target));
            assert(state.stencilWriteMask == j);
        }
    });
    for (unsigned j = 0; j < count; ++j) {
        assert(rwvkStreamWrite(s, j & 1, &j, sizeof(j), &refs[j]) == RWVK_STREAM_OK);
        RwvkStateChange change = {RWVK_STENCIL_WRITE_MASK, j, 0, 0};
        assert(rwvkStreamEnqueue(s, RWVK_STATE, &change, sizeof(change), &stateRefs[j]) == RWVK_STREAM_OK);
        ready.store(j + 1, std::memory_order_release);
    }
    consumer.join();
    assert(rwvkStreamReset(s));
    rwvkStreamClose(s, &stats);
    assert(stats.consumed == count && stats.bytes == count * sizeof(unsigned));
    assert(stats.queued == count && stats.states == count && stats.peak == count * 40);
}

#include "vkworker.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <thread>

namespace {
unsigned received, saved;
const void *view;
std::atomic<bool> entered{false}, resume{false};
void consume(const void *source, uint32_t bytes, bool index)
{
    unsigned n;
    assert(!index && bytes == sizeof(n));
    std::memcpy(&n, source, bytes);
    assert(n == received++);
    view = source;
    // Publish a second record while the first dispatch is still in flight.
    if (!n) {
        entered.store(true);
        while (!resume.load()) std::this_thread::yield();
    }
}
void preserve()
{
    if (view) {
        std::memcpy(&saved, view, sizeof(saved));
        assert(saved + 1 == received);
        view = nullptr;
    }
}
}

int main()
{
    RwvkStream *stream = rwvkStreamOpen(256);
    RwvkDispatch dispatch = {};
    dispatch.client = consume;
    assert(!rwvkStreamWorkerOpen(stream, &dispatch, nullptr));
    auto *w = rwvkStreamWorkerOpen(stream, &dispatch, preserve);
    assert(w);
    RwvkStreamRef ref;
    auto publish = [&](unsigned value) {
        auto result = rwvkStreamWrite(stream, false, &value, sizeof(value), &ref);
        if (result == RWVK_STREAM_FULL) {
            assert(rwvkWorkerBarrier(w, RWVK_FLUSH));
            result = rwvkStreamWrite(stream, false, &value, sizeof(value), &ref);
        }
        assert(result == RWVK_STREAM_OK);
        rwvkWorkerNotify(w);
    };
    publish(0);
    std::thread consumer([&] { assert(rwvkWorkerRun(w)); });
    while (!entered.load()) std::this_thread::yield();
    publish(1);
    resume.store(true);
    assert(rwvkWorkerBarrier(w, RWVK_FINISH) && received == 2 && view);
    assert(rwvkWorkerBarrier(w, RWVK_FLUSH) && !view && saved == 1);
    for (unsigned i = 2; i < 50000; ++i) {
        publish(i);
        if (i % 13 == 0) {
            assert(rwvkWorkerBarrier(w, RWVK_FINISH));
            assert(received == i + 1 && view);
        }
    }
    assert(rwvkWorkerBarrier(w, RWVK_STOP));
    consumer.join();
    assert(received == 50000 && !rwvkStreamPending(stream));
    assert(!rwvkWorkerBarrier(w, RWVK_FINISH));
    RwvkWorkerStats stats;
    rwvkWorkerClose(w, &stats);
    assert(stats.finishes > 3000 && stats.flushes > 3000 && stats.batches >= stats.finishes + stats.flushes);
    assert(rwvkStreamReset(stream));
    // Reopen on the same reset stream. Stop must drain the last publication
    // even without a separate notification, without carrying old barriers.
    for (unsigned cycle = 0; cycle < 64; ++cycle) {
        w = rwvkStreamWorkerOpen(stream, &dispatch, preserve);
        assert(w);
        std::thread next([&] { assert(rwvkWorkerRun(w)); });
        unsigned value = 50000 + cycle;
        assert(rwvkStreamWrite(stream, false, &value, sizeof(value), &ref) == RWVK_STREAM_OK);
        assert(rwvkWorkerBarrier(w, RWVK_STOP));
        next.join();
        rwvkWorkerClose(w, &stats);
        assert(stats.batches == 1 && !stats.finishes && !stats.flushes);
        assert(received == value + 1 && !rwvkStreamPending(stream));
        preserve();
        assert(saved == value && rwvkStreamReset(stream));
    }
    // A failed dispatch must unblock a producer arriving before or after failure.
    dispatch.client = nullptr;
    w = rwvkStreamWorkerOpen(stream, &dispatch, preserve);
    assert(w);
    std::thread reject([&] { assert(!rwvkWorkerRun(w)); });
    publish(0);
    assert(!rwvkWorkerBarrier(w, RWVK_FINISH));
    reject.join();
    rwvkWorkerClose(w, nullptr);
    rwvkStreamClose(stream, nullptr);
    std::puts("Worker FIFO, wake, borrowed views, reset, stop, 64 reopens and failure passed");
}

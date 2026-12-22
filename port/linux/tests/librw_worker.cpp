#include "vkworker.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>

namespace {
unsigned received, idles;
std::atomic<bool> entered{false}, resume{false};
void consume(uint32_t flags)
{
    assert(flags == received % 8);
    // Publish a second record while the first dispatch is still in flight.
    if (!received++) {
        entered.store(true);
        while (!resume.load()) std::this_thread::yield();
    }
}
}

int main()
{
    RwvkStream *stream = rwvkStreamOpen(256);
    RwvkDispatch dispatch = {};
    dispatch.prepareMesh = consume;
    assert(!rwvkStreamWorkerOpen(stream, nullptr) && !rwvkStreamWorkerOpen(nullptr, &dispatch));
    auto *w = rwvkStreamWorkerOpen(stream, &dispatch);
    assert(w);
    RwvkStreamRef ref;
    auto put = [&](unsigned value) {
        value %= 8;
        return rwvkStreamEnqueue(stream, RWVK_PREPARE_MESH, &value, sizeof(value), &ref);
    };
    auto publish = [&](unsigned value) {
        auto result = put(value);
        if (result == RWVK_STREAM_FULL) {
            assert(rwvkWorkerBarrier(w, RWVK_FLUSH));
            result = put(value);
        }
        assert(result == RWVK_STREAM_OK);
        rwvkWorkerNotify(w);
    };
    publish(0);
    std::thread consumer([&] { assert(rwvkWorkerRun(w)); });
    while (!entered.load()) std::this_thread::yield();
    publish(1);
    // A long wait keeps calling back on this thread, outside the lock.
    static std::thread::id waiter = std::this_thread::get_id();
    assert(rwvkWorkerBarrier(w, RWVK_FINISH, [] {
        assert(std::this_thread::get_id() == waiter);
        if (++idles == 2) resume.store(true);
    }));
    assert(received == 2 && idles >= 2);
    for (unsigned i = 2; i < 50000; ++i) {
        publish(i);
        if (i % 13 == 0) {
            assert(rwvkWorkerBarrier(w, RWVK_FINISH));
            assert(received == i + 1);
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
        w = rwvkStreamWorkerOpen(stream, &dispatch);
        assert(w);
        std::thread next([&] { assert(rwvkWorkerRun(w)); });
        assert(put(50000 + cycle) == RWVK_STREAM_OK);
        assert(rwvkWorkerBarrier(w, RWVK_STOP));
        next.join();
        rwvkWorkerClose(w, &stats);
        assert(stats.batches == 1 && !stats.finishes && !stats.flushes);
        assert(received == 50001 + cycle && !rwvkStreamPending(stream) && rwvkStreamReset(stream));
    }
    // A failed dispatch must unblock a producer arriving before or after failure.
    dispatch.prepareMesh = nullptr;
    w = rwvkStreamWorkerOpen(stream, &dispatch);
    std::thread reject([&] { assert(!rwvkWorkerRun(w)); });
    publish(0);
    assert(!rwvkWorkerBarrier(w, RWVK_FINISH));
    reject.join();
    rwvkWorkerClose(w, nullptr);
    rwvkStreamClose(stream, nullptr);
    std::puts("Worker FIFO, wake, idle calls, reset, stop, 64 reopens and failure passed");
}

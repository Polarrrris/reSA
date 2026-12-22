#include "nodename.h"
#include "reader.h"
#include <rw.h>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <initializer_list>

// Standalone CPU test: link with the RW_NULL reader sources, never the game.
int main()
{
    std::lock_guard<std::mutex> guard(cpuReader::mutex);
    assert(cpuReader::ready());
    for (unsigned length : {0u, 1u, 23u}) {
        auto *frame = rw::Frame::create();
        assert(cpuNodeName::get(frame)[0] == 0);
        unsigned char bytes[128] = {};
        rw::StreamMemory stream;
        stream.open(bytes, sizeof(bytes), sizeof(bytes));
        rw::writeChunkHeader(&stream, rw::ID_EXTENSION, 12 + length);
        rw::writeChunkHeader(&stream, cpuNodeName::id, length);
        char name[24];
        std::memset(name, 'x', sizeof(name));
        stream.write8(name, length);
        stream.seek(0, 0);
        assert(rw::Frame::s_plglist.streamRead(&stream, frame));
        assert(std::strlen(cpuNodeName::get(frame)) == length);
        auto *clone = frame->cloneHierarchy();
        assert(clone && !std::strcmp(cpuNodeName::get(frame), cpuNodeName::get(clone)));
        stream.seek(0, 0);
        rw::Frame::s_plglist.streamWrite(&stream, clone);
        assert(stream.tell() == (length ? 24 + length : 12));
        frame->destroyHierarchy();
        clone->destroyHierarchy();
        stream.close();
    }
    // The callback rejects oversized and truncated payloads without changing
    // adjacent plugin storage. The projection rejects them before upstream,
    // whose PluginList::streamRead ignores a callback's null return.
    auto *frame = rw::Frame::create();
    for (unsigned length : {24u, 4096u}) {
        unsigned char bytes[24] = {};
        rw::StreamMemory stream;
        stream.open(bytes, sizeof(bytes));
        rw::writeChunkHeader(&stream, rw::ID_EXTENSION, 12 + length);
        rw::writeChunkHeader(&stream, cpuNodeName::id, length);
        stream.seek(0, 0);
        rw::Frame::s_plglist.streamRead(&stream, frame);
        assert(cpuNodeName::get(frame)[0] == 0 && stream.tell() == 24);
        stream.close();
    }
    frame->destroy();
    std::puts("NodeName CPU stream/copy/bounds/cleanup tests passed");
}

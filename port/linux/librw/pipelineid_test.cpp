#include "pipelineid.h"
#include "reader.h"
#include <rw.h>
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main()
{
    std::lock_guard<std::mutex> guard(cpuReader::mutex);
    assert(cpuReader::ready());
    assert(cpuPipelineID::get(nullptr) == 0);
    for (uint32_t value : {0u, 1u, 0x53f20098u, 0xffffffffu}) {
        auto *atomic = rw::Atomic::create();
        assert(atomic && cpuPipelineID::get(atomic) == 0);
        unsigned char bytes[64] = {};
        rw::StreamMemory stream;
        stream.open(bytes, sizeof(bytes), sizeof(bytes));
        rw::writeChunkHeader(&stream, rw::ID_EXTENSION, 16);
        rw::writeChunkHeader(&stream, cpuPipelineID::id, 4);
        stream.writeU32(value);
        stream.seek(0, 0);
        assert(rw::Atomic::s_plglist.streamRead(&stream, atomic));
        assert(stream.tell() == 28 && cpuPipelineID::get(atomic) == value);
        auto *clone = atomic->clone();
        assert(clone && cpuPipelineID::get(clone) == value);
        // Size stays four even for zero, matching PC, unlike Android.
        assert(rw::Atomic::s_plglist.streamGetSize(clone) == 16);
        stream.seek(0, 0);
        rw::Atomic::s_plglist.streamWrite(&stream, clone);
        assert(stream.tell() == 28);
        auto *roundtrip = rw::Atomic::create();
        stream.seek(0, 0);
        assert(rw::Atomic::s_plglist.streamRead(&stream, roundtrip));
        assert(cpuPipelineID::get(roundtrip) == value);
        roundtrip->destroy();
        clone->destroy();
        atomic->destroy();
        stream.close();
    }
    // Exercise the registered callback independently: PluginList ignores its
    // return value and advances its own counter using unsigned wire lengths.
    rw::Plugin *plugin = nullptr;
    FORLIST(link, rw::Atomic::s_plglist.plugins) {
        auto *entry = LLLinkGetData(link, rw::Plugin, inParentList);
        if (entry->id == cpuPipelineID::id)
            plugin = entry;
    }
    assert(plugin && plugin->read && plugin->size == 4);
    auto *atomic = rw::Atomic::create();
    assert(atomic);
    for (int length : {-1, 0, 3, 5, 4096}) {
        unsigned char bytes[] = {7, 0, 0, 0};
        rw::StreamMemory stream;
        stream.open(bytes, sizeof(bytes));
        assert(plugin->read(&stream, 4, atomic, plugin->offset, plugin->size));
        assert(cpuPipelineID::get(atomic) == 7);
        stream.seek(0, 0);
        assert(!plugin->read(&stream, length, atomic, plugin->offset, plugin->size));
        assert(stream.tell() == 0 && cpuPipelineID::get(atomic) == 0);
        stream.close();
    }
    unsigned char truncated[] = {7, 0, 0};
    rw::StreamMemory stream;
    stream.open(truncated, sizeof(truncated));
    assert(!plugin->read(&stream, 4, atomic, plugin->offset, plugin->size));
    assert(stream.eof() && cpuPipelineID::get(atomic) == 0);
    stream.close();
    atomic->destroy();
    std::puts("Atomic PipelineID default/read/clone/roundtrip/fixed-size/bounds tests passed");
}

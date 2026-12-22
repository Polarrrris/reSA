#include "pipelineid.h"
#include "scene_plugins.h"
#include <rw.h>
#include <cstring>

namespace cpuPipelineID {
namespace {
rw::int32 pluginOffset = -1;
void *storage(void *object, rw::int32 offset)
{
    return static_cast<char *>(object) + offset;
}
using Pipeline = scenePlugin::Lifecycle<scenePlugin::Pipeline>;
static_assert(sizeof(scenePlugin::Pipeline) == sizeof(uint32_t) && id == scenePlugin::pipelineID, "PipelineID ABI");
rw::Stream *read(rw::Stream *stream, rw::int32 length, void *object, rw::int32 offset, rw::int32)
{
    uint32_t value = 0;
    std::memset(storage(object, offset), 0, sizeof(value));
    if (length != sizeof(value) || stream->read32(&value, sizeof(value)) != sizeof(value))
        return nullptr;
    std::memcpy(storage(object, offset), &value, sizeof(value));
    return stream;
}
rw::int32 size(void *, rw::int32, rw::int32)
{
    return sizeof(uint32_t);
}
// PC has no writer; librw unconditionally calls it for positive sizes.
// Supply a CPU-only writer without changing the PC plugin or its stream path.
rw::Stream *write(rw::Stream *stream, rw::int32 length, void *object, rw::int32 offset, rw::int32)
{
    return length == sizeof(uint32_t) &&
        stream->write32(storage(object, offset), sizeof(uint32_t)) == sizeof(uint32_t) ? stream : nullptr;
}
}
bool attach()
{
    // Register once per engine lifetime, after Engine::init resets the lists.
    pluginOffset = rw::Atomic::registerPlugin(sizeof(uint32_t), id, Pipeline::construct, nullptr, Pipeline::copyRW);
    if (pluginOffset < 0 || rw::Atomic::registerPluginStream(id, read, write, size) < 0) {
        pluginOffset = -1;
        return false;
    }
    return true;
}
uint32_t get(const rw::Atomic *atomic)
{
    uint32_t value = 0;
    if (atomic && pluginOffset >= 0)
        std::memcpy(&value, reinterpret_cast<const char *>(atomic) + pluginOffset, sizeof(value));
    return value;
}
}

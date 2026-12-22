#include "nodename.h"
#include "scene_plugins.h"
#include <rw.h>
#include <cstring>

namespace cpuNodeName {
namespace {
rw::int32 pluginOffset = -1;
char *storage(void *object, rw::int32 offset)
{
    return static_cast<char *>(object) + offset;
}
using Name = scenePlugin::Lifecycle<scenePlugin::Name>;
static_assert(capacity == sizeof(scenePlugin::Name) && id == scenePlugin::nodeName, "NodeName ABI");
rw::Stream *read(rw::Stream *stream, rw::int32 length, void *object, rw::int32 offset, rw::int32)
{
    char *name = storage(object, offset);
    std::memset(name, 0, capacity);
    if (length < 0 || length >= rw::int32(capacity))
        return nullptr;
    if (stream->read8(name, length) != rw::uint32(length)) {
        std::memset(name, 0, capacity);
        return nullptr;
    }
    return stream;
}
rw::int32 size(void *object, rw::int32 offset, rw::int32)
{
    const char *name = storage(object, offset);
    unsigned n = 0;
    while (n < capacity - 1 && name[n]) ++n;
    return n;
}
rw::Stream *write(rw::Stream *stream, rw::int32 length, void *object, rw::int32 offset, rw::int32 bytes)
{
    if (length < 0 || length != size(object, offset, bytes))
        return nullptr;
    return stream->write8(storage(object, offset), length) == rw::uint32(length) ? stream : nullptr;
}
}
bool attach()
{
    // Engine::init resets the plugin list; register once per engine lifetime.
    pluginOffset = rw::Frame::registerPlugin(capacity, id, Name::construct, Name::construct, Name::copyRW);
    return pluginOffset >= 0 && rw::Frame::registerPluginStream(id, read, write, size) >= 0;
}
const char *get(const rw::Frame *frame)
{
    return frame && pluginOffset >= 0 ? reinterpret_cast<const char *>(frame) + pluginOffset : nullptr;
}
}

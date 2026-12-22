#include "ui.h"
#include "reader.h"
#include "nodename.h"
#include "pipelineid.h"
#include "scene_plugins.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
#include <rw.h>

namespace {
// The game owns SDL and the GPU. This engine only decodes CPU data.
struct Reader {
    bool initialized = false, opened = false, started = false;
    bool plugins = false;
    Reader()
    {
        initialized = rw::Engine::init();
        if (initialized) {
            rw::registerHAnimPlugin();
            rw::registerSkinPlugin();
            rw::registerAnisotropyPlugin();
            using namespace scenePlugin;
            plugins = rw::Texture::getPluginOffset(rw::ID_ANISOT) >= 0 &&
                      Lifecycle<Parent<rw::TexDictionary>>::attach<rw::TexDictionary>(txdParent) &&
                      cpuNodeName::attach() &&
                      Lifecycle<AtomicVisibility>::attach<rw::Atomic>(atomicVisibility) &&
                      Lifecycle<FrameVisibility>::attach<rw::Frame>(frameVisibility) &&
                      Lifecycle<ClumpVisibility<rw::Clump>>::attach<rw::Clump>(clumpVisibility) &&
                      cpuPipelineID::attach();
        }
        opened = initialized && plugins && rw::Engine::open(nullptr);
        started = opened && rw::Engine::start();
    }
    ~Reader()
    {
        if (started) {
            rw::Engine::stop();
            // In librw 18532c2 these RW_NULL drivers each allocate a private
            // pipeline on start. Their close callbacks leave it in the slot;
            // Engine::close frees only the shared dummy, not these four.
            // PS2 owns a cached pipeline and must not be included here.
            const unsigned platforms[] = {rw::PLATFORM_XBOX, rw::PLATFORM_D3D8, rw::PLATFORM_D3D9, rw::PLATFORM_WDGL};
            for (unsigned platform : platforms) {
                auto &pipe = rw::engine->driver[platform]->defaultPipeline;
                if (pipe && pipe != rw::engine->dummyDefaultPipeline) {
                    pipe->destroy();
                    pipe = rw::engine->dummyDefaultPipeline;
                }
            }
        }
        if (opened) rw::Engine::close();
        if (initialized) rw::Engine::term();
    }
};

} // namespace

std::mutex cpuReader::mutex;
bool cpuReader::ready()
{
    static Reader reader;
    return reader.started;
}

namespace {
using Bytes = std::vector<uint8_t>;
uint32_t word(const uint8_t *p)
{
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

// librw reads the stored mip length into a buffer sized from the dimensions.
// Admit only the stock single-level PC UI layout, with no palette or plugin data.
int validate(const Bytes &data)
{
    const uint8_t *p = data.data(), *end = p + data.size();
    if (data.size() < 40 || word(p) != rw::ID_TEXDICTIONARY || word(p + 4) != data.size() - 12 ||
        word(p + 12) != rw::ID_STRUCT || word(p + 16) != 4 || (word(p + 24) >> 16) != 2)
        return 0;
    const int count = word(p + 24) & 0xffff;
    if (!count || count > 128)
        return 0;
    p += 28;
    for (int i = 0; i < count; ++i) {
        if (end - p < 128 || word(p) != rw::ID_TEXTURENATIVE || word(p + 12) != rw::ID_STRUCT)
            return 0;
        const uint8_t *native = p + 24;
        const uint32_t format = word(native + 72), fourcc = word(native + 76);
        const uint32_t width = word(native + 80) & 0xffff, height = word(native + 80) >> 16;
        const bool dxt1 = fourcc == 0x31545844 && (format == 0x100 || format == 0x200);
        const bool dxt3 = fourcc == 0x33545844 && format == 0x300;
        const uint32_t sampling = word(native + 4);
        if ((sampling != 0x1101 && sampling != 0x1102) || word(native) != rw::PLATFORM_D3D9 ||
            (!dxt1 && !dxt3) || width < 4 || height < 4 ||
            width > 2048 || height > 2048 || (width % 4) || (height % 4) ||
            !memchr(native + 8, 0, 32) || !memchr(native + 40, 0, 32) ||
            native[84] != 16 || native[85] != 1 || native[86] != 4 || native[87] != (format == 0x200 ? 8 : 9))
            return 0;
        const uint32_t bytes = width * height / (dxt1 ? 2 : 1);
        if (word(native + 88) != bytes || word(p + 16) != 92 + bytes || word(p + 4) != 116 + bytes ||
            end - p < 128 + bytes)
            return 0;
        p += 128 + bytes;
        if (word(p - 12) != rw::ID_EXTENSION || word(p - 8) != 0)
            return 0;
    }
    return end - p == 12 && word(p) == rw::ID_EXTENSION && word(p + 4) == 0 ? count : 0;
}
} // namespace

int LibrwReadUi(const char *path, void *context, UiUpload upload)
{
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(path, "rb"), fclose);
    if (!file || fseek(file.get(), 0, SEEK_END))
        return 0;
    long length = ftell(file.get());
    if (length < 40 || length > 16 * 1024 * 1024)
        return 0;
    rewind(file.get());
    Bytes data(length);
    if (fread(data.data(), 1, length, file.get()) != data.size())
        return 0;
    int count = validate(data);
    if (!count)
        return 0;
    std::lock_guard<std::mutex> guard(cpuReader::mutex);
    if (!cpuReader::ready())
        return 0;
    rw::StreamMemory stream;
    stream.open(data.data(), data.size());
    stream.seek(12);
    auto *dict = rw::TexDictionary::streamRead(&stream);
    stream.close();
    if (!dict)
        return 0;
    int imported = 0;
    FORLIST(link, dict->textures) {
        rw::Texture *tex = rw::Texture::fromDict(link);
        rw::Raster *raster = tex->raster;
        if (!raster || raster->platform != rw::PLATFORM_D3D9)
            break;
        auto *ext = GETD3DRASTEREXT(raster);
        auto *pixels = raster->lock(0, rw::Raster::LOCKREAD);
        if (!pixels)
            break;
        UiMip mip = {tex->name, tex->mask, pixels, uint32_t(rw::d3d::getLevelSize(raster, 0)),
                     ext->format, tex->filterAddressing, raster->width, raster->height, ext->hasAlpha};
        bool ok = upload(context, mip);
        raster->unlock(0);
        if (!ok)
            break;
        ++imported;
    }
    dict->destroy();
    return imported == count ? imported : 0;
}

int LibrwReadWorld(const uint8_t *data, uint32_t length, void *context, WorldUpload upload)
{
    if (!data || !upload || length < 100 || word(data) != rw::ID_STRUCT || word(data + 4) != length - 12)
        return -1;
    const uint8_t *native = data + 12;
    const uint32_t format = word(native + 72), fourcc = word(native + 76);
    const unsigned width = word(native + 80) & 0xffff, height = word(native + 80) >> 16;
    const unsigned levels = native[85];
    const bool dxt1 = fourcc == 0x31545844, dxt3 = fourcc == 0x33545844;
    const bool bgra = native[84] == 32 && levels == 1 &&
        ((fourcc == 21 && format == 0x500 && native[87] == 1) ||
         (fourcc == 22 && format == 0x600 && native[87] == 0));
    const unsigned baseFormat = format & ~0x8000u;
    const bool compressed = native[84] == 16 &&
        ((dxt1 && (baseFormat == 0x100 || baseFormat == 0x200) && (native[87] == 8 || native[87] == 9)) ||
         (dxt3 && baseFormat == 0x300 && native[87] == 9));
    if (word(native) != rw::PLATFORM_D3D9 || (!compressed && !bgra) || native[86] != 4 ||
        width > 2048 || height > 2048 || (width & (width - 1)) || (height & (height - 1)))
        return 0;
    if (!width || !height || !levels || levels > 12 || !memchr(native + 8, 0, 32) || !memchr(native + 40, 0, 32))
        return -1;
    if ((levels > 1) != bool(format & 0x8000))
        return 0;
    // Validate every byte count before invoking librw, which copies stored
    // sizes into allocations computed from the dimensions, not the stream.
    uint32_t sizes[12];
    unsigned sourceLevel[12];
    uint32_t pos = 100;
    unsigned w = width, h = height;
    for (unsigned i = 0; i < levels; ++i) {
        const uint32_t bytes = bgra ? w * h * 4 : ((w + 3) / 4) * ((h + 3) / 4) * (dxt1 ? 8u : 16u);
        if (length - pos < 4)
            return -1;
        const uint32_t stored = word(data + pos);
        if (stored > length - pos - 4)
            return -1;
        // Some PC TXDs omit the last sub-block mips. RWMBR uploads the
        // prefix of the last populated level again, not uninitialized data.
        if (stored == bytes)
            sourceLevel[i] = i;
        else if (!stored && i && (w < 4 || h < 4) && bytes <= sizes[i - 1])
            sourceLevel[i] = sourceLevel[i - 1];
        else
            return -1;
        sizes[i] = bytes;
        pos += 4 + stored;
        if (w == 1 && h == 1 && i + 1 != levels)
            return -1;
        if (i + 1 < levels) {
            w = w > 1 ? w / 2 : 1;
            h = h > 1 ? h / 2 : 1;
        }
    }
    if (pos != length || (levels > 1 && (w != 1 || h != 1)))
        return 0;
    std::lock_guard<std::mutex> guard(cpuReader::mutex);
    if (!cpuReader::ready())
        return -1;
    rw::StreamMemory stream;
    stream.open(const_cast<uint8_t *>(data), length);
    auto *tex = rw::Texture::streamReadNative(&stream);
    const bool consumed = stream.tell() == length;
    stream.close();
    if (!tex)
        return -1;
    rw::Raster *raster = tex->raster;
    bool ok = consumed && raster && raster->platform == rw::PLATFORM_D3D9 &&
              raster->getNumLevels() == int(levels);
    for (unsigned i = 0; ok && i < levels; ++i) {
        if (rw::d3d::getLevelSize(raster, i) != int(sizes[i])) {
            ok = false;
            break;
        }
        auto *pixels = raster->lock(sourceLevel[i], rw::Raster::LOCKREAD);
        if (!pixels) {
            ok = false;
            break;
        }
        auto *ext = GETD3DRASTEREXT(raster);
        UiMip mip = {tex->name, tex->mask, pixels, sizes[i], ext->format, tex->filterAddressing,
                     int((width >> i) ? width >> i : 1), int((height >> i) ? height >> i : 1), ext->hasAlpha};
        ok = upload(context, mip, i, levels);
        raster->unlock(sourceLevel[i]);
    }
    tex->destroy();
    return ok ? int(levels) : -1;
}

// Assemble the CPU reader's validated clump graph without a second PC clump
// or atomic reader. Host materials, rights and stream extensions still run
// in file order. A borrowed librw pointer is never installed in the game.
#include "scene.h"
#include <rwcore.h>
#include <rpworld.h>
#include <cstring>

extern "C" {
#ifdef GTASA_LIBRW_OBJECT_ABI
#include "registry.h"
#else
extern RwPluginRegistry clumpTKList;
#endif
int PortLibrwAtomic(RwStream *, RwUInt32, RwInt32 *, RwInt32 *, RwInt32 *);
RwBool PortLibrwAtomicPlugins(RwStream *, RpAtomic *);
}

namespace {
struct Build {
    RpClump *clump = nullptr;
    rwFrameList frames = {};
    RpGeometry *geometry[128] = {};
    unsigned loaded = 0;

    ~Build()
    {
        // Each attached atomic has already retained its own geometry.
        while (loaded) RpGeometryDestroy(geometry[--loaded]);
        if (frames.frames) _rwFrameListDeinitialize(&frames);
        if (clump) RpClumpDestroy(clump);
    }

    bool read(RwStream *stream, const LibrwScene &scene, unsigned lights)
    {
        clump = RpClumpCreate();
        if (!clump || !RwStreamSkip(stream, 24 + 12)) return false; // STRUCT and FRAMELIST header
        rwFrameList list = {};
        if (!_rwFrameListStreamRead(stream, &list)) return false;
        frames = list;
        if (frames.numFrames <= 0 || !frames.frames || !frames.frames[0]) return false;
        RpClumpSetFrame(clump, frames.frames[0]);
        if (uint32_t(frames.numFrames) != scene.frameCount || !RwStreamSkip(stream, 12 + 16)) return false;
        for (; loaded < scene.geometryCount; ++loaded) {
            if (!RwStreamSkip(stream, 12)) return false; // GEOMETRY header
            geometry[loaded] = RpGeometryStreamRead(stream);
            if (!geometry[loaded]) return false;
        }
        for (unsigned i = 0; i < scene.atomicCount; ++i) {
            RwInt32 frame, mesh, flags;
            if (!RwStreamSkip(stream, 24) || PortLibrwAtomic(stream, 16, &frame, &mesh, &flags) != 1 ||
                uint32_t(frame) >= scene.frameCount || uint32_t(mesh) >= loaded) return false;
            RpAtomic *atom = RpAtomicCreate();
            if (!atom) return false;
            RpAtomicSetFlags(atom, flags);
            RpAtomicSetFrame(atom, frames.frames[frame]);
            RpAtomicSetGeometry(atom, geometry[mesh], 0);
            if (!PortLibrwAtomicPlugins(stream, atom)) {
                RpAtomicDestroy(atom);
                return false;
            }
            RpClumpAddAtomic(clump, atom);
        }
        for (unsigned i = 0; i < lights; ++i) {
            RwInt32 frame;
            if (!RwStreamSkip(stream, 12) || !RwStreamReadInt32(stream, &frame, sizeof(frame)) ||
                uint32_t(frame) >= scene.frameCount || !RwStreamSkip(stream, 12)) return false;
            RpLight *light = RpLightStreamRead(stream);
            if (!light) return false;
            RpLightSetFrame(light, frames.frames[frame]);
            RpClumpAddLight(clump, light);
        }
#ifdef GTASA_LIBRW_OBJECT_ABI
        return _rwPluginRegistryReadDataChunks(LibrwRpClumpRegistry(), stream, clump) != nullptr;
#else
        return _rwPluginRegistryReadDataChunks(&clumpTKList, stream, clump) != nullptr;
#endif
    }
};
}

RpClump *PortLibrwAssemble(RwStream *stream, const LibrwScene &scene)
{
    auto &memory = stream->Type.memory;
    const uint32_t start = memory.position, limit = memory.nSize;
    if (start < 12 || start > limit || limit - start < 24 || !scene.frameCount || scene.frameCount > 128 ||
        !scene.geometryCount || scene.geometryCount > 128 || !scene.atomicCount || scene.atomicCount > 128)
        return nullptr;
    // The CPU preflight accepts only a 12-byte count record and no cameras.
    // Bound all legacy extension reads to this model, not the rest of the archive.
    uint32_t length, lights;
    std::memcpy(&length, memory.memBlock + start - 8, 4);
    std::memcpy(&lights, memory.memBlock + start + 16, 4);
    if (length > limit - start || length < 24 || lights > 128) return nullptr;
    memory.nSize = start + length;
    Build build;
    const bool complete = build.read(stream, scene, lights) && memory.position == start + length;
    memory.nSize = limit;
    if (!complete) return nullptr;
    RpClump *result = build.clump;
    build.clump = nullptr;
    return result;
}

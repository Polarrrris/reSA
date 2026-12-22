#include "scene.h"
#include "scene_plugins.h"
#include "host_objects.h"
#include <rwcore.h>
#include <rpworld.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

RpClump *PortLibrwAssemble(RwStream *, const LibrwScene &);

namespace {
// Match both stream identity and cursor: nested reads must never use our data.
struct Import {
    RwStream *stream;
    RwUInt32 start;
    const LibrwScene *scene;
    RpClump *clump;
    uint32_t frame, geometry, atomic, hierarchy, skin, name, pipeline;
};
thread_local Import *current;

bool assemble(void *context, const LibrwScene &scene)
{
    Import &dst = *static_cast<Import *>(context);
    Import *outer = current;
    dst.scene = &scene;
    current = &dst;
    dst.clump = PortLibrwAssemble(dst.stream, scene);
    current = outer;
    dst.scene = nullptr;
    if (!dst.clump)
        return false;
    if (dst.frame != scene.frameCount || dst.geometry != scene.geometryCount || dst.atomic != scene.atomicCount ||
        dst.hierarchy != scene.hierarchyCount || dst.skin != scene.skinCount ||
        dst.name != scene.nameCount || dst.pipeline != scene.pipelineCount) {
        RpClumpDestroy(dst.clump);
        dst.clump = nullptr;
        return false;
    }
    if (getenv("GTASA_PORT_TRACE")) {
        static thread_local unsigned loaded, hierarchies, multiple, skinned, animated, vehicles;
        static thread_local bool named, pipelined;
        if (!loaded)
            fprintf(stderr, "librw-scene: CPU clump graph assembled\n");
        if (dst.name && !named) {
            fprintf(stderr, "librw-scene: NodeName (%u frame names)\n", dst.name);
            named = true;
        }
        if (dst.pipeline && !pipelined) {
            fprintf(stderr, "librw-scene: PipelineID (%u atomic IDs)\n", dst.pipeline);
            pipelined = true;
        }
        if (scene.skinCount && ++skinned == 1)
            fprintf(stderr, "librw-scene: skin (%u bones, %u used, %u weights, %u vertices)\n",
                    scene.skins[0].bones, scene.skins[0].used, scene.skins[0].weights, scene.skins[0].vertices);
        if (scene.hierarchyCount && ++animated == 1)
            fprintf(stderr, "librw-scene: HAnim (%u frame plugins)\n", scene.hierarchyCount);
        if (scene.collisionOffset && ++vehicles == 1)
            fprintf(stderr, "librw-scene: vehicle (%u frames, %u atomics, PC collision)\n",
                    scene.frameCount, scene.atomicCount);
        if (scene.frameCount > 1 && ++hierarchies == 1)
            fprintf(stderr, "librw-scene: imported hierarchy (%u frames)\n", scene.frameCount);
        if (scene.atomicCount > 1 && ++multiple == 1)
            fprintf(stderr, "librw-scene: imported multi-atomic (%u frames, %u geometries, %u atomics)\n",
                    scene.frameCount, scene.geometryCount, scene.atomicCount);
        ++loaded;
        if (!(loaded & (loaded - 1)))
            fprintf(stderr, "librw-scene: loaded %u model clumps (last: %u frames, %u atomics)\n",
                    loaded, scene.frameCount, scene.atomicCount);
    }
    return true;
}
} // namespace

bool PortLibrwSceneEnabled()
{
    static const char *setting = getenv("GTASA_LIBRW_SCENE");
    static const bool enabled = setting && !strcmp(setting, "1");
    return enabled;
}

int PortLibrwObjectsEnabled()
{
    static const char *setting = getenv("GTASA_LIBRW_OBJECTS");
    static const bool enabled = PortLibrwSceneEnabled() && setting && !strcmp(setting, "1");
    return enabled;
}

RpClump *PortLibrwClump(RwStream *stream, bool allowStatic)
{
    static const char *rig = getenv("GTASA_LIBRW_RIG");
    static const bool extended = rig && !strcmp(rig, "1");
    if (!PortLibrwSceneEnabled() || (!allowStatic && !extended) || stream->type != rwSTREAMMEMORY)
        return RpClumpStreamRead(stream);
    const auto &mem = stream->Type.memory;
    if (!mem.memBlock || mem.position < 12 || mem.position > mem.nSize)
        return nullptr;
    Import dst = {};
    dst.stream = stream;
    dst.start = mem.position - 12;
    const int result = LibrwReadClumpPlugins(mem.memBlock + dst.start, mem.nSize - dst.start, &dst, assemble, extended);
    if (!result)
        return RpClumpStreamRead(stream);
    if (result < 0) {
        fprintf(stderr, "librw-scene: invalid clump or failed import\n");
        return nullptr;
    }
    return dst.clump;
}

// Native plugin callbacks run in file order after their parent data. Match
// the exact payload before consuming it; no borrowed pointers survive import.
int PortLibrwNodeName(RwStream *stream, RwInt32 length, char *dst, RwInt32 capacity)
{
    if (!current || current->stream != stream)
        return 0;
    const auto &scene = *current->scene;
    if (current->frame != scene.frameCount || current->name >= scene.nameCount)
        return -1;
    const auto &name = scene.names[current->name];
    if (length < 0 || length >= capacity || uint32_t(length) != name.bytes ||
        stream->Type.memory.position != current->start + name.offset || !RwStreamSkip(stream, name.bytes))
        return -1;
    memcpy(dst, name.value, name.bytes);
    dst[name.bytes] = '\0';
    ++current->name;
    return 1;
}

int PortLibrwPipelineID(RwStream *stream, RwInt32 length, char *dst, RwInt32 capacity)
{
    if (!current || current->stream != stream)
        return 0;
    const auto &scene = *current->scene;
    if (current->pipeline >= scene.pipelineCount)
        return -1;
    const auto &id = scene.pipelines[current->pipeline];
    if (current->atomic != id.atomic + 1 || length != int(sizeof(id.value)) || length != capacity ||
        stream->Type.memory.position != current->start + id.offset || !RwStreamSkip(stream, length))
        return -1;
    memcpy(dst, &id.value, sizeof(id.value));
    ++current->pipeline;
    return 1;
}

extern "C" int PortLibrwHAnim(RwStream *stream, RwInt32 length, const LibrwHAnim **out)
{
    if (!current || current->stream != stream)
        return 0;
    const auto &scene = *current->scene;
    if (current->hierarchy >= scene.hierarchyCount || current->frame != scene.frameCount)
        return -1;
    const auto &h = scene.hierarchies[current->hierarchy];
    if (length != int(h.bytes) || stream->Type.memory.position != current->start + h.offset ||
        !RwStreamSkip(stream, h.bytes))
        return -1;
    ++current->hierarchy;
    *out = &h;
    return 1;
}

extern "C" int PortLibrwSkin(RwStream *stream, RwInt32 length, RwUInt32 vertices, const LibrwSkin **out)
{
    static_assert(sizeof(RwMatrix) == 64 && sizeof(RwReal) == 4, "Unexpected skin layout");
    if (!current || current->stream != stream)
        return 0;
    const auto &scene = *current->scene;
    if (current->skin >= scene.skinCount)
        return -1;
    const auto &s = scene.skins[current->skin];
    if (length != int(s.bytes) || s.geometry + 1 != current->geometry || vertices != s.vertices ||
        stream->Type.memory.position != current->start + s.offset || !RwStreamSkip(stream, s.bytes))
        return -1;
    ++current->skin;
    *out = &s;
    return 1;
}

extern "C" int PortLibrwFrame(RwStream *stream, void *dst, RwUInt32 bytes)
{
    static_assert(sizeof(LibrwFrame) == 56 && sizeof(RwV3d) == 12, "Unexpected frame layout");
    if (!current || current->stream != stream)
        return 0;
    const auto &scene = *current->scene;
    if (bytes != sizeof(LibrwFrame) || current->frame >= scene.frameCount ||
        stream->Type.memory.position != current->start + scene.frameData + current->frame * bytes ||
        !RwStreamSkip(stream, bytes))
        return -1;
    memcpy(dst, &scene.frames[current->frame++], bytes);
    return 1;
}

extern "C" int PortLibrwGeometry(RwStream *stream, RpGeometry *g)
{
    static_assert(sizeof(RpTriangle) == 8 && sizeof(RwV3d) == 12 && sizeof(RwSphere) == 16 &&
                  sizeof(RwRGBA) == 4 && sizeof(RwTexCoords) == 8 && rwMAXTEXTURECOORDS == 8,
                  "Unexpected PC vertex layout");
    if (!current || current->stream != stream)
        return 0;
    const auto &scene = *current->scene;
    if (current->frame != scene.frameCount || current->geometry >= scene.geometryCount)
        return -1;
    const auto &s = scene.geometries[current->geometry];
    if (stream->Type.memory.position != current->start + s.geometryData ||
        g->numVertices != int(s.vertices) || g->numTriangles != int(s.triangles) ||
        g->numTexCoordSets != int(s.uvSets) || g->numMorphTargets != 1 ||
        bool(g->preLitLum) != bool(s.colors) || bool(g->morphTarget->normals) != bool(s.normals))
        return -1;
    if (s.colors)
        memcpy(g->preLitLum, s.colors, s.vertices * sizeof(RwRGBA));
    for (unsigned i = 0; i < s.uvSets; ++i)
        memcpy(g->texCoords[i], s.uv[i], s.vertices * sizeof(RwTexCoords));
    memcpy(g->triangles, s.faces, s.triangles * sizeof(RpTriangle));
    memcpy(&g->morphTarget->boundingSphere, s.sphere, sizeof(RwSphere));
    memcpy(g->morphTarget->verts, s.positions, s.vertices * sizeof(RwV3d));
    if (s.normals)
        memcpy(g->morphTarget->normals, s.normals, s.vertices * sizeof(RwV3d));
    ++current->geometry;
    return RwStreamSkip(stream, s.geometryEnd - s.geometryData) ? 1 : -1;
}

extern "C" int PortLibrwAtomic(RwStream *stream, RwUInt32 bytes, RwInt32 *frame, RwInt32 *geometry, RwInt32 *flags)
{
    if (!current || current->stream != stream)
        return 0;
    const auto &scene = *current->scene;
    if (current->geometry != scene.geometryCount || current->atomic >= scene.atomicCount || bytes != 16)
        return -1;
    const auto &a = scene.atomics[current->atomic];
    if (stream->Type.memory.position != current->start + a.offset || !RwStreamSkip(stream, bytes))
        return -1;
    *frame = a.frame;
    *geometry = a.geometry;
    *flags = a.flags;
    ++current->atomic;
    return 1;
}

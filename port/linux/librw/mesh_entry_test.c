#include "mesh_entry.h"
#include "resources_abi.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static struct MeshEngine {
    RwGlobals globals;
    rwResourcesGlobals resources;
    rpMeshGlobals mesh;
} engine;
static struct {
    RpMeshHeader header;
    RpMesh meshes[3];
} source;
static RpMaterial materials[3];
static RxVertexIndex indices[][3] = {{7, 9, 8}, {65535, 0, 7}, {12, 12, 12}};
static RwUInt32 primitives[7] = {[rwPRIMTYPETRILIST] = 42};
static int allocations, failAt, live, calls, rejectAt, created, deleted, updates;
static void *expected;
static RwBool updating;

static void *allocate(size_t size, RwUInt32 hint)
{
    (void)hint;
    if (++allocations == failAt) return NULL;
    void *p = malloc(size);
    assert(p);
    ++live;
    return memset(p, 0xa5, size);
}

static void release(void *p)
{
    assert(p && live > 0);
    --live;
    free(p);
}

static void drop(u_native ref)
{
    ++deleted;
    assert(deleted <= created && ref == (u_native)deleted);
}

static void destroy(RwResEntry *entry)
{
    assert(*entry->ownerRef == entry);
    LibrwMeshDestroy(entry, drop);
}

static RwBool instance(void *object, RxOpenGLMeshInstanceData *mesh, RwBool arrays, RwBool reinstance)
{
    int i = calls++;
    assert(i < 3 && object == expected && arrays && reinstance == updating);
    assert(mesh->material == materials + i && mesh->primType == 42);
    if (source.header.flags & rpMESHHEADERUNINDEXED) {
        assert(!mesh->indexData && !mesh->numIndices && mesh->numVertices == 3);
        assert(mesh->minVertexIdx == (RwUInt32)i * 3);
    } else {
        static const RwUInt32 first[] = {7, 0, 12}, count[] = {3, 65536, 1};
        assert(mesh->numVertices == count[i] && mesh->minVertexIdx == first[i]);
        assert(mesh->indexData != indices[i] && mesh->numIndices == 3);
        for (int j = 0; j < 3; ++j) assert(mesh->indexData[j] == indices[i][j] - first[i]);
    }
    if (updating) {
        assert(mesh->emuArrayRef);
    } else {
        assert(!mesh->emuArrayRef && !mesh->vertexBufferRef && !mesh->indexBufferRef);
        mesh->emuArrayRef = ++created; /* A rejecting callback can already own a GPU array. */
    }
    return calls != rejectAt;
}

static RwBool wrapped(void *object, RwResEntry *entry, const RpMeshHeader *header,
                      RwBool arrays, RxOpenGLAllInOneInstanceCallBack cb)
{
    assert(cb == instance);
    ++updates;
    updating = TRUE;
    RwBool result = LibrwMeshReinstance(object, entry, header, arrays, cb);
    updating = FALSE;
    return result;
}

void meshEntryTest(void)
{
    void *saved = RwEngineInstance;
    RwModuleInfo savedModule = meshModule;
    RwEngineInstance = &engine;
    engine.globals.memoryFuncs.rwmalloc = allocate;
    engine.globals.memoryFuncs.rwfree = release;
    meshModule.globalsOffset = offsetof(struct MeshEngine, mesh);
    engine.mesh.meshFlagsToPrimType[0] = rwPRIMTYPETRILIST;
    int offset = offsetof(struct MeshEngine, resources);
    assert(RwResourcesSetArenaSize(4096));
    assert(_rwResourcesOpen(&engine, offset, sizeof(engine.resources)) && live == 1);
    source.header = (RpMeshHeader){.numMeshes = 3, .serialNum = 7, .totalIndicesInMesh = 9};
    for (int i = 0; i < 3; ++i) source.meshes[i] = (RpMesh){indices[i], 3, materials + i};
    RpGeometry geometry = {.numMorphTargets = 1, .mesh = &source.header, .lockedSinceLastInst = 1};
    RpAtomic atomic = {.geometry = &geometry};
    RpWorldSector sector = {.mesh = &source.header};
    _rxOpenGLAllInOnePrivateData pipe = {.instanceDLandVA = TRUE, .instanceCB = instance, .reinstanceCB = wrapped};
    expected = &atomic;
    for (int i = 1; i <= 3; ++i) {
        calls = 0;
        failAt = allocations + i;
        assert(!LibrwMeshAtomic(&atomic, &pipe, primitives, destroy));
        assert(calls == i - 1 && !geometry.repEntry && live == 1 && deleted == created);
        failAt = 0;
        calls = 0;
        rejectAt = i;
        assert(!LibrwMeshAtomic(&atomic, &pipe, primitives, destroy));
        assert(calls == i && !geometry.repEntry && live == 1 && deleted == created);
        assert(geometry.lockedSinceLastInst && !RwResourcesGetArenaUsage());
        rejectAt = 0;
    }
    calls = 0;
    RwResEntry *entry = LibrwMeshAtomic(&atomic, &pipe, primitives, destroy);
    assert(entry && entry == geometry.repEntry && entry->owner == &geometry && !atomic.repEntry);
    assert(calls == 3 && !geometry.lockedSinceLastInst && live == 4);
    RxOpenGLResEntryHeader *h = (RxOpenGLResEntryHeader *)(entry + 1);
    assert(h->serialNumber == 7 && h->numMeshes == 3);
    assert(sizeof(void *) != 8 || (char *)(h + 1) - (char *)entry == 56);
    calls = 0;
    assert(LibrwMeshAtomic(&atomic, &pipe, primitives, destroy) == entry && updates == 1 && !calls);
    geometry.lockedSinceLastInst = 1;
    assert(LibrwMeshAtomic(&atomic, &pipe, primitives, destroy) == entry && updates == 2 && calls == 3);
    assert(!geometry.lockedSinceLastInst && live == 4);
    geometry.lockedSinceLastInst = 1;
    calls = 0;
    rejectAt = 2;
    assert(!LibrwMeshAtomic(&atomic, &pipe, primitives, destroy));
    assert(calls == 2 && updates == 3 && geometry.lockedSinceLastInst && !geometry.repEntry);
    assert(live == 1 && created == deleted);

    rejectAt = calls = 0;
    geometry.numMorphTargets = 2;
    entry = LibrwMeshAtomic(&atomic, &pipe, primitives, destroy);
    assert(entry && entry == atomic.repEntry && entry->owner == &atomic && !geometry.repEntry);
    ++source.header.serialNum;
    calls = 0;
    assert(LibrwMeshAtomic(&atomic, &pipe, primitives, destroy) && calls == 3 && updates == 3);
    assert(live == 4 && RwResourcesFreeResEntry(atomic.repEntry) && !atomic.repEntry && live == 1);
    expected = &sector;
    source.header.flags = rpMESHHEADERUNINDEXED;
    calls = 0;
    entry = LibrwMeshSector(&sector, &pipe, primitives, destroy);
    assert(entry && entry == sector.repEntry && entry->owner == &sector && live == 1 && calls == 3);
    assert(LibrwMeshSector(&sector, &pipe, primitives, destroy) == entry && updates == 3 && calls == 3);
    assert(_rwResourcesClose(&engine, offset, sizeof(engine.resources)));
    assert(!sector.repEntry && !live && created == deleted);
    meshModule = savedModule;
    RwEngineInstance = saved;
}

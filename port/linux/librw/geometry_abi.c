#include "math_abi.h"
#include "engine_abi.h"
#include "graph_abi.h"
#include "materials_abi.h"
#include "registry.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

static LibrwGeometryHost meshes;
void LibrwBindGeometry(const LibrwGeometryHost *host)
{
    meshes = host ? *host : (LibrwGeometryHost){0};
}

static void *allocate(LibrwObjectStore *store, RwUInt32 bytes)
{
    return store ? LibrwObjectResize(store, NULL, bytes) : meshes.allocate(bytes);
}

static void release(LibrwObjectStore *store, void *ptr)
{
    if (store) LibrwObjectFree(store, ptr);
    else meshes.release(ptr);
}

GRAPH_ABI RpGeometry *RpGeometryTriangleSetMaterial(RpGeometry *g, RpTriangle *t, RpMaterial *m)
{
    if (!m) {
        t->matIndex = UINT16_MAX;
        return g;
    }
    int index = _rpMaterialListFindMaterialIndex(&g->matList, m);
    if (index < 0 && g->matList.numMaterials < UINT16_MAX) index = _rpMaterialListAppendMaterial(&g->matList, m);
    if (index < 0 || index >= UINT16_MAX) return NULL;
    t->matIndex = (RwUInt16)index;
    return g;
}

GRAPH_ABI RpMaterial *RpGeometryTriangleGetMaterial(const RpGeometry *g, const RpTriangle *t)
{
    return t->matIndex == UINT16_MAX || t->matIndex >= g->matList.numMaterials ? NULL : g->matList.materials[t->matIndex];
}

GRAPH_ABI const RpGeometry *RpGeometryTriangleSetVertexIndices(const RpGeometry *g, RpTriangle *t,
                                                              RwUInt16 a, RwUInt16 b, RwUInt16 c)
{
    t->vertIndex[0] = a;
    t->vertIndex[1] = b;
    t->vertIndex[2] = c;
    return g;
}

GRAPH_ABI RpGeometry *RpGeometryForAllMaterials(RpGeometry *g, RpMaterialCallBack visit, void *data)
{
    int count = g->matList.numMaterials;
    for (int i = 0; i < count; ++i)
        if (!visit(g->matList.materials[i], data)) break;
    return g;
}

GRAPH_ABI RpGeometry *RpGeometryLock(RpGeometry *g, RwInt32 mode)
{
    g->lockedSinceLastInst |= mode;
    if ((mode & rpGEOMETRYLOCKPOLYGONS) && g->mesh) {
        meshes.destroyMesh(g->mesh);
        g->mesh = NULL;
    }
    return g;
}

/* Geometry and sector windows share the reader topology builder. */
GRAPH_ABI RpGeometry *RpGeometryUnlock(RpGeometry *g)
{
    if (g->mesh) return g;
    if (!meshes.createBuildMesh || !meshes.addTriangle || !meshes.destroyBuildMesh ||
        !meshes.optimiseMesh || !meshes.allocate || !meshes.release) return NULL;
    if (g->numTriangles < 0 || g->numVertices < 0 ||
        (size_t)g->numTriangles > UINT32_MAX / sizeof(RpBuildMeshTriangle)) return NULL;

    typedef struct MaterialKeys {
        RwTexture *texture;
        RwRaster *raster;
        RxPipeline *pipeline;
    } MaterialKeys;
    MaterialKeys *keys = NULL;
    unsigned textures = 0, rasters = 0, pipelines = 0;
    if (g->numTriangles) {
        /* Native geometries must already carry a mesh; never read absent CPU arrays. */
        if ((g->flags & rpGEOMETRYNATIVE) || !g->triangles || !g->matList.materials ||
            g->matList.numMaterials <= 0 || g->matList.numMaterials > UINT16_MAX) return NULL;
        RwUInt32 bytes = (RwUInt32)((size_t)g->matList.numMaterials * sizeof(*keys));
        keys = meshes.allocate(bytes);
        if (!keys) {
            if (meshes.outOfMemory) meshes.outOfMemory(bytes);
            return NULL;
        }
    }
    RpBuildMesh *build = meshes.createBuildMesh((RwUInt32)g->numTriangles);
    if (!build) {
        if (keys) meshes.release(keys);
        return NULL;
    }
    for (int i = 0; i < g->numTriangles; ++i) {
        const RpTriangle *t = &g->triangles[i];
        if (t->matIndex == UINT16_MAX || t->matIndex >= g->matList.numMaterials ||
            t->vertIndex[0] >= g->numVertices || t->vertIndex[1] >= g->numVertices ||
            t->vertIndex[2] >= g->numVertices) goto failed;
        RpMaterial *m = g->matList.materials[t->matIndex];
        if (!m) goto failed;
        RwTexture *texture = m->texture;
        RwRaster *raster = texture ? texture->raster : NULL;
        RxPipeline *pipeline = m->pipeline;
        unsigned ti = 0, ri = 0, pi = 0;
        while (ti < textures && keys[ti].texture != texture) ++ti;
        if (ti == textures) keys[textures++].texture = texture;
        while (ri < rasters && keys[ri].raster != raster) ++ri;
        if (ri == rasters) keys[rasters++].raster = raster;
        while (pi < pipelines && keys[pi].pipeline != pipeline) ++pi;
        if (pi == pipelines) keys[pipelines++].pipeline = pipeline;
        if (!meshes.addTriangle(build, m, t->vertIndex[0], t->vertIndex[1], t->vertIndex[2],
                                t->matIndex, (RwUInt16)ti, (RwUInt16)ri, (RwUInt16)pi)) goto failed;
    }
    if (keys) meshes.release(keys);
    RpMeshHeader *mesh = meshes.optimiseMesh(build, (g->flags & rpGEOMETRYTRISTRIP) ? rpMESHHEADERTRISTRIP : 0);
    if (!mesh) {
        meshes.destroyBuildMesh(build);
        return NULL;
    }
    g->mesh = mesh;
    /* The renderer, not unlock, consumes lockedSinceLastInst. */
    return g;

failed:
    if (keys) meshes.release(keys);
    meshes.destroyBuildMesh(build);
    return NULL;
}

/* Headers precede all vertex arrays. Rebuild pointers only after the entire
 * replacement is allocated, so a rejected resize leaves every old view valid. */
static RwBool rebuildMorphs(RpGeometry *g, int count, int omit)
{
    size_t vertices = (g->flags & rpGEOMETRYNATIVE) ? 0 : (size_t)g->numVertices;
    size_t vectors = vertices * ((g->flags & rpGEOMETRYNORMALS) ? 2 : 1);
    size_t stride = sizeof(RpMorphTarget) + vectors * sizeof(RwV3d);
    if (count < 1 || (size_t)count > INT_MAX / stride) return FALSE;
    RwUInt32 bytes = (RwUInt32)(count * stride);
    RpMorphTarget *targets = allocate(meshes.morphStore, bytes);
    if (!targets) {
        meshes.outOfMemory(bytes);
        return FALSE;
    }
    RwV3d *data = (RwV3d *)(targets + count);
    for (int i = 0; i < count; ++i) {
        int old = omit >= 0 && i >= omit ? i + 1 : i;
        RpMorphTarget *t = targets + i;
        *t = (RpMorphTarget){.parentGeom = g};
        if (vertices) {
            t->verts = data;
            if (vectors > vertices) t->normals = data + vertices;
        }
        if (old < g->numMorphTargets) {
            const RpMorphTarget *previous = &g->morphTarget[old];
            t->boundingSphere = previous->boundingSphere;
            if (t->verts && previous->verts) memcpy(t->verts, previous->verts, vertices * sizeof(*data));
            if (t->normals && previous->normals) memcpy(t->normals, previous->normals, vertices * sizeof(*data));
        }
        data += vectors;
    }
    if (g->morphTarget) release(meshes.morphStore, g->morphTarget);
    g->morphTarget = targets;
    g->numMorphTargets = count;
    return TRUE;
}

GRAPH_ABI RwInt32 RpGeometryAddMorphTargets(RpGeometry *g, RwInt32 count)
{
    int old = g->numMorphTargets;
    if (count <= 0 || old < 0 || count > INT_MAX - old || !rebuildMorphs(g, old + count, -1)) return -1;
    return old;
}

GRAPH_ABI RwInt32 RpGeometryAddMorphTarget(RpGeometry *g) { return RpGeometryAddMorphTargets(g, 1); }

GRAPH_ABI RpGeometry *RpGeometryRemoveMorphTarget(RpGeometry *g, RwInt32 index)
{
    if (index < 0 || index >= g->numMorphTargets || (g->flags & rpGEOMETRYNATIVE)) return NULL;
    return rebuildMorphs(g, g->numMorphTargets - 1, index) ? g : NULL;
}

/* Internal CPU-reader square root; supplied by the reader math module. */

GRAPH_ABI const RpMorphTarget *RpMorphTargetCalcBoundingSphere(const RpMorphTarget *target,
                                                              RwSphere *boundingSphere)
{
    if (!target || !boundingSphere || !target->parentGeom) return NULL;
    const RwInt32 count = target->parentGeom->numVertices;
    const RwV3d *verts = target->verts;
    /* The SDK requires at least one CPU vertex; reject absent arrays safely. */
    if (count <= 0 || !verts) return NULL;

    RwV3d inf = verts[0], sup = verts[0];
    for (RwInt32 i = 1; i < count; ++i) {
        if (inf.x > verts[i].x) inf.x = verts[i].x;
        if (inf.y > verts[i].y) inf.y = verts[i].y;
        if (inf.z > verts[i].z) inf.z = verts[i].z;
        if (sup.x < verts[i].x) sup.x = verts[i].x;
        if (sup.y < verts[i].y) sup.y = verts[i].y;
        if (sup.z < verts[i].z) sup.z = verts[i].z;
    }

    /* Preserve the SDK's float operation order and radius padding. */
    RwSphere sphere;
    sphere.center.x = (inf.x + sup.x) * 0.5f;
    sphere.center.y = (inf.y + sup.y) * 0.5f;
    sphere.center.z = (inf.z + sup.z) * 0.5f;
    RwReal maxRadSq = 0.0f;
    for (RwInt32 i = 0; i < count; ++i) {
        RwV3d delta = {verts[i].x - sphere.center.x,
                       verts[i].y - sphere.center.y,
                       verts[i].z - sphere.center.z};
        RwReal radSq = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
        if (radSq > maxRadSq) maxRadSq = radSq;
    }
    if (maxRadSq > 0.0f) maxRadSq = ReaderRoot(maxRadSq);
    sphere.radius = maxRadSq * 1.001f;
    *boundingSphere = sphere;
    return target;
}

static void releaseGeometry(RpGeometry *g, RwBool constructed)
{
    if (g->repEntry) RwResourcesFreeResEntry(g->repEntry);
    RpGeometryLock(g, rpGEOMETRYLOCKALL);
    if (constructed) LibrwRegistryDestroy(meshes.plugins, g);
    if (g->morphTarget) release(meshes.morphStore, g->morphTarget);
    g->morphTarget = NULL;
    _rpMaterialListDeinitialize(&g->matList);
    release(meshes.geometryStore, g);
}

GRAPH_ABI RpGeometry *RpGeometryCreate(RwInt32 vertices, RwInt32 triangles, RwUInt32 format)
{
    if (!meshes.plugins || vertices < 0 || triangles < 0) return NULL;
    if (vertices > UINT16_MAX) {
        meshes.tooManyVertices();
        return NULL;
    }
    unsigned sets = (format >> 16) & 0xff;
    if (!sets) sets = format & rpGEOMETRYTEXTURED2 ? 2 : !!(format & rpGEOMETRYTEXTURED);
    if (sets > rwMAXTEXTURECOORDS) return NULL;
    RwUInt32 flags = format & (rpGEOMETRYFLAGSMASK | rpGEOMETRYNATIVEFLAGSMASK);
    flags &= ~(rpGEOMETRYTEXTURED | rpGEOMETRYTEXTURED2);
    if (sets) flags |= sets == 1 ? rpGEOMETRYTEXTURED : rpGEOMETRYTEXTURED2;
    const size_t base = meshes.plugins->sizeOfStruct;
    size_t bytes = base;
    if (!(flags & rpGEOMETRYNATIVE)) {
        if (flags & rpGEOMETRYPRELIT) bytes += vertices * sizeof(RwRGBA);
        bytes += vertices * sets * sizeof(RwTexCoords) + triangles * sizeof(RpTriangle);
    }
    if (base < sizeof(RpGeometry) || bytes > INT_MAX) return NULL;
    RpGeometry *g = allocate(meshes.geometryStore, (RwUInt32)bytes);
    if (!g) return NULL;
    *g = (RpGeometry){.flags = flags, .refCount = 1, .numVertices = vertices,
                      .numTriangles = triangles, .numTexCoordSets = sets};
    rwObjectInitialize(g, rpGEOMETRY, 0);
    if (!(flags & rpGEOMETRYNATIVE)) {
        RwUInt8 *next = (RwUInt8 *)g + base;
        if (vertices && (flags & rpGEOMETRYPRELIT)) {
            g->preLitLum = (RwRGBA *)next;
            next += vertices * sizeof(RwRGBA);
        }
        for (unsigned i = 0; vertices && i < sets; ++i) {
            g->texCoords[i] = (RwTexCoords *)next;
            next += vertices * sizeof(RwTexCoords);
        }
        if (triangles) g->triangles = (RpTriangle *)next;
        for (int i = 0; i < triangles; ++i) g->triangles[i].matIndex = UINT16_MAX;
    }
    if (RpGeometryAddMorphTarget(g) < 0 || !LibrwRegistryInit(meshes.plugins, g)) {
        releaseGeometry(g, FALSE);
        return NULL;
    }
    return g;
}

GRAPH_ABI RpGeometry *_rpGeometryAddRef(RpGeometry *g)
{
    ++g->refCount;
    return g;
}

GRAPH_ABI RwBool RpGeometryDestroy(RpGeometry *g)
{
    /* Finalizers see the last reference, not a zero-count geometry. */
    if (g->refCount > 1) --g->refCount;
    else releaseGeometry(g, TRUE);
    return TRUE;
}

/* A fallback read is limited to the STRUCT payload. The optional librw
 * scene importer consumes the same payload on a validated model stream. */
static RwBool take(RwStream *stream, RwUInt32 *left, void *data, size_t bytes)
{
    if (bytes > *left || (bytes && (!data || RwStreamRead(stream, data, bytes) != bytes))) return FALSE;
    *left -= bytes;
    return TRUE;
}
static RwBool readArrays(RwStream *s, RpGeometry *g, RwUInt32 bytes)
{
    const size_t vertices = g->numVertices;
    if (!(g->flags & rpGEOMETRYNATIVE)) {
        if (g->preLitLum && !take(s, &bytes, g->preLitLum, vertices * sizeof(RwRGBA))) return FALSE;
        for (int i = 0; i < g->numTexCoordSets; ++i)
            if (!take(s, &bytes, g->texCoords[i], vertices * sizeof(RwTexCoords))) return FALSE;
        _Static_assert(sizeof(RpTriangle) == 8, "Triangle ABI");
        if (!take(s, &bytes, g->triangles, (size_t)g->numTriangles * sizeof(RpTriangle))) return FALSE;
        for (int i = 0; i < g->numTriangles; ++i) {
            RwUInt32 packed[2];
            memcpy(packed, g->triangles + i, sizeof(packed));
            g->triangles[i] = (RpTriangle){.vertIndex = {packed[0] >> 16, packed[0] & 65535, packed[1] >> 16},
                                            .matIndex = packed[1] & 65535};
        }
    }
    for (int i = 0; i < g->numMorphTargets; ++i) {
        struct { RwSphere sphere; RwInt32 points, normals; } morph;
        RpMorphTarget *out = &g->morphTarget[i];
        if (!take(s, &bytes, &morph, sizeof(morph))) return FALSE;
        out->boundingSphere = morph.sphere;
        if (morph.points && !take(s, &bytes, out->verts, vertices * sizeof(RwV3d))) return FALSE;
        if (morph.normals && !take(s, &bytes, out->normals, vertices * sizeof(RwV3d))) return FALSE;
    }
    return !bytes || RwStreamSkip(s, bytes);
}
static RwBool geometryChunk(RwStream *s, RwUInt32 type, RwUInt32 *size, RwUInt32 *version)
{
    if (!RwStreamFindChunk(s, type, size, version)) return FALSE;
    if (*version >= rwLIBRARYBASEVERSION && *version <= rwLIBRARYCURRENTVERSION) return TRUE;
    RwError error = {rwID_COREPLUGIN, E_RW_BADVERSION};
    RwErrorSet(&error);
    return FALSE;
}
GRAPH_ABI RpGeometry *RpGeometryStreamRead(RwStream *s)
{
    RwUInt32 bytes, version;
    RpGeometryChunkInfo info;
    RwSurfaceProperties surface;
    if (!s || !geometryChunk(s, rwID_STRUCT, &bytes, &version) ||
        !take(s, &bytes, &info, sizeof(info)) || info.numMorphTargets <= 0) return NULL;
    RwBool legacy = version < rwLIBRARYVERSION34001;
    if (legacy && !take(s, &bytes, &surface, sizeof(surface))) return NULL;
    if ((RwUInt32)info.numMorphTargets > bytes / 24 || info.numTriangles < 0 ||
        (!(info.format & rpGEOMETRYNATIVE) && (RwUInt32)info.numTriangles > bytes / 8)) return NULL;
    RpGeometry *g = RpGeometryCreate(info.numVertices, info.numTriangles, info.format);
    if (!g) return NULL;
    if (info.numMorphTargets > 1 && RpGeometryAddMorphTargets(g, info.numMorphTargets - 1) < 0) goto fail;
    int imported = meshes.importGeometry ? meshes.importGeometry(s, g) : 0;
    if (imported < 0 || (!imported && !readArrays(s, g, bytes))) goto fail;
    if (!geometryChunk(s, rwID_MATLIST, &bytes, &version)) goto fail;
    RwSurfaceProperties previous = *LibrwMaterialDefaultSurface();
    if (legacy) _rpMaterialSetDefaultSurfaceProperties(&surface);
    RpMaterialList *materials = _rpMaterialListStreamRead(s, &g->matList);
    if (legacy) _rpMaterialSetDefaultSurfaceProperties(&previous);
    if (!materials || !_rwPluginRegistryReadDataChunks(meshes.plugins, s, g) || !RpGeometryUnlock(g)) goto fail;
    return g;
fail:
    RpGeometryDestroy(g);
    return NULL;
}

static int (*observeGeometry)(RwStream *, RpGeometry *);
void LibrwObserveGeometry(int (*callback)(RwStream *, RpGeometry *)) { observeGeometry = callback; }
static void *newGeometry(RwUInt32 bytes) { return RwMalloc(bytes, rwMEMHINTDUR_EVENT | rwID_GEOMETRY); }
static void freeGeometry(void *p) { RwFree(p); }
static void geometryError(RwInt32 code)
{
    RwError error = {rwID_WORLDPLUGIN, code};
    RwErrorSet(&error);
}
static void tooManyVertices(void) { geometryError(E_RP_WORLD_TOOMANYVERTICES); }
static void noMemory(RwUInt32 bytes) { geometryError(E_RW_NOMEM); }
GRAPH_ABI void *_rpGeometryOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    if (meshes.plugins) return NULL;
    LibrwGeometryHost services = {LibrwRpGeometryRegistry(), NULL, NULL, newGeometry, freeGeometry,
        _rpMeshDestroy, tooManyVertices, noMemory, _rpBuildMeshCreate, _rpBuildMeshAddTriangle,
        _rpBuildMeshDestroy, _rpMeshOptimise, observeGeometry};
    if (LibrwUseObjectStores()) {
        services.geometryStore = LibrwObjectsOpen(LIBRW_GEOMETRY, services.plugins->sizeOfStruct);
        if (!services.geometryStore) return NULL;
        services.morphStore = LibrwObjectsOpen(LIBRW_MORPH, sizeof(RpMorphTarget));
        if (!services.morphStore) {
            LibrwObjectsClose(services.geometryStore, NULL);
            return NULL;
        }
    }
    meshes = services;
    return instance;
}
GRAPH_ABI void *_rpGeometryClose(void *instance, RwInt32 offset, RwInt32 size)
{
    if (meshes.geometryStore) LibrwObjectsClose(meshes.geometryStore, NULL);
    if (meshes.morphStore) LibrwObjectsClose(meshes.morphStore, NULL);
    meshes = (LibrwGeometryHost){0};
    return instance;
}
GRAPH_ABI RpGeometry *RpGeometryCreateSpace(RwReal radius)
{
    RpGeometry *g = RpGeometryCreate(0, 0, 0);
    if (!g) return NULL;
    g->morphTarget->boundingSphere = (RwSphere){{0, 0, 0}, radius};
    if (RpGeometryUnlock(g)) return g;
    RpGeometryDestroy(g);
    return NULL;
}
GRAPH_ABI RpGeometry *RpGeometryTransform(RpGeometry *g, const RwMatrix *matrix)
{
    if (!g || !matrix) return NULL;
    g->lockedSinceLastInst |= rpGEOMETRYLOCKVERTICES | rpGEOMETRYLOCKNORMALS;
    for (int i = 0; i < g->numMorphTargets; ++i) {
        RpMorphTarget *m = g->morphTarget + i;
        if (m->verts) {
            RwV3dTransformPoints(m->verts, m->verts, g->numVertices, matrix);
            RpMorphTargetCalcBoundingSphere(m, &m->boundingSphere);
        }
        if (m->normals) {
            RwV3dTransformVectors(m->normals, m->normals, g->numVertices, matrix);
            for (int j = 0; j < g->numVertices; ++j) _rwV3dNormalize(m->normals+j, m->normals+j);
        }
    }
    if (RpGeometryUnlock(g)) return g;
    RpGeometryDestroy(g);
    return NULL;
}
GRAPH_ABI const RpGeometry *RpGeometryTriangleGetVertexIndices(const RpGeometry *g, const RpTriangle *t,
                                                              RwUInt16 *a, RwUInt16 *b, RwUInt16 *c)
{
    if (a) *a = t->vertIndex[0];
    if (b) *b = t->vertIndex[1];
    if (c) *c = t->vertIndex[2];
    return g;
}
GRAPH_ABI const RpGeometry *RpGeometryForAllMeshes(const RpGeometry *g, RpMeshCallBack cb, void *data)
{
    return g && g->mesh && _rpMeshHeaderForAllMeshes(g->mesh, cb, data) ? g : NULL;
}
GRAPH_ABI RwInt32 RpGeometrySetStreamAlwaysCallBack(RwUInt32 id, RwPluginDataChunkAlwaysCallBack cb)
{ return _rwPluginRegistryAddPlgnStrmlwysCB(LibrwRpGeometryRegistry(), id, cb); }
GRAPH_ABI RwBool RpGeometryValidatePlugins(const RpGeometry *g) { return g != NULL; }
GRAPH_ABI RpGeometryChunkInfo *_rpGeometryChunkInfoRead(RwStream *s, RpGeometryChunkInfo *info, RwInt32 *read)
{
    RwUInt32 bytes, version;
    if (!s || !info || !read || !geometryChunk(s, rwID_STRUCT, &bytes, &version) ||
        bytes > INT_MAX - rwCHUNKHEADERSIZE) return NULL;
    *read = bytes + rwCHUNKHEADERSIZE;
    return take(s, &bytes, info, sizeof(*info)) && (!bytes || RwStreamSkip(s, bytes)) ? info : NULL;
}
/* The writer mirrors readArrays. Count and emit from the same layout so
 * multiple morph targets, including native records, cannot skew the size. */
static RwBool emit(RwStream *s, uint64_t *total, const void *p, size_t size)
{
    *total += size;
    return *total <= UINT32_MAX && (!size || (p && (!s || RwStreamWrite(s, p, size))));
}
static RwUInt32 geometryRecord(const RpGeometry *g, RwStream *s)
{
    if (!g || g->numVertices < 0 || g->numVertices > 65535 || g->numTriangles < 0 ||
        g->numTexCoordSets < 0 || g->numTexCoordSets > rwMAXTEXTURECOORDS ||
        g->numMorphTargets < 1 || !g->morphTarget) return 0;
    const RwBool native = (g->flags & rpGEOMETRYNATIVE) != 0;
    RpGeometryChunkInfo info = {.format = RpGeometryGetFlags(g) | rpGEOMETRYTEXCOORDSETS(g->numTexCoordSets),
        .numTriangles = g->numTriangles, .numVertices = g->numVertices, .numMorphTargets = g->numMorphTargets};
    uint64_t n = 0;
    if (!emit(s, &n, &info, sizeof(info))) return 0;
    if (!native) {
        if ((g->flags & rpGEOMETRYPRELIT) && !emit(s, &n, g->preLitLum, g->numVertices * sizeof(RwRGBA))) return 0;
        for (int i = 0; i < g->numTexCoordSets; ++i)
            if (!emit(s, &n, g->texCoords[i], g->numVertices * sizeof(RwTexCoords))) return 0;
        if (g->numTriangles && !g->triangles) return 0;
        n += (uint64_t)g->numTriangles * 8;
        if (n > UINT32_MAX) return 0;
        if (s) for (int i = 0; i < g->numTriangles; ++i) {
            const RpTriangle *t = &g->triangles[i];
            RwUInt32 packed[] = {((RwUInt32)t->vertIndex[0] << 16) | t->vertIndex[1],
                                 ((RwUInt32)t->vertIndex[2] << 16) | (RwUInt16)t->matIndex};
            if (!RwStreamWrite(s, packed, sizeof(packed))) return 0;
        }
    }
    for (int i = 0; i < g->numMorphTargets; ++i) {
        const RpMorphTarget *m = g->morphTarget + i;
        struct { RwSphere sphere; RwInt32 points, normals; } record =
            {m->boundingSphere, !native && m->verts, !native && m->normals};
        if (!emit(s, &n, &record, sizeof(record)) ||
            (record.points && !emit(s, &n, m->verts, g->numVertices * sizeof(RwV3d))) ||
            (record.normals && !emit(s, &n, m->normals, g->numVertices * sizeof(RwV3d)))) return 0;
    }
    return n;
}
GRAPH_ABI RwUInt32 GeometryStreamGetSizeActual(const RpGeometry *g) { return geometryRecord(g, NULL); }
GRAPH_ABI RwUInt32 RpGeometryStreamGetSize(const RpGeometry *g)
{
    RwUInt32 bytes = geometryRecord(g, NULL);
    if (!bytes) return 0;
    RwInt32 plugins = _rwPluginRegistryGetSize(LibrwRpGeometryRegistry(), g);
    uint64_t n = (uint64_t)bytes + 3 * rwCHUNKHEADERSIZE + _rpMaterialListStreamGetSize(&g->matList) + plugins;
    return plugins < 0 || n > UINT32_MAX ? 0 : n;
}
GRAPH_ABI const RpGeometry *RpGeometryStreamWrite(const RpGeometry *g, RwStream *s)
{
    RwUInt32 bytes = RpGeometryStreamGetSize(g), record = geometryRecord(g, NULL);
    if (!s || !bytes || !RwStreamWriteChunkHeader(s, rwID_GEOMETRY, bytes) ||
        !RwStreamWriteChunkHeader(s, rwID_STRUCT, record) || geometryRecord(g, s) != record ||
        !_rpMaterialListStreamWrite(&g->matList, s) ||
        !_rwPluginRegistryWriteDataChunks(LibrwRpGeometryRegistry(), s, g)) return NULL;
    return g;
}

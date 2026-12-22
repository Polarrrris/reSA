/* World wire records are little endian. A single allocation owns the BSP,
 * but only fully constructed leaves own registry/plugin resources. */
#include "world_abi.h"
#include "registry.h"
#include <stdint.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>
#pragma GCC visibility push(default)
#define rpWORLDTEXCOORDSETSMASK 0x00ff0000
#define rpWORLDTEXCOORDSETSSHIFT 16

#define rwLIBRARYVERSION34003 0x34003

static RwUInt32 lastSeenSectExtraData;
static RwUInt32 lastSeenWorldExtraData;
static RwUInt32 lastSeenWorldRightsPluginId;
static RwUInt32 lastSeenSectRightsPluginId;
static RwModuleInfo binWorldModule;

RwStream *_rpReadWorldRights(RwStream *s, RwInt32 len, void *obj, RwInt32 off, RwInt32 size)
{
    if (!RwStreamReadInt32(s, (RwInt32 *)&lastSeenWorldRightsPluginId, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (len == sizeof(RwInt32) * 2)
    {
        if (!RwStreamReadInt32(s, (RwInt32 *)&lastSeenWorldExtraData, sizeof(RwInt32)))
        {
            return NULL;
        }
    }

    return s;
}

RwStream *_rpWriteWorldRights(RwStream *s, RwInt32 len, const void *obj, RwInt32 off, RwInt32 size)
{
    const RpWorld *world = (const RpWorld *)obj;

    if (!RwStreamWriteInt32(s, (RwInt32 *)&world->pipeline->pluginId, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (!RwStreamWriteInt32(s, (RwInt32 *)&world->pipeline->pluginData, sizeof(RwInt32)))
    {
        return NULL;
    }

    return s;
}

RwInt32 _rpSizeWorldRights(const void *obj, RwInt32 off, RwInt32 size)
{
    const RpWorld *world = (const RpWorld *)obj;

    if (world->pipeline && world->pipeline->pluginId)
    {
        return sizeof(RwInt32) * 2;
    }

    return 0;
}

RwStream *_rpReadSectRights(RwStream *s, RwInt32 len, void *obj, RwInt32 off, RwInt32 size)
{
    if (!RwStreamReadInt32(s, (RwInt32 *)&lastSeenSectRightsPluginId, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (len == sizeof(RwInt32) * 2)
    {
        if (!RwStreamReadInt32(s, (RwInt32 *)&lastSeenSectExtraData, sizeof(RwInt32)))
        {
            return NULL;
        }
    }

    return s;
}

RwStream *_rpWriteSectRights(RwStream *s, RwInt32 len, const void *obj, RwInt32 off, RwInt32 size)
{
    const RpWorldSector *sector = (const RpWorldSector *)obj;

    if (!RwStreamWriteInt32(s, (RwInt32 *)&sector->pipeline->pluginId, sizeof(RwInt32)))
    {
        return NULL;
    }

    if (!RwStreamWriteInt32(s, (RwInt32 *)&sector->pipeline->pluginData, sizeof(RwInt32)))
    {
        return NULL;
    }

    return s;
}

RwInt32 _rpSizeSectRights(const void *obj, RwInt32 off, RwInt32 size)
{
    const RpWorldSector *sector = (const RpWorldSector *)obj;

    if (sector->pipeline && sector->pipeline->pluginId)
    {
        return sizeof(RwInt32) * 2;
    }

    return 0;
}

static RwUInt32 WorldSectorStreamGetSizeActual(const RpWorldSector *worldSector, const RpWorld *world, RwUInt32 flags)
{
    RwUInt32 size;

    size = sizeof(_rpWorldSector);

    if (!(RpWorldGetFlags(world) & rpWORLDNATIVE))
    {
        size += sizeof(RwV3d) * worldSector->numVertices;

        if (flags & rpWORLDNORMALS)
        {
            size += sizeof(RpVertexNormal) * worldSector->numVertices;
        }

        if (flags & rpWORLDPRELIT)
        {
            size += sizeof(RwRGBA) * worldSector->numVertices;
        }

        size += sizeof(RwTexCoords) * world->numTexCoordSets * worldSector->numVertices;
        size += sizeof(RpTriangle) * worldSector->numTriangles;
    }

    return size;
}

static RwUInt32 WorldSectorStreamGetSize(const RpWorldSector *worldSector, const RpWorld *world, RwUInt32 flags)
{
    RwUInt32 size;

    size = WorldSectorStreamGetSizeActual(worldSector, world, flags) + rwCHUNKHEADERSIZE;
    size += rwCHUNKHEADERSIZE + _rwPluginRegistryGetSize(&sectorTKList, worldSector);

    return size;
}

static RwUInt32 PlaneSectorStreamGetSize(const RpPlaneSector *planeSector, const RpWorld *world, RwUInt32 flags)
{
    RwUInt32 size;

    size = sizeof(_rpPlaneSector) + rwCHUNKHEADERSIZE;

    if (planeSector->leftSubTree->type < 0)
    {
        size += rwCHUNKHEADERSIZE + WorldSectorStreamGetSize((RpWorldSector *)planeSector->leftSubTree, world, flags);
    }
    else
    {
        size += rwCHUNKHEADERSIZE + PlaneSectorStreamGetSize((RpPlaneSector *)planeSector->leftSubTree, world, flags);
    }

    if (planeSector->rightSubTree->type < 0)
    {
        size += rwCHUNKHEADERSIZE + WorldSectorStreamGetSize((RpWorldSector *)planeSector->rightSubTree, world, flags);
    }
    else
    {
        size += rwCHUNKHEADERSIZE + PlaneSectorStreamGetSize((RpPlaneSector *)planeSector->rightSubTree, world, flags);
    }

    return size;
}

RwUInt32 RpWorldStreamGetSize(const RpWorld *world)
{
    RwUInt32 size;
    RwUInt32 flags = RpWorldGetFlags(world);

    if (!world->rootSector) return 0;
    size = sizeof(_rpWorld) + rwCHUNKHEADERSIZE;
    size += _rpMaterialListStreamGetSize(&world->matList) + rwCHUNKHEADERSIZE;

    if (world->rootSector->type < 0)
    {
        size += rwCHUNKHEADERSIZE + WorldSectorStreamGetSize((RpWorldSector *)world->rootSector, world, flags);
    }
    else
    {
        size += rwCHUNKHEADERSIZE + PlaneSectorStreamGetSize((RpPlaneSector *)world->rootSector, world, flags);
    }

    size += rwCHUNKHEADERSIZE + _rwPluginRegistryGetSize(&worldTKList, world);

    return size;
}

static const RpWorldSector *WorldSectorStreamWrite(const RpWorldSector *worldSector, RwStream *stream, const RpWorld *world,
                                                   RwUInt32 flags);
static const RpPlaneSector *PlaneSectorStreamWrite(const RpPlaneSector *planeSector, RwStream *stream, const RpWorld *world,
                                                   RwUInt32 flags);

static void WorldFindSize(const RpWorld *world, RwInt32 *numTriangles, RwInt32 *numVertices, RwInt32 *numPlaneSectors,
                          RwInt32 *numWorldSectors)
{
    RwInt32 nStack = 0;
    RpSector *spaStack[rpWORLDMAXBSPDEPTH] = {NULL};
    RpSector *spSect = world->rootSector;

    *numTriangles = 0;
    *numVertices = 0;
    *numPlaneSectors = 0;
    *numWorldSectors = 0;

    do
    {
        if (spSect->type < 0)
        {
            RpWorldSector *worldSector = (RpWorldSector *)spSect;

            (*numWorldSectors)++;
            (*numTriangles) += worldSector->numTriangles;
            (*numVertices) += worldSector->numVertices;

            spSect = spaStack[nStack--];
        }
        else
        {
            RpPlaneSector *pspPlane = (RpPlaneSector *)spSect;

            (*numPlaneSectors)++;

            spSect = pspPlane->leftSubTree;
            spaStack[++nStack] = pspPlane->rightSubTree;
        }
    } while (nStack >= 0);
}

const RpWorld *RpWorldStreamWrite(const RpWorld *world, RwStream *stream)
{
    _rpWorld w = {0};
    RwInt32 numTriangles, numVertices;
    RwInt32 numPlaneSectors, numWorldSectors;
    RwUInt32 flags;

    flags = RpWorldGetFlags(world);

    if (!world->rootSector || !RwStreamWriteChunkHeader(stream, rwID_WORLD, RpWorldStreamGetSize(world)))
    {
        return NULL;
    }

    if (!RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(w)))
    {
        return NULL;
    }

    WorldFindSize(world, &numTriangles, &numVertices, &numPlaneSectors, &numWorldSectors);

    w.format = flags | rpWORLDSECTORSOVERLAP | rpWORLDTEXCOORDSETS(world->numTexCoordSets);
    w.rootIsWorldSector = (world->rootSector->type < 0);
    RwV3dScale(&w.invWorldOrigin, &world->worldOrigin, -1.0f);
    w.numVertices = numVertices;
    w.numTriangles = numTriangles;
    w.numPlaneSectors = numPlaneSectors;
    w.numWorldSectors = numWorldSectors;
    w.colSectorSize = 0;
    w.boundingBox = world->boundingBox;

    if (!RwStreamWrite(stream, &w, sizeof(w)))
    {
        return NULL;
    }

    if (!_rpMaterialListStreamWrite(&world->matList, stream))
    {
        return NULL;
    }

    if (world->rootSector->type < 0)
    {
        if (!WorldSectorStreamWrite((const RpWorldSector *)world->rootSector, stream, world, flags))
        {
            return NULL;
        }
    }
    else
    {
        if (!PlaneSectorStreamWrite((const RpPlaneSector *)world->rootSector, stream, world, flags))
        {
            return NULL;
        }
    }

    if (!_rwPluginRegistryWriteDataChunks(&worldTKList, stream, world))
    {
        return NULL;
    }

    return world;
}

static const RpWorldSector *WorldSectorStreamWrite(const RpWorldSector *worldSector, RwStream *stream,
                                                   const RpWorld *world, RwUInt32 flags)
{
    _rpWorldSector ws = {0};

    if (!RwStreamWriteChunkHeader(stream, rwID_ATOMICSECT, WorldSectorStreamGetSize(worldSector, world, flags)))
    {
        return NULL;
    }

    if (!RwStreamWriteChunkHeader(stream, rwID_STRUCT, WorldSectorStreamGetSizeActual(worldSector, world, flags)))
    {
        return NULL;
    }

    ws.matListWindowBase = worldSector->matListWindowBase;
    ws.numTriangles = worldSector->numTriangles;
    ws.numVertices = worldSector->numVertices;
    ws.inf = worldSector->tightBoundingBox.inf;
    ws.sup = worldSector->tightBoundingBox.sup;
    ws.unused = 0;

    if (!RwStreamWrite(stream, &ws, sizeof(ws)))
    {
        return NULL;
    }

    if (!(world->flags & rpWORLDNATIVE))
    {
        if (worldSector->numVertices)
        {
            RwInt32 vertexSize = sizeof(RwV3d) * worldSector->numVertices;

            if (!RwStreamWriteReal(stream, (const RwReal *)worldSector->vertices, vertexSize))
            {
                return NULL;
            }

            if (flags & rpWORLDNORMALS)
            {
                RwInt32 normalSize = sizeof(RpVertexNormal) * worldSector->numVertices;

                if (!RwStreamWrite(stream, worldSector->normals, normalSize))
                {
                    return NULL;
                }
            }

            if (flags & rpWORLDPRELIT)
            {
                RwInt32 preLitLumSize = sizeof(RwRGBA) * worldSector->numVertices;

                if (!RwStreamWrite(stream, worldSector->preLitLum, preLitLumSize))
                {
                    return NULL;
                }
            }

            if (world->numTexCoordSets > 0)
            {
                RwInt32 i;
                RwInt32 texCoordsSize = worldSector->numVertices * sizeof(RwTexCoords);

                for (i = 0; i < world->numTexCoordSets; i++)
                {
                    if (!RwStreamWriteReal(stream, (RwReal *)worldSector->texCoords[i], texCoordsSize))
                    {
                        return NULL;
                    }
                }
            }
        }

        if (worldSector->numTriangles)
        {
            RwInt32 triangleSize = sizeof(RpTriangle) * worldSector->numTriangles;

            if (!RwStreamWriteInt16(stream, (const RwInt16 *)worldSector->triangles, triangleSize))
            {
                return NULL;
            }
        }
    }

    if (!_rwPluginRegistryWriteDataChunks(&sectorTKList, stream, worldSector))
    {
        return NULL;
    }

    return worldSector;
}

static const RpPlaneSector *PlaneSectorStreamWrite(const RpPlaneSector *planeSector, RwStream *stream, const RpWorld *world,
                                                   RwUInt32 flags)
{
    _rpPlaneSector ps;
    const RpSector *sector;

    if (!RwStreamWriteChunkHeader(stream, rwID_PLANESECT, PlaneSectorStreamGetSize(planeSector, world, flags)))
    {
        return NULL;
    }

    if (!RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(ps)))
    {
        return NULL;
    }

    ps.type = planeSector->type;
    ps.value = planeSector->value;
    ps.leftIsWorldSector = (planeSector->leftSubTree->type < 0);
    ps.rightIsWorldSector = (planeSector->rightSubTree->type < 0);
    ps.leftValue = planeSector->leftValue;
    ps.rightValue = planeSector->rightValue;

    if (!RwStreamWrite(stream, &ps, sizeof(ps)))
    {
        return NULL;
    }

    sector = planeSector->leftSubTree;
    if (sector->type < 0)
    {
        if (!WorldSectorStreamWrite((const RpWorldSector *)sector, stream, world, flags))
        {
            return NULL;
        }
    }
    else
    {
        if (!PlaneSectorStreamWrite((const RpPlaneSector *)sector, stream, world, flags))
        {
            return NULL;
        }
    }

    sector = planeSector->rightSubTree;
    if (sector->type < 0)
    {
        if (!WorldSectorStreamWrite((const RpWorldSector *)sector, stream, world, flags))
        {
            return NULL;
        }
    }
    else
    {
        if (!PlaneSectorStreamWrite((const RpPlaneSector *)sector, stream, world, flags))
        {
            return NULL;
        }
    }

    return planeSector;
}

void *_rpBinaryWorldClose(void *instance, RwInt32 offset, RwInt32 size)
{
    binWorldModule.numInstances--;

    return instance;
}

void *_rpBinaryWorldOpen(void *instance, RwInt32 offset, RwInt32 size)
{
    binWorldModule.numInstances++;

    return instance;
}

static RwBool find(RwStream *s, RwUInt32 id, RwUInt32 *size, RwUInt32 *version)
{
    RwUInt32 v;
    if (!RwStreamFindChunk(s, id, size, &v) || v < rwLIBRARYBASEVERSION || v > rwLIBRARYCURRENTVERSION) return FALSE;
    if (version) *version = v;
    return TRUE;
}
static RwBool worldInfo(RwStream *s, _rpWorld *w, RwInt32 *read, RwUInt32 *version)
{
    RwUInt32 n;
    if (!find(s, rwID_STRUCT, &n, version)) return FALSE;
    *w = (_rpWorld){0};
    if (*version < rwLIBRARYVERSION34001) {
        rpWorldChunkInfo34000 old = {0};
        if (n != sizeof(old) || RwStreamRead(s, &old, n) != n) return FALSE;
        w->rootIsWorldSector = old.rootIsWorldSector;
        w->invWorldOrigin = old.invWorldOrigin;
        w->numTriangles = old.numTriangles;
        w->numVertices = old.numVertices;
        w->numPlaneSectors = old.numPlaneSectors;
        w->numWorldSectors = old.numWorldSectors;
        w->colSectorSize = old.colSectorSize;
        w->format = old.format;
    } else if (n < offsetof(_rpWorld, boundingBox) || n > sizeof(*w) || RwStreamRead(s, w, n) != n) return FALSE;
    *read = n + rwCHUNKHEADERSIZE;
    return TRUE;
}
_rpWorld *_rpWorldChunkInfoRead(RwStream *s, _rpWorld *w, RwInt32 *read)
{
    RwUInt32 version;
    return worldInfo(s, w, read, &version) ? w : NULL;
}
_rpWorldSector *_rpWorldSectorChunkInfoRead(RwStream *s, _rpWorldSector *info, RwInt32 *read)
{
    RwUInt32 n;
    if (!find(s, rwID_STRUCT, &n, NULL) || n < sizeof(*info) || n > INT_MAX - rwCHUNKHEADERSIZE ||
        RwStreamRead(s, info, sizeof(*info)) != sizeof(*info) ||
        (n > sizeof(*info) && !RwStreamSkip(s, n-sizeof(*info)))) return NULL;
    *read = n + rwCHUNKHEADERSIZE;
    return info;
}
_rpPlaneSector *_rpPlaneSectorChunkInfoRead(RwStream *s, _rpPlaneSector *info, RwInt32 *read)
{
    RwUInt32 n;
    *info = (_rpPlaneSector){0};
    if (!find(s, rwID_STRUCT, &n, NULL) || n < offsetof(_rpPlaneSector, leftValue) || n > sizeof(*info) ||
        RwStreamRead(s, info, n) != n) return NULL;
    *read = n + rwCHUNKHEADERSIZE;
    return info;
}
typedef struct Tree {
    RwStream *stream;
    RpWorld *world;
    RwUInt8 *next, *end;
    RwUInt32 leaves, planes, vertices, triangles;
} Tree;
static void *take(Tree *t, size_t n, size_t align)
{
    size_t pad = (-(uintptr_t)t->next) & (align-1);
    size_t left = t->end - t->next;
    if (pad > left || n > left-pad) return NULL;
    t->next += pad+n;
    return t->next-n;
}
static void *array(Tree *t, size_t n)
{
    void *p = take(t, n, 4);
    return p && RwStreamRead(t->stream, p, n) == n ? p : NULL;
}
static RpSector *readLeaf(Tree *t)
{
    _rpWorldSector info;
    RwUInt32 n, version;
    RpWorld *w = t->world;
    RwStream *s = t->stream;
    if (!t->leaves || !find(s, rwID_STRUCT, &n, &version) || n < sizeof(info) ||
        RwStreamRead(s, &info, sizeof(info)) != sizeof(info) || info.collSectorPresent ||
        (unsigned)info.numTriangles > UINT16_MAX || (unsigned)info.numVertices > UINT16_MAX ||
        (unsigned)info.matListWindowBase > UINT16_MAX || (unsigned)info.numVertices > t->vertices ||
        (unsigned)info.numTriangles > t->triangles) return NULL;
    RpWorldSector *leaf = take(t, sectorTKList.sizeOfStruct, sizeof(void *));
    if (!leaf) return NULL;
    memset(leaf, 0, sectorTKList.sizeOfStruct);
    --t->leaves;
    t->vertices -= info.numVertices;
    t->triangles -= info.numTriangles;
    leaf->type = rwSECTORATOMIC;
    leaf->tightBoundingBox.inf = info.inf;
    leaf->tightBoundingBox.sup = info.sup;
    leaf->matListWindowBase = info.matListWindowBase;
    leaf->numVertices = info.numVertices;
    leaf->numTriangles = info.numTriangles;
    rwLinkListInitialize(&leaf->collAtomicsInWorldSector);
    rwLinkListInitialize(&leaf->lightsInWorldSector);
    if (n != WorldSectorStreamGetSizeActual(leaf, w, w->flags)) return NULL;
    if (!(w->flags & rpWORLDNATIVE)) {
        unsigned v = leaf->numVertices;
        if (v) {
            if (!(leaf->vertices = array(t, v*sizeof(RwV3d)))) return NULL;
            if ((w->flags & rpWORLDNORMALS) && !(leaf->normals = array(t, v*sizeof(RpVertexNormal)))) return NULL;
            if ((w->flags & rpWORLDPRELIT) && !(leaf->preLitLum = array(t, v*sizeof(RwRGBA)))) return NULL;
            for (int i = 0; i < w->numTexCoordSets; ++i)
                if (!(leaf->texCoords[i] = array(t, v*sizeof(RwTexCoords)))) return NULL;
        }
        if (leaf->numTriangles) {
            leaf->triangles = array(t, leaf->numTriangles * sizeof(RpTriangle));
            if (!leaf->triangles) return NULL;
            if (version < rwLIBRARYVERSION36002) for (int i = 0; i < leaf->numTriangles; ++i) {
                RpTriangle old = leaf->triangles[i];
                leaf->triangles[i] = (RpTriangle){{old.vertIndex[1], old.vertIndex[2], old.matIndex}, old.vertIndex[0]};
            }
        }
    }
    if (!LibrwRegistryInit(&sectorTKList, leaf)) return NULL;
    lastSeenSectRightsPluginId = lastSeenSectExtraData = 0;
    if (!_rwPluginRegistryReadDataChunks(&sectorTKList, s, leaf)) {
        _rpWorldSectorDeinstanceAll((RpSector *)leaf);
        return NULL;
    }
    if (lastSeenSectRightsPluginId)
        _rwPluginRegistryInvokeRights(&sectorTKList, lastSeenSectRightsPluginId, leaf, lastSeenSectExtraData);
    return (RpSector *)leaf;
}
static RpSector *readTree(Tree *t, RwBool leaf, unsigned depth)
{
    if (depth >= rpWORLDMAXBSPDEPTH || !find(t->stream, leaf ? rwID_ATOMICSECT : rwID_PLANESECT, NULL, NULL)) return NULL;
    if (leaf) return readLeaf(t);
    _rpPlaneSector info;
    RwInt32 bytes;
    if (!t->planes || !_rpPlaneSectorChunkInfoRead(t->stream, &info, &bytes) ||
        (info.type != 0 && info.type != 4 && info.type != 8)) return NULL;
    --t->planes;
    RpPlaneSector *p = take(t, sizeof(*p), sizeof(void *));
    if (!p) return NULL;
    p->type = info.type;
    p->value = info.value;
    RwBool overlap = t->world->flags & rpWORLDSECTORSOVERLAP;
    p->leftValue = overlap ? info.leftValue : info.value;
    p->rightValue = overlap ? info.rightValue : info.value;
    p->leftSubTree = readTree(t, info.leftIsWorldSector, depth+1);
    if (!p->leftSubTree) return NULL;
    p->rightSubTree = readTree(t, info.rightIsWorldSector, depth+1);
    if (!p->rightSubTree) {
        _rpWorldSectorDeinstanceAll(p->leftSubTree);
        return NULL;
    }
    return (RpSector *)p;
}
RpWorld *RpWorldStreamRead(RwStream *s)
{
    _rpWorld info;
    RwUInt32 version;
    RwInt32 read;
    if (!binWorldModule.numInstances || !worldInfo(s, &info, &read, &version) || info.colSectorSize ||
        info.numVertices < 0 || info.numTriangles < 0 || info.numPlaneSectors < 0 || info.numWorldSectors <= 0 ||
        info.numWorldSectors-1 != info.numPlaneSectors) return NULL;
    unsigned sets = ((unsigned)info.format >> 16) & 255;
    if (!sets) sets = (info.format & rpWORLDTEXTURED2) ? 2 : (info.format & rpWORLDTEXTURED) ? 1 : 0;
    if (sets > rwMAXTEXTURECOORDS) return NULL;
    uint64_t bytes = worldTKList.sizeOfStruct + (uint64_t)info.numWorldSectors * (sectorTKList.sizeOfStruct + 7ULL) +
                     (uint64_t)info.numPlaneSectors * (sizeof(RpPlaneSector) + 7);
    if (!(info.format & rpWORLDNATIVE)) {
        unsigned stride = sizeof(RwV3d) + sets*sizeof(RwTexCoords);
        if (info.format & rpWORLDNORMALS) stride += sizeof(RpVertexNormal);
        if (info.format & rpWORLDPRELIT) stride += sizeof(RwRGBA);
        bytes += (uint64_t)info.numVertices*stride + (uint64_t)info.numTriangles*sizeof(RpTriangle);
    }
    if (bytes > INT_MAX) return NULL;
    RpWorld *w = RwMalloc(bytes, rwMEMHINTDUR_EVENT | rwID_WORLD);
    if (!w) return NULL;
    memset(w, 0, worldTKList.sizeOfStruct);
    rwObjectInitialize(w, rpWORLD, 0);
    rwObjectSetPrivateFlags(w, rpWORLDSINGLEMALLOC);
    w->renderOrder = rpWORLDRENDERBACK2FRONT;
    w->flags = info.format;
    w->numTexCoordSets = sets;
    RwV3dScale(&w->worldOrigin, &info.invWorldOrigin, -1.0f);
    rwLinkListInitialize(&w->clumpList);
    rwLinkListInitialize(&w->lightList);
    rwLinkListInitialize(&w->directionalLightList);
    w->currentClumpLink = rwLinkListGetTerminator(&w->clumpList);
    if (!LibrwTrackWorld(w, bytes)) { RwFree(w); return NULL; }
    if (!find(s, rwID_MATLIST, NULL, NULL) || !_rpMaterialListStreamRead(s, &w->matList)) goto fail;
    Tree tree = {s, w, (RwUInt8 *)w + worldTKList.sizeOfStruct, (RwUInt8 *)w + bytes,
                 info.numWorldSectors, info.numPlaneSectors, info.numVertices, info.numTriangles};
    w->rootSector = readTree(&tree, info.rootIsWorldSector, 0);
    if (!w->rootSector || tree.leaves || tree.planes || tree.vertices || tree.triangles) goto fail;
    if (version < rwLIBRARYVERSION34003) _rpWorldFindBBox(w, &w->boundingBox);
    else w->boundingBox = info.boundingBox;
    _rpWorldSetupSectorBoundingBoxes(w);
    RpWorldSetSectorRenderCallBack(w, NULL);
    if (!LibrwRegistryInit(&worldTKList, w)) goto fail;
    lastSeenWorldRightsPluginId = lastSeenWorldExtraData = 0;
    if (!_rwPluginRegistryReadDataChunks(&worldTKList, s, w)) goto destroy;
    if (lastSeenWorldRightsPluginId)
        _rwPluginRegistryInvokeRights(&worldTKList, lastSeenWorldRightsPluginId, w, lastSeenWorldExtraData);
    if (RpWorldUnlock(w)) return w;
destroy:
    RpWorldDestroy(w);
    return NULL;
fail:
    if (w->rootSector) _rpWorldSectorDeinstanceAll(w->rootSector);
    _rpMaterialListDeinitialize(&w->matList);
    _rpWorldUnregisterWorld(w);
    RwFree(w);
    return NULL;
}
#pragma GCC visibility pop

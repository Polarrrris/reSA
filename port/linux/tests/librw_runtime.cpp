// Opt-in sandbox probe after the live plugin tables and pools are ready.
#include "../librw/scene_plugins.h"
#include "../librw/host_objects.h"
#include <climits>
#include "Game/RwStuff/NodeNamePlugin.h"
#include "Game/RwStuff/PipelinePlugin.h"
#include "Game/RwStuff/VisibilityPlugins.h"
#include "Game/RwStuff/TxdStore.h"
#include <rpanisot.h>
#ifdef GTASA_LIBRW_RECORDS
#include "Game/Pipes/MBR/CustomCarEnvMapPipeline.h"
#include "Game/Pipes/MBR/CustomBuildingDNPipeline.h"
#include "Game/Objects/BreakObject.h"
#include "Game/Renderer/2DEffect.h"
#include "game_records.h"
extern "C" {
#include "RenderWare/world/bageomet.h"
}
#endif
#include <cstdio>
#include <cstdlib>

namespace {
using namespace scenePlugin;
typedef CVisibilityPlugins V;
typedef ClumpVisibility<RpClump> Visibility;

void require(bool ok, int line)
{
    if (!ok) {
        fprintf(stderr, "librw-runtime: failed at line %d\n", line);
        std::abort();
    }
}
#define CHECK_LIFETIME(expr) require((expr), __LINE__)

RwBool hidden(RpClump *) { return 0; }
RpAtomic *collect(RpAtomic *a, void *context)
{
    *static_cast<RpAtomic **>(context) = a;
    return a;
}

void meshes(RpAtomic *a)
{
    RpGeometry *g = RpGeometryCreate(3, 1, rpGEOMETRYPOSITIONS | rpGEOMETRYNORMALS | rpGEOMETRYPRELIT |
                                          rpGEOMETRYTEXTURED2);
    CHECK_LIFETIME(g && g->refCount == 1 && g->morphTarget && g->texCoords[1] && g->preLitLum);
    g->morphTarget[0].verts[2].x = 19.0f;
    g->morphTarget[0].normals[2].z = -1.0f;
    CHECK_LIFETIME(RpGeometryAddMorphTargets(g, 2) == 1);
    g->morphTarget[2].verts[2].y = 27.0f;
    if (PortLibrwObjectsEnabled()) {
        CHECK_LIFETIME(RpGeometryAddMorphTargets(g, INT_MAX) < 0);
        CHECK_LIFETIME(!RpGeometryRemoveMorphTarget(g, 3));
        CHECK_LIFETIME(!RpGeometryCreate(3, 1, 9u << 16));
        CHECK_LIFETIME(!RpGeometryCreate(3, INT_MAX, 0));
    }
    CHECK_LIFETIME(RpGeometryRemoveMorphTarget(g, 1) == g && g->numMorphTargets == 2);
    CHECK_LIFETIME(g->morphTarget[0].verts[2].x == 19.0f && g->morphTarget[0].normals[2].z == -1.0f);
    CHECK_LIFETIME(g->morphTarget[1].verts[2].y == 27.0f && g->morphTarget[1].parentGeom == g);
    RpMaterial *material = RpMaterialCreate();
    CHECK_LIFETIME(material && material->refCount == 1);
    material->color.red = 42;
    RpMaterial *clone = RpMaterialClone(material);
    CHECK_LIFETIME(clone && clone != material && clone->color.red == 42);
    material->color.red = 19;
    CHECK_LIFETIME(RpGeometryTriangleSetMaterial(g, g->triangles, clone) && clone->refCount == 2);
    RpMaterialDestroy(clone);
    RpMaterialDestroy(material);
    RpAtomicSetGeometry(a, g, 0);
    CHECK_LIFETIME(g->refCount == 2);
    RpGeometryDestroy(g);
}

void malformedFrames(bool badParent)
{
    // Two independent roots followed by a child. Reject the third frame's
    // forward reference, or fail on a missing extension after all three exist.
    RwMemory bytes = {};
    RwStream *out = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, &bytes);
    const RwInt32 count = 3;
    RwInt32 frame[14] = {};
    CHECK_LIFETIME(out && RwStreamWriteChunkHeader(out, rwID_STRUCT, sizeof(count) + count * sizeof(frame)));
    CHECK_LIFETIME(RwStreamWrite(out, &count, sizeof(count)));
    for (int i = 0; i < count; ++i) {
        frame[12] = i < 2 ? -1 : (badParent ? count : 0);
        CHECK_LIFETIME(RwStreamWrite(out, frame, sizeof(frame)));
    }
    CHECK_LIFETIME(RwStreamWriteChunkHeader(out, rwID_EXTENSION, 0));
    CHECK_LIFETIME(RwStreamClose(out, &bytes));
    RwStream *in = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &bytes);
    rwFrameList list = {};
    CHECK_LIFETIME(in && !_rwFrameListStreamRead(in, &list) && !list.frames && !list.numFrames);
    CHECK_LIFETIME(RwStreamClose(in, NULL));
    RwFree(bytes.start);
}

void exercise(bool reverse)
{
    RpClump *source = RpClumpCreate();
    RwFrame *root = RwFrameCreate(), *child = RwFrameCreate();
    RpAtomic *a = RpAtomicCreate();
    CHECK_LIFETIME(source && root && child && a);
    RwFrameAddChild(root, child);
    RpClumpSetFrame(source, root);
    RpAtomicSetFrame(a, child);
    RpClumpAddAtomic(source, a);
    meshes(a);
    CHECK_LIFETIME(!GetFrameNodeName(child)[0] && !GetPipelineID(a) && !V::GetFrameHierarchyId(child));
    CHECK_LIFETIME(V::GetModelInfoIndex(a) == -1 && !V::GetAtomicId(a));
    CHECK_LIFETIME(V::GetClumpAlpha(source) == 255 && V::IsClumpVisible(source));
    SetFrameNodeName(child, "abcdefghijklmnopqrstuvw0123");
    SetPipelineID(a, 0xfedcba98u);
    V::SetFrameHierarchyId(child, s_native(0x123456789LL));
    V::SetModelInfoIndex(a, 314);
    V::SetAtomicId(a, 0xc001);
    V::SetClumpAlpha(source, 17);
    const int offset = RpClumpGetPluginOffset(clumpVisibility);
    CHECK_LIFETIME(offset >= int(sizeof(RpClump)));
    Lifecycle<Visibility>::get(source, offset).m_visibilityCB = hidden;
    RpClump *clone = RpClumpClone(source);
    CHECK_LIFETIME(clone && RpClumpGetNumAtomics(clone) == 1 && root->root == root && child->root == root);
    RpAtomic *other = NULL;
    RpClumpForAllAtomics(clone, collect, &other);
    RwFrame *copy = RpClumpGetFrame(clone)->child;
    CHECK_LIFETIME(other && other != a && copy && copy != child && RpAtomicGetFrame(other) == copy);
    CHECK_LIFETIME(copy->root == RpClumpGetFrame(clone) && RpAtomicGetClump(other) == clone);
    SetFrameNodeName(child, "mutated");
    SetPipelineID(a, 0);
    V::SetFrameHierarchyId(child, 0);
    V::SetModelInfoIndex(a, 0);
    V::SetAtomicId(a, 0);
    CHECK_LIFETIME(other->geometry == a->geometry && other->geometry->refCount == 2);
    if (reverse) RpClumpDestroy(source);
    CHECK_LIFETIME(other->geometry->refCount == (reverse ? 1 : 2));
    CHECK_LIFETIME(RpGeometryGetMaterial(other->geometry, 0)->color.red == 42);
    CHECK_LIFETIME(!memcmp(GetFrameNodeName(copy), "abcdefghijklmnopqrstuvw", 24));
    CHECK_LIFETIME(GetPipelineID(other) == 0xfedcba98u);
    CHECK_LIFETIME(V::GetFrameHierarchyId(copy) == s_native(0x123456789LL));
    CHECK_LIFETIME(V::GetModelInfoIndex(other) == 314 && V::GetAtomicId(other) == 0xc001);
    CHECK_LIFETIME(V::GetClumpAlpha(clone) == 255 && !V::IsClumpVisible(clone));
    RpClumpDestroy(clone);
    if (!reverse) {
        CHECK_LIFETIME(a->geometry->refCount == 1);
        RpClumpDestroy(source);
    }
}
}

#ifdef GTASA_LIBRW_RECORDS
// Exercise the registered host callback, not a consuming decoder stub.
static bool geometryRecord(RpGeometry *geometry, unsigned id, void *bytes, unsigned length)
{
    RwPluginRegEntry *entry = _rpGeometryGetTKListFirstRegEntry();
    while (entry && entry->pluginID != id) entry = entry->nextRegEntry;
    CHECK_LIFETIME(entry && entry->readCB);
    RwStream stream = {};
    stream.type = rwSTREAMMEMORY;
    stream.Type.memory.memBlock = static_cast<RwUInt8 *>(bytes);
    stream.Type.memory.nSize = length;
    return entry->readCB(&stream, length, geometry, entry->offset, entry->size) == &stream &&
           stream.Type.memory.position == length;
}

static void geometryRecords(RwTexture *texture, bool replace)
{
    RpGeometry *g = RpGeometryCreate(3, 1, rpGEOMETRYPOSITIONS | rpGEOMETRYPRELIT);
    CHECK_LIFETIME(g && g->preLitLum);
    memset(g->preLitLum, 31, 3 * sizeof(RwRGBA));
    RwUInt32 colours[4] = {1, 9, 10, 11};
    CHECK_LIFETIME(geometryRecord(g, LIBRW_NIGHT, colours, sizeof(colours)));
    memset(colours + 1, 0, 12);
    g->preLitLum[1].red = 1;
    CDNGeomExtension *dn = RWPLUGINOFFSET(CDNGeomExtension, g, RpGeometryGetPluginOffset(LIBRW_NIGHT));
    CHECK_LIFETIME(!geometryRecord(g, LIBRW_NIGHT, colours, 12));
    CHECK_LIFETIME(dn->m_pDayColTable[1].red == 31 && dn->m_pNightColTable[1].red == 10);

    // One triangle, one group and a texture borrowed from the private dictionary.
    const int refs = texture->refCount;
    RwUInt32 fragments[41] = {};
    fragments[0] = fragments[2] = fragments[6] = fragments[9] = 1;
    fragments[1] = 19;
    memcpy(fragments + 22, "probe-spec", 11);
    CHECK_LIFETIME(geometryRecord(g, LIBRW_BREAK, fragments, sizeof(fragments)));
    fragments[20] = 1;
    CHECK_LIFETIME(!geometryRecord(g, LIBRW_BREAK, fragments, sizeof(fragments)));
    memset(fragments, 0, sizeof(fragments));
    BreakInfo_t **info = RWPLUGINOFFSET(BreakInfo_t *, g, RpGeometryGetPluginOffset(LIBRW_BREAK));
    CHECK_LIFETIME(*info && (*info)->version == 19 && (*info)->vtxIndices[0] == 0);
    CHECK_LIFETIME((uintptr_t)(*info)->pTexture % sizeof(void *) == 0);
    CHECK_LIFETIME((*info)->pTexture[0] == texture && texture->refCount == refs + 1);

    // Drop a wrong-sized particle, consume the next one and keep a zero-size sun glare.
    RwUInt32 effects[23] = {};
    effects[0] = 3;
    effects[4] = ET_PARTICLE;
    effects[5] = 4;
    effects[10] = ET_PARTICLE;
    effects[11] = 24;
    memcpy(effects + 12, "probe-fx", 9);
    effects[21] = ET_SUNGLARE;
    CHECK_LIFETIME(geometryRecord(g, LIBRW_EFFECTS, effects, sizeof(effects)));
    effects[22] = 1;
    CHECK_LIFETIME(!geometryRecord(g, LIBRW_EFFECTS, effects, sizeof(effects)));
    memset(effects, 0, sizeof(effects));
    CHECK_LIFETIME(RpGeometryGetNum2dEffects(g) == 2);
    C2dEffect *first = RpGeometryGet2dEffect(g, 0);
    CHECK_LIFETIME((uintptr_t)first % __alignof__(C2dEffect) == 0 && first->m_type == ET_PARTICLE);
    CHECK_LIFETIME(!strcmp(first->attr.p.m_name, "probe-fx") && RpGeometryGet2dEffect(g, 1)->m_type == ET_SUNGLARE);
    if (replace) {
        RwUInt32 empty = 0;
        CHECK_LIFETIME(geometryRecord(g, LIBRW_BREAK, &empty, 4) && !*info && texture->refCount == refs);
        CHECK_LIFETIME(geometryRecord(g, LIBRW_NIGHT, &empty, 4) && !dn->m_pDayColTable && !dn->m_pNightColTable);
        CHECK_LIFETIME(geometryRecord(g, LIBRW_EFFECTS, &empty, 4) && !RpGeometryGetNum2dEffects(g));
    }
    RpGeometryDestroy(g);
    CHECK_LIFETIME(texture->refCount == refs);
}

static void carMaterials(bool reverse)
{
    typedef CCustomCarEnvMapPipeline Car;
    CHECK_LIFETIME(Car::m_gEnvMapPipeMatDataPool && Car::m_gSpecMapPipeMatDataPool);
    const int envCount = Car::m_gEnvMapPipeMatDataPool->GetNoOfUsedSpaces();
    const int specCount = Car::m_gSpecMapPipeMatDataPool->GetNoOfUsedSpaces();
    RwTexDictionary *saved = RwTexDictionaryGetCurrent();
    RwTexDictionary *dictionary = RwTexDictionaryCreate();
    RwTexture *texture = RwTextureCreate(NULL);
    CHECK_LIFETIME(dictionary && texture);
    RwTextureSetName(texture, "probe-spec");
    RwTexDictionaryAddTexture(dictionary, texture);
    RwTexDictionarySetCurrent(dictionary);
    geometryRecords(texture, reverse);
    const int refs = texture->refCount;
    RwMemory bytes = {};
    RwStream *out = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, &bytes);
    const RwUInt32 material[7] = {};
    const float env[6] = {2.0f, -0.5f, 3.0f, 4.0f, 0.5f, 1.0f};
    const float spec = 0.75f;
    const char name[24] = "probe-spec";
    CHECK_LIFETIME(out && RwStreamWriteChunkHeader(out, rwID_STRUCT, sizeof(material)));
    CHECK_LIFETIME(RwStreamWrite(out, material, sizeof(material)));
    CHECK_LIFETIME(RwStreamWriteChunkHeader(out, rwID_EXTENSION, 12 + 24 + 12 + 28));
    CHECK_LIFETIME(RwStreamWriteChunkHeader(out, rwID_CUSTOMENVMAPMATPLUGIN, 24));
    CHECK_LIFETIME(RwStreamWrite(out, env, sizeof(env)));
    CHECK_LIFETIME(RwStreamWriteChunkHeader(out, rwID_CUSTOMSPECMAPMATPLUGIN, 28));
    CHECK_LIFETIME(RwStreamWrite(out, &spec, sizeof(spec)) && RwStreamWrite(out, name, sizeof(name)));
    CHECK_LIFETIME(RwStreamClose(out, &bytes));
    RwStream *in = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &bytes);
    RpMaterial *source = in ? RpMaterialStreamRead(in) : NULL;
    CHECK_LIFETIME(source && in->Type.memory.position == bytes.length);
    CHECK_LIFETIME(RwStreamClose(in, NULL));
    RwFree(bytes.start);
    CHECK_LIFETIME(Car::GetFxEnvScaleX(source) == 2.0f && !Car::GetFxEnvTexture(source));
    CHECK_LIFETIME(Car::GetFxSpecTexture(source) == texture && texture->refCount == refs + 1);
    RpMaterial *clone = RpMaterialClone(source);
    CHECK_LIFETIME(clone && Car::GetFxEnvTransSclY(clone) == 4.0f);
    CHECK_LIFETIME(Car::fakeEnvMapPipeMatData.GetfEnvScaleX() == 1.0f);
    CHECK_LIFETIME(Car::GetFxSpecSpecularity(clone) == spec && texture->refCount == refs + 2);
    Car::SetFxEnvScale(source, 5.0f, 6.0f);
    CHECK_LIFETIME(Car::GetFxEnvScaleX(clone) == 2.0f && Car::GetFxEnvScaleY(clone) == -0.5f);
    RpMaterialDestroy(reverse ? clone : source);
    CHECK_LIFETIME(texture->refCount == refs + 1);
    RpMaterialDestroy(reverse ? source : clone);
    CHECK_LIFETIME(texture->refCount == refs);
    CHECK_LIFETIME(Car::m_gEnvMapPipeMatDataPool->GetNoOfUsedSpaces() == envCount);
    CHECK_LIFETIME(Car::m_gSpecMapPipeMatDataPool->GetNoOfUsedSpaces() == specCount);
    RwTexDictionarySetCurrent(saved);
    RwTexDictionaryDestroy(dictionary);
}

void PortLibrwTestCarMaterials()
{
    carMaterials(false);
    carMaterials(true);
    fprintf(stderr, "librw-runtime: car materials, geometry plugin replacement and texture references passed\n");
}
#endif

static void texturePlugins()
{
    RwTexDictionary *saved = RwTexDictionaryGetCurrent();
    RwTexDictionary *parent = RwTexDictionaryCreate(), *child = RwTexDictionaryCreate();
    RwTexture *texture = RwTextureCreate(NULL);
    int offset = RwTexDictionaryGetPluginOffset(txdParent);
    CHECK_LIFETIME(parent && child && texture && offset >= int(sizeof(RwTexDictionary)));
    Parent<RwTexDictionary> &slot = Lifecycle<Parent<RwTexDictionary> >::get(child, offset);
    CHECK_LIFETIME(!slot.value);
    RwTextureSetName(texture, "probe-parent");
    RwTexDictionaryAddTexture(parent, texture);
    RwTexDictionarySetCurrent(child);
    CHECK_LIFETIME(!CTxdStore::TxdStoreFindCB("probe-parent"));
    slot.value = parent;
    CHECK_LIFETIME(CTxdStore::TxdStoreFindCB("probe-parent") == texture);
    CHECK_LIFETIME(RpAnisotTextureGetMaxAnisotropy(texture) == 1);
    const RwInt8 maxFilter = RpAnisotGetMaxSupportedMaxAnisotropy();
    CHECK_LIFETIME(RpAnisotTextureSetMaxAnisotropy(texture, 127) == texture);
    CHECK_LIFETIME(RpAnisotTextureGetMaxAnisotropy(texture) == maxFilter);
    RwTexDictionarySetCurrent(saved);
    RwTexDictionaryDestroy(child);
    CHECK_LIFETIME(RwTexDictionaryFindNamedTexture(parent, "probe-parent") == texture);
    RwTexDictionaryDestroy(parent);
}

void PortLibrwTestRuntime()
{
    CHECK_LIFETIME(PortLibrwSceneEnabled());
    texturePlugins();
    malformedFrames(true);
    malformedFrames(false);
    for (int i = 0; i < 128; ++i)
        exercise(i & 1);
    fprintf(stderr, "librw-runtime: 128 live plugin clones passed\n");
}

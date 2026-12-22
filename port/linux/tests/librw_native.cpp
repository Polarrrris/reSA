// The game's RenderWare API on librw's objects, with a device that only counts. Every object made here has to be gone
// at the end, whoever held the last reference.
#include "device_abi.h"
#include "skin_pose.h"
#include <rphanim.h>
#include <rpmatfx.h>
#include <rpskin.h>
#include <rpuvanim.h>
#include <rtslerp.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

static int drawn, instanced;
static struct { RwUInt32 type, vertices, indices, flags; const RwIm3DVertex *first; const RwMatrix *world; } im3D;
static bool near(float a, float b) { return fabsf(a - b) < 1e-4f; }

static void start()
{
    static RxPipeline pipes[3];
    static PortTarget *none;
    for (int i = 0; i < 3; ++i) {
        pipes[i].pluginId = i;
        pipes[i].instance = [](RxPipeline *, RpAtomic *) { ++instanced; };
        pipes[i].render = [](RxPipeline *p, RpAtomic *) { drawn = p->pluginId; };
    }
    LibrwDevice d = {};
    d.raster.createTarget = [](RwInt32, RwInt32, PortTexture **) { return none; };
    d.raster.deleteTarget = [](PortTarget *) {};
    d.raster.deleteTexture = [](PortTexture *) {};
    d.camera.selected = [] { return none; };
    d.camera.select = [](PortTarget *, RwInt32, RwInt32) {};
    d.display.window = [](RwInt32, void *, void *, RwInt32) -> RwBool { return FALSE; };
    d.display.open = [] { return RwBool(TRUE); };
    d.display.close = d.display.start = d.display.stop = [] {};
    d.atomic = &pipes[0];
    d.skin = &pipes[1];
    d.matFX = &pipes[2];
    d.draw3D = [](RwUInt32 type, const RwIm3DVertex *v, RwUInt32 n, const RwUInt16 *, RwUInt32 indices, const RwMatrix *world,
                  RwUInt32 flags) { im3D = {type, n, indices, flags, v, world}; };
    LibrwBindDevice(&d, [](const RwChar *name, const RwChar *mode) -> void * { return fopen(name, mode); });
    assert(!RwEngineStart() && RwEngineInit(NULL, 0, 0) && !RwEngineInit(NULL, 0, 0));
    assert(RwEngineGetNumSubSystems() == 1 && RwEngineSetSubSystem(0) && RwEngineGetNumVideoModes() == -1);
    // The game's order.
    assert(RpWorldPluginAttach() && RpSkinPluginAttach() && RtAnimInitialize() && RpHAnimPluginAttach() &&
           RpMatFXPluginAttach() && RpUVAnimPluginAttach());
    // Its scheme, from a copy that is gone afterwards.
    RtAnimInterpolatorInfo info = {};
    info.typeID = 0x1000;
    info.interpKeyFrameSize = 32;
    info.animKeyFrameSize = sizeof(RpHAnimKeyFrame);
    info.keyFrameBlendCB = RpHAnimKeyFrameBlend;
    assert(RtAnimRegisterInterpolationScheme(&info));
    memset(&info, 0, sizeof(info));
    RwEngineOpenParams params = {};
    assert(RwEngineOpen(&params) && RwEngineStart());
    RwStringFunctions &s = RWSRCGLOBAL(stringFuncs);
    char text[] = "Mixed 9";
    assert(!s.vecStricmp("aBc", "AbC") && s.vecStricmp("ab", "abc") < 0 && !strcmp(s.vecStrupr(text), "MIXED 9"));
}

static RpGeometry *geometry(RpMaterial *m)
{
    RpGeometry *g = RpGeometryCreate(4, 2, rpGEOMETRYNORMALS | rpGEOMETRYTEXTURED | rpGEOMETRYPRELIT);
    for (int i = 0; i < 4; ++i) {
        g->morphTarget[0].verts[i] = {float(i % 2), float(i / 2), 0};
        g->morphTarget[0].normals[i] = {0, 0, 1};
        g->texCoords[0][i] = {i * .5f, 1};
        g->preLitLum[i] = {1, 2, 3, 4};
    }
    for (int i = 0; i < 2; ++i) {
        RpGeometryTriangleSetVertexIndices(g, &g->triangles[i], i, i + 1, i + 2);
        RpGeometryTriangleSetMaterial(g, &g->triangles[i], m);
    }
    RpMorphTargetCalcBoundingSphere(&g->morphTarget[0], &g->morphTarget[0].boundingSphere);
    RpGeometryUnlock(g);
    assert(g->mesh->numMeshes == 1 && near(g->morphTarget[0].boundingSphere.radius, sqrtf(.5f)));
    return g;
}

// A bone a frame, each one unit along x from the last.
enum { BONES = 3 };
static RpHAnimHierarchy *skeleton(RwFrame *root, RpHAnimHierarchyFlag flags)
{
    RpHAnimHierarchy pattern = {};
    RpHAnimNodeInfo nodes[BONES] = {{10, 0, 0, NULL}, {11, 1, rpHANIMPUSHPARENTMATRIX, NULL}, {12, 2, rpHANIMPOPPARENTMATRIX, NULL}};
    pattern.numNodes = BONES;
    pattern.pNodeInfo = nodes;
    RpHAnimHierarchy *h = RpHAnimHierarchyCreateFromHierarchy(&pattern, flags, sizeof(RpHAnimKeyFrame) + 8);
    assert(RpHAnimFrameSetHierarchy(root, h) && RpHAnimFrameGetHierarchy(root) == h && h->parentFrame == root);
    assert(RpHAnimIDGetIndex(h, 11) == 1 && RpHAnimIDGetIndex(h, 99) == -1);
    return h;
}

static void animations(RpHAnimHierarchy *h)
{
    assert(!RtAnimAnimationCreate(0x7777, 1, 0, 1));
    RtAnimAnimation *a = RtAnimAnimationCreate(rpHANIMSTDKEYFRAMETYPEID, BONES * 2, 0, 2);
    RpHAnimKeyFrame *f = static_cast<RpHAnimKeyFrame *>(a->pFrames);
    for (int i = 0; i < BONES * 2; ++i) {
        f[i].prevFrame = i < BONES ? NULL : f + i - BONES;
        f[i].time = i < BONES ? 0 : 2;
        f[i].q = {{0, 0, 0}, 1};
        f[i].t = {1, i < BONES ? 0.f : 2.f, 0};
    }
    assert(RtAnimInterpolatorSetCurrentAnim(h->currentAnim, a) && h->currentAnim->numNodes == BONES);
    assert(RpHAnimHierarchyUpdateMatrices(h));
    const RwMatrix *m = RpHAnimHierarchyGetMatrixArray(h);
    for (int i = 0; i < BONES; ++i) assert(near(m[i].pos.x, i + 1.f) && !m[i].pos.z);
    // Written and read back.
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(RpHAnimKeyFrameStreamGetSize(a) == BONES * 2 * 36 && RpHAnimKeyFrameStreamWrite(a, s));
    RwMemory written;
    RwStreamClose(s, &written);
    assert(written.length == BONES * 2 * 36);
    RtAnimAnimation *b = RtAnimAnimationCreate(rpHANIMSTDKEYFRAMETYPEID, BONES * 2, 0, 2);
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &written);
    assert(RpHAnimKeyFrameStreamRead(s, b));
    const RpHAnimKeyFrame *g = static_cast<RpHAnimKeyFrame *>(b->pFrames);
    for (int i = 0; i < BONES * 2; ++i)
        assert(g[i].time == f[i].time && g[i].t.y == f[i].t.y && g[i].q.real == 1 && (i < BONES || g[i].prevFrame == g + i - BONES));
    RwStreamClose(s, NULL);
    RwFree(written.start);
    // The arithmetic of its own frames.
    RpHAnimInterpFrame x = {}, y = {}, out;
    x.q.real = y.q.real = 1;
    x.t.x = y.t.x = 1;
    y.t.y = 2;
    RpHAnimKeyFrameBlend(&out, &x, &y, .25f);
    assert(near(out.t.y, .5f) && near(out.q.real, 1));
    RpHAnimKeyFrameAdd(&out, &x, &y);
    assert(near(out.t.x, 2) && near(out.q.real, 1));
    RpHAnimKeyFrame moved = f[BONES];
    RpHAnimKeyFrameMulRecip(&moved, &f[0]);
    assert(near(moved.t.x, 0) && near(moved.t.y, 2) && near(moved.q.real, 1));
    RtQuat from = {{0, 0, 0}, 1}, to = {{0, 0, -1}, 0}, away = {{0, 0, 0}, -1};
    RtQuatSlerpCache cache;
    RtQuatSetupSlerpCache(&from, &to, &cache);
    assert(near(cache.omega, float(M_PI / 2)) && !cache.nearlyZeroOm && near(cache.raFrom.real, 1));
    RtQuatSetupSlerpCache(&from, &away, &cache);
    assert(near(cache.omega, 0) && cache.nearlyZeroOm && near(cache.raTo.real, 1));
    RtAnimAnimationDestroy(b);
    h->currentAnim->pCurrentAnim = NULL;
    RtAnimAnimationDestroy(a);
}

static void scene()
{
    RwTexture *t = RwTextureCreate(NULL);
    RwTextureSetName(t, "map");
    RpMaterial *m = RpMaterialCreate();
    RpMaterialSetTexture(m, t);
    RwTextureDestroy(t);
    assert(t->refCount == 1);

    // Effects.
    assert(RpMatFXMaterialGetEffects(m) == rpMATFXEFFECTNULL && !RpMaterialUVAnimExists(m));
    RpMatFXMaterialSetEffects(m, rpMATFXEFFECTENVMAP);
    RpMatFXMaterialSetEnvMapCoefficient(m, .5f);
    RpMatFXMaterialSetEnvMapFrame(m, NULL);
    assert(RpMatFXMaterialGetEffects(m) == rpMATFXEFFECTENVMAP);

    RpGeometry *g = geometry(m);
    RpMaterialDestroy(m);
    RpAtomic *a = RpAtomicCreate();
    RpAtomicSetGeometry(a, g, 0);
    RpGeometryDestroy(g);
    RwFrame *root = RwFrameCreate(), *child = RwFrameCreate();
    RwFrameAddChild(root, child);
    RpClump *c = RpClumpCreate();
    RpClumpSetFrame(c, root);
    RpAtomicSetFrame(a, child);
    RpClumpAddAtomic(c, a);
    a->renderCallBack(a);
    assert(drawn == 0 && !RpMatFXAtomicQueryEffects(a));

    // A skin and its pose, in and out of the atomic's space.
    RwMatrix inverse[BONES];
    RwMatrixWeights weights[4] = {{.25f, .75f, 0, 0}, {1, 0, 0, 0}, {.1f, .2f, .7f, 0}, {1, 0, 0, 0}};
    RwUInt32 bones[4] = {0x0100, 0, 0x020100, 2};
    for (int i = 0; i < BONES; ++i) { RwMatrixSetIdentityMacro(&inverse[i]); inverse[i].pos.x = -1.f - i; RwMatrixUpdate(&inverse[i]); }
    RpSkin *skin = RpSkinCreate(4, BONES, weights, bones, inverse);
    RpSkinGeometrySetSkin(g, skin);
    RpSkinAtomicSetType(a, rpSKINTYPEGENERIC);
    assert(RpSkinGeometryGetSkin(g) == skin && RpSkinGetNumBones(skin) == BONES && LibrwSkinWeightCount(skin) == 3);
    const RwMatrixWeights *sorted = RpSkinGetVertexBoneWeights(skin);
    assert(sorted[0].w0 == .75f && sorted[0].w1 == .25f && RpSkinGetVertexBoneIndices(skin)[0] == 0x0001);
    assert(sorted[2].w0 == .7f && (RpSkinGetVertexBoneIndices(skin)[2] & 0xffffff) == 0x000102);
    assert(near(RpSkinGetSkinToBoneMatrices(skin)[1].pos.x, -2));
    RpHAnimHierarchy *h = skeleton(root, rpHANIMHIERARCHYUPDATELTMS);
    RpSkinAtomicSetHAnimHierarchy(a, h);
    assert(RpSkinAtomicGetHAnimHierarchy(a) == h);
    animations(h);
    const RwV3d away = {0, 0, 5};
    RwFrameTranslate(child, &away, rwCOMBINEREPLACE);
    const RwMatrix *pose = LibrwSkinPose(a, skin, h);
    assert(pose && near(pose[0].pos.x, 0) && near(pose[0].pos.z, -5) && near(pose[2].pos.x, 0));
    a->renderCallBack(a);
    assert(drawn == 1);
    assert(RpAtomicInstance(a) && instanced == 1);
    g->flags &= ~rpGEOMETRYNATIVE;

    // A clone has its own hierarchy and frames, and the same geometry.
    RpClump *copy = RpClumpClone(c);
    RpAtomic *other = NULL;
    RpClumpForAllAtomics(copy, [](RpAtomic *found, void *out) { *static_cast<RpAtomic **>(out) = found; return found; }, &other);
    assert(RpClumpGetNumAtomics(copy) == 1 && other != a && other->geometry == g && g->refCount == 2);
    assert(RpAtomicGetFrame(other) != child && RpHAnimFrameGetHierarchy(RpClumpGetFrame(copy)) != h);

    // Through a stream and back.
    RwStream *s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMWRITE, NULL);
    assert(RpClumpStreamWrite(c, s));
    RwMemory written;
    RwStreamClose(s, &written);
    s = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &written);
    assert(RwStreamFindChunk(s, rwID_CLUMP, NULL, NULL));
    RpClump *read = RpClumpStreamRead(s);
    RwStreamClose(s, NULL);
    RwFree(written.start);
    assert(read);
    RpClumpForAllAtomics(read, [](RpAtomic *found, void *out) { *static_cast<RpAtomic **>(out) = found; return found; }, &other);
    const RpGeometry *again = other->geometry;
    assert(again->numVertices == 4 && again->preLitLum[2].blue == 3 && again->mesh->numMeshes == 1);
    RpSkin *skinAgain = RpSkinGeometryGetSkin(const_cast<RpGeometry *>(again));
    assert(skinAgain && !memcmp(RpSkinGetVertexBoneWeights(skinAgain), sorted, sizeof(weights)));
    assert(RpHAnimFrameGetHierarchy(RpClumpGetFrame(read)) && RpMatFXMaterialGetEffects(again->matList.materials[0]) == rpMATFXEFFECTENVMAP);

    RpClumpDestroy(read);
    RpClumpDestroy(copy);
    RpClumpDestroy(c);
}

static void lights()
{
    RpLight *list[LIBRW_DEVICE_LIGHT_LIMIT + 1];
    for (RpLight *&l : list) l = RpLightCreate(rpLIGHTDIRECTIONAL);
    for (int i = LIBRW_DEVICE_LIGHT_LIMIT; i >= 0; --i)
        assert(LibrwDeviceLightGetIndex(list[i]) == (i ? LIBRW_DEVICE_LIGHT_LIMIT - i : -1));
    RpLightDestroy(list[5]);
    assert(LibrwDeviceLightGetIndex(list[0]) == LIBRW_DEVICE_LIGHT_LIMIT - 5 && LibrwDeviceLightGetIndex(list[1]) == 7);
    for (int i = 0; i <= LIBRW_DEVICE_LIGHT_LIMIT; ++i) if (i != 5) RpLightDestroy(list[i]);
}

static void immediate()
{
    RwIm3DVertex v[5] = {};
    RwUInt16 indices[] = {0, 1, 2, 3, 9, 1, 2};
    RwMatrix world;
    assert(!RwIm3DTransform(v, 65537, NULL, 0) && RwIm3DTransform(v, 5, &world, rwIM3D_VERTEXUV));
    RwIm3DRenderPrimitive(rwPRIMTYPETRILIST);
    assert(im3D.type == rwPRIMTYPETRILIST && im3D.vertices == 3 && !im3D.indices && im3D.world == &world && im3D.flags == rwIM3D_VERTEXUV);
    RwIm3DRenderIndexedPrimitive(rwPRIMTYPELINELIST, indices, 3);
    assert(im3D.type == rwPRIMTYPELINELIST && im3D.indices == 2 && im3D.vertices == 3);
    im3D = {};
    RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRISTRIP, indices, 7); // One is out of range.
    assert(!im3D.type && !RwIm3DRenderLine(0, 5) && RwIm3DRenderLine(3, 1) && im3D.vertices == 2);
    assert(RwIm3DEnd() && !RwIm3DRenderLine(0, 1));
}

int main()
{
    setenv("GTASA_PORT_TRACE", "1", 1);

    start();
    scene();
    lights();
    immediate();
    assert(RwEngineStop() && RwEngineClose());
    char line[512] = "";
    FILE *log = tmpfile();
    const int saved = dup(2);
    dup2(fileno(log), 2);
    assert(RwEngineTerm());
    fflush(stderr);
    dup2(saved, 2);
    rewind(log);
    assert(fgets(line, sizeof(line), log) && strstr(line, "objects left"));
    for (const char *p = line; (p = strchr(p, '=')); ) if (atoi(++p)) { fputs(line, stderr); return 1; }
    puts("scenes, skins, animations, effects, lights and immediate mode passed, nothing left");
}

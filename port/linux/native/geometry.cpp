// Materials, geometries and their meshes.
#include "native.h"

NATIVE RpMaterial *RpMaterialCreate(void) { return game(rw::Material::create()); }
NATIVE RwBool RpMaterialDestroy(RpMaterial *m)
{
    lib(m)->destroy();
    return TRUE;
}
NATIVE RpMaterial *RpMaterialSetTexture(RpMaterial *m, RwTexture *t)
{
    lib(m)->setTexture(lib(t));
    return m;
}

NATIVE RwInt32 _rpMaterialListAppendMaterial(RpMaterialList *list, RpMaterial *m) { return lib(list)->appendMaterial(lib(m)); }
NATIVE RwInt32 _rpMaterialListFindMaterialIndex(const RpMaterialList *list, const RpMaterial *m)
{
    return const_cast<rw::MaterialList *>(lib(list))->findIndex(const_cast<rw::Material *>(lib(m)));
}
NATIVE RpMaterialList *_rpMaterialListDeinitialize(RpMaterialList *list)
{
    lib(list)->deinit();
    lib(list)->init();
    return list;
}

NATIVE RpGeometry *RpGeometryCreate(RwInt32 vertices, RwInt32 triangles, RwUInt32 format)
{
    return game(rw::Geometry::create(vertices, triangles, format));
}
NATIVE RwBool RpGeometryDestroy(RpGeometry *g)
{
    lib(g)->destroy();
    return TRUE;
}
NATIVE RpGeometry *_rpGeometryAddRef(RpGeometry *g)
{
    lib(g)->addRef();
    return g;
}
NATIVE RpGeometry *RpGeometryLock(RpGeometry *g, RwInt32 mode)
{
    lib(g)->lock(mode);
    return g;
}
NATIVE RpGeometry *RpGeometryUnlock(RpGeometry *g)
{
    lib(g)->unlock();
    return g;
}
NATIVE RpGeometry *RpGeometryStreamRead(RwStream *s) { return game(rw::Geometry::streamRead(lib(s))); }

NATIVE RpGeometry *RpGeometryForAllMaterials(RpGeometry *g, RpMaterialCallBack visit, void *data)
{
    for (RwInt32 i = 0; i < g->matList.numMaterials; ++i)
        if (!visit(g->matList.materials[i], data)) break;
    return g;
}
NATIVE RpGeometry *RpGeometryTriangleSetMaterial(RpGeometry *g, RpTriangle *t, RpMaterial *m)
{
    RwInt32 i = 0xffff;
    if (m && (i = lib(g)->matList.findIndex(lib(m))) < 0 && (i = lib(g)->matList.appendMaterial(lib(m))) < 0) return NULL;
    t->matIndex = RwUInt16(i);
    return g;
}
NATIVE RpMaterial *RpGeometryTriangleGetMaterial(const RpGeometry *g, const RpTriangle *t)
{
    return RwUInt16(t->matIndex) < g->matList.numMaterials ? g->matList.materials[RwUInt16(t->matIndex)] : NULL;
}
NATIVE const RpGeometry *RpGeometryTriangleSetVertexIndices(const RpGeometry *g, RpTriangle *t, RwUInt16 a, RwUInt16 b,
                                                            RwUInt16 c)
{
    t->vertIndex[0] = a;
    t->vertIndex[1] = b;
    t->vertIndex[2] = c;
    return g;
}
NATIVE const RpMorphTarget *RpMorphTargetCalcBoundingSphere(const RpMorphTarget *t, RwSphere *sphere)
{
    *lib(sphere) = lib(t)->calculateBoundingSphere();
    return t;
}

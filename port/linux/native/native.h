#pragma once
// The game's RenderWare API on librw. Its structures have librw's layout (librw/native_layout.cpp), so an object is
// the same object on both sides and only its type's name changes.
#include <rwcore.h>
#include <rpworld.h>
#include <rphanim.h>
#include <rtquat.h>
#include <rw.h>

#define NATIVE extern "C" __attribute__((visibility("default")))

#define NATIVE_TYPE(pc, theirs) \
    inline rw::theirs *lib(pc *p) { return reinterpret_cast<rw::theirs *>(p); } \
    inline const rw::theirs *lib(const pc *p) { return reinterpret_cast<const rw::theirs *>(p); } \
    inline pc *game(rw::theirs *p) { return reinterpret_cast<pc *>(p); } \
    inline const pc *game(const rw::theirs *p) { return reinterpret_cast<const pc *>(p); }
NATIVE_TYPE(RwV2d, V2d)
NATIVE_TYPE(RwV3d, V3d)
NATIVE_TYPE(RwRGBA, RGBA)
NATIVE_TYPE(RwRGBAReal, RGBAf)
NATIVE_TYPE(RwSphere, Sphere)
NATIVE_TYPE(RwBBox, BBox)
NATIVE_TYPE(RwRect, Rect)
NATIVE_TYPE(RwMatrix, Matrix)
NATIVE_TYPE(RwLLLink, LLLink)
NATIVE_TYPE(RwLinkList, LinkList)
NATIVE_TYPE(RwObject, Object)
NATIVE_TYPE(RwObjectHasFrame, ObjectWithFrame)
NATIVE_TYPE(RwFrame, Frame)
NATIVE_TYPE(RwImage, Image)
NATIVE_TYPE(RwRaster, Raster)
NATIVE_TYPE(RwTexture, Texture)
NATIVE_TYPE(RwTexDictionary, TexDictionary)
NATIVE_TYPE(RwCamera, Camera)
NATIVE_TYPE(RpMaterial, Material)
NATIVE_TYPE(RpMaterialList, MaterialList)
NATIVE_TYPE(RpGeometry, Geometry)
NATIVE_TYPE(RpMorphTarget, MorphTarget)
NATIVE_TYPE(RpMeshHeader, MeshHeader)
NATIVE_TYPE(RpAtomic, Atomic)
NATIVE_TYPE(RpClump, Clump)
NATIVE_TYPE(RpLight, Light)
NATIVE_TYPE(RpWorld, World)
NATIVE_TYPE(RwStream, Stream)
NATIVE_TYPE(RtQuat, Quat)
NATIVE_TYPE(RtAnimAnimation, Animation)
NATIVE_TYPE(RtAnimInterpolator, AnimInterpolator)
NATIVE_TYPE(RtAnimInterpolatorInfo, AnimInterpolatorInfo)
NATIVE_TYPE(RpHAnimHierarchy, HAnimHierarchy)
NATIVE_TYPE(RxPipeline, ObjPipeline)
NATIVE_TYPE(RwPluginRegistry, PluginList)
NATIVE_TYPE(RwPluginRegEntry, Plugin)

namespace native {
void error(RwInt32 code, RwUInt32 plugin = rwID_COREPLUGIN);
// Give each rw:: list the size of PC's structure, before the first registration.
void sizeObjects();
void registerScene(); // PC's own fields, which follow librw's.
void bindCameras();
void bindImmediate();
}

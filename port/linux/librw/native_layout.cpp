// The game's RenderWare structures against librw's, field by field. An object made by one is an object of the other;
// PC's own fields follow librw's last one, where its plugins begin.
#include <rwcore.h>
#include <rpworld.h>
#include <rphanim.h>
#include "RenderWare/plugin/matfx/effectPipes.h"
#include <rw.h>
#include <cstddef>

#define SAME(pc, a, theirs, b) \
    static_assert(offsetof(pc, a) == offsetof(rw::theirs, b) && sizeof(static_cast<pc *>(0)->a) == sizeof(static_cast<rw::theirs *>(0)->b), \
                  #pc "::" #a)
#define SIZE(pc, theirs) static_assert(sizeof(pc) == sizeof(rw::theirs), #pc)
#define TAIL(pc, first, theirs) static_assert(offsetof(pc, first) == sizeof(rw::theirs), #pc " tail")

SIZE(RwV2d, V2d); SIZE(RwV3d, V3d); SIZE(RwRGBA, RGBA); SIZE(RwRGBAReal, RGBAf); SIZE(RwSphere, Sphere);
SIZE(RwBBox, BBox); SIZE(RwPlane, Plane); SIZE(RwTexCoords, TexCoords); SIZE(RwLLLink, LLLink); SIZE(RwLinkList, LinkList);
SAME(RwBBox, sup, BBox, sup); SAME(RwLLLink, next, LLLink, next);

SIZE(RwMatrix, Matrix);
SAME(RwMatrix, right, Matrix, right); SAME(RwMatrix, flags, Matrix, flags); SAME(RwMatrix, up, Matrix, up);
SAME(RwMatrix, at, Matrix, at); SAME(RwMatrix, pos, Matrix, pos);

SIZE(RwObject, Object);
SAME(RwObject, type, Object, type); SAME(RwObject, subType, Object, subType); SAME(RwObject, flags, Object, flags);
SAME(RwObject, privateFlags, Object, privateFlags); SAME(RwObject, parent, Object, parent);
SIZE(RwObjectHasFrame, ObjectWithFrame);
SAME(RwObjectHasFrame, lFrame, ObjectWithFrame, inFrame); SAME(RwObjectHasFrame, sync, ObjectWithFrame, syncCB);

SIZE(RwFrame, Frame);
SAME(RwFrame, inDirtyListLink, Frame, inDirtyList); SAME(RwFrame, objectList, Frame, objectList);
SAME(RwFrame, modelling, Frame, matrix); SAME(RwFrame, ltm, Frame, ltm); SAME(RwFrame, child, Frame, child);
SAME(RwFrame, next, Frame, next); SAME(RwFrame, root, Frame, root);

SIZE(RwImage, Image);
SAME(RwImage, depth, Image, depth); SAME(RwImage, bytesPerPixel, Image, bpp); SAME(RwImage, stride, Image, stride);
SAME(RwImage, cpPixels, Image, pixels); SAME(RwImage, palette, Image, palette);

SIZE(RwTexture, Texture);
SAME(RwTexture, raster, Texture, raster); SAME(RwTexture, dict, Texture, dict); SAME(RwTexture, lInDictionary, Texture, inDict);
SAME(RwTexture, name, Texture, name); SAME(RwTexture, mask, Texture, mask);
SAME(RwTexture, filterAddressing, Texture, filterAddressing); SAME(RwTexture, refCount, Texture, refCount);
SIZE(RwTexDictionary, TexDictionary);
SAME(RwTexDictionary, texturesInDict, TexDictionary, textures); SAME(RwTexDictionary, lInInstance, TexDictionary, inGlobalList);

SIZE(RwRaster, Raster);
SAME(RwRaster, cType, Raster, type); SAME(RwRaster, cFlags, Raster, flags); SAME(RwRaster, privateFlags, Raster, privateFlags);
SAME(RwRaster, cFormat, Raster, format); SAME(RwRaster, width, Raster, width); SAME(RwRaster, height, Raster, height);
SAME(RwRaster, depth, Raster, depth); SAME(RwRaster, stride, Raster, stride); SAME(RwRaster, cpPixels, Raster, pixels);
SAME(RwRaster, palette, Raster, palette); SAME(RwRaster, originalPixels, Raster, originalPixels);
SAME(RwRaster, originalStride, Raster, originalStride); SAME(RwRaster, parent, Raster, parent);
SAME(RwRaster, nOffsetX, Raster, offsetX); SAME(RwRaster, nOffsetY, Raster, offsetY);

SAME(RwCamera, beginUpdate, Camera, beginUpdateCB); SAME(RwCamera, viewWindow, Camera, viewWindow);
SAME(RwCamera, viewOffset, Camera, viewOffset); SAME(RwCamera, nearPlane, Camera, nearPlane); SAME(RwCamera, fogPlane, Camera, fogPlane);
SAME(RwCamera, projectionType, Camera, projection); SAME(RwCamera, viewMatrix, Camera, viewMatrix); SAME(RwCamera, zScale, Camera, zScale);
SAME(RwCamera, frustumPlanes, Camera, frustumPlanes); SAME(RwCamera, frustumCorners, Camera, frustumCorners);
SAME(RwCamera, frustumBoundBox, Camera, frustumBoundBox); SAME(RwCamera, frameBuffer, Camera, frameBuffer);
SAME(RwCamera, zBuffer, Camera, zBuffer); SAME(RwCamera, inClumpLink, Camera, inClump); SAME(RwCamera, world, Camera, world);
SAME(RwFrustumPlane, closestZ, FrustumPlane, closestZ);
TAIL(RwCamera, recipViewWindow, Camera);

SIZE(RpMaterial, Material);
SAME(RpMaterial, texture, Material, texture); SAME(RpMaterial, color, Material, color); SAME(RpMaterial, surfaceProps, Material, surfaceProps);
SAME(RpMaterial, pipeline, Material, pipeline); SAME(RpMaterial, refCount, Material, refCount);
SAME(RwSurfaceProperties, ambient, SurfaceProperties, ambient); SAME(RwSurfaceProperties, specular, SurfaceProperties, specular);
SIZE(RpMaterialList, MaterialList); SIZE(RpTriangle, Triangle); SAME(RpTriangle, matIndex, Triangle, matId);
SIZE(RpMeshHeader, MeshHeader); SAME(RpMeshHeader, numMeshes, MeshHeader, numMeshes);
SAME(RpMeshHeader, totalIndicesInMesh, MeshHeader, totalIndices); SAME(RpMeshHeader, serialNum, MeshHeader, serialNum);
SIZE(RpMesh, Mesh); SAME(RpMesh, material, Mesh, material);
SIZE(RpMorphTarget, MorphTarget); SAME(RpMorphTarget, verts, MorphTarget, vertices); SAME(RpMorphTarget, normals, MorphTarget, normals);

SAME(RpGeometry, flags, Geometry, flags); SAME(RpGeometry, lockedSinceLastInst, Geometry, lockedSinceInst);
SAME(RpGeometry, numTriangles, Geometry, numTriangles); SAME(RpGeometry, numTexCoordSets, Geometry, numTexCoordSets);
SAME(RpGeometry, triangles, Geometry, triangles); SAME(RpGeometry, preLitLum, Geometry, colors); SAME(RpGeometry, texCoords, Geometry, texCoords);
SAME(RpGeometry, morphTarget, Geometry, morphTargets); SAME(RpGeometry, matList, Geometry, matList);
SAME(RpGeometry, mesh, Geometry, meshHeader); SAME(RpGeometry, instanceData, Geometry, instData); SAME(RpGeometry, refCount, Geometry, refCount);
TAIL(RpGeometry, repEntry, Geometry);

SAME(RpAtomic, geometry, Atomic, geometry); SAME(RpAtomic, boundingSphere, Atomic, boundingSphere);
SAME(RpAtomic, worldBoundingSphere, Atomic, worldBoundingSphere); SAME(RpAtomic, clump, Atomic, clump);
SAME(RpAtomic, inClumpLink, Atomic, inClump); SAME(RpAtomic, pipeline, Atomic, pipeline); SAME(RpAtomic, renderCallBack, Atomic, renderCB);
SAME(RpAtomic, world, Atomic, world); SAME(RpAtomic, originalSync, Atomic, originalSync);
TAIL(RpAtomic, repEntry, Atomic);

SAME(RpClump, atomicList, Clump, atomics); SAME(RpClump, lightList, Clump, lights); SAME(RpClump, cameraList, Clump, cameras);
SAME(RpClump, world, Clump, world); SAME(RpClump, inWorldLink, Clump, inWorld);
TAIL(RpClump, callback, Clump);

SAME(RpLight, radius, Light, radius); SAME(RpLight, color, Light, color); SAME(RpLight, minusCosAngle, Light, minusCosAngle);
SAME(RpLight, inWorld, Light, inWorld); SAME(RpLight, inClumpLink, Light, inClump); SAME(RpLight, originalSync, Light, originalSync);
TAIL(RpLight, WorldSectorsInLight, Light);

SAME(RpWorld, lightList, World, localLights); SAME(RpWorld, directionalLightList, World, globalLights); SAME(RpWorld, clumpList, World, clumps);
TAIL(RpWorld, flags, World);

SIZE(RxPipeline, ObjPipeline); SAME(RxPipeline, pluginData, ObjPipeline, pluginData); SAME(RxPipeline, render, ObjPipeline, impl.render);
SAME(RpAtomic, pipeline, Atomic, pipeline);

SIZE(RtAnimAnimation, Animation); SAME(RtAnimAnimation, pFrames, Animation, keyframes);
SIZE(RtAnimInterpolatorInfo, AnimInterpolatorInfo);
SAME(RtAnimInterpolatorInfo, customDataSize, AnimInterpolatorInfo, customDataSize);
SAME(RtAnimInterpolatorInfo, keyFrameApplyCB, AnimInterpolatorInfo, applyCB);
SAME(RtAnimInterpolatorInfo, keyFrameInterpolateCB, AnimInterpolatorInfo, interpCB);
SIZE(RtAnimInterpolator, AnimInterpolator);
SAME(RtAnimInterpolator, currentInterpKeyFrameSize, AnimInterpolator, currentInterpKeyFrameSize);
SAME(RtAnimInterpolator, numNodes, AnimInterpolator, numNodes); SAME(RtAnimInterpolator, keyFrameApplyCB, AnimInterpolator, applyCB);

SIZE(RpHAnimHierarchy, HAnimHierarchy);
SAME(RpHAnimHierarchy, pMatrixArray, HAnimHierarchy, matrices); SAME(RpHAnimHierarchy, pNodeInfo, HAnimHierarchy, nodeInfo);
SAME(RpHAnimHierarchy, parentFrame, HAnimHierarchy, parentFrame); SAME(RpHAnimHierarchy, currentAnim, HAnimHierarchy, interpolator);
SIZE(RpHAnimNodeInfo, HAnimNodeInfo); SAME(RpHAnimNodeInfo, pFrame, HAnimNodeInfo, frame);
SIZE(RpHAnimInterpFrame, HAnimInterpFrame); SAME(RpHAnimInterpFrame, t, HAnimInterpFrame, t);
SIZE(RpHAnimKeyFrame, HAnimKeyFrame); SAME(RpHAnimKeyFrame, t, HAnimKeyFrame, t);

SIZE(rpMatFXMaterialData, MatFX); SAME(rpMatFXMaterialData, flags, MatFX, type); SAME(rpMatFXMaterialData, data[1], MatFX, fx[1]);
SAME(rpMatFXMaterialData, data[0].data.bumpMap.bumpTexture, MatFX, fx[0].bump.tex);
SAME(rpMatFXMaterialData, data[0].data.bumpMap.coef, MatFX, fx[0].bump.coefficient);
SAME(rpMatFXMaterialData, data[0].data.envMap.coef, MatFX, fx[0].env.coefficient);
SAME(rpMatFXMaterialData, data[0].data.dual.dstBlendMode, MatFX, fx[0].dual.dstBlend);
SAME(rpMatFXMaterialData, data[0].data.uvAnim.dualTransform, MatFX, fx[0].uvtransform.dualTransform);

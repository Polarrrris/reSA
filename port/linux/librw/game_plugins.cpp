// Host adapters for CPU-decoded material and vertex colour records. Keep the
// game's plugin slots and pool ABI; never use them as offsets on rw:: objects.
#include "Game/Pipes/MBR/CustomCarEnvMapPipeline.h"
#include "Game/Pipes/MBR/CustomBuildingDNPipeline.h"
#include "Game/RwStuff/MemoryMgr.h"
#include "game_input.h"

namespace {
typedef CCustomCarEnvMapPipeline Car;
typedef CustomEnvMapPipeMaterialData Environment;
typedef CustomSpecMapPipeMaterialData Specular;

template<class T> T *&slot(void *object, int offset)
{
    return *RWPLUGINOFFSET(T *, object, offset);
}

template<class T> const T *sourceSlot(const void *object, int offset)
{
    return *reinterpret_cast<T *const *>(static_cast<const RwUInt8 *>(object) + offset);
}

// The default environment is immutable. MatFX owns the environment texture;
// only the non-default material payload belongs to this extension.
void releaseEnvironment(Environment *&dst)
{
    if (dst && dst != &Car::fakeEnvMapPipeMatData) Car::m_gEnvMapPipeMatDataPool->Delete(dst);
    dst = &Car::fakeEnvMapPipeMatData;
}

void assignEnvironment(Environment *&dst, const Environment *src)
{
    if (!src || src == &Car::fakeEnvMapPipeMatData) {
        releaseEnvironment(dst);
        return;
    }
    if (!dst || dst == &Car::fakeEnvMapPipeMatData) {
        dst = Car::m_gEnvMapPipeMatDataPool->New();
        if (!dst) {
            dst = &Car::fakeEnvMapPipeMatData;
            return;
        }
    }
    *dst = *src;
}

// Take one owned texture reference on entry, including on pool exhaustion.
void assignSpecular(Specular *&dst, RwTexture *texture, float coefficient)
{
    if (!dst && texture) {
        dst = Car::m_gSpecMapPipeMatDataPool->New();
        if (!dst) {
            RwTextureDestroy(texture);
            return;
        }
    } else if (dst && dst->pSpecularTexture) {
        RwTextureDestroy(dst->pSpecularTexture);
    }
    if (texture) {
        dst->fSpecularity = coefficient;
        dst->pSpecularTexture = texture;
    } else if (dst) {
        Car::m_gSpecMapPipeMatDataPool->Delete(dst);
        dst = NULL;
    }
}

void releaseColours(CDNGeomExtension &ext)
{
    if (ext.m_pNightColTable) CMemoryMgr::Free(ext.m_pNightColTable);
    if (ext.m_pDayColTable) CMemoryMgr::Free(ext.m_pDayColTable);
    memset(&ext, 0, sizeof(ext));
}
}

void *Car::pluginEnvMatConstructorCB(void *obj, int offset, int)
{
    slot<Environment>(obj, offset) = &fakeEnvMapPipeMatData;
    return obj;
}

void *Car::pluginEnvMatDestructorCB(void *obj, int offset, int)
{
    releaseEnvironment(slot<Environment>(obj, offset));
    return obj;
}

void *Car::pluginEnvMatCopyConstructorCB(void *dst, const void *src, int offset, int)
{
    // The PC callback copied only the pointer-sized prefix, sometimes into the shared default.
    if (dst != src) assignEnvironment(slot<Environment>(dst, offset), sourceSlot<Environment>(src, offset));
    return dst;
}

RwStream *Car::pluginEnvMatStreamReadCB(RwStream *s, int length, void *obj, int offset, int)
{
    LibrwGameInput input;
    if (!input.read(s, length, LIBRW_CAR_ENV)) return NULL;
    Environment data = {};
    data.SetfEnvScaleX(input.record.env.scaleX);
    data.SetfEnvScaleY(input.record.env.scaleY);
    data.SetfEnvTransSclX(input.record.env.translationX);
    data.SetfEnvTransSclY(input.record.env.translationY);
    data.cfShininess = static_cast<uint8>(ClFtol(input.record.env.shininess * 255.0f));
    assignEnvironment(slot<Environment>(obj, offset), IsCustomEnvMapPipeMaterialDataDefault(&data) ? NULL : &data);
    return s;
}

void *Car::pluginSpecMatConstructorCB(void *obj, int offset, int)
{
    slot<Specular>(obj, offset) = NULL;
    return obj;
}

void *Car::pluginSpecMatDestructorCB(void *obj, int offset, int)
{
    assignSpecular(slot<Specular>(obj, offset), NULL, 0);
    return obj;
}

void *Car::pluginSpecMatCopyConstructorCB(void *dst, const void *src, int offset, int)
{
    if (dst == src) return dst;
    const Specular *data = sourceSlot<Specular>(src, offset);
    RwTexture *texture = data ? data->pSpecularTexture : NULL;
    if (texture) RwTextureAddRef(texture);
    assignSpecular(slot<Specular>(dst, offset), texture, data ? data->fSpecularity : 0);
    return dst;
}

RwStream *Car::pluginSpecMatStreamReadCB(RwStream *s, int length, void *obj, int offset, int)
{
    LibrwGameInput input;
    if (!input.read(s, length, LIBRW_CAR_SPEC)) return NULL;
    const float value = input.record.spec.coefficient;
    RwTexture *texture = value != 0.0f ? RwTextureRead(input.record.spec.name, NULL) : NULL;
    assignSpecular(slot<Specular>(obj, offset), texture, value);
    return s;
}

void *CCustomBuildingDNPipeline::pluginExtraVertColourConstructorCB(void *obj, int offset, int)
{
    memset(RWPLUGINOFFSET(CDNGeomExtension, obj, offset), 0, sizeof(CDNGeomExtension));
    return obj;
}

void *CCustomBuildingDNPipeline::pluginExtraVertColourDestructorCB(void *obj, int offset, int)
{
    releaseColours(*RWPLUGINOFFSET(CDNGeomExtension, obj, offset));
    return obj;
}

RwStream *CCustomBuildingDNPipeline::pluginExtraVertColourStreamReadCB(RwStream *s, int length, void *obj,
                                                                      int offset, int)
{
    RpGeometry *geometry = static_cast<RpGeometry *>(obj);
    LibrwGameInput input;
    if (!input.read(s, length, LIBRW_NIGHT, geometry->numVertices)) return NULL;
    CDNGeomExtension next = {};
    const unsigned bytes = input.record.night.bytes;
    if (bytes) {
        next.m_pNightColTable = static_cast<RwRGBA *>(CMemoryMgr::Malloc(bytes, 0));
        next.m_pDayColTable = static_cast<RwRGBA *>(CMemoryMgr::Malloc(bytes, 0));
        if (!next.m_pNightColTable || !next.m_pDayColTable) {
            releaseColours(next);
            return NULL;
        }
        next.m_fCurrentDNValue = 1.0f;
        memcpy(next.m_pNightColTable, input.record.night.rgba, bytes);
        if (geometry->preLitLum) memcpy(next.m_pDayColTable, geometry->preLitLum, bytes);
        else memcpy(next.m_pDayColTable, next.m_pNightColTable, bytes);
    }
    CDNGeomExtension &live = *RWPLUGINOFFSET(CDNGeomExtension, obj, offset);
    releaseColours(live);
    live = next;
    return s;
}

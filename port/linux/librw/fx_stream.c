#include "fx_abi.h"
#include "matfx_pipeline.h"
#include "attach_abi.h"
#include "registry.h"
#include "sector_abi.h"
#include <rpcriter.h>
#include <string.h>
#include <stdint.h>

#define ABI __attribute__((visibility("default")))
ABI RwInt32 MatFXMaterialDataOffset;
ABI RwMatFXInfo MatFXInfo;
static RwInt32 atomicOffset, sectorOffset, blockSize = 128, preallocate = 1;
static RwFreeList pool;
ABI void RpMatFXMaterialDataSetFreeListCreateParams(RwInt32 count, RwInt32 blocks)
{
    blockSize = count;
    preallocate = blocks;
}
static void *start(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!MatFXInfo.Module.numInstances) {
        RwFreeList *list = RwFreeListCreateAndPreallocateSpace(sizeof(rpMatFXMaterialData), blockSize,
            __alignof__(rpMatFXMaterialData), preallocate, &pool, rwMEMHINTDUR_GLOBAL | rwID_MATERIALEFFECTSPLUGIN);
        if (!list) return NULL;
        if (!_rpMatFXPipelinesCreate()) {
            RwFreeListDestroy(list);
            return NULL;
        }
        MatFXInfo.MaterialData = list;
        LibrwFXHost host = {MatFXMaterialDataOffset, atomicOffset, sectorOffset, list,
                            LibrwMatFXAtomicPipeline(), LibrwMatFXSectorPipeline()};
        LibrwBindFX(&host);
    }
    ++MatFXInfo.Module.numInstances;
    return instance;
}
static void *stop(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!--MatFXInfo.Module.numInstances) {
        LibrwBindFX(NULL);
        _rpMatFXPipelinesDestroy();
        RwFreeListDestroy(MatFXInfo.MaterialData);
        MatFXInfo.MaterialData = NULL;
    }
    return instance;
}
static void *reset(void *o, RwInt32 offset, RwInt32 size)
{
    memset((RwUInt8 *)o + offset, 0, size);
    return o;
}
static void *destroy(void *o, RwInt32 offset, RwInt32 size)
{
    rpMatFXMaterialData **slot = MATFXMATERIALGETDATA(o);
    if (*slot) {
        LibrwFXClear(*slot);
        RwFreeListFree(MatFXInfo.MaterialData, *slot);
        *slot = NULL;
    }
    return o;
}
static void *copy(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    const rpMatFXMaterialData *d = *MATFXMATERIALGETDATA(src);
    if (dst == src) return dst;
    if (!d) return destroy(dst, offset, size);
    if (!RpMatFXMaterialSetEffects(dst, d->flags)) return NULL;
    rpMatFXMaterialData *out = *MATFXMATERIALGETDATA(dst);
    LibrwFXClear(out);
    *out = *d;
    /* Frames and UV matrices are borrowed. Only texture slots hold references. */
    for (int i = 0; i < rpMAXPASS; ++i) {
        MatFXEffectUnion *u = &out->data[i].data;
        switch (out->data[i].flag) {
        case rpMATFXEFFECTBUMPMAP:
            if (u->bumpMap.bumpTexture) RwTextureAddRef(u->bumpMap.bumpTexture);
            if (u->bumpMap.texture) RwTextureAddRef(u->bumpMap.texture);
            break;
        case rpMATFXEFFECTENVMAP: if (u->envMap.texture) RwTextureAddRef(u->envMap.texture); break;
        case rpMATFXEFFECTDUAL: if (u->dual.texture) RwTextureAddRef(u->dual.texture); break;
        default: break;
        }
    }
    return dst;
}
ABI RwStream *_rpMatFXStreamWriteTexture(RwStream *s, const RwTexture *t)
{
    RwInt32 present = t != NULL;
    return RwStreamWriteInt32(s, &present, 4) && (!t || RwTextureStreamWrite(t, s)) ? s : NULL;
}
ABI RwStream *_rpMatFXStreamReadTexture(RwStream *s, RwTexture **out)
{
    RwInt32 present;
    if (!RwStreamReadInt32(s, &present, 4)) return NULL;
    *out = NULL;
    if (!present) return s;
    if (!RwStreamFindChunk(s, rwID_TEXTURE, NULL, NULL)) return NULL;
    RwError error;
    RwErrorGet(&error);
    *out = RwTextureStreamRead(s);
    if (!*out) {
        RwErrorGet(&error);
        if (error.errorCode != E_RW_NOERROR && error.errorCode != E_RW_READTEXMASK) {
            RwErrorSet(&error);
            return NULL;
        }
    }
    return s;
}
ABI RwUInt32 _rpMatFXStreamSizeTexture(const RwTexture *t)
{
    return 4 + (t ? rwCHUNKHEADERSIZE + RwTextureStreamGetSize(t) : 0);
}
static RwInt32 materialSize(const void *o, RwInt32 offset, RwInt32 size)
{
    const rpMatFXMaterialData *d = *MATFXMATERIALGETDATA(o);
    if (!d || !d->flags) return 0;
    uint64_t n = 4 + 4 * rpMAXPASS;
    for (int i = 0; i < rpMAXPASS; ++i) {
        const MatFXEffectUnion *u = &d->data[i].data;
        switch (d->data[i].flag) {
        case rpMATFXEFFECTBUMPMAP:
            n += 4ULL + _rpMatFXStreamSizeTexture(u->bumpMap.texture) + _rpMatFXStreamSizeTexture(u->bumpMap.bumpTexture);
            break;
        case rpMATFXEFFECTENVMAP: n += 8ULL + _rpMatFXStreamSizeTexture(u->envMap.texture); break;
        case rpMATFXEFFECTDUAL: n += 8ULL + _rpMatFXStreamSizeTexture(u->dual.texture); break;
        default: break;
        }
    }
    return n <= INT32_MAX ? (RwInt32)n : -1;
}
static RwStream *writeMaterial(RwStream *s, RwInt32 n, const void *o, RwInt32 offset, RwInt32 size)
{
    const rpMatFXMaterialData *d = *MATFXMATERIALGETDATA(o);
    if (!d || n <= 0 || n != materialSize(o, offset, size)) return NULL;
    RwInt32 word = d->flags;
    if (!RwStreamWriteInt32(s, &word, 4)) return NULL;
    for (int i = 0; i < rpMAXPASS; ++i) {
        const MatFXEffectUnion *u = &d->data[i].data;
        word = d->data[i].flag;
        if (!RwStreamWriteInt32(s, &word, 4)) return NULL;
        switch (word) {
        case rpMATFXEFFECTBUMPMAP: {
            RwReal coef = -u->bumpMap.coef;
            if (!RwStreamWriteReal(s, &coef, 4) || !_rpMatFXStreamWriteTexture(s, u->bumpMap.texture) ||
                !_rpMatFXStreamWriteTexture(s, u->bumpMap.bumpTexture)) return NULL;
            break;
        }
        case rpMATFXEFFECTENVMAP:
            if (!RwStreamWriteReal(s, &u->envMap.coef, 4) || !RwStreamWriteInt32(s, &u->envMap.useFrameBufferAlpha, 4) ||
                !_rpMatFXStreamWriteTexture(s, u->envMap.texture)) return NULL;
            break;
        case rpMATFXEFFECTDUAL: {
            RwInt32 blend[] = {u->dual.srcBlendMode, u->dual.dstBlendMode};
            if (!RwStreamWriteInt32(s, blend, 8) || !_rpMatFXStreamWriteTexture(s, u->dual.texture)) return NULL;
            break;
        }
        }
    }
    return s;
}
static RwStream *readMaterial(RwStream *s, RwInt32 n, void *o, RwInt32 offset, RwInt32 size)
{
    RwInt32 flags, word;
    rpMatFXMaterialData **slot = MATFXMATERIALGETDATA(o), *old = *slot;
    if (n < 12 || !RwStreamReadInt32(s, &flags, 4)) return NULL;
    *slot = NULL;
    if (!RpMatFXMaterialSetEffects(o, flags)) goto fail;
    for (int i = 0; i < rpMAXPASS; ++i) {
        MatFXEffectData *p = &(*slot)->data[i];
        if (!RwStreamReadInt32(s, &word, 4) || word != (RwInt32)p->flag) goto fail;
        switch (word) {
        case rpMATFXEFFECTBUMPMAP: {
            MatFXBumpMapData *b = &p->data.bumpMap;
            if (!RwStreamReadReal(s, &b->coef, 4) || !_rpMatFXStreamReadTexture(s, &b->texture) ||
                !_rpMatFXStreamReadTexture(s, &b->bumpTexture)) goto fail;
            b->coef = -b->coef;
            if (b->texture) {
                RwRaster *r = b->texture->raster;
                b->invBumpWidth = r && r->width ? 1.0f / r->width : 0;
            } else if (b->bumpTexture && !RpMatFXMaterialSetBumpMapTexture(o, b->bumpTexture)) goto fail;
            break;
        }
        case rpMATFXEFFECTENVMAP: {
            MatFXEnvMapData *e = &p->data.envMap;
            if (!RwStreamReadReal(s, &e->coef, 4) || !RwStreamReadInt32(s, &e->useFrameBufferAlpha, 4) ||
                !_rpMatFXStreamReadTexture(s, &e->texture)) goto fail;
            break;
        }
        case rpMATFXEFFECTDUAL: {
            RwInt32 blend[2];
            if (!RwStreamReadInt32(s, blend, 8) || !_rpMatFXStreamReadTexture(s, &p->data.dual.texture)) goto fail;
            RpMatFXMaterialSetDualBlendModes(o, blend[0], blend[1]);
            break;
        }
        }
    }
    if (old) {
        LibrwFXClear(old);
        RwFreeListFree(MatFXInfo.MaterialData, old);
    }
    return s;
fail:
    destroy(o, offset, size);
    *slot = old;
    return NULL;
}
static void *copyFlag(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    *(RwBool *)((RwUInt8 *)dst + offset) = *(const RwBool *)((const RwUInt8 *)src + offset);
    return dst;
}
static RwInt32 flagSize(const void *o, RwInt32 offset, RwInt32 size)
{
    return *(const RwBool *)((const RwUInt8 *)o + offset) ? 4 : 0;
}
static RwStream *writeFlag(RwStream *s, RwInt32 n, const void *o, RwInt32 offset, RwInt32 size)
{
    return RwStreamWriteInt32(s, (const RwInt32 *)((const RwUInt8 *)o + offset), 4);
}
static RwStream *readAtomic(RwStream *s, RwInt32 n, void *o, RwInt32 offset, RwInt32 size)
{
    RwInt32 enabled;
    return n == 4 && RwStreamReadInt32(s, &enabled, 4) && (!enabled || RpMatFXAtomicEnableEffects(o)) ? s : NULL;
}
static RwStream *readSector(RwStream *s, RwInt32 n, void *o, RwInt32 offset, RwInt32 size)
{
    RwInt32 enabled;
    return n == 4 && RwStreamReadInt32(s, &enabled, 4) && (!enabled || RpMatFXWorldSectorEnableEffects(o)) ? s : NULL;
}
ABI void PortDescribeFX(void)
{
    const LibrwModulePlan plan = {
        .engine = {{0, rwID_MATERIALEFFECTSPLUGIN, start, stop}},
        .extensions = {
            {LibrwMaterialRegistry(), sizeof(rpMatFXMaterialData *), &MatFXMaterialDataOffset,
             reset, destroy, copy, readMaterial, writeMaterial, materialSize},
            {LibrwRpAtomicRegistry(), sizeof(RwBool), &atomicOffset, reset, reset, copyFlag, readAtomic, writeFlag, flagSize},
            {LibrwSectorRegistry(), sizeof(RwBool), &sectorOffset, reset, reset, copyFlag, readSector, writeFlag, flagSize}},
    };
    LibrwDescribeModule(LIBRW_FX_MODULE, &plan);
}

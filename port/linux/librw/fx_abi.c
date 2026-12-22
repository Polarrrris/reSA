#include "fx_abi.h"
#include <string.h>
#include "resample_abi.h"
#define RwImageCreateResample(...) NULL /* Until rw::MatFX replaces this file. */
#define RwImageApplyMask(...) NULL
#define ABI __attribute__((visibility("default")))
static LibrwFXHost fx;
void LibrwBindFX(const LibrwFXHost *host) { fx = host ? *host : (LibrwFXHost){0}; }
static rpMatFXMaterialData *data(const RpMaterial *m)
{
    return m && fx.materialData ? *(rpMatFXMaterialData **)((RwUInt8 *)m + fx.materialOffset) : NULL;
}
static MatFXEffectUnion *pass(const RpMaterial *m, RpMatFXMaterialFlags flag)
{
    rpMatFXMaterialData *d = data(m);
    if (d) for (unsigned i = 0; i < rpMAXPASS; ++i)
        if (d->data[i].flag == flag) return &d->data[i].data;
    return NULL;
}
static void drop(RwTexture *t) { if (t) RwTextureDestroy(t); }
static void replace(RwTexture **slot, RwTexture *t)
{
    /* Acquire before release, including self assignment at refcount one. */
    if (t) ++t->refCount;
    drop(*slot); *slot = t;
}
ABI RpMatFXMaterialFlags RpMatFXMaterialGetEffects(const RpMaterial *m)
{ rpMatFXMaterialData *d = data(m); return d ? d->flags : rpMATFXEFFECTNULL; }
void LibrwFXClear(rpMatFXMaterialData *d)
{
    for (unsigned i=0;i<rpMAXPASS;++i) {
        MatFXEffectData *p = &d->data[i];
        switch (p->flag) {
        case rpMATFXEFFECTBUMPMAP: drop(p->data.bumpMap.texture); drop(p->data.bumpMap.bumpTexture); break;
        case rpMATFXEFFECTENVMAP: drop(p->data.envMap.texture); break;
        case rpMATFXEFFECTDUAL: drop(p->data.dual.texture); break;
        default: break;
        }
    }
    memset(d, 0, sizeof(*d));
}
ABI RpMaterial *RpMatFXMaterialSetEffects(RpMaterial *m, RpMatFXMaterialFlags flag)
{
    static const RpMatFXMaterialFlags passes[][2] = {
        {0,0}, {1,0}, {2,0}, {1,2}, {4,0}, {5,0}, {5,4}
    };
    if (!m || !fx.materialData || flag < 0 || flag >= rpMATFXEFFECTMAX) return NULL;
    rpMatFXMaterialData **slot = (rpMatFXMaterialData **)((RwUInt8 *)m + fx.materialOffset);
    if (!*slot) { *slot = RwFreeListAlloc(fx.materialData, rwMEMHINTDUR_EVENT | rwID_MATERIALEFFECTSPLUGIN); if (!*slot) return NULL; memset(*slot,0,sizeof(**slot)); }
    rpMatFXMaterialData *d = *slot;
    if (flag == rpMATFXEFFECTNULL || (d->flags && d->flags != flag)) {
        LibrwFXClear(d);
    }
    d->flags = flag;
    for (unsigned i=0;i<rpMAXPASS;++i) d->data[i].flag = passes[flag][i];
    if (pass(m,rpMATFXEFFECTDUAL)) RpMatFXMaterialSetDualBlendModes(m,rwBLENDSRCALPHA,rwBLENDINVSRCALPHA);
    return m;
}
ABI RwFrame * RpMatFXMaterialGetBumpMapFrame(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTBUMPMAP); return p ? p->bumpMap.frame : 0; }
ABI RpMaterial *RpMatFXMaterialSetBumpMapFrame(RpMaterial *m, RwFrame * v) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTBUMPMAP); if (!p) return NULL; p->bumpMap.frame=v; return m; }
ABI RwReal RpMatFXMaterialGetBumpMapCoefficient(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTBUMPMAP); return p ? -p->bumpMap.coef : 0; }
ABI RpMaterial *RpMatFXMaterialSetBumpMapCoefficient(RpMaterial *m, RwReal v) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTBUMPMAP); if (!p) return NULL; p->bumpMap.coef=-v; return m; }
ABI RwTexture * RpMatFXMaterialGetBumpMapTexture(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTBUMPMAP); return p ? p->bumpMap.bumpTexture : 0; }
ABI RwTexture * RpMatFXMaterialGetBumpMapBumpedTexture(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTBUMPMAP); return p ? p->bumpMap.texture : 0; }
ABI RwFrame * RpMatFXMaterialGetEnvMapFrame(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); return p ? p->envMap.frame : 0; }
ABI RpMaterial *RpMatFXMaterialSetEnvMapFrame(RpMaterial *m, RwFrame * v) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); if (!p) return NULL; p->envMap.frame=v; return m; }
ABI RwReal RpMatFXMaterialGetEnvMapCoefficient(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); return p ? p->envMap.coef : 0; }
ABI RpMaterial *RpMatFXMaterialSetEnvMapCoefficient(RpMaterial *m, RwReal v) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); if (!p) return NULL; p->envMap.coef=v; return m; }
ABI RwBool RpMatFXMaterialGetEnvMapFrameBufferAlpha(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); return p ? p->envMap.useFrameBufferAlpha : 0; }
ABI RpMaterial *RpMatFXMaterialSetEnvMapFrameBufferAlpha(RpMaterial *m, RwBool v) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); if (!p) return NULL; p->envMap.useFrameBufferAlpha=v; return m; }
ABI RwTexture * RpMatFXMaterialGetEnvMapTexture(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); return p ? p->envMap.texture : 0; }
ABI RpMaterial *RpMatFXMaterialSetEnvMapTexture(RpMaterial *m, RwTexture * v) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTENVMAP); if (!p) return NULL; replace(&p->envMap.texture,v); return m; }
ABI RwTexture * RpMatFXMaterialGetDualTexture(const RpMaterial *m) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTDUAL); return p ? p->dual.texture : 0; }
ABI RpMaterial *RpMatFXMaterialSetDualTexture(RpMaterial *m, RwTexture * v) { MatFXEffectUnion *p=pass(m,rpMATFXEFFECTDUAL); if (!p) return NULL; replace(&p->dual.texture,v); return m; }
ABI RpMaterial *RpMatFXMaterialSetDualBlendModes(RpMaterial *m,RwBlendFunction src,RwBlendFunction dst)
{ MatFXEffectUnion *p=pass(m,rpMATFXEFFECTDUAL); if (!p) return NULL; p->dual.srcBlendMode=src; p->dual.dstBlendMode=dst;
  return m; }
ABI const RpMaterial *RpMatFXMaterialGetDualBlendModes(const RpMaterial *m,RwBlendFunction *src,RwBlendFunction *dst)
{ MatFXEffectUnion *p=pass(m,rpMATFXEFFECTDUAL); if (!p) return NULL; if(src)*src=p->dual.srcBlendMode; if(dst)*dst=p->dual.dstBlendMode; return m; }
ABI RpMaterial *RpMatFXMaterialSetUVTransformMatrices(RpMaterial *m,RwMatrix *base,RwMatrix *dual)
{ MatFXEffectUnion *p=pass(m,rpMATFXEFFECTUVTRANSFORM); if (!p) return NULL; p->uvAnim=(MatFXUVAnimData){base,dual}; return m; }
ABI const RpMaterial *RpMatFXMaterialGetUVTransformMatrices(const RpMaterial *m,RwMatrix **base,RwMatrix **dual)
{ MatFXEffectUnion *p=pass(m,rpMATFXEFFECTUVTRANSFORM); if (!p) return NULL; if(base)*base=p->uvAnim.baseTransform; if(dual)*dual=p->uvAnim.dualTransform; return m; }
ABI RpAtomic *RpMatFXAtomicEnableEffects(RpAtomic *o) { if (!o || !fx.atomicPipeline) return NULL; RwBool *enabled=(RwBool *)((RwUInt8 *)o+fx.atomicOffset); if (!*enabled) { RpAtomicSetPipeline(o,fx.atomicPipeline); *enabled=TRUE; } return o; }
ABI RwBool RpMatFXAtomicQueryEffects(RpAtomic *o) { return o && fx.atomicPipeline ? *(RwBool *)((RwUInt8 *)o+fx.atomicOffset) : FALSE; }
ABI RpWorldSector *RpMatFXWorldSectorEnableEffects(RpWorldSector *o) { if (!o || !fx.sectorPipeline) return NULL; RwBool *enabled=(RwBool *)((RwUInt8 *)o+fx.sectorOffset); if (!*enabled) { o->pipeline=fx.sectorPipeline; *enabled=TRUE; } return o; }
ABI RwBool RpMatFXWorldSectorQueryEffects(RpWorldSector *o) { return o && fx.sectorPipeline ? *(RwBool *)((RwUInt8 *)o+fx.sectorOffset) : FALSE; }
ABI RwBool RpMaterialUVAnimExists(const RpMaterial *m)
{ RpUVAnimMaterialExtension *e=LibrwUVExtension(m); if(e)for(unsigned i=0;i<RP_UVANIM_MAXSLOTS;++i)if(e->interp[i])return TRUE; return FALSE; }
ABI RpUVAnimInterpolator *RpMaterialUVAnimGetInterpolator(RpMaterial *m,RwUInt32 slot)
{ RpUVAnimMaterialExtension *e=LibrwUVExtension(m); return e && slot<RP_UVANIM_MAXSLOTS ? e->interp[slot] : NULL; }
ABI RpMaterial *RpMaterialUVAnimSetInterpolator(RpMaterial *m,RpUVAnimInterpolator *interp,RwUInt32 slot)
{ RpUVAnimMaterialExtension *e=LibrwUVExtension(m); if(!e || slot>=RP_UVANIM_MAXSLOTS)return NULL; e->interp[slot]=interp; return m; }
ABI RpMaterial *RpMaterialUVAnimSetCurrentTime(RpMaterial *m, RwReal time)
{
    RpUVAnimMaterialExtension *e = LibrwUVExtension(m);
    if (!e) return NULL;
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i)
        if (e->interp[i] && !RtAnimInterpolatorSetCurrentTime(e->interp[i], time)) return NULL;
    return m;
}
ABI RpMaterial *RpMaterialUVAnimAddAnimTime(RpMaterial *m, RwReal time)
{
    RpUVAnimMaterialExtension *e = LibrwUVExtension(m);
    if (!e) return NULL;
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i)
        if (e->interp[i] && !RtAnimInterpolatorAddAnimTime(e->interp[i], time)) return NULL;
    return m;
}
ABI RpMaterial *RpMaterialUVAnimSubAnimTime(RpMaterial *m, RwReal time)
{
    RpUVAnimMaterialExtension *e = LibrwUVExtension(m);
    if (!e) return NULL;
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i)
        if (e->interp[i] && !RtAnimInterpolatorSubAnimTime(e->interp[i], time)) return NULL;
    return m;
}
ABI RpMaterial *RpMaterialUVAnimApplyUpdate(RpMaterial *m)
{
    RpUVAnimMaterialExtension *e=LibrwUVExtension(m); if(!e)return NULL;
    for(unsigned ch=0;ch<RP_UVANIM_APPLIEDCHANNELS;++ch)if(e->uv[ch]) {
        memset(e->uv[ch],0,sizeof(RwMatrix));
        e->uv[ch]->right.x=e->uv[ch]->up.y=e->uv[ch]->at.z=1.0f;
        e->uv[ch]->flags=rwMATRIXTYPEORTHONORMAL | rwMATRIXINTERNALIDENTITY;
    }
    for(unsigned slot=0;slot<RP_UVANIM_MAXSLOTS;++slot) {
        RtAnimInterpolator *ip=e->interp[slot]; if(!ip)continue;
        if(!ip->pCurrentAnim || !ip->pCurrentAnim->customData || !ip->keyFrameApplyCB || ip->numNodes<0 || ip->numNodes>8 || ip->currentInterpKeyFrameSize<=0)return NULL;
        const _rpUVAnimCustomData *custom=ip->pCurrentAnim->customData;
        /* Advance for every node, even if its channel has no matrix. */
        for(int node=0;node<ip->numNodes;++node) {
            unsigned ch=custom->nodeToUVChannelMap[node];
            if(ch>=RP_UVANIM_APPLIEDCHANNELS || !e->uv[ch])continue;
            RwMatrix local;
            memset(&local,0,sizeof(local));
            ip->keyFrameApplyCB(&local,(RwUInt8 *)rtANIMGETINTERPFRAME(ip,0)+node*ip->currentInterpKeyFrameSize);
            if(!RwMatrixTransform(e->uv[ch],&local,rwCOMBINEPRECONCAT))return NULL;
        }
    }
    return RpMatFXMaterialSetUVTransformMatrices(m,e->uv[0],e->uv[1]);
}

/* Allocate images through the reader so plugin lifetime remains balanced. */
static RwImage *maskImageCreate(RwInt32 width, RwInt32 height, RwRaster *raster)
{
    RwImage *image = RwImageCreate(width, height, 32);
    if (!image) return NULL;
    if (!RwImageAllocatePixels(image) || (raster && !RwImageSetFromRaster(image, raster))) {
        RwImageDestroy(image);
        return NULL;
    }
    if (!raster)
        for (RwInt32 y = 0; y < height; ++y)
            memset(image->cpPixels + (size_t)y * image->stride, 255, (size_t)width * 4);
    return image;
}

static void maskName(RwChar *name, const RwTexture *base, const RwTexture *mask)
{
    const RwChar *names[2] = {base ? base->name : mask->name, mask->name};
    unsigned offsets[2] = {0, 0}, used = 0;
    while (used < rwTEXTUREBASENAMELENGTH - 2) {
        unsigned before = used;
        for (unsigned i = 0; i < 2; ++i)
            if (offsets[i] < rwTEXTUREBASENAMELENGTH && names[i][offsets[i]])
                name[used++] = names[i][offsets[i]++];
        if (used == before) break;
    }
    name[used] = 0;
}

ABI RwTexture *_rpMatFXTextureMaskCreate(const RwTexture *base, const RwTexture *mask)
{
    RwImage *color = NULL, *alpha = NULL;
    RwRaster *raster = NULL;
    RwTexture *result = NULL;
    if (!mask || !mask->raster || (base && !base->raster)) return NULL;
    RwRaster *reference = base ? base->raster : mask->raster;
    alpha = maskImageCreate(mask->raster->width, mask->raster->height, mask->raster);
    color = maskImageCreate(reference->width, reference->height, base ? reference : NULL);
    if (!alpha || !color) goto done;
    if (alpha->width != color->width || alpha->height != color->height) {
        RwImage *scaled = RwImageCreateResample(alpha, color->width, color->height);
        if (!scaled) goto done;
        RwImageDestroy(alpha);
        alpha = scaled;
    }
    if (!RwImageMakeMask(alpha) || !RwImageApplyMask(color, alpha)) goto done;
    RwInt32 width, height, depth, flags;
    if (!RwImageFindRasterFormat(color, rwRASTERTYPETEXTURE, &width, &height, &depth, &flags)) goto done;
    if (RwRasterGetFormat(reference) & rwRASTERFORMATMIPMAP)
        flags |= rwRASTERFORMATMIPMAP | rwRASTERFORMATAUTOMIPMAP;
    raster = RwRasterCreate(width, height, depth, flags);
    if (!raster || !RwRasterSetFromImage(raster, color)) goto done;
    result = RwTextureCreate(raster);
    if (!result) goto done;
    raster = NULL; /* Ownership transfers only after successful texture creation. */
    const RwTexture *settings = base ? base : mask;
    RwTextureSetFilterMode(result, RwTextureGetFilterMode(settings));
    RwTextureSetAddressing(result, RwTextureGetAddressing(settings));
    RwChar name[rwTEXTUREBASENAMELENGTH] = {0};
    maskName(name, base, mask);
    RwTextureSetName(result, name);
done:
    if (raster) RwRasterDestroy(raster);
    if (color) RwImageDestroy(color);
    if (alpha) RwImageDestroy(alpha);
    return result;
}

ABI RpMaterial *RpMatFXMaterialSetBumpMapTexture(RpMaterial *m, RwTexture *mask)
{
    MatFXEffectUnion *p = pass(m, rpMATFXEFFECTBUMPMAP);
    if (!p || (mask && !mask->raster)) return NULL;
    RwTexture *base = m->texture, *bumped = NULL;
    if (mask && mask->raster->width && (!base || (base->raster && base->raster->width))) {
        RwChar name[rwTEXTUREBASENAMELENGTH];
        maskName(name, base, mask);
        RwTexDictionary *dict = RwTexDictionaryGetCurrent();
        if (dict) bumped = RwTexDictionaryFindNamedTexture(dict, name);
        if (!bumped) {
            bumped = _rpMatFXSetupBumpMapTexture(base, mask);
            if (!bumped) return NULL;
            if (dict && !RwTexDictionaryAddTexture(dict, bumped)) {
                drop(bumped);
                return NULL;
            }
            if (dict) RwTextureAddRef(bumped);
        } else RwTextureAddRef(bumped);
    }
    RwTexture *source = mask ? bumped : base;
    RwInt32 width = source && source->raster ? source->raster->width : 0;
    replace(&p->bumpMap.bumpTexture, mask);
    drop(p->bumpMap.texture);
    p->bumpMap.texture = bumped;
    p->bumpMap.invBumpWidth = width ? 1.0f / width : 0.0f;
    return m;
}
ABI RpMaterial *RpMatFXMaterialSetupBumpMap(RpMaterial *m, RwTexture *t, RwFrame *frame, RwReal coef)
{
    return RpMatFXMaterialSetBumpMapTexture(m, t) && RpMatFXMaterialSetBumpMapFrame(m, frame)
        ? RpMatFXMaterialSetBumpMapCoefficient(m, coef) : NULL;
}
ABI RpMaterial *RpMatFXMaterialSetupEnvMap(RpMaterial *m, RwTexture *t, RwFrame *frame, RwBool alpha, RwReal coef)
{
    return RpMatFXMaterialSetEnvMapTexture(m, t) && RpMatFXMaterialSetEnvMapFrame(m, frame) &&
           RpMatFXMaterialSetEnvMapFrameBufferAlpha(m, alpha) ? RpMatFXMaterialSetEnvMapCoefficient(m, coef) : NULL;
}
ABI RpMaterial *RpMatFXMaterialSetupDualTexture(RpMaterial *m, RwTexture *t, RwBlendFunction src, RwBlendFunction dst)
{
    return RpMatFXMaterialSetDualTexture(m, t) ? RpMatFXMaterialSetDualBlendModes(m, src, dst) : NULL;
}

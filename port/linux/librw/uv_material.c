#include "attach_abi.h"
#include "animation_abi.h"
#include "registry.h"
#include "fx_abi.h"
#include <string.h>
#define ABI __attribute__((visibility("default")))

static RwInt32 materialOffset = -1;
static RwBool active;
RpUVAnimMaterialExtension *LibrwUVExtension(const RpMaterial *material)
{
    return active && material ? (RpUVAnimMaterialExtension *)((RwUInt8 *)material + materialOffset) : NULL;
}

/* Dictionary callbacks have different signatures from the animation API. */
static void *retain(void *a) { return RpUVAnimAddRef(a); }
static RwBool release(void *a) { return RpUVAnimDestroy(a); }
static const char *nameOf(const void *a) { return RpUVAnimGetName(a); }
static RwUInt32 sizeOf(const void *a) { return RtAnimAnimationStreamGetSize(a); }
static void *readEntry(RwStream *s)
{
    RtAnimAnimation *a = RtAnimAnimationStreamRead(s);
    if (!a) return NULL;
    if (a->interpInfo->typeID == rwID_UVANIMLINEAR || a->interpInfo->typeID == rwID_UVANIMPARAM) return a;
    RtAnimAnimationDestroy(a);
    return NULL;
}
static const RtDictEntryType writeEntry(const void *a, RwStream *s)
{ return RtAnimAnimationStreamWrite(a, s) ? (void *)a : NULL; }

static void *openUV(void *instance, RwInt32 offset, RwInt32 size)
{
    if (!instance || active || materialOffset < (RwInt32)sizeof(RpMaterial) ||
        !RtDictSchemaInit(&_rpUVAnimDictSchema)) return NULL;
    if (!LibrwRegisterUVSchemes()) {
        RtDictSchemaDestruct(&_rpUVAnimDictSchema);
        return NULL;
    }
    active = TRUE;
    return instance;
}
static void *closeUV(void *instance, RwInt32 offset, RwInt32 size)
{
    active = FALSE;
    RtDictSchemaDestruct(&_rpUVAnimDictSchema);
    return instance;
}
static void drop(RtAnimInterpolator *ip)
{
    if (!ip) return;
    RpUVAnimDestroy(ip->pCurrentAnim);
    RtAnimInterpolatorDestroy(ip);
}
/* MatFX borrows these matrices and is copied first. Retarget only references
 * to our storage; independent game-provided transforms must stay borrowed. */
static void retarget(RpMaterial *m, const RpUVAnimMaterialExtension *from,
                     const RpUVAnimMaterialExtension *to)
{
    RwMatrix *bound[2];
    if (!RpMatFXMaterialGetUVTransformMatrices(m, &bound[0], &bound[1])) return;
    for (unsigned i = 0; i < 2; ++i) {
        if (!bound[i]) continue;
        for (unsigned j = 0; j < RP_UVANIM_APPLIEDCHANNELS; ++j) {
            if (bound[i] == from->uv[j]) {
                bound[i] = to ? to->uv[j] : NULL;
                break;
            }
        }
    }
    RpMatFXMaterialSetUVTransformMatrices(m, bound[0], bound[1]);
}
static void clear(RpUVAnimMaterialExtension *e)
{
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i) drop(e->interp[i]);
    for (unsigned i = 0; i < RP_UVANIM_APPLIEDCHANNELS; ++i)
        if (e->uv[i]) RwMatrixDestroy(e->uv[i]);
    *e = (RpUVAnimMaterialExtension){0};
}
static void *construct(void *object, RwInt32 offset, RwInt32 size)
{
    memset((RwUInt8 *)object + offset, 0, sizeof(RpUVAnimMaterialExtension));
    return object;
}
static void *destruct(void *object, RwInt32 offset, RwInt32 size)
{
    RpUVAnimMaterialExtension *e = (void *)((RwUInt8 *)object + offset);
    retarget(object, e, NULL);
    clear(e);
    return object;
}
static RtAnimInterpolator *makeInterpolator(RpUVAnim *a)
{
    RwUInt32 n = RtAnimAnimationGetNumNodes(a);
    if (!n || n > 8 || !a->customData || (a->interpInfo->typeID != rwID_UVANIMLINEAR &&
        a->interpInfo->typeID != rwID_UVANIMPARAM)) return NULL;
    RtAnimInterpolator *ip = RtAnimInterpolatorCreate(n, sizeof(RpUVAnimInterpFrame));
    if (!ip) return NULL;
    if (!RtAnimInterpolatorSetCurrentAnim(ip, a) || !RpUVAnimAddRef(a)) {
        RtAnimInterpolatorDestroy(ip);
        return NULL;
    }
    return ip;
}
/* Allocate all missing matrices before retiring any old channel. */
static RwBool channels(RpMaterial *m, RpUVAnimMaterialExtension *e)
{
    RwBool used[RP_UVANIM_APPLIEDCHANNELS] = {0};
    RwMatrix *added[RP_UVANIM_APPLIEDCHANNELS] = {0};
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i) {
        RtAnimInterpolator *ip = e->interp[i];
        if (!ip) continue;
        if (!ip->pCurrentAnim || !ip->pCurrentAnim->customData || ip->numNodes < 1 || ip->numNodes > 8) return FALSE;
        const _rpUVAnimCustomData *data = ip->pCurrentAnim->customData;
        for (int j = 0; j < ip->numNodes; ++j) {
            unsigned ch = data->nodeToUVChannelMap[j];
            if (ch < RP_UVANIM_APPLIEDCHANNELS) used[ch] = TRUE;
        }
    }
    for (unsigned i = 0; i < RP_UVANIM_APPLIEDCHANNELS; ++i) {
        if (used[i] && !e->uv[i] && !(added[i] = RwMatrixCreate())) {
            for (unsigned j = 0; j < i; ++j) if (added[j]) RwMatrixDestroy(added[j]);
            return FALSE;
        }
    }
    RpUVAnimMaterialExtension next = *e;
    for (unsigned i = 0; i < RP_UVANIM_APPLIEDCHANNELS; ++i)
        if (!used[i] || added[i]) next.uv[i] = added[i];
    if (m) retarget(m, e, &next);
    for (unsigned i = 0; i < RP_UVANIM_APPLIEDCHANNELS; ++i)
        if (!used[i] && e->uv[i]) RwMatrixDestroy(e->uv[i]);
    *e = next;
    return TRUE;
}
ABI RpMaterial *RpMaterialSetUVAnim(RpMaterial *m, RpUVAnim *a, RwUInt32 slot)
{
    RpUVAnimMaterialExtension *e = LibrwUVExtension(m);
    if (!e || slot >= RP_UVANIM_MAXSLOTS) return NULL;
    RtAnimInterpolator *ip = makeInterpolator(a);
    if (!ip) return NULL;
    RtAnimInterpolator *old = e->interp[slot];
    e->interp[slot] = ip;
    if (!channels(m, e)) {
        e->interp[slot] = old;
        drop(ip);
        return NULL;
    }
    drop(old);
    return m;
}
static void *copyUV(void *dst, const void *src, RwInt32 offset, RwInt32 size)
{
    const RpUVAnimMaterialExtension *from = (const void *)((const RwUInt8 *)src + offset);
    RpUVAnimMaterialExtension *to = (void *)((RwUInt8 *)dst + offset), tmp = {0};
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i) {
        const RtAnimInterpolator *ip = from->interp[i];
        if (!ip) continue;
        tmp.interp[i] = makeInterpolator(ip->pCurrentAnim);
        if (!tmp.interp[i] || (ip->currentTime && !RtAnimInterpolatorSetCurrentTime(tmp.interp[i], ip->currentTime))) goto fail;
    }
    for (unsigned i = 0; i < RP_UVANIM_APPLIEDCHANNELS; ++i) {
        if (!from->uv[i]) continue;
        if (!(tmp.uv[i] = RwMatrixCreate())) goto fail;
        *tmp.uv[i] = *from->uv[i];
    }
    retarget(dst, from, &tmp);
    retarget(dst, to, &tmp);
    clear(to);
    *to = tmp;
    return dst;
fail:
    retarget(dst, from, NULL);
    clear(&tmp);
    return NULL;
}
static RpUVAnim *findOrCreate(const char *name)
{
    RtDict *dict = RtDictSchemaGetCurrentDict(&_rpUVAnimDictSchema);
    RpUVAnim *a = dict ? RtDictFindNamedEntry(dict, name) : NULL;
    if (a) return RpUVAnimAddRef(a);
    RwUInt32 channel = 0;
    a = RpUVAnimCreate(name, 1, 2, 1.0f, &channel, rpUVANIMLINEARKEYFRAMES);
    if (!a) return NULL;
    RwMatrix identity = {0};
    RwMatrixSetIdentityMacro(&identity);
    RpUVAnimKeyFrame *frames = a->pFrames;
    RpUVAnimKeyFrameInit(a, frames, frames + 1, 0, &identity);
    RpUVAnimKeyFrameInit(a, frames + 1, frames, 1, &identity);
    return a;
}
static RwStream *readUV(RwStream *s, RwInt32 length, void *object, RwInt32 offset, RwInt32 size)
{
    RpUVAnimMaterialExtension *e = LibrwUVExtension(object), tmp = {0};
    RwUInt32 bytes;
    RwInt32 flags;
    if (!e || length < rwCHUNKHEADERSIZE + 4 || !RwStreamFindChunk(s, rwID_STRUCT, &bytes, NULL) ||
        bytes > (RwUInt32)length - rwCHUNKHEADERSIZE || bytes < 4 || !RwStreamReadInt32(s, &flags, 4) ||
        (flags & ~0xff) || bytes != 4 + RP_UVANIM_MAXNAME * __builtin_popcount((unsigned)flags)) return NULL;
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i) {
        if (!(flags & (1 << i))) continue;
        char name[RP_UVANIM_MAXNAME + 1] = {0};
        if (RwStreamRead(s, name, RP_UVANIM_MAXNAME) != RP_UVANIM_MAXNAME) goto fail;
        RpUVAnim *a = findOrCreate(name);
        if (!a) goto fail;
        tmp.interp[i] = makeInterpolator(a);
        RpUVAnimDestroy(a);
        if (!tmp.interp[i]) goto fail;
    }
    if (!channels(NULL, &tmp)) goto fail;
    retarget(object, e, &tmp);
    clear(e);
    *e = tmp;
    return s;
fail:
    clear(&tmp);
    return NULL;
}
static RwInt32 sizeUV(const void *object, RwInt32 offset, RwInt32 size)
{
    const RpUVAnimMaterialExtension *e = LibrwUVExtension(object);
    RwInt32 bytes = 0;
    if (e) for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i)
        if (e->interp[i]) bytes += RP_UVANIM_MAXNAME;
    return bytes ? rwCHUNKHEADERSIZE + 4 + bytes : 0;
}
static RwStream *writeUV(RwStream *s, RwInt32 length, const void *object, RwInt32 offset, RwInt32 size)
{
    const RpUVAnimMaterialExtension *e = LibrwUVExtension(object);
    RwInt32 flags = 0, bytes = sizeUV(object, offset, size);
    if (!e || !bytes || !RwStreamWriteChunkHeader(s, rwID_STRUCT, bytes - rwCHUNKHEADERSIZE)) return NULL;
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i) if (e->interp[i]) flags |= 1 << i;
    if (!RwStreamWriteInt32(s, &flags, sizeof(flags))) return NULL;
    for (unsigned i = 0; i < RP_UVANIM_MAXSLOTS; ++i) {
        if (!e->interp[i]) continue;
        const char *name = RpUVAnimGetName(e->interp[i]->pCurrentAnim);
        if (!name || !RwStreamWrite(s, name, RP_UVANIM_MAXNAME)) return NULL;
    }
    return s;
}
ABI void PortDescribeUV(void)
{
    const RtDictSchema schema = {"UVAnim", rwID_UVANIMDICT, rwID_ANIMANIMATION,
        rwLIBRARYVERSION36000, NULL, NULL, retain, release, nameOf, sizeOf, readEntry, NULL, writeEntry};
    const LibrwModulePlan plan = {
        .engine = {{0, rwID_UVANIMPLUGIN, openUV, closeUV}},
        .extensions = {{LibrwMaterialRegistry(), sizeof(RpUVAnimMaterialExtension), &materialOffset,
                        construct, destruct, copyUV, readUV, writeUV, sizeUV}},
    };
    if (active) return;
    LibrwDescribeUV(&schema);
    LibrwDescribeModule(LIBRW_UV_MODULE, &plan);
}

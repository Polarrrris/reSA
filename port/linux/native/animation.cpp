// Animations, hierarchies and their key frames: rw::Animation, rw::AnimInterpolator and rw::HAnimHierarchy.
#include "native.h"
#include <rphanim.h>
#include <rtslerp.h>
#include <cmath>

namespace {
// The game's scheme. librw's list owns a copy of it while the engine runs.
rw::AnimInterpolatorInfo scheme;

void *openSchemes(void *instance, rw::int32, rw::int32)
{
    if (scheme.id) {
        rw::AnimInterpolatorInfo *info = rwNewT(rw::AnimInterpolatorInfo, 1, rw::MEMDUR_GLOBAL | rwID_ANIMTOOLKIT);
        *info = scheme;
        rw::AnimInterpolatorInfo::registerInterp(info);
    }
    return instance;
}
void *closeSchemes(void *instance, rw::int32, rw::int32)
{
    if (scheme.id) rw::AnimInterpolatorInfo::unregisterInterp(rw::AnimInterpolatorInfo::find(scheme.id));
    return instance;
}

const rw::AnimInterpolatorInfo &keyFrames() { return *rw::AnimInterpolatorInfo::find(1); } // librw's own, of HAnim.
}

NATIVE RwBool RtAnimInitialize(void)
{
    scheme.id = 0;
    return RwEngineRegisterPlugin(0, rwID_ANIMTOOLKIT, openSchemes, closeSchemes) >= 0;
}
NATIVE RwBool RtAnimRegisterInterpolationScheme(RtAnimInterpolatorInfo *info)
{
    scheme = *lib(info);
    return TRUE;
}
NATIVE RtAnimAnimation *RtAnimAnimationCreate(RwInt32 type, RwInt32 frames, RwInt32 flags, RwReal duration)
{
    rw::AnimInterpolatorInfo *info = rw::AnimInterpolatorInfo::find(type);
    return info ? game(rw::Animation::create(info, frames, flags, duration)) : NULL;
}
NATIVE RwBool RtAnimAnimationDestroy(RtAnimAnimation *a)
{
    lib(a)->destroy();
    return TRUE;
}
NATIVE RwBool RtAnimInterpolatorSetCurrentAnim(RtAnimInterpolator *i, RtAnimAnimation *a) { return lib(i)->setCurrentAnim(lib(a)); }

NATIVE void RtQuatSetupSlerpCache(RtQuat *from, RtQuat *to, RtQuatSlerpCache *cache)
{
    const rw::Quat a = *lib(from);
    rw::Quat b = *lib(to);
    float cosine = rw::dot(a, b);
    if (cosine < 0) {
        b = rw::negate(b);
        cosine = -cosine;
    }
    cache->omega = acosf(cosine < 1 ? cosine : 1);
    cache->nearlyZeroOm = cosine >= 0.99999f;
    const float scale = cache->nearlyZeroOm ? 1 : 1 / sinf(cache->omega);
    *lib(&cache->raFrom) = rw::scale(a, scale);
    *lib(&cache->raTo) = rw::scale(b, scale);
}

NATIVE RwBool RpHAnimPluginAttach(void)
{
    rw::registerHAnimPlugin();
    return TRUE;
}
NATIVE RpHAnimHierarchy *RpHAnimHierarchyCreateFromHierarchy(RpHAnimHierarchy *from, RpHAnimHierarchyFlag flags, RwInt32 frameSize)
{
    RpHAnimHierarchy *h = game(rw::HAnimHierarchy::create(from->numNodes, NULL, NULL, flags, frameSize));
    for (int i = 0; h && i < h->numNodes; ++i) {
        h->pNodeInfo[i] = from->pNodeInfo[i];
        h->pNodeInfo[i].pFrame = NULL;
    }
    return h;
}
NATIVE RwBool RpHAnimHierarchyUpdateMatrices(RpHAnimHierarchy *h)
{
    lib(h)->updateMatrices();
    return TRUE;
}
NATIVE RwMatrix *RpHAnimHierarchyGetMatrixArray(RpHAnimHierarchy *h) { return h->pMatrixArray; }
NATIVE RwInt32 RpHAnimIDGetIndex(RpHAnimHierarchy *h, RwInt32 id) { return lib(h)->getIndex(rw::int32(id)); }
NATIVE RpHAnimHierarchy *RpHAnimFrameGetHierarchy(RwFrame *f) { return game(rw::HAnimHierarchy::get(lib(f))); }
NATIVE RwBool RpHAnimFrameSetHierarchy(RwFrame *f, RpHAnimHierarchy *h)
{
    rw::HAnimHierarchy *&own = rw::HAnimData::get(lib(f))->hierarchy;
    if (own) own->parentFrame = NULL;
    own = lib(h);
    if (own) own->parentFrame = lib(f);
    return TRUE;
}

// The game names these in its scheme, whose animations it neither blends this way nor streams.
NATIVE void RpHAnimKeyFrameBlend(void *out, void *a, void *b, RwReal t)
{
    rw::HAnimInterpFrame *o = static_cast<rw::HAnimInterpFrame *>(out);
    const rw::HAnimInterpFrame *from = static_cast<rw::HAnimInterpFrame *>(a), *to = static_cast<rw::HAnimInterpFrame *>(b);
    o->t = rw::lerp(from->t, to->t, t);
    o->q = rw::slerp(from->q, to->q, t);
}
NATIVE void RpHAnimKeyFrameAdd(void *out, void *a, void *b)
{
    rw::HAnimInterpFrame *o = static_cast<rw::HAnimInterpFrame *>(out);
    const rw::HAnimInterpFrame *first = static_cast<rw::HAnimInterpFrame *>(a), *second = static_cast<rw::HAnimInterpFrame *>(b);
    o->q = rw::mult(first->q, second->q);
    o->t = rw::add(first->t, second->t);
}
NATIVE void RpHAnimKeyFrameMulRecip(void *frame, void *start)
{
    rw::HAnimKeyFrame *f = static_cast<rw::HAnimKeyFrame *>(frame);
    const rw::HAnimKeyFrame *s = static_cast<rw::HAnimKeyFrame *>(start);
    f->q = rw::mult(rw::inv(s->q), f->q);
    f->t = rw::sub(f->t, s->t);
}
NATIVE RtAnimAnimation *RpHAnimKeyFrameStreamRead(RwStream *s, RtAnimAnimation *a)
{
    keyFrames().streamRead(lib(s), lib(a));
    return a;
}
NATIVE RwBool RpHAnimKeyFrameStreamWrite(const RtAnimAnimation *a, RwStream *s)
{
    keyFrames().streamWrite(lib(s), const_cast<rw::Animation *>(lib(a)));
    return TRUE;
}
NATIVE RwInt32 RpHAnimKeyFrameStreamGetSize(const RtAnimAnimation *a)
{
    return keyFrames().streamGetSize(const_cast<rw::Animation *>(lib(a)));
}

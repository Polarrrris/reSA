// Material effects and texture coordinate animations: rw::MatFX and rw::UVAnim on the material.
#include "native.h"
#include <rpuvanim.h>
extern "C" {
#include "RenderWare/plugin/matfx/effectPipes.h"

__attribute__((visibility("default"))) RwInt32 MatFXMaterialDataOffset;
// librw has the one dictionary of animations a schema stands for.
__attribute__((visibility("default"))) RtDictSchema _rpUVAnimDictSchema;
}

NATIVE_TYPE(rpMatFXMaterialData, MatFX)
NATIVE_TYPE(RtDict, UVAnimDictionary)

NATIVE RwBool RpMatFXPluginAttach(void)
{
    rw::registerMatFXPlugin();
    MatFXMaterialDataOffset = rw::matFXGlobals.materialOffset;
    return TRUE;
}
NATIVE RwBool RpMatFXAtomicQueryEffects(RpAtomic *a) { return rw::MatFX::getEffects(lib(a)); }
NATIVE RpMatFXMaterialFlags RpMatFXMaterialGetEffects(const RpMaterial *m)
{
    return RpMatFXMaterialFlags(rw::MatFX::getEffects(lib(m)));
}
NATIVE RpMaterial *RpMatFXMaterialSetEffects(RpMaterial *m, RpMatFXMaterialFlags effects)
{
    rw::MatFX::setEffects(lib(m), effects);
    return m;
}
NATIVE RpMaterial *RpMatFXMaterialSetEnvMapCoefficient(RpMaterial *m, RwReal coefficient)
{
    rw::MatFX::get(lib(m))->setEnvCoefficient(coefficient);
    return m;
}
NATIVE RpMaterial *RpMatFXMaterialSetEnvMapFrame(RpMaterial *m, RwFrame *frame)
{
    rw::MatFX::get(lib(m))->setEnvFrame(lib(frame));
    return m;
}

NATIVE RwBool RpUVAnimPluginAttach(void)
{
    rw::registerUVAnimPlugin();
    return TRUE;
}
NATIVE RwBool RpMaterialUVAnimExists(const RpMaterial *m) { return rw::UVAnim::exists(const_cast<rw::Material *>(lib(m))); }
NATIVE RpMaterial *RpMaterialUVAnimAddAnimTime(RpMaterial *m, RwReal time)
{
    rw::UVAnim::addTime(lib(m), time);
    return m;
}
NATIVE RpMaterial *RpMaterialUVAnimApplyUpdate(RpMaterial *m)
{
    rw::UVAnim::applyUpdate(lib(m));
    return m;
}
NATIVE RtDict *RtDictSchemaStreamReadDict(RtDictSchema *, RwStream *s) { return game(rw::UVAnimDictionary::streamRead(lib(s))); }
NATIVE RtDictSchema *RtDictSchemaSetCurrentDict(RtDictSchema *schema, RtDict *dict)
{
    rw::currentUVAnimDictionary = lib(dict);
    return schema;
}
NATIVE RwBool RtDictDestroy(RtDict *dict)
{
    lib(dict)->destroy();
    return TRUE;
}

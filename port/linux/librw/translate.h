#pragma once
#include "vktranslate.h"

// Both the differential test and the live renderer consume the same bridge.
inline bool LibrwTranslate(const char *pixel, const char *vertex, VKGLSL &glsl, RwvkBindings *bindings = nullptr)
{
    glsl.uniforms.clear();
    RwvkTranslation sink = {
        &glsl,
        [](void *user, const char *name, const char *type, uint32_t count, uint32_t offset) {
            static_cast<VKGLSL *>(user)->uniforms.push_back({name, type, count, offset});
        },
        [](void *user, const char *vs, const char *fs, uint32_t size, uint32_t attributes, uint32_t samplers) {
            auto &s = *static_cast<VKGLSL *>(user);
            s.vertex = vs;
            s.pixel = fs;
            s.blockSize = size;
            s.attributeMask = attributes;
            s.samplerMask = samplers;
        }};
    if (!bindings) return rwvkTranslate(vertex, pixel, &sink);
    sink.field = nullptr;
    return rwvkTranslateBound(vertex, pixel, &sink, bindings);
}

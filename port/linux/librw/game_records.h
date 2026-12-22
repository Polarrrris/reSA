#pragma once
#include <stdint.h>

/* CPU reader ABI: pointers are borrowed byte spans, never host struct pointers.
 * A consumer must copy retained data before returning from the stream callback. */
enum {
    LIBRW_CAR_ENV = 0x0253f2fc, LIBRW_CAR_SPEC = 0x0253f2f6,
    LIBRW_NIGHT = 0x0253f2f9, LIBRW_BREAK = 0x0253f2fd,
    LIBRW_EFFECTS = 0x0253f2f8, LIBRW_COLLISION = 0x0253f2fa
};

typedef struct LibrwFragments {
    uint32_t version, vertices, triangles, groups;
    const uint8_t *arrays;
    uint32_t bytes, uv, colours, indices, groupIds, names, masks, materials;
} LibrwFragments;

typedef struct LibrwEffects {
    const uint8_t *next;
    uint32_t remaining, count;
} LibrwEffects;

typedef struct LibrwEffect {
    float position[3];
    uint32_t type, size;
    const uint8_t *payload;
} LibrwEffect;

typedef union LibrwGameRecord {
    struct { float scaleX, scaleY, translationX, translationY, shininess; } env;
    struct { float coefficient; char name[25]; } spec;
    struct { const uint8_t *rgba; uint32_t bytes; } night;
    struct { const uint8_t *model; uint32_t version, bytes; } collision;
    LibrwFragments fragments;
    LibrwEffects effects;
} LibrwGameRecord;

#ifdef __cplusplus
extern "C" {
#endif
#define LIBRW_RECORD __attribute__((visibility("default")))
LIBRW_RECORD int LibrwDecodeGameRecord(uint32_t id, const uint8_t *data, uint32_t size,
                                       int32_t vertices, LibrwGameRecord *result);
LIBRW_RECORD int LibrwNextEffect(LibrwEffects *cursor, LibrwEffect *result);
#undef LIBRW_RECORD
#ifdef __cplusplus
}
#endif

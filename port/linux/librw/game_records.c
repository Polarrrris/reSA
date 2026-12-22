#include "game_records.h"
#include <string.h>

/* The Linux targets and the PC wire format are little endian. Chunk starts
 * need not satisfy host alignment. Never import serialized pointer bits. */
static uint32_t word(const uint8_t *p)
{
    uint32_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static uint16_t half(const uint8_t *p)
{
    uint16_t value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static float scalar(const uint8_t *p)
{
    float value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static int fragments(const uint8_t *p, uint32_t size, LibrwFragments *f)
{
    if (size < 4) return 0;
    if (!word(p)) return size == 4;
    if (size < 56) return 0;
    f->version = word(p + 4);
    f->vertices = half(p + 8);
    f->triangles = half(p + 24);
    f->groups = half(p + 36);
    /* The three counts are 16-bit, so all byte offsets fit in 32 bits. */
    f->uv = 12 * f->vertices;
    f->colours = f->uv + 8 * f->vertices;
    f->indices = f->colours + 4 * f->vertices;
    f->groupIds = f->indices + 6 * f->triangles;
    f->names = f->groupIds + 2 * f->triangles;
    f->masks = f->names + 32 * f->groups;
    f->materials = f->masks + 32 * f->groups;
    f->bytes = f->materials + 12 * f->groups;
    if (size != 56 + f->bytes) return 0;
    f->arrays = p + 56;
    for (uint32_t i = 0; i < 3 * f->triangles; ++i)
        if (half(f->arrays + f->indices + 2 * i) >= f->vertices) return 0;
    for (uint32_t i = 0; i < f->triangles; ++i)
        if (half(f->arrays + f->groupIds + 2 * i) >= f->groups) return 0;
    return 1;
}

int LibrwNextEffect(LibrwEffects *cursor, LibrwEffect *out)
{
    if (!cursor || !cursor->next || !cursor->count || cursor->remaining < 20) return 0;
    const uint8_t *p = cursor->next;
    const uint32_t size = word(p + 16);
    if (size > cursor->remaining - 20) return 0;
    if (out) {
        memcpy(out->position, p, 12);
        out->type = word(p + 12);
        out->size = size;
        out->payload = p + 20;
    }
    cursor->next += 20 + size;
    cursor->remaining -= 20 + size;
    --cursor->count;
    return 1;
}

/* Original collision models have a bounding volume followed by five
 * count-prefixed arrays. The legacy loader has no length parameter. */
static int legacyCollision(const uint8_t *p, uint32_t size)
{
    const uint32_t stride[] = {20, 24, 28, 12, 16};
    uint32_t pos = 40;
    for (unsigned i = 0; i < 5; ++i) {
        if (pos > size || size - pos < 4) return 0;
        const uint32_t count = word(p + pos);
        pos += 4;
        if (count > (size - pos) / stride[i]) return 0;
        pos += count * stride[i];
    }
    return 1;
}

int LibrwDecodeGameRecord(uint32_t id, const uint8_t *p, uint32_t size, int32_t vertices, LibrwGameRecord *out)
{
    LibrwGameRecord record;
    if (!p) return 0;
    /* Empty optional payloads must have no borrowed pointers, including in
     * union members larger than the first one. */
    memset(&record, 0, sizeof(record));
    switch (id) {
    case LIBRW_CAR_ENV:
        if (size != 24) return 0;
        record.env.scaleX = scalar(p);
        record.env.scaleY = scalar(p + 4);
        record.env.translationX = scalar(p + 8);
        record.env.translationY = scalar(p + 12);
        record.env.shininess = scalar(p + 16);
        break;
    case LIBRW_CAR_SPEC:
        if (size != 28) return 0;
        record.spec.coefficient = scalar(p);
        memcpy(record.spec.name, p + 4, 24);
        record.spec.name[24] = 0;
        break;
    case LIBRW_BREAK:
        if (!fragments(p, size, &record.fragments)) return 0;
        break;
    case LIBRW_NIGHT:
        if (size < 4 || vertices < 0) return 0;
        if (word(p)) {
            if (size != 4 + 4ull * vertices) return 0;
            record.night.rgba = p + 4;
            record.night.bytes = size - 4;
        } else if (size != 4) return 0;
        break;
    case LIBRW_EFFECTS: {
        if (size < 4 || word(p) > (size - 4) / 20) return 0;
        record.effects = (LibrwEffects){p + 4, size - 4, word(p)};
        /* Validate the entire list before the host allocates or resolves textures. */
        LibrwEffects check = record.effects;
        while (check.count) if (!LibrwNextEffect(&check, NULL)) return 0;
        if (check.remaining) return 0;
        break;
    }
    case LIBRW_COLLISION: {
        if (size < 32 || size > 4096 * 4) return 0;
        const unsigned version = !memcmp(p, "COLL", 4) ? 1 : !memcmp(p, "COL2", 4) ? 2 :
                                 !memcmp(p, "COL3", 4) ? 3 : 0;
        if (version && word(p + 4) != size - 8) return 0;
        /* Untagged legacy data starts at byte zero, without the name and ID. */
        record.collision.version = version;
        record.collision.model = p + (version ? 32 : 0);
        record.collision.bytes = size - (version ? 32 : 0);
        if (version < 2) {
            if (!legacyCollision(record.collision.model, record.collision.bytes)) return 0;
        } else if (record.collision.bytes < (version == 3 ? 88u : 76u)) return 0;
        break;
    }
    default: return 0;
    }
    if (out) *out = record;
    return 1;
}

#pragma once
#include "game_input.h"
#include <limits.h>

// The game expects a four-byte count immediately before the first effect.
// Keep this ABI but align the effects themselves, including native pointers.
class LibrwEffectBatch {
    uint8 *base;
    C2dEffect *effects;
    uint32 used;
    LibrwEffectBatch(const LibrwEffectBatch &);
    LibrwEffectBatch &operator=(const LibrwEffectBatch &);
    enum { prefix = __alignof__(C2dEffect) > 4 ? __alignof__(C2dEffect) : 4 };
public:
    LibrwEffectBatch() : base(NULL), effects(NULL), used(0) {}
    ~LibrwEffectBatch()
    {
        if (!base) return;
        for (uint32 i = 0; i < used; ++i) effects[i].Shutdown();
        CMemoryMgr::Free(base);
    }
    C2dEffect *allocate(uint32 count)
    {
        if (count > (INT_MAX - prefix) / sizeof(C2dEffect)) return NULL;
        base = (uint8 *)CMemoryMgr::Malloc(prefix + count * sizeof(C2dEffect), 0);
        if (!base) return NULL;
        effects = (C2dEffect *)(base + prefix);
        memset(effects, 0, count * sizeof(C2dEffect));
        return effects;
    }
    void keep() { ++used; }
    static void clear(void *&slot)
    {
        if (!slot) return;
        C2dEffect *items = (C2dEffect *)((uint8 *)slot + 4);
        for (uint32 i = 0; i < *(uint32 *)slot; ++i) items[i].Shutdown();
        CMemoryMgr::Free((uint8 *)slot + 4 - prefix);
        slot = NULL;
    }
    void publish(void *&slot)
    {
        clear(slot);
        if (!used) return;
        slot = base + prefix - 4;
        *(uint32 *)slot = used;
        base = NULL;
    }
};

static void ReadEffectAttribute(const uint8 *bytes, void *dst, uint32 length)
{
    memcpy(dst, bytes, length);
}

static RwTexture *ReadEffectTexture(const char *field)
{
    char name[EFFECT_TEXTURE_NAME_LENGTH + 1] = {};
    memcpy(name, field, EFFECT_TEXTURE_NAME_LENGTH);
    return RwTextureRead(name, NULL);
}

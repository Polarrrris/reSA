#pragma once

#include <stdint.h>
#include <string.h>

// The PC registry and librw pass different offsets and have different source
// qualifiers. Share the payload rules, never an offset or an owning object.
namespace scenePlugin {
enum {
    nodeName = 0x0253f2fe, pipelineID = 0x0253f2f3, txdParent = 0x0253f2f5,
    atomicVisibility = 0x0253f200, clumpVisibility = 0x0253f201, frameVisibility = 0x0253f202
};

struct Name {
    char value[24];
    void init() { memset(value, 0, sizeof(value)); }
    void set(const char *src) {
        strncpy(value, src, sizeof(value) - 1);
        value[sizeof(value) - 1] = 0;
    }
    void copy(const Name &src) { set(src.value); }
};
struct Pipeline {
    uint32_t value;
    void init() { value = 0; }
    void copy(const Pipeline &src) { value = src.value; }
};
// Parent lifetime belongs to the streaming slot, not the dictionary extension.
template<class Dictionary> struct Parent {
    Dictionary *value;
    void init() { value = 0; }
    void copy(const Parent &src) { value = src.value; }
};
struct AtomicVisibility {
    int16_t m_modelId;
    uint16_t m_flags;
    void init() { m_modelId = -1; m_flags = 0; }
    void copy(const AtomicVisibility &src) { *this = src; }
};
struct FrameVisibility {
    intptr_t m_hierarchyId;
    void init() { m_hierarchyId = 0; }
    void copy(const FrameVisibility &src) { *this = src; }
};
template<class Clump> struct ClumpVisibility {
    typedef int32_t (*Callback)(Clump *);
    Callback m_visibilityCB;
    int32_t m_alpha;
    static int32_t visible(Clump *) { return 1; }
    void init(Callback fn = visible) { m_visibilityCB = fn; m_alpha = 255; }
    // PC starts a new fade for each instance. Inherit the predicate only.
    void copy(const ClumpVisibility &src) { m_visibilityCB = src.m_visibilityCB; }
};

template<class T> struct Lifecycle {
    static T &get(void *object, int32_t offset) {
        return *reinterpret_cast<T *>(static_cast<char *>(object) + offset);
    }
    static void *construct(void *object, int32_t offset, int32_t size) {
        if (size != int32_t(sizeof(T))) return 0;
        get(object, offset).init();
        return object;
    }
    static void *copy(void *dst, const void *src, int32_t offset, int32_t size) {
        if (size != int32_t(sizeof(T))) return 0;
        if (dst != src)
            get(dst, offset).copy(*reinterpret_cast<const T *>(static_cast<const char *>(src) + offset));
        return dst;
    }
    static void *copyRW(void *dst, void *src, int32_t offset, int32_t size) {
        return copy(dst, src, offset, size);
    }
    template<class Object> static bool attach(uint32_t id) {
        return Object::registerPlugin(sizeof(T), id, construct, 0, copyRW) >= 0;
    }
};
}

bool PortLibrwSceneEnabled();

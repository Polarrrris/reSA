#include "reader.h"
#include "scene_plugins.h"
#include <rw.h>
#include <cassert>
#include <cstdio>
#include <set>

namespace {
using namespace scenePlugin;
using Visibility = ClumpVisibility<rw::Clump>;

template<class T, class Object>
T &extension(Object *object, uint32_t id)
{
    const auto offset = Object::getPluginOffset(id);
    assert(offset >= int(sizeof(Object)) && offset + sizeof(T) <= size_t(Object::s_plglist.size));
    return Lifecycle<T>::get(object, offset);
}

int32_t hidden(rw::Clump *) { return 0; }

// In librw 18532c2 destroyHierarchy frees frames without decrementing
// Frame::numAllocated. Track the actual addresses, not the debug counter.
rw::MemoryFunctions allocator;
std::set<void *> live;
void *allocate(size_t bytes, rw::uint32 hint)
{
    void *p = allocator.rwmalloc(bytes, hint);
    assert(p && live.insert(p).second);
    return p;
}
void release(void *p)
{
    if (p) assert(live.erase(p) == 1);
    allocator.rwfree(p);
}

void checkTerminator()
{
    struct Slot { char prefix[16]; Name name; unsigned char guard; } src = {}, dst;
    memset(&dst, 0xa5, sizeof(dst));
    src.name.set("abcdefghijklmnopqrstuvw");
    assert(Lifecycle<Name>::copy(&dst, &src, 16, sizeof(Name)) == &dst);
    assert(!memcmp(dst.name.value, src.name.value, 24) && dst.guard == 0xa5);
}

void dictionaries()
{
    using ParentSlot = Parent<rw::TexDictionary>;
    auto *parent = rw::TexDictionary::create();
    auto *child = rw::TexDictionary::create();
    auto *texture = rw::Texture::create(nullptr);
    assert(parent && child && texture);
    auto &slot = extension<ParentSlot>(child, txdParent);
    assert(!slot.value && !extension<ParentSlot>(parent, txdParent).value);
    slot.value = parent;
    assert(texture->getMaxAnisotropy() == 1);
    texture->setMaxAnisotropy(4);
    parent->add(texture);
    assert(slot.value->count() == 1 && !child->count());
    child->destroy();
    assert(parent->count() == 1 && texture->getMaxAnisotropy() == 4);
    parent->destroy();
}

void exercise(bool reverse)
{
    auto *clump = rw::Clump::create();
    auto *root = rw::Frame::create();
    auto *child = rw::Frame::create();
    auto *atomic = rw::Atomic::create();
    assert(clump && root && child && atomic);
    root->addChild(child);
    clump->setFrame(root);
    atomic->setFrame(child);
    clump->addAtomic(atomic);
    auto &name = extension<Name>(child, nodeName);
    auto &pipeline = extension<Pipeline>(atomic, pipelineID);
    auto &frame = extension<FrameVisibility>(child, frameVisibility);
    auto &part = extension<AtomicVisibility>(atomic, atomicVisibility);
    auto &model = extension<Visibility>(clump, clumpVisibility);
    assert(!name.value[0] && !pipeline.value && !frame.m_hierarchyId);
    assert(part.m_modelId == -1 && !part.m_flags && model.m_alpha == 255 && model.m_visibilityCB(clump));
    name.set("abcdefghijklmnopqrstuvw0123");
    pipeline.value = 0xfedcba98u;
    frame.m_hierarchyId = intptr_t(0x123456789LL);
    part.m_modelId = 314;
    part.m_flags = 0xc001;
    model.m_alpha = 17;
    model.m_visibilityCB = hidden;
    auto *clone = clump->clone();
    assert(clone && clone->countAtomics() == 1 && root->root == root && child->root == root);
    auto *other = rw::Atomic::fromClump(clone->atomics.link.next);
    auto *copy = clone->getFrame()->child;
    assert(live.count(root) && live.count(child) && live.count(atomic) && live.count(clump));
    assert(live.count(clone->getFrame()) && live.count(copy) && live.count(other) && live.count(clone));
    assert(other != atomic && copy != child && other->getFrame() == copy && copy->root == clone->getFrame());
    name.set("mutated");
    pipeline.value = 0;
    frame.m_hierarchyId = 42;
    part.init();
    model.init();
    if (reverse) clump->destroy();
    assert(!memcmp(extension<Name>(copy, nodeName).value, "abcdefghijklmnopqrstuvw", 24));
    assert(extension<Pipeline>(other, pipelineID).value == 0xfedcba98u);
    assert(extension<FrameVisibility>(copy, frameVisibility).m_hierarchyId == intptr_t(0x123456789LL));
    assert(extension<AtomicVisibility>(other, atomicVisibility).m_modelId == 314);
    assert(extension<AtomicVisibility>(other, atomicVisibility).m_flags == 0xc001);
    auto &visibility = extension<Visibility>(clone, clumpVisibility);
    assert(!visibility.m_visibilityCB(clone) && visibility.m_alpha == 255);
    clone->destroy();
    if (!reverse) clump->destroy();
}
}

int main()
{
    std::lock_guard<std::mutex> guard(cpuReader::mutex);
    assert(cpuReader::ready());
    checkTerminator();
    const int atomics = rw::Atomic::numAllocated, clumps = rw::Clump::numAllocated;
    allocator = rw::Engine::memfuncs;
    rw::Engine::memfuncs.rwmalloc = allocate;
    rw::Engine::memfuncs.rwfree = release;
    for (int i = 0; i < 256; ++i) {
        dictionaries();
        exercise(i & 1);
        assert(live.empty() && rw::Atomic::numAllocated == atomics && rw::Clump::numAllocated == clumps);
    }
    rw::Engine::memfuncs = allocator;
    std::puts("Frame/Atomic/Clump plugin edits, clones and both destruction orders passed");
}

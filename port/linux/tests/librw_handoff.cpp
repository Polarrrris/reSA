// Linux diagnostic build only. Interpose on the renderer lifetime, not the
// device lifetime. Never link the wrappers into a normal package.
#include "vkrenderer.h"
#include <cstdio>
#include <cstdlib>

extern "C" bool __real__Z16PortRendererOpenv();
extern "C" void __real__Z17PortRendererClosev();

namespace {
RwvkTexture *retained;
RwvkTarget *first, *second;

void require(bool ok, int line)
{
    if (!ok) {
        fprintf(stderr, "probe: handoff failed at line %d\n", line);
        abort();
    }
}
#define CHECK(x) require((x), __LINE__)

void verifySampler(RwvkTexture *t, unsigned expected)
{
    uint32_t key;
    VkSamplerCreateInfo info;
    CHECK(rwvkStreamSamplerInfo(rwvkRendererStream(), t, true, 3.0f, &key, &info));
    CHECK(key == expected);
}

size_t verifyTargets()
{
    void *const *view;
    const size_t count = rwvkStreamTargets(rwvkRendererStream(), &view);
    CHECK(count >= 2 && view[count - 2] == first && view[count - 1] == second);
    return count;
}
}

extern "C" bool __wrap__Z16PortRendererOpenv()
{
    if (!__real__Z16PortRendererOpenv()) return false;
    if (!rwvkRendererThreaded()) return true;
    first = rwvkCreateTarget(16, 16);
    second = rwvkCreateTarget(16, 16);
    retained = rwvkCreateTexture(RWVK_RGBA8, 16, 16, true);
    rwvkSetWrap(retained, true, false);
    rwvkSetAniso(retained, RWVK_ANISO_4);
    rwvkSetFilter(retained, RWVK_LINEAR_LEVELS);
    rwvkSetWrap(&second->color, true, true);
    // Read only after consumer acknowledgement, before any further publication.
    rwvkFlush();
    verifyTargets();
    verifySampler(retained, 26);
    verifySampler(&second->color, 0);
    fprintf(stderr, "probe: typed samplers and targets passed\n");
    return true;
}

extern "C" void __wrap__Z17PortRendererClosev()
{
    const bool threaded = rwvkRendererThreaded();
    __real__Z17PortRendererClosev();
    if (!threaded) return;
    CHECK(__real__Z16PortRendererOpenv() && !rwvkRendererThreaded());
    const size_t count = verifyTargets();
    verifySampler(retained, 26);
    rwvkSetAniso(retained, RWVK_ANISO_2);
    rwvkSetWrap(retained, false, true);
    verifySampler(retained, 9); // The levels stay: it has them.
    rwvkDeleteTexture(retained);
    rwvkDeleteTarget(second);
    rwvkDeleteTarget(first);
    CHECK(rwvkStreamTargets(rwvkRendererStream(), nullptr) + 2 == count);
    __real__Z17PortRendererClosev();
    for (int n = 0; n < 32; ++n) {
        CHECK(__real__Z16PortRendererOpenv() && !rwvkRendererThreaded());
        RwvkTexture *t = rwvkCreateTexture(RWVK_RGBA8, 4, 4, false);
        verifySampler(t, 3);
        rwvkDeleteTexture(t);
        __real__Z17PortRendererClosev();
    }
    fprintf(stderr, "probe: synchronous sampler handoff, release and 32 reopens passed\n");
}

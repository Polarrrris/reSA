// Linux diagnostic build only. Interpose on the renderer lifetime, not the
// device lifetime. Never link the wrappers into a normal package.
#include "vulkan/queue.h"
#include "vulkan/texture.h"
#include <cstdio>
#include <cstdlib>

extern "C" bool __real__Z16PortRendererOpenv();
extern "C" void __real__Z17PortRendererClosev();

namespace {
PortTexture *retained;
PortTarget *first, *second;

void require(bool ok, int line)
{
    if (!ok) {
        fprintf(stderr, "probe: handoff failed at line %d\n", line);
        abort();
    }
}
#define CHECK(x) require((x), __LINE__)

void verifySampler(PortTexture *t, unsigned expected)
{
    uint32_t key;
    VkSamplerCreateInfo info;
    CHECK(rwvkStreamSamplerInfo(vk::stream, t, true, 3.0f, &key, &info));
    CHECK(key == expected);
}

size_t verifyTargets()
{
    void *const *view;
    const size_t count = rwvkStreamTargets(vk::stream, &view);
    CHECK(count >= 2 && view[count - 2] == first && view[count - 1] == second);
    return count;
}
}

extern "C" bool __wrap__Z16PortRendererOpenv()
{
    if (!__real__Z16PortRendererOpenv()) return false;
    if (!PortQueueThreaded()) return true;
    first = PortCreateTarget(16, 16);
    second = PortCreateTarget(16, 16);
    retained = PortCreateTexture(PORT_RGBA8, 16, 16, true);
    PortSetWrap(retained, true, false);
    PortSetAniso(retained, PORT_ANISO_4);
    PortSetFilter(retained, PORT_LINEAR_LEVELS);
    PortSetWrap(&second->color, true, true);
    // Read only after consumer acknowledgement, before any further publication.
    PortFlush();
    verifyTargets();
    verifySampler(retained, 26);
    verifySampler(&second->color, 0);
    fprintf(stderr, "probe: typed samplers and targets passed\n");
    return true;
}

extern "C" void __wrap__Z17PortRendererClosev()
{
    const bool threaded = PortQueueThreaded();
    __real__Z17PortRendererClosev();
    if (!threaded) return;
    CHECK(__real__Z16PortRendererOpenv() && !PortQueueThreaded());
    const size_t count = verifyTargets();
    verifySampler(retained, 26);
    PortSetAniso(retained, PORT_ANISO_2);
    PortSetWrap(retained, false, true);
    verifySampler(retained, 9); // The levels stay: it has them.
    PortDeleteTexture(retained);
    PortDeleteTarget(second);
    PortDeleteTarget(first);
    CHECK(rwvkStreamTargets(vk::stream, nullptr) + 2 == count);
    __real__Z17PortRendererClosev();
    for (int n = 0; n < 32; ++n) {
        CHECK(__real__Z16PortRendererOpenv() && !PortQueueThreaded());
        PortTexture *t = PortCreateTexture(PORT_RGBA8, 4, 4, false);
        verifySampler(t, 3);
        PortDeleteTexture(t);
        __real__Z17PortRendererClosev();
    }
    fprintf(stderr, "probe: synchronous sampler handoff, release and 32 reopens passed\n");
}

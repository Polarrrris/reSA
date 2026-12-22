// Linux diagnostic build only. Interpose on the renderer lifetime, not the
// device lifetime. Never link the wrappers into a normal package.
#include "../renderer/RWMBR/SDK/rq/vulkan/RQVK.h"
#include "stream.h"

extern "C" bool __real__Z16PortRendererOpenv();
extern "C" void __real__Z17PortRendererClosev();

namespace {
RQTexture *retained;
RQRenderTarget *shared, *parent;

void require(bool ok, int line)
{
    if (!ok) {
        fprintf(stderr, "probe: handoff failed at line %d\n", line);
        abort();
    }
}
#define CHECK(x) require((x), __LINE__)

void verifySampler(RQTexture *tex, unsigned expected)
{
    uint32_t key;
    VkSamplerCreateInfo info;
    CHECK(rwvkStreamSamplerInfo(vk::clientStream, tex, true, 3.0f, &key, &info));
    CHECK(key == expected);
}

size_t verifyTargets()
{
    void *const *view;
    const size_t count = rwvkStreamTargets(vk::clientStream, &view);
    CHECK(count >= 2 && view[count - 2] == parent && view[count - 1] == shared);
    return count;
}
}

extern "C" bool __wrap__Z16PortRendererOpenv()
{
    if (!__real__Z16PortRendererOpenv()) return false;
    if (!LibrwThreaded()) return true;
    parent = RQRenderTarget::RQ_BACKEND_MEMBER(Create)(16, 16, TCT_RGBA_8888, TDT_HighAcc);
    shared = RQRenderTarget::RQ_BACKEND_MEMBER(Create)(16, 16, TCT_RGBA_8888, parent);
    retained = RQTexture::RQ_BACKEND_MEMBER(Create)(TF_RGBA_8888, 16, 16, true);
    retained->SetWrap(WM_Repeat, WM_Clamp);
    retained->SetAniso(AM_High);
    retained->SetMipMode(MM_LinearLinear);
    shared->GetTexture()->SetWrap(WM_Repeat, WM_Repeat);
    // Read only after consumer acknowledgement, before any further publication.
    renderQueue->Flush();
    verifyTargets();
    verifySampler(retained, 26);
    verifySampler(shared->GetTexture(), 0);
    fprintf(stderr, "probe: typed samplers and shared depth passed\n");
    return true;
}

extern "C" void __wrap__Z17PortRendererClosev()
{
    const bool threaded = LibrwThreaded();
    __real__Z17PortRendererClosev();
    if (!threaded) return;
    CHECK(__real__Z16PortRendererOpenv() && !renderQueue->multiThread);
    const size_t count = verifyTargets();
    verifySampler(retained, 26);
    retained->SetAniso(AM_Normal);
    retained->SetWrap(WM_Clamp, WM_Repeat);
    retained->SetMipMode(MM_NearestLinear);
    verifySampler(retained, 9);
    RQTexture::RQ_BACKEND_MEMBER(Delete)(retained);
    RQRenderTarget::RQ_BACKEND_MEMBER(Delete)(shared);
    RQRenderTarget::RQ_BACKEND_MEMBER(Delete)(parent);
    CHECK(rwvkStreamTargets(vk::clientStream, nullptr) + 2 == count);
    __real__Z17PortRendererClosev();
    for (int n = 0; n < 32; ++n) {
        CHECK(__real__Z16PortRendererOpenv() && !renderQueue->multiThread);
        auto *texture = RQTexture::RQ_BACKEND_MEMBER(Create)(TF_RGBA_8888, 4, 4, false);
        verifySampler(texture, 3);
        RQTexture::RQ_BACKEND_MEMBER(Delete)(texture);
        __real__Z17PortRendererClosev();
    }
    fprintf(stderr, "probe: synchronous sampler handoff, release and 32 reopens passed\n");
}

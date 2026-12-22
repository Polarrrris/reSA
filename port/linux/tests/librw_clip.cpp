// Diagnostic link only. Exercise the real reader, queues, target selection and GPU readback.
#include "raster_state.h"
#include "RWMBR/SDK/rq/RQEnums.h"
#include "RWMBR/SDK/rq/RQRenderTarget.h"
#include <cstdio>
#include <cstdlib>

extern "C" RwCamera *__real_RwCameraClear(RwCamera *, RwRGBA *, RwInt32);
void emu_glReadPixels(int, int, int, int, unsigned, unsigned, void *);

namespace {
void require(bool ok, int line)
{
    if (!ok) {
        fprintf(stderr, "probe: clear failed at line %d\n", line);
        abort();
    }
}
#define CHECK(x) require((x), __LINE__)
const int W = 16, H = 10;
const RwRect view = {2, 1, 5, 3};

int verify(const char *name, const RwRect *rect)
{
    unsigned char pixels[H][W][4] = {};
    emu_glReadPixels(0, 0, W, H, 0x1908, 0x1401, pixels);
    int differences = 0;
    char image[W * H + 1] = {};
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const unsigned char *p = pixels[H - 1 - y][x];
            const bool inside = rect && x >= rect->x && x < rect->x + rect->w &&
                                y >= rect->y && y < rect->y + rect->h;
            const char actual = p[0] == 255 && !p[1] && !p[2] ? 'R' :
                                !p[0] && !p[1] && p[2] == 255 ? 'B' : '?';
            image[y * W + x] = actual;
            differences += actual != (inside ? 'R' : 'B');
        }
    }
    fprintf(stderr, "probe: %s pixels=%s differences=%d\n", name, image, differences);
    return differences;
}

void checkClear()
{
    RQRenderTarget *saved = RQRenderTarget::GetSelectedTarget();
    RwCamera *camera = RwCameraCreate();
    RwRaster *rt = RwRasterCreate(W, H, 0, rwRASTERTYPECAMERATEXTURE);
    CHECK(camera && rt && LibrwRasterData(rt)->rt);
    RwRect area = view;
    RwRaster *sub = RwRasterSubRaster(RwRasterCreate(0, 0, 0, 0), rt, &area);
    CHECK(sub);
    RwRGBA blue = {0, 0, 255, 255}, red = {255, 0, 0, 255};
    camera->frameBuffer = rt;
    CHECK(__real_RwCameraClear(camera, &blue, rwCAMERACLEARIMAGE));
    camera->frameBuffer = sub;
    CHECK(__real_RwCameraClear(camera, &red, rwCAMERACLEARIMAGE | rwCAMERACLEARZ));
    CHECK(RQRenderTarget::GetSelectedTarget() == saved);
    RQRenderTarget::Select(LibrwRasterData(rt)->rt, false);
    int errors = verify("camera", &view);
    camera->frameBuffer = rt;
    // A leaked scissor would leave blue pixels outside the view.
    CHECK(__real_RwCameraClear(camera, &red, rwCAMERACLEARIMAGE));
    RwRect all = {0, 0, W, H};
    errors += verify("full", &all);
    CHECK(__real_RwCameraClear(camera, &blue, rwCAMERACLEARIMAGE));
    errors += verify("reset", nullptr);
    RwRaster *screen = RwRasterCreate(W, H, 0, rwRASTERTYPECAMERA);
    CHECK(screen && RwRasterPushContext(screen));
    RwRect corner = {W - 4, H - 2, 4, 2};
    CHECK(RwRasterClearRect(&corner, 0xffff0000) && RwRasterPopContext() == screen);
    errors += verify("raster", &corner);
    CHECK(RwRasterDestroy(screen));
    // A target can be smaller than the logical raster. A missed intersection
    // must not be interpreted as the protocol's full-target sentinel.
    float rgba[] = {1, 0, 0, 1};
    CHECK(__real_RwCameraClear(camera, &blue, rwCAMERACLEARIMAGE));
    RQRenderTarget::ClearRect(CC_Color, rgba, 1, 0, W, 0, 1, H);
    RQRenderTarget::ClearRect(CC_Color, rgba, 1, 0, 0, 0, 0, H);
    errors += verify("empty", nullptr);
    RQRenderTarget::ClearRect(CC_Color, rgba, 1, 0, corner.x, corner.y, W, H);
    errors += verify("edge", &corner);
    RQRenderTarget::Select(saved, false);
    camera->frameBuffer = nullptr;
    CHECK(RwRasterDestroy(sub) && RwRasterDestroy(rt) && RwCameraDestroy(camera));
    CHECK(!errors);
    fprintf(stderr, "probe: clipped camera and raster clears passed\n");
}
}

extern "C" RwCamera *__wrap_RwCameraClear(RwCamera *camera, RwRGBA *color, RwInt32 mode)
{
    static bool tested;
    if (!tested) {
        tested = true;
        checkClear();
    }
    return __real_RwCameraClear(camera, color, mode);
}

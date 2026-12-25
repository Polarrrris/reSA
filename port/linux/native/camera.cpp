// Cameras: rw::Camera's planes and clip space, and the device's view for an update.
#include "native.h"
#include "raster.h"

namespace {
const LibrwCameraBackend &gpu() { return LibrwActiveDevice()->camera; }
RwvkTarget *previous; // Selected before the update.
bool inverted;

void fill(RwReal *p, RwReal *v, const RwCamera *c, const RwMatrix *m)
{
    const RwReal n = c->nearPlane, f = c->farPlane, w = c->viewWindow.x, h = c->viewWindow.y;
    const RwReal x = c->viewOffset.x, y = c->viewOffset.y;
    if (c->projectionType == rwPARALLEL) {
        p[0] = 1 / w;
        p[5] = 1 / h;
        p[8] = -(p[0] * x);
        p[9] = -(p[5] * y);
        p[10] = -2 / (f - n);
        p[14] = -(f + n) / (f - n);
        p[15] = 1;
    } else {
        const RwReal l = -(w * n) - x * n, r = w * n - x * n, b = -(h * n) - y * n, t = h * n - y * n;
        const RwReal depth = 1.0 / (double(f) - n);
        p[0] = 2 * n / (r - l);
        p[5] = 2 * n / (t - b);
        p[8] = (r + l) / (r - l);
        p[9] = (t + b) / (t - b);
        p[10] = -(f + n) * depth;
        p[11] = -1;
        p[14] = -(2 * f * n) * depth;
    }
    v[0] = -m->right.x; v[4] = -m->right.y; v[8] = -m->right.z;
    v[1] = m->up.x;     v[5] = m->up.y;     v[9] = m->up.z;
    v[2] = -m->at.x;    v[6] = -m->at.y;    v[10] = -m->at.z;
    v[12] = RwV3dDotProduct(&m->right, &m->pos);
    v[13] = -RwV3dDotProduct(&m->up, &m->pos);
    v[14] = RwV3dDotProduct(&m->at, &m->pos);
    v[15] = 1;
}

void done() { rw::engine->currentCamera = NULL, rw::engine->currentWorld = NULL; }

void begin(rw::Camera *camera)
{
    const RwCamera *c = game(camera);
    const RwRaster *buffer = c->frameBuffer;
    if (!camera->getFrame() || !buffer || buffer->width <= 0 || buffer->height <= 0) return done();
    LibrwView view = {};
    const RwMatrix *m = game(camera->getFrame()->getLTM());
    fill(view.projection, view.view, c, m);
    view.eye[0] = m->pos.x;
    view.eye[1] = m->pos.y;
    view.eye[2] = m->pos.z;
    view.shiftX = 1.0f / buffer->width;
    view.shiftY = -1.0f / buffer->height;
    view.inverted = inverted = buffer->cType == rwRASTERTYPECAMERATEXTURE;
    previous = gpu().selected();
    if (RwvkTarget *target = LibrwRasterData(buffer->parent)->rt) gpu().select(target, buffer->width, buffer->height);
    gpu().view(&view);
}
void end(rw::Camera *)
{
    gpu().select(previous, 0, 0);
    if (inverted) gpu().resetWinding();
    done();
}
void clear(rw::Camera *camera, rw::RGBA *color, rw::uint32 mode)
{
    const RwRaster *buffer = game(camera)->frameBuffer;
    if (!buffer) return;
    const RwRaster *root = buffer->parent;
    const RwRect clip = {buffer->nOffsetX, buffer->nOffsetY, buffer->width, buffer->height};
    const bool sub = root->width != clip.w || root->height != clip.h || root->nOffsetX != clip.x || root->nOffsetY != clip.y;
    RwvkTarget *before = gpu().selected(), *target = LibrwRasterData(root)->rt;
    if (target && before != target) gpu().select(target, 0, 0);
    gpu().clear(game(color), mode, sub ? &clip : NULL);
    gpu().select(before, 0, 0);
}
}

void native::bindCameras()
{
    rw::Device &device = rw::engine->device;
    device.zNear = RwIm2DGetNearScreenZ();
    device.zFar = RwIm2DGetFarScreenZ();
    device.beginUpdate = begin;
    device.endUpdate = end;
    device.clearCamera = clear;
}

NATIVE RwCamera *RwCameraCreate(void)
{
    rw::Camera *c = rw::Camera::create();
    if (!c) return NULL;
    game(c)->recipViewWindow.x = game(c)->recipViewWindow.y = 1;
    return game(c);
}
NATIVE RwBool RwCameraDestroy(RwCamera *camera)
{
    rw::Camera *c = lib(camera);
    if (rw::engine->currentCamera == c) c->endUpdate();
    if (c->world) c->world->removeCamera(c);
    if (c->clump) c->clump->removeCamera(c);
    c->destroy();
    return TRUE;
}
// NULL without a frame, or a raster of any size: nothing may be drawn then.
NATIVE RwCamera *RwCameraBeginUpdate(RwCamera *c)
{
    // RenderWare starts again over an update that nobody ended, and the game relies on it: CMenuManager::MessageScreen
    // leaves one open (a save's loading, a required collision or map file that is late). Refused, no frame after it
    // was drawn
    if (rw::Camera *open = rw::engine->currentCamera) open->endUpdate();
    lib(c)->beginUpdate();
    return rw::engine->currentCamera ? c : NULL;
}
NATIVE RwCamera *RwCameraEndUpdate(RwCamera *c)
{
    lib(c)->endUpdate();
    return c;
}
NATIVE RwCamera *RwCameraClear(RwCamera *c, RwRGBA *color, RwInt32 mode)
{
    lib(c)->clear(lib(color), mode);
    return c;
}
NATIVE RwCamera *RwCameraShowRaster(RwCamera *c, void *window, RwUInt32 flags)
{
    return RwRasterShowRaster(c->frameBuffer, window, flags) ? c : NULL;
}
NATIVE RwCamera *RwCameraSetNearClipPlane(RwCamera *c, RwReal plane)
{
    lib(c)->setNearPlane(plane);
    return c;
}
NATIVE RwCamera *RwCameraSetFarClipPlane(RwCamera *c, RwReal plane)
{
    lib(c)->setFarPlane(plane);
    return c;
}
NATIVE RwCamera *RwCameraSetProjection(RwCamera *c, RwCameraProjection projection)
{
    lib(c)->setProjection(projection);
    return c;
}
NATIVE RwCamera *RwCameraSetViewWindow(RwCamera *c, const RwV2d *window)
{
    lib(c)->setViewWindow(lib(window));
    c->recipViewWindow.x = 1 / window->x;
    c->recipViewWindow.y = 1 / window->y;
    return c;
}
NATIVE RwFrustumTestResult RwCameraFrustumTestSphere(const RwCamera *c, const RwSphere *sphere)
{
    return RwFrustumTestResult(lib(c)->frustumTestSphere(lib(sphere)));
}

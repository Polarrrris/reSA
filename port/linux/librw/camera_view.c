#include "camera_abi.h"
#include "device_abi.h"

/* Target handles are borrowed. Never let a target be released between
 * selection and restoration, even if an update is still open at stop. */
static struct {
    RwCamera *camera;
    RwRaster *buffer;
    RQRenderTarget *previous;
    RwBool inverted;
} active;

static void matrices(LibrwView *v, const RwCamera *camera, const RwMatrix *m)
{
    RwReal n = camera->nearPlane, f = camera->farPlane;
    RwReal w = camera->viewWindow.x, h = camera->viewWindow.y;
    RwReal x = camera->viewOffset.x, y = camera->viewOffset.y;
    RwReal *p = v->projection;
    if (camera->projectionType == rwPARALLEL) {
        p[0] = 1 / w;
        p[5] = 1 / h;
        p[8] = -(p[0] * x);
        p[9] = -(p[5] * y);
        p[10] = -2 / (f - n);
        p[14] = -(f + n) / (f - n);
        p[15] = 1;
    } else {
        RwReal l = -(w * n) - x * n, r = w * n - x * n;
        RwReal b = -(h * n) - y * n, t = h * n - y * n;
        RwReal depth = 1.0 / ((double)f - n);
        p[0] = 2 * n / (r - l);
        p[5] = 2 * n / (t - b);
        p[8] = (r + l) / (r - l);
        p[9] = (t + b) / (t - b);
        p[10] = -(f + n) * depth;
        p[11] = -1;
        p[14] = -(2 * f * n) * depth;
    }
    RwReal *a = v->view;
    a[0] = -m->right.x; a[4] = -m->right.y; a[8] = -m->right.z;
    a[1] = m->up.x;     a[5] = m->up.y;     a[9] = m->up.z;
    a[2] = -m->at.x;    a[6] = -m->at.y;    a[10] = -m->at.z;
    a[12] = RwV3dDotProduct(&m->right, &m->pos);
    a[13] = -RwV3dDotProduct(&m->up, &m->pos);
    a[14] = RwV3dDotProduct(&m->at, &m->pos);
    a[15] = 1;
    v->eye[0] = m->pos.x; v->eye[1] = m->pos.y; v->eye[2] = m->pos.z;
}

RwBool LibrwCameraStartView(RwCamera *camera)
{
    const LibrwCameraBackend *gpu = &LibrwActiveDevice()->camera;
    RwRaster *buffer = camera->frameBuffer;
    RwFrame *frame = RwCameraGetFrame(camera);
    if (active.camera || !gpu->view || !gpu->selected || !gpu->select || !gpu->resetWinding ||
        !frame || !buffer || buffer->width <= 0 || buffer->height <= 0) return FALSE;
    LibrwRasterState *state = LibrwRasterData(buffer->parent);
    if (!state) return FALSE;
    LibrwView view = {0};
    matrices(&view, camera, RwFrameGetLTM(frame));
    view.shiftX = 1.0f / buffer->width;
    view.shiftY = -1.0f / buffer->height;
    view.inverted = buffer->cType == rwRASTERTYPECAMERATEXTURE;
    active.camera = camera;
    active.buffer = buffer;
    active.previous = gpu->selected();
    active.inverted = view.inverted;
    if (state->rt) gpu->select(state->rt, buffer->width, buffer->height);
    gpu->view(&view);
    return TRUE;
}

RwBool LibrwCameraFinishView(RwCamera *camera)
{
    if (!camera || camera != active.camera) return FALSE;
    const LibrwCameraBackend *gpu = &LibrwActiveDevice()->camera;
    gpu->select(active.previous, 0, 0);
    if (active.inverted) gpu->resetWinding();
    active.camera = NULL;
    active.buffer = NULL;
    active.previous = NULL;
    return TRUE;
}

void LibrwCameraStopView(void)
{
    if (active.camera) {
        LibrwCameraFinishView(active.camera);
        RWSRCGLOBAL(curCamera) = NULL;
        RWSRCGLOBAL(curWorld) = NULL;
    }
}
RwBool LibrwCameraUsesRaster(const RwRaster *raster)
{
    return active.camera && (active.buffer == raster ||
           (active.previous && LibrwRasterData(raster)->rt == active.previous));
}

RwBool LibrwCameraClearView(RwCamera *camera, const RwRGBA *color, RwInt32 mask)
{
    const LibrwCameraBackend *gpu = &LibrwActiveDevice()->camera;
    RwRaster *buffer = camera->frameBuffer;
    if (!buffer || !gpu->selected || !gpu->select || !gpu->clear ||
        (!color && (mask & rwCAMERACLEARIMAGE))) return FALSE;
    RwRaster *root = buffer->parent;
    LibrwRasterState *state = LibrwRasterData(root);
    if (!state) return FALSE;
    RwRect clip = {buffer->nOffsetX, buffer->nOffsetY, buffer->width, buffer->height};
    RwBool sub = root->width != clip.w || root->height != clip.h ||
                 root->nOffsetX != clip.x || root->nOffsetY != clip.y;
    RQRenderTarget *previous = gpu->selected();
    if (state->rt && previous != state->rt) gpu->select(state->rt, 0, 0);
    gpu->clear(color, mask, sub ? &clip : NULL);
    gpu->select(previous, 0, 0);
    return TRUE;
}

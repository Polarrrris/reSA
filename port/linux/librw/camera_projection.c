#include "camera_abi.h"
#include <math.h>

/* The ABI view maps the window to [0,1]. Keep the order of the two dot
 * products and the centre-of-projection subtraction for distant geometry. */
static void view(RwCamera *camera, const RwMatrix *m)
{
    RwMatrix *v = &camera->viewMatrix;
    RwReal sx = -0.5f * camera->recipViewWindow.x;
    RwReal sy = -0.5f * camera->recipViewWindow.y;
    RwReal dx = -(sx * camera->viewOffset.x), dy = sy * camera->viewOffset.y;
    if (camera->projectionType == rwPERSPECTIVE) {
        dx += 0.5f;
        dy += 0.5f;
    }
    RwV3d x, y;
    RwV3dScale(&x, &m->right, sx);
    RwV3dScale(&y, &m->up, sy);
    RwV3dIncrementScaled(&x, &m->at, dx);
    RwV3dIncrementScaled(&y, &m->at, dy);
    v->right = (RwV3d){x.x, y.x, m->at.x};
    v->up = (RwV3d){x.y, y.y, m->at.y};
    v->at = (RwV3d){x.z, y.z, m->at.z};
    v->pos.x = 0.5f - (dx + RwV3dDotProduct(&x, &m->pos));
    v->pos.y = 0.5f - (dy + RwV3dDotProduct(&y, &m->pos));
    v->pos.z = -RwV3dDotProduct(&m->pos, &m->at);
    RwMatrixOptimize(v, NULL);
}

static void corners(RwCamera *camera, const RwMatrix *m)
{
    RwV3d *p = camera->frustumCorners;
    RwReal w = camera->viewWindow.x, h = camera->viewWindow.y;
    RwReal ox = -camera->viewOffset.x, oy = camera->viewOffset.y;
    if (camera->projectionType == rwPARALLEL) {
        for (int i = 0; i < 8; i += 4) {
            RwReal z = i ? camera->farPlane : camera->nearPlane;
            RwReal x = ox * (1 - z), y = oy * (1 - z);
            p[i] = (RwV3d){x + w, y + h, z};
            p[i+1] = (RwV3d){x - w, y + h, z};
            p[i+2] = (RwV3d){x - w, y - h, z};
            p[i+3] = (RwV3d){x + w, y - h, z};
        }
        RwV3dTransformPoints(p, p, 8, m);
        return;
    }
    RwV3d centre, right, up, ray;
    RwV3dScale(&centre, &m->right, ox);
    RwV3dIncrementScaled(&centre, &m->up, oy);
    RwV3dScale(&right, &m->right, w);
    RwV3dScale(&up, &m->up, h);
    RwV3dAdd(p, &m->at, &right);
    RwV3dAdd(p, p, &up);
    RwV3dScale(&right, &right, 2.0f);
    RwV3dScale(&up, &up, 2.0f);
    RwV3dSub(&p[1], p, &right);
    RwV3dSub(&p[2], &p[1], &up);
    RwV3dAdd(&p[3], &p[2], &right);
    for (int i = 0; i < 4; ++i) {
        RwV3dSub(&ray, &p[i], &centre);
        RwV3dAdd(&p[i], &centre, &m->pos);
        p[i+4] = p[i];
        RwV3dIncrementScaled(&p[i], &ray, camera->nearPlane);
        RwV3dIncrementScaled(&p[i+4], &ray, camera->farPlane);
    }
}

static RwV3d normal(const RwV3d *a, const RwV3d *b)
{
    RwV3d n;
    RwReal inverse;
    RwV3dCrossProduct(&n, a, b);
    _rwV3dNormalizeMacro(inverse, &n, &n);
    return n;
}

void LibrwCameraProjection(RwCamera *camera, const RwMatrix *ltm)
{
    view(camera, ltm);
    corners(camera, ltm);
    RwV3d *p = camera->frustumCorners;
    RwFrustumPlane *planes = camera->frustumPlanes;
    RwV3d n[6], along, across;
    n[0] = ltm->at;
    RwV3dNegate(&n[1], &n[0]);
    RwV3dSub(&along, &p[1], &p[5]);
    RwV3dSub(&across, &p[6], &p[5]);
    n[2] = normal(&along, &across);
    RwV3dSub(&across, &p[4], &p[5]);
    n[3] = normal(&across, &along);
    if (camera->projectionType == rwPARALLEL) {
        RwV3dNegate(&n[4], &n[2]);
        RwV3dNegate(&n[5], &n[3]);
    } else {
        RwV3dSub(&along, &p[3], &p[7]);
        RwV3dSub(&across, &p[4], &p[7]);
        n[4] = normal(&along, &across);
        RwV3dSub(&across, &p[6], &p[7]);
        n[5] = normal(&across, &along);
    }
    const int point[] = {4, 0, 1, 1, 3, 3};
    for (int i = 0; i < 6; ++i) {
        planes[i].plane.normal = n[i];
        planes[i].plane.distance = RwV3dDotProduct(&n[i], &p[point[i]]);
        /* The sector test distinguishes negative zero. */
        planes[i].closestX = !signbit(n[i].x);
        planes[i].closestY = !signbit(n[i].y);
        planes[i].closestZ = !signbit(n[i].z);
    }
    RwBBoxCalculate(&camera->frustumBoundBox, p, 8);
}

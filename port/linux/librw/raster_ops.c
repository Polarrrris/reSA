#include "display_internal.h"
#include <limits.h>
#include <string.h>

static RwBool valid(const RwRaster *r)
{
    if (!r || !r->parent || r->width <= 0 || r->height <= 0 || r->nOffsetX < 0 || r->nOffsetY < 0)
        return FALSE;
    const RwRaster *root = r->parent;
    return root->parent == root && root->width <= INT_MAX / 4 && root->width >= r->width &&
           root->height >= r->height && r->nOffsetX <= root->width - r->width &&
           r->nOffsetY <= root->height - r->height && !LibrwRasterData(root)->lockedMipLevel;
}

static RwBool textureType(const RwRaster *r)
{
    return r->cType == rwRASTERTYPETEXTURE || r->cType == rwRASTERTYPENORMAL ||
           r->cType == rwRASTERTYPECAMERATEXTURE;
}

static RwBool clearRect(void *unused, void *area, RwInt32 pixel)
{
    RwRaster *dst = RwRasterGetCurrentContext();
    const RwRect *rect = area;
    if (!valid(dst) || !rect || rect->x < 0 || rect->y < 0 || rect->w <= 0 || rect->h <= 0 ||
        rect->w > dst->width - rect->x || rect->h > dst->height - rect->y ||
        (dst->parent->privateFlags & rwRASTERPIXELLOCKED)) return FALSE;
    if (dst->cType == rwRASTERTYPECAMERA || dst->cType == rwRASTERTYPEZBUFFER) {
        if (dst->parent->cpPixels) return FALSE;
        RwUInt32 word = (RwUInt32)pixel;
        RwRGBA color = {word >> 16, word >> 8, word, word >> 24};
        RwRect clip = {rect->x + dst->nOffsetX, rect->y + dst->nOffsetY, rect->w, rect->h};
        LibrwActiveDisplay()->clear(&clip, dst->cType == rwRASTERTYPECAMERA ? &color : NULL);
        return TRUE;
    }
    if (!textureType(dst) || (RwRasterGetFormat(dst) & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8)))
        return FALSE;
    RwRaster *root = dst->parent;
    RwBool fresh = !root->cpPixels;
    RwUInt8 *data = RwRasterLock(dst, 0, rwRASTERLOCKWRITE);
    if (!data) return FALSE;
    /* Unlock uploads the entire parent, including untouched rows of a new view. */
    if (fresh && (rect->w != root->width || rect->h != root->height))
        memset(root->cpPixels, 0, (size_t)root->stride * root->height);
    size_t bytes = dst->depth / 8;
    for (int y = 0; y < rect->h; ++y) {
        RwUInt8 *row = data + (size_t)(rect->y + y) * dst->stride + rect->x * bytes;
        for (int x = 0; x < rect->w; ++x) {
            row[0] = (RwUInt8)pixel;
            if (bytes >= 2) row[1] = (RwUInt8)((RwUInt32)pixel >> 8);
            if (bytes == 4) {
                row[2] = (RwUInt8)((RwUInt32)pixel >> 16);
                row[3] = (RwUInt8)((RwUInt32)pixel >> 24);
            }
            row += bytes;
        }
    }
    return RwRasterUnlock(dst) != NULL;
}

static RwBool clear(void *out, void *in, RwInt32 pixel)
{
    RwRaster *dst = RwRasterGetCurrentContext();
    if (!dst) return FALSE;
    RwRect rect = {0, 0, dst->width, dst->height};
    return clearRect(NULL, &rect, pixel);
}

/* RWMBR skipped the lock when already held, but used a NULL local pointer
 * and unconditionally unlocked both owners. Borrow only compatible locks. */
static RwBool copyRows(RwRaster *src, RwRaster *dst, RwInt32 x, RwInt32 y,
                       RwInt32 width, RwInt32 height, RwBool opaque)
{
    RwBool read = !(src->privateFlags & rwRASTERPIXELLOCKED);
    RwBool write = !(dst->privateFlags & rwRASTERPIXELLOCKED);
    if ((!read && !(src->privateFlags & rwRASTERPIXELLOCKEDREAD)) ||
        (!write && !(dst->privateFlags & rwRASTERPIXELLOCKEDWRITE))) return FALSE;
    RwUInt8 *from = read ? RwRasterLock(src, 0, rwRASTERLOCKREAD) : src->cpPixels;
    if (!from) return FALSE;
    RwBool fresh = !dst->cpPixels;
    RwUInt8 *to = write ? RwRasterLock(dst, 0, rwRASTERLOCKWRITE) : dst->cpPixels;
    RwBool ok = to != NULL && src->stride >= width * 4 && dst->stride >= (x + width) * 4;
    if (ok) {
        if (fresh && (width != dst->width || height != dst->height))
            memset(to, 0, (size_t)dst->stride * dst->height);
        for (int row = 0; row < height; ++row) {
            RwUInt8 *p = to + (size_t)(row + y) * dst->stride + 4 * x;
            memcpy(p, from + (size_t)row * src->stride, (size_t)width * 4);
            if (opaque) for (int i = 0; i < width; ++i) p[4 * i + 3] = 255;
        }
    }
    if (read && !RwRasterUnlock(src)) ok = FALSE;
    if (write && to && !RwRasterUnlock(dst)) ok = FALSE;
    return ok;
}

static RwBool copy(RwRaster *src, RwRaster *dst)
{
    RwRaster *from = src->parent, *to = dst->parent;
    const int mask = rwRASTERFORMATPIXELFORMATMASK | rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8;
    int sf = RwRasterGetFormat(src) & mask, df = RwRasterGetFormat(dst) & mask;
    if (from->depth != 32 || to->depth != 32 || (sf != rwRASTERFORMAT888 && sf != rwRASTERFORMAT8888) ||
        (df != rwRASTERFORMAT888 && df != rwRASTERFORMAT8888)) return FALSE;
    /* Preserve the post-effects copy convention: root origin to the source
     * view's offset in the destination root. Camera resize can leave stale stride. */
    int x = src->nOffsetX, y = src->nOffsetY;
    int w = to->width - x, h = to->height - y;
    if (w > src->width) w = src->width;
    if (h > src->height) h = src->height;
    if (w <= 0 || h <= 0) return TRUE;
    if (from == to) return x == 0 && y == 0;
    LibrwRasterState *state = LibrwRasterData(to);
    if (src->cType == rwRASTERTYPECAMERA && textureType(dst) && (state->rt || sf == df) &&
        !(from->privateFlags & rwRASTERPIXELLOCKED) && !(to->privateFlags & rwRASTERPIXELLOCKED) &&
        !to->cpPixels) {
        const RwInt32 rect[8] = {0, from->height - h, w, from->height, x, y + h, x + w, y};
        PortTexture *tex = LibrwActiveDisplay()->copy(state->rt, state->tex, to->width, to->height, rect);
        if (tex) {
            LibrwRasterSetTexture(to, tex);
            return TRUE;
        }
    }
    if (sf != df && df != rwRASTERFORMAT888) return FALSE;
    return copyRows(from, to, x, y, w, h, sf != df);
}

static RwReal padded(RwInt32 size)
{
    RwUInt32 n = 1;
    while (n < (RwUInt32)size) n <<= 1;
    return (RwReal)n;
}

static RwBool render(RwRaster *src, const RwRect *rect, RwBool scaled, RwBool fast)
{
    RwRaster *dst = RwRasterGetCurrentContext();
    if (!valid(src) || !valid(dst)) return FALSE;
    if (textureType(dst) || (dst->cType == rwRASTERTYPECAMERA && src->cType == rwRASTERTYPECAMERA))
        return copy(src, dst);
    if (dst->cType != rwRASTERTYPECAMERA || !textureType(src) || !rect) return FALSE;
    PortTexture *tex = LibrwRasterData(src->parent)->tex;
    if (!tex) return FALSE;
    RwReal u = padded(src->parent->width), v = padded(src->parent->height);
    LibrwRasterQuad q = {
        (RwReal)rect->x / dst->width * 2.0f - 1.0f, 1.0f - (RwReal)rect->y / dst->height * 2.0f,
        2.0f * (scaled ? rect->w : src->width) / dst->width,
        -2.0f * (scaled ? rect->h : src->height) / dst->height,
        src->nOffsetX / u, src->nOffsetY / v, src->width / u, src->height / v,
        fast || (RwRasterGetFormat(src) & rwRASTERFORMATPIXELFORMATMASK) == rwRASTERFORMAT888
    };
    LibrwActiveDisplay()->quad(tex, &q);
    return TRUE;
}

static RwBool normal(void *src, void *rect, RwInt32 flags) { return render(src, rect, FALSE, FALSE); }
static RwBool fast(void *src, void *rect, RwInt32 flags) { return render(src, rect, FALSE, TRUE); }
static RwBool scaled(void *src, void *rect, RwInt32 flags) { return render(src, rect, TRUE, FALSE); }
static RwBool unsupported(void *out, void *in, RwInt32 flags) { return FALSE; }

RwBool LibrwRasterStandards(RwStandardFunc *table, RwInt32 count)
{
    if (!table || count < 0) return FALSE;
    const RwStandardFunc ops[] = {
        [rwSTANDARDRASTERSHOWRASTER] = LibrwActiveDisplay()->show,
        [rwSTANDARDRASTERCLEAR] = clear, [rwSTANDARDRASTERCLEARRECT] = clearRect,
        [rwSTANDARDRASTERRENDER] = normal, [rwSTANDARDRASTERRENDERFAST] = fast,
        [rwSTANDARDRASTERRENDERSCALED] = scaled
    };
    for (int i = 0; i < count; ++i)
        table[i] = (size_t)i < sizeof(ops) / sizeof(*ops) && ops[i] ? ops[i] : unsupported;
    return TRUE;
}

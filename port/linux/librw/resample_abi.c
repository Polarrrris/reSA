#include "resample_abi.h"
#include <stdint.h>
#include <stddef.h>

#define RESAMPLE_ABI __attribute__((visibility("default")))
#define UNIT INT64_C(65536)

typedef struct Sample { RwReal channel[4]; } Sample;
typedef struct Interval { int64_t first, last; } Interval;

static RwBool readable(const RwImage *image, RwBool rgbaOnly)
{
    if (!image || image->width <= 0 || image->height <= 0 || !image->cpPixels ||
        image->stride <= 0) return FALSE;
    if (image->depth != 32 && (rgbaOnly || (image->depth != 4 && image->depth != 8)))
        return FALSE;
    if ((uint64_t)image->width * (image->depth == 32 ? 4u : 1u) > (uint64_t)image->stride ||
        (uint64_t)image->stride * image->height > SIZE_MAX) return FALSE;
    if (image->depth != 32) {
        if (!image->palette) return FALSE;
        if (image->depth == 4)
            for (RwInt32 y = 0; y < image->height; ++y)
                for (RwInt32 x = 0; x < image->width; ++x)
                    if (image->cpPixels[(size_t)y * image->stride + x] >= 16) return FALSE;
    }
    return TRUE;
}

/* Preserve the legacy float-to-fixed step and inclusive-minus-one endpoint.
 * Widen coordinates before multiplication and clamp float rounding at edges.
 * A collapsed interval samples its containing pixel instead of dividing by zero. */
static Interval interval(RwInt32 index, int64_t step, RwInt32 extent)
{
    const int64_t limit = (int64_t)extent * UNIT - 1;
    int64_t start = (int64_t)index * step;
    int64_t end = start + step - 1;
    if (start > limit) start = limit;
    if (end > limit) end = limit;
    if (end < start) end = start;
    return (Interval){start, end};
}

static RwReal weight(int64_t amount)
{
    return (RwReal)amount * (1.0f / 65536.0f);
}

static void scale(Sample *s, RwReal factor)
{
    for (int c = 0; c < 4; ++c) s->channel[c] *= factor;
}

static void add(Sample *sum, const Sample *s)
{
    for (int c = 0; c < 4; ++c) sum->channel[c] += s->channel[c];
}

static Sample pixel(const RwImage *image, int64_t x, int64_t y)
{
    const RwRGBA *p = (const RwRGBA *)(image->cpPixels + (size_t)y * image->stride) + x;
    const RwReal unit = 1.0f / 255.0f;
    return (Sample){{p->red * unit, p->green * unit, p->blue * unit, p->alpha * unit}};
}

/* Straight-alpha box integration: alpha is filtered exactly like RGB, without
 * premultiplication, gamma conversion or dropping transparent-pixel colors. */
static Sample row(const RwImage *image, Interval x, int64_t y)
{
    int64_t first = x.first / UNIT, last = x.last / UNIT;
    Sample sum = pixel(image, first, y);
    if (x.first == x.last) return sum;
    if (first == last) {
        scale(&sum, weight(x.last - x.first));
    } else {
        scale(&sum, weight((first + 1) * UNIT - x.first));
        for (int64_t i = first + 1; i <= last; ++i) {
            Sample s = pixel(image, i, y);
            if (i == last) scale(&s, weight(x.last - i * UNIT));
            add(&sum, &s);
        }
    }
    scale(&sum, 1.0f / weight(x.last - x.first));
    return sum;
}

static Sample box(const RwImage *image, Interval x, Interval y)
{
    int64_t first = y.first / UNIT, last = y.last / UNIT;
    Sample sum = row(image, x, first);
    if (y.first == y.last) return sum;
    if (first == last) {
        scale(&sum, weight(y.last - y.first));
    } else {
        scale(&sum, weight((first + 1) * UNIT - y.first));
        for (int64_t i = first + 1; i <= last; ++i) {
            Sample s = row(image, x, i);
            if (i == last) scale(&s, weight(y.last - i * UNIT));
            add(&sum, &s);
        }
    }
    scale(&sum, 1.0f / weight(y.last - y.first));
    return sum;
}

RESAMPLE_ABI RwImage *RwImageResample(RwImage *dstImage, const RwImage *srcImage)
{
    if (!readable(srcImage, TRUE) || !readable(dstImage, TRUE)) return NULL;
    const int64_t dx = (int64_t)(((RwReal)srcImage->width / dstImage->width) * 65536.0f);
    const int64_t dy = (int64_t)(((RwReal)srcImage->height / dstImage->height) * 65536.0f);
    dstImage->flags |= srcImage->flags & rwIMAGEGAMMACORRECTED;
    for (RwInt32 y = 0; y < dstImage->height; ++y) {
        RwRGBA *out = (RwRGBA *)(dstImage->cpPixels + (size_t)y * dstImage->stride);
        Interval ys = interval(y, dy, srcImage->height);
        for (RwInt32 x = 0; x < dstImage->width; ++x) {
            Sample s = box(srcImage, interval(x, dx, srcImage->width), ys);
            RwRGBAReal color = {s.channel[0], s.channel[1], s.channel[2], s.channel[3]};
            RwRGBAFromRwRGBAReal(out + x, &color);
        }
    }
    return dstImage;
}

RESAMPLE_ABI RwImage *RwImageCreateResample(const RwImage *srcImage, RwInt32 width, RwInt32 height)
{
    if (!readable(srcImage, FALSE) || width <= 0 || height <= 0) return NULL;
    RwImage *dst = RwImageCreate(width, height, 32);
    RwImage *converted = NULL;
    if (!dst) return NULL;
    if (!RwImageAllocatePixels(dst)) goto fail;
    if (srcImage->depth != 32) {
        converted = RwImageCreate(srcImage->width, srcImage->height, 32);
        if (!converted || !RwImageAllocatePixels(converted) ||
            !RwImageCopy(converted, srcImage)) goto fail;
    }
    if (!RwImageResample(dst, converted ? converted : srcImage)) goto fail;
    if (converted) RwImageDestroy(converted);
    return dst;
fail:
    /* Reader destruction releases owned pixels and unwinds image plugins. */
    if (converted) RwImageDestroy(converted);
    RwImageDestroy(dst);
    return NULL;
}

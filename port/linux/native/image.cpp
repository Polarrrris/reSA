// Images: rw::Image.
#include "native.h"
#include "raster.h"
#include <cstring>
#include <rtbmp.h>
#include <rtpng.h>

NATIVE RwImage *RwImageCreate(RwInt32 width, RwInt32 height, RwInt32 depth) { return game(rw::Image::create(width, height, depth)); }
NATIVE RwBool RwImageDestroy(RwImage *image)
{
    lib(image)->destroy();
    return TRUE;
}
NATIVE RwImage *RwImageAllocatePixels(RwImage *image)
{
    lib(image)->allocate();
    return image;
}
NATIVE const RwChar *RwImageSetPath(const RwChar *path)
{
    rw::Image::setSearchPath(path);
    return path;
}
NATIVE RwImage *RwImageMakeMask(RwImage *image)
{
    // The brightest channel becomes the alpha, in place, which librw's own mask images don't do.
    RwRGBA *row = image->palette;
    int rows = 1, columns = 1 << image->depth;
    if (!row) rows = image->height, columns = image->width;
    for (int y = 0; y < rows; ++y) {
        if (!image->palette) row = reinterpret_cast<RwRGBA *>(image->cpPixels + size_t(y) * image->stride);
        for (int x = 0; x < columns; ++x) {
            const RwUInt8 rg = row[x].red > row[x].green ? row[x].red : row[x].green;
            row[x].alpha = rg > row[x].blue ? rg : row[x].blue;
        }
    }
    return image;
}
NATIVE RwImage *RwImageFindRasterFormat(RwImage *image, RwInt32 type, RwInt32 *width, RwInt32 *height, RwInt32 *depth,
                                        RwInt32 *format)
{
    return rw::Raster::imageFindRasterFormat(lib(image), type, width, height, depth, format) ? image : NULL;
}
NATIVE RwImage *RwImageSetFromRaster(RwImage *image, RwRaster *raster)
{
    if (image->depth != 32) return NULL;
    const bool locked = raster->privateFlags & rwRASTERPIXELLOCKED;
    if (!locked && !RwRasterLock(raster, 0, rwRASTERLOCKREAD)) return NULL;
    native::readRGBA(raster, reinterpret_cast<RwRGBA *>(image->cpPixels),
                     image->width < raster->width ? image->width : raster->width,
                     image->height < raster->height ? image->height : raster->height, image->stride);
    if (!locked) RwRasterUnlock(raster);
    return image;
}

// Each pixel is the average of the source pixels it covers.
RwImage *native::resample(const RwImage *source, int width, int height)
{
    rw::Image *image = rw::Image::create(width, height, 32);
    image->allocate();
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const int x0 = int(int64_t(x) * source->width / width), y0 = int(int64_t(y) * source->height / height);
            int x1 = int(int64_t(x + 1) * source->width / width), y1 = int(int64_t(y + 1) * source->height / height);
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            uint64_t sum[4] = {};
            for (int v = y0; v < y1; ++v)
                for (int u = x0; u < x1; ++u) {
                    const RwUInt8 *row = source->cpPixels + size_t(v) * source->stride;
                    const RwUInt8 *p = source->palette ? &source->palette[row[u]].red : row + u * source->bytesPerPixel;
                    for (int c = 0; c < 4; ++c) sum[c] += c == 3 && !source->palette && source->bytesPerPixel < 4 ? 255 : p[c];
                }
            const uint64_t n = uint64_t(x1 - x0) * (y1 - y0);
            for (int c = 0; c < 4; ++c) image->pixels[size_t(y) * image->stride + 4 * x + c] = RwUInt8((sum[c] + n / 2) / n);
        }
    return game(image);
}

NATIVE RwImage *RtBMPImageRead(const RwChar *path)
{
    RwStream *file = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, path);
    if (!file) return NULL;
    RwStreamClose(file, NULL);
    rw::Image *image = rw::readBMP(path);
    if (image) image->convertTo32();
    return game(image);
}
NATIVE RwImage *RtBMPImageWrite(RwImage *image, const RwChar *path)
{
    rw::writeBMP(lib(image), path);
    return image;
}
NATIVE RwImage *RtPNGImageWrite(RwImage *image, const RwChar *path)
{
    rw::writePNG(lib(image), path);
    return image;
}

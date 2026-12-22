#include "images_abi.h"
#include <limits.h>
#include <stdint.h>
#include <string.h>

/* The STRUCT only describes the rows. Pixels and the optional RGBA palette
 * follow it directly inside IMAGE, with one byte per index even at depth 4. */
typedef RwInt32 Descriptor[4];

static RwInt32 wireSize(RwInt32 w, RwInt32 h, RwInt32 depth, RwInt32 stride)
{
    if (w <= 0 || h <= 0 || stride <= 0 || (depth != 4 && depth != 8 && depth != 32)) return 0;
    if ((int64_t)w * (depth == 32 ? 4 : 1) > stride) return 0;
    uint64_t size = rwCHUNKHEADERSIZE + sizeof(Descriptor) + (uint64_t)stride * h;
    if (depth != 32) size += (1u << depth) * sizeof(RwRGBA);
    return size <= INT_MAX ? (RwInt32)size : 0;
}

IMAGE_ABI RwInt32 RwImageStreamGetSize(const RwImage *image)
{
    return image ? wireSize(image->width, image->height, image->depth, image->stride) : 0;
}

/* A successful file seek doesn't prove padding exists at EOF. */
static RwBool discard(RwStream *stream, RwUInt32 bytes)
{
    RwUInt8 scratch[512];
    while (bytes) {
        RwUInt32 n = bytes < sizeof(scratch) ? bytes : sizeof(scratch);
        if (RwStreamRead(stream, scratch, n) != n) return FALSE;
        bytes -= n;
    }
    return TRUE;
}

IMAGE_ABI RwImage *RwImageStreamRead(RwStream *stream)
{
    Descriptor desc;
    RwUInt32 length;
    if (!stream || !RwStreamFindChunk(stream, rwID_STRUCT, &length, NULL) || length != sizeof(desc) ||
        !RwStreamReadInt32(stream, desc, sizeof(desc))) return NULL;
    RwInt32 size = wireSize(desc[0], desc[1], desc[2], desc[3]);
    if (!size) return NULL;
    if (stream->type == rwSTREAMMEMORY) {
        const RwStreamMemory *mem = &stream->Type.memory;
        if (mem->position > mem->nSize || size - sizeof(desc) - rwCHUNKHEADERSIZE > mem->nSize - mem->position)
            return NULL;
    }
    RwImage *image = RwImageCreate(desc[0], desc[1], desc[2]);
    if (!image) return NULL;
    if (!RwImageAllocatePixels(image)) goto fail;
    RwUInt32 bytes = desc[0] * (desc[2] == 32 ? 4 : 1);
    for (RwInt32 y = 0; y < desc[1]; ++y) {
        RwUInt8 *row = image->cpPixels + (size_t)y * image->stride;
        if (RwStreamRead(stream, row, bytes) != bytes || !discard(stream, desc[3] - bytes)) goto fail;
        memset(row + bytes, 0, image->stride - bytes);
    }
    if (image->palette) {
        RwUInt32 n = (1u << desc[2]) * sizeof(RwRGBA);
        if (RwStreamRead(stream, image->palette, n) != n || !LibrwImageReadable(image)) goto fail;
    }
    return image;
fail:
    RwImageDestroy(image);
    return NULL;
}

IMAGE_ABI const RwImage *RwImageStreamWrite(const RwImage *image, RwStream *stream)
{
    RwInt32 size = RwImageStreamGetSize(image);
    if (!stream || !size || !LibrwImageReadable(image)) return NULL;
    Descriptor desc = {image->width, image->height, image->depth, image->stride};
    if (!RwStreamWriteChunkHeader(stream, rwID_IMAGE, size) ||
        !RwStreamWriteChunkHeader(stream, rwID_STRUCT, sizeof(desc)) ||
        !RwStreamWriteInt32(stream, desc, sizeof(desc))) return NULL;
    /* Do not serialize uninitialized row padding or bytes from an adjacent subimage. */
    static const RwUInt8 zero[512];
    RwUInt32 bytes = image->width * (image->depth == 32 ? 4 : 1);
    for (RwInt32 y = 0; y < image->height; ++y) {
        if (!RwStreamWrite(stream, image->cpPixels + (size_t)y * image->stride, bytes)) return NULL;
        for (RwUInt32 pad = image->stride - bytes; pad;) {
            RwUInt32 n = pad < sizeof(zero) ? pad : sizeof(zero);
            if (!RwStreamWrite(stream, zero, n)) return NULL;
            pad -= n;
        }
    }
    if (image->depth != 32 && !RwStreamWrite(stream, image->palette, (1u << image->depth) * sizeof(RwRGBA)))
        return NULL;
    return image;
}

#include "dxt.h"
#include <string.h>

static unsigned word(const uint8_t *p) { return p[0] | (p[1] << 8); }

/* Interpolate in the destination path's precision. The packed path mixes
 * 565 components before repacking, not the high bits of an RGBA8 result. */
static void colors(uint32_t table[4], const uint8_t *p, LibrwNativeFormat format, unsigned pixelBytes)
{
    unsigned a = word(p), b = word(p + 2);
    int bc1 = format <= LIBRW_DXT1A, midpoint = bc1 && a < b;
    const unsigned shift[] = {11, 5, 0};
    for (unsigned i = 0; i < 3; ++i) {
        unsigned bits = i == 1 ? 6 : 5, mask = (1u << bits) - 1;
        unsigned x = (a >> shift[i]) & mask, y = (b >> shift[i]) & mask;
        unsigned dest = shift[i];
        if (pixelBytes == 4) {
            x = (x << (8 - bits)) | (x >> (2 * bits - 8));
            y = (y << (8 - bits)) | (y >> (2 * bits - 8));
            dest = 8 * i;
        }
        table[0] |= x << dest;
        table[1] |= y << dest;
        table[2] |= (midpoint ? (x + y) / 2 : (2*x + y) / 3) << dest;
        if (!midpoint) table[3] |= ((x + 2*y) / 3) << dest;
    }
    /* Preserve the PC fallback's zero-entry test, including black endpoints.
     * Its packed DXT1A path leaves four-color blocks in 565. */
    if (pixelBytes == 4 && bc1) {
        int transparent = !table[3] && format == LIBRW_DXT1A;
        if (!table[3]) table[3] = table[2];
        for (unsigned i = 0; i < (transparent ? 3u : 4u); ++i) table[i] |= 0xff000000u;
    } else if (pixelBytes == 2 && !bc1) {
        for (unsigned i = 0; i < 4; ++i) {
            unsigned c = table[i];
            table[i] = (c & 0xf000) | ((c << 1) & 0xf00) | ((c << 3) & 0xf0);
        }
    } else if (pixelBytes == 2 && format == LIBRW_DXT1A && !table[3]) {
        for (unsigned i = 0; i < 3; ++i)
            table[i] = (table[i] & 0xffc0) | ((table[i] << 1) & 0x3e) | 1;
        table[3] = table[2] & ~1u;
    }
}

static void decodeBlock(LibrwNativeFormat format, const uint8_t *src, uint8_t *dst, size_t stride,
                        unsigned cols, unsigned rows, unsigned pixelBytes)
{
    const uint8_t *p = src + (format <= LIBRW_DXT1A ? 0 : 8);
    uint32_t table[4] = {0};
    colors(table, p, format, pixelBytes);
    unsigned alpha[8] = {src[0], src[1], 0, 0, 0, 0, 0, 255};
    uint64_t indices = 0;
    if (format == LIBRW_DXT5) {
        unsigned d = alpha[0] > alpha[1] ? 7 : 5;
        for (unsigned i = 1; i < d; ++i) alpha[i+1] = ((d-i)*alpha[0] + i*alpha[1]) / d;
        for (unsigned i = 0; i < 6; ++i) indices |= (uint64_t)src[2+i] << (8*i);
    }
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < cols; ++x) {
            unsigned i = 4*y + x;
            uint32_t c = table[(p[4+y] >> (2*x)) & 3];
            if (format == LIBRW_DXT3 || format == LIBRW_DXT5) {
                unsigned a = format == LIBRW_DXT3 ? ((src[i/2] >> (4*(i%2))) & 15) * 17
                                                  : alpha[(indices >> (3*i)) & 7];
                c |= pixelBytes == 4 ? a << 24 : a >> 4;
            }
            /* Both supported Linux targets are little endian. */
            memcpy(dst + y*stride + x*pixelBytes, &c, pixelBytes);
        }
    }
}

int LibrwDecodeDXT(LibrwNativeFormat format, unsigned w, unsigned h, const void *src, size_t bytes,
                   void *dst, size_t capacity, unsigned pixelBytes)
{
    if (!src || !dst || !bytes || bytes != LibrwDxtBytes(format, w, h) ||
        (pixelBytes != 2 && pixelBytes != 4) || (uint64_t)w * h > capacity / pixelBytes) return 0;
    size_t stride = (size_t)w * pixelBytes;
    const uint8_t *block = src;
    for (size_t y = 0; y < h; y += 4) {
        for (size_t x = 0; x < w; x += 4) {
            decodeBlock(format, block, (uint8_t *)dst + y*stride + x*pixelBytes, stride,
                        w-x < 4 ? w-x : 4, h-y < 4 ? h-y : 4, pixelBytes);
            block += format <= LIBRW_DXT1A ? 8 : 16;
        }
    }
    return 1;
}

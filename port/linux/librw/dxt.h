#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum LibrwNativeFormat {
    LIBRW_RGBA8, LIBRW_DXT1, LIBRW_DXT1A, LIBRW_DXT3, LIBRW_DXT5
} LibrwNativeFormat;

/* A wire mip has whole blocks even when the last row or column is partial.
 * The queue carries a 32-bit byte count. Zero is never a valid level. */
static inline uint32_t LibrwDxtBytes(LibrwNativeFormat format, unsigned w, unsigned h)
{
    if (!w || !h || format < LIBRW_DXT1 || format > LIBRW_DXT5) return 0;
    uint64_t blocks = (uint64_t)((w - 1) / 4 + 1) * ((h - 1) / 4 + 1);
    unsigned bytes = format <= LIBRW_DXT1A ? 8 : 16;
    return blocks > UINT32_MAX / bytes ? 0 : (uint32_t)blocks * bytes;
}

/* Non-overlapping spans. Output is tightly packed RGBA8 (4) or the PC
 * fallback's RGB565, RGBA5551 or RGBA4444 words (2), depending on format. */
__attribute__((visibility("default")))
int LibrwDecodeDXT(LibrwNativeFormat format, unsigned w, unsigned h, const void *src, size_t bytes,
                   void *dst, size_t capacity, unsigned pixelBytes);

#ifdef __cplusplus
}
#endif

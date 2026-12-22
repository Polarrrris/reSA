#pragma once
#include <stdint.h>

// No RenderWare pointers cross the library boundary. The callback borrows one locked mip.
struct UiMip {
    const char *name, *mask;
    const void *pixels;
    uint32_t bytes, format, filterAddressing;
    int width, height, alpha;
};
using UiUpload = bool (*)(void *, const UiMip &);
using WorldUpload = bool (*)(void *, const UiMip &, unsigned level, unsigned levels);
// A complete native STRUCT, including the 12-byte header. Return the mip
// count, 0 for an unsupported layout, or -1 on invalid data/upload failure.
extern "C" __attribute__((visibility("default"))) int LibrwReadWorld(const uint8_t *data, uint32_t length,
                                                                    void *context, WorldUpload upload);
extern "C" __attribute__((visibility("default"))) int LibrwReadUi(const char *path, void *context, UiUpload upload);

// Textures and render targets, as the game's thread uses them.
#pragma once
#include "host.h"

// vkmaterial.h's numbers.
enum PortFormat { PORT_RGBA8 = 0, PORT_TARGET_COLOR = 2, PORT_DXT1 = 7, PORT_DXT1A = 8, PORT_DXT3 = 9, PORT_DXT5 = 10 };
enum PortFilter { PORT_BASE_LEVEL, PORT_NEAREST_LEVEL, PORT_LINEAR_LEVELS };
enum PortAniso { PORT_ANISO_2, PORT_ANISO_4, PORT_ANISO_OFF };

struct PortTexture {
    PortFormat format;
    uint32_t width, height;
    bool mips, repeatU, repeatV;
    PortFilter filter;
    PortAniso aniso;
    // The render thread's.
    uint32_t convert; // vkmaterial.h's RWVK_EXPAND...
    vk::Image image;
};
struct PortTarget {
    vk::Image depth;   // First: the stream tells a target from its color by the address.
    PortTexture color; // Sampled with an alpha of one, and never uploaded to.
};

PortTexture *PortCreateTexture(PortFormat, uint32_t width, uint32_t height, bool mips);
void PortDeleteTexture(PortTexture *);
uint32_t PortTextureBytes(PortFormat, uint32_t width, uint32_t height); // Of one level.
// The pixels are copied, or read before this returns.
void PortUploadMip(PortTexture *, uint32_t level, const void *pixels);
void PortSelectTexture(PortTexture *, uint32_t slot);
PortTexture *PortSelectedTexture(uint32_t slot);
void PortSetWrap(PortTexture *, bool repeatU, bool repeatV);
void PortSetFilter(PortTexture *, PortFilter);
void PortSetAniso(PortTexture *, PortAniso);
// Back buffer pixels (x0, y0, x1, y1) to the texture's, scaled.
void PortCopyBackBuffer(PortTexture *, const int32_t rect[8]);

PortTarget *PortCreateTarget(uint32_t width, uint32_t height);
void PortDeleteTarget(PortTarget *);
PortTarget *PortSelectedTarget(); // NULL: the back buffer.
void PortSelectTarget(PortTarget *, bool force = false);
void PortSetViewport(int32_t x, int32_t y, uint32_t width, uint32_t height);

enum { PORT_CLEAR_COLOR = 1, PORT_CLEAR_DEPTH = 2, PORT_CLEAR_STENCIL = 4 };
struct PortRect { int32_t x, y, width, height; }; // From the top left.
void PortClear(uint32_t flags, const float color[4], float depth, int32_t stencil, const PortRect *clip = NULL);
// RGBA rows of the selected target, from the bottom one. The render thread has caught up before and after.
void PortReadPixels(int32_t x, int32_t y, int32_t width, int32_t height, void *pixels);

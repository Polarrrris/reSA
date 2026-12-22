// The device's render states, as RenderWare's D3D9 driver keeps them.
#pragma once
#include <rwcore.h>
#include <stdint.h>

RwBool PortSetRenderState(RwRenderState state, void *value);
RwBool PortGetRenderState(RwRenderState state, void *value);
void PortOpenRenderState();
void PortCloseRenderState();
// After raster commands that bypass the cache.
void PortRestoreRasterState(bool blend);

template <class T> inline void PortSetState(RwRenderState state, T value)
{
    PortSetRenderState(state, reinterpret_cast<void *>(uintptr_t(RwUInt32(value))));
}
// The texture and its filter for stage 0. NULL: no texture.
void PortBindTexture(RwTexture *);
// Overrides blending for one draw, which must put the returned value back.
bool PortSetBlending(bool on);
// The raster's alpha as the D3D9 driver counts it.
bool PortTextureHasAlpha(const RwTexture *);

RwUInt32 RwOpenGLGetStencilClear();
void RwOpenGLSetStencilClear(RwUInt32 value);
void RwOpenGLSetColorWriteMask(RwUInt32 mask);

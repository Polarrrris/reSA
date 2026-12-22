#include <stdlib.h>
#include <string.h>
#include "RQTexture.h"
#include "RQRenderTarget.h"
#include "RQVector.h"
#include "RenderQueue.h"
#ifdef GTASA_LIBRW_RASTER
#include "../../../OSWrapper/OS_BASE/OS/OSSystem.h"
#endif
#ifdef GTASA_WITH_RWVK
#include "stream.h"
#endif

#ifdef GTASA_LIBRW_RASTER
#include "dxt_adapter.h"
#else
// defined in DXTTextureSwizzler.cpp
void *ConvertDXTToRaw8888(const void *src, RQTextureFormat format, unsigned int w, unsigned int h);
void *ConvertDXTToRaw16(const void *src, RQTextureFormat format, unsigned int w, unsigned int h);
#endif

RQTexture *RQTexture::selected[4];
RQRenderTarget *RQRenderTarget::selected;

void RQTexture::SetAniso(RQAnisoMode withAniso)
{
    if (anisoMode != withAniso)
    {
        anisoMode = withAniso;
        if (RQHasCap(RQC_Aniso))
        {
#ifdef GTASA_WITH_RWVK
            const RwvkSampling sample = {this, RWVK_ANISO, uint32_t(withAniso), uint32_t(0)};
            if (LibrwSend(RWVK_SET_SAMPLER, sample))
                return;
#endif
            renderQueue->QueueCommand(rqTextureAniso);
            {
                const RQTexture *send = this;
                renderQueue->QueueData(&send, sizeof(send));
            }
            {
                const unsigned int send = withAniso;
                renderQueue->QueueData(&send, sizeof(send));
            }
            renderQueue->ApplyQueued();
        }
    }
}

void RQTexture::SetWrap(RQWrapMode x, RQWrapMode y)
{
    if (xWrap != x || yWrap != y)
    {
        xWrap = x;
        yWrap = y;
#ifdef GTASA_WITH_RWVK
        const RwvkSampling sample = {this, RWVK_WRAP, uint32_t(xWrap), uint32_t(yWrap)};
        if (LibrwSend(RWVK_SET_SAMPLER, sample))
            return;
#endif
        renderQueue->QueueCommand(rqTextureWrap);
        {
            const RQTexture *send = this;
            renderQueue->QueueData(&send, sizeof(send));
        }
        {
            const unsigned int send = xWrap;
            renderQueue->QueueData(&send, sizeof(send));
        }
        {
            const unsigned int send = yWrap;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
    }
}

void RQTexture::SetMipMode(RQMipMode mode)
{
    if (hasMips)
        mode = MM_LinearLinear;
    if (mode != mipMode)
    {
        mipMode = mode;
#ifdef GTASA_WITH_RWVK
        const RwvkSampling sample = {this, RWVK_FILTER, uint32_t(mode), uint32_t(0)};
        if (LibrwSend(RWVK_SET_SAMPLER, sample))
            return;
#endif
        renderQueue->QueueCommand(rqTextureMipMode);
        {
            const RQTexture *send = this;
            renderQueue->QueueData(&send, sizeof(send));
        }
        {
            const unsigned int send = mode;
            renderQueue->QueueData(&send, sizeof(send));
        }
        renderQueue->ApplyQueued();
    }
}

void RQTexture::GetMipDimensions(unsigned int mipLevel, int &x, int &y) const
{
    int sizeX = RQMax((int)(width >> mipLevel), 1);
    int sizeY = RQMax((int)(height >> mipLevel), 1);

    switch (format)
    {
    case TF_DXT1:
    case TF_DXT1A:
    case TF_DXT3:
    case TF_DXT5:
    case TF_ATC_NoAlpha:
    case TF_ATC_InterpAlpha:
    case TF_ATC_ExplicitAlpha:
    case TF_ETC1:
        x = RQMax(sizeX, 4);
        y = RQMax(sizeY, 4);
        break;
    case TF_PVR_4BPP_RGB:
    case TF_PVR_4BPP_RGBA:
        x = RQMax(sizeX, 8);
        y = RQMax(sizeY, 8);
        break;
    case TF_PVR_2BPP_RGB:
    case TF_PVR_2BPP_RGBA:
        x = RQMax(sizeX, 16);
        y = RQMax(sizeY, 8);
        break;
    default:
        x = sizeX;
        y = sizeY;
        break;
    }
}

unsigned int RQTexture::GetTextureSize(unsigned int w, unsigned int h, RQTextureFormat format)
{
#ifdef GTASA_LIBRW_RASTER
    if (format >= TF_DXT1 && format <= TF_DXT5)
        return LibrwDxtBytes(DxtFormat(format), w, h);
#endif
    switch (format)
    {
    case TF_RGBA_8888:
        return w * h * 4;
    case TF_RGB_888:
        return w * h * 3;
    case TF_RGB_565:
    case TF_RGBA_5551:
    case TF_RGBA_4444:
    case TF_LA_88:
        return w * h * 2;
    case TF_L_8:
        return w * h;
    case TF_DXT1:
    case TF_DXT1A:
    case TF_ATC_NoAlpha:
    case TF_ETC1:
        return RQMax(w, 4u) * RQMax(h, 4u) / 2;
    case TF_DXT3:
    case TF_DXT5:
    case TF_ATC_InterpAlpha:
    case TF_ATC_ExplicitAlpha:
        return RQMax(w, 4u) * RQMax(h, 4u);
    case TF_PVR_2BPP_RGB:
    case TF_PVR_2BPP_RGBA:
        return (RQMax((int)w, 8) * RQMax((int)h, 8) * 2 + 7) / 8;
    case TF_PVR_4BPP_RGB:
    case TF_PVR_4BPP_RGBA:
        return (RQMax((int)w, 8) * RQMax((int)h, 8) * 4 + 7) / 8;
    }
    return 0;
}

unsigned int RQTexture::GetMipOffset(unsigned int w, unsigned int h, RQTextureFormat format, unsigned int forMip)
{
    int curMip = 0;
    int curSize = 0;
    int curW = w;
    int curH = h;
    while (curMip < forMip && curW * curH > 1)
    {
        curW = RQMax((int)(w >> curMip), 1);
        curH = RQMax((int)(h >> curMip), 1);
        curSize += GetTextureSize(curW, curH, format);
        curMip++;
    }
    return curSize;
}

unsigned int RQTexture::GetMipSize(unsigned int mipLevel) const
{
    int x, y;
    GetMipDimensions(mipLevel, x, y);
    return GetTextureSize(x, y, format);
}

unsigned int RQTexture::GetNumComponents() const
{
    switch (format)
    {
    case TF_RGBA_8888:
        return 4;
    case TF_RGB_888:
        return 3;
    case TF_RGB_565:
        return 3;
    case TF_RGBA_5551:
        return 4;
    case TF_RGBA_4444:
        return 4;
    case TF_L_8:
        return 1;
    case TF_LA_88:
        return 2;
    case TF_DXT1:
        return 3;
    case TF_DXT1A:
        return 4;
    case TF_DXT3:
        return 4;
    case TF_DXT5:
        return 4;
    case TF_ATC_NoAlpha:
        return 3;
    case TF_ATC_InterpAlpha:
        return 4;
    case TF_ATC_ExplicitAlpha:
        return 4;
    case TF_PVR_2BPP_RGB:
        return 3;
    case TF_PVR_2BPP_RGBA:
        return 4;
    case TF_PVR_4BPP_RGB:
        return 3;
    case TF_PVR_4BPP_RGBA:
        return 4;
    case TF_ETC1:
        return 3;
    }
    return 0;
}

void RQRenderTarget::Viewport(int x, int y, unsigned int width, unsigned int height)
{
#ifdef GTASA_WITH_RWVK
    if (LibrwSend(RWVK_VIEWPORT, RwvkViewport{x, y, width, height}))
        return;
#endif
    renderQueue->QueueCommand(rqTargetViewport);
    {
        const int send = x;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const int send = y;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const unsigned int send = width;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const unsigned int send = height;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

void RQRenderTarget::Clear(unsigned int flags, float *color, float depth, int stencil)
{
#ifdef GTASA_WITH_RWVK
    if (LibrwThreaded())
    {
        RwvkClear clear = {flags, {}, depth, stencil, {}};
        memcpy(clear.color, color, sizeof(clear.color));
        LibrwQueueCommand(RWVK_CLEAR, &clear, sizeof(clear));
        return;
    }
#endif
    renderQueue->QueueCommand(rqTargetClear);
    {
        const unsigned int send = flags;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const RQVector send = *(RQVector *)color;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const float send = depth;
        renderQueue->QueueData(&send, sizeof(send));
    }
    {
        const int send = stencil;
        renderQueue->QueueData(&send, sizeof(send));
    }
    renderQueue->ApplyQueued();
}

#ifdef GTASA_LIBRW_RASTER
static void QueueScissor(int x, int y, int width, int height)
{
    const int rect[] = {x, y, width, height};
    renderQueue->QueueCommand(rqTargetScissor);
    renderQueue->QueueData(rect, sizeof(rect));
    renderQueue->ApplyQueued();
}

void RQRenderTarget::ClearRect(unsigned flags, float *color, float depth, int stencil,
                               int x, int y, int width, int height)
{
    // Reader rectangles are top-origin pixels on the selected target, not the window.
    // Never send an empty intersection: zero is the queue's scissor-disable sentinel.
    const int w = selected ? selected->GetWidth() : OS_ScreenGetWidth();
    const int h = selected ? selected->GetHeight() : OS_ScreenGetHeight();
    if (x < 0 || y < 0 || x >= w || y >= h || width <= 0 || height <= 0)
        return;
    width = RQMin(width, w - x);
    height = RQMin(height, h - y);
    if (width == w && height == h)
        return Clear(flags, color, depth, stencil);
#ifdef GTASA_WITH_RWVK
    // The worker drains a different FIFO. Keep the rectangle and clear in one record.
    if (LibrwThreaded())
    {
        RwvkClear clear = {flags, {}, depth, stencil, {x, h - y - height, width, height}};
        memcpy(clear.color, color, sizeof(clear.color));
        LibrwQueueCommand(RWVK_CLEAR, &clear, sizeof(clear));
        return;
    }
#endif
    QueueScissor(x, y, width, height);
    Clear(flags, color, depth, stencil);
    QueueScissor(0, 0, 0, 0);
}
#endif

void RQTexture::ConvertToRaw32(unsigned char *rawData, unsigned char *srcData, unsigned int w, unsigned int h,
                               RQTextureFormat format)
{
    const unsigned int numPixels = w * h;
    switch (format)
    {
    case TF_RGBA_8888:
        memcpy(rawData, srcData, numPixels * 4);
        break;
    case TF_RGBA_4444:
        for (unsigned int p = 0; p < numPixels; p++, rawData += 4, srcData += 2)
        {
            rawData[0] = (srcData[0] & 0xf0);
            rawData[1] = (srcData[0] & 0x0f) << 4;
            rawData[2] = (srcData[1] & 0xf0);
            // original bug: alpha comes from the next pixel's first byte (srcData[2]; 5551's alpha below too), and
            // the last pixel reads past the source
            rawData[3] = (srcData[2] & 0x0f) << 4;
        }
        break;
    case TF_RGBA_5551:
        // The masks are what decides the vector widths of the vectorized loops (the line table's columns fit these
        // terms); masks that keep the same bits, such as 0xe0 or 0xff before `>> 5`, give the same code.
        for (unsigned int p = 0; p < numPixels; p++, rawData += 4, srcData += 2)
        {
            rawData[0] = (srcData[0] & 0xf8) | ((srcData[0] & 0xe0) >> 5);
            rawData[1] = ((srcData[0] & 0x07) << 5) | ((srcData[1] & 0xc0) >> 3) | (srcData[0] & 0x07);
            rawData[2] = ((srcData[1] & 0x3e) << 2) | ((srcData[1] & 0x38) >> 3);
            rawData[3] = (srcData[2] & 0x01) * 0xff;  // original bug: the next pixel's byte, as for 4444
        }
        break;
    case TF_RGB_565:
        for (unsigned int p = 0; p < numPixels; p++, rawData += 4, srcData += 2)
        {
            rawData[0] = (srcData[0] & 0xf8) | ((srcData[0] & 0xe0) >> 5);
            rawData[1] = ((srcData[0] & 0x07) << 5) | ((srcData[1] & 0xe0) >> 3) | ((srcData[0] & 0x07) >> 1);
            rawData[2] = ((srcData[1] & 0x1f) << 3) | ((srcData[1] & 0x1f) >> 2);
            rawData[3] = 0xff;
        }
        break;
    case TF_RGB_888:
        for (unsigned int p = 0; p < numPixels; p++, rawData += 4, srcData += 3)
        {
            rawData[0] = srcData[0];
            rawData[1] = srcData[1];
            rawData[2] = srcData[2];
            rawData[3] = 0xff;
        }
        break;
    case TF_DXT1:
    case TF_DXT1A:
    case TF_DXT3:
    case TF_DXT5:
    {
#ifdef GTASA_LIBRW_RASTER
        LibrwDecodeDXT(DxtFormat(format), w, h, srcData, GetTextureSize(w, h, format), rawData, size_t(w) * h * 4, 4);
#else
        void *toFree = ConvertDXTToRaw8888(srcData, format, w, h);
        memcpy(rawData, toFree, numPixels * 4);
        free(toFree);
#endif
        break;
    }
    default:
        break;
    }
}

void RQTexture::ConvertToRaw16(unsigned char *rawData, unsigned char *srcData, unsigned int w, unsigned int h,
                               RQTextureFormat format)
{
    const unsigned int numPixels = w * h;
    unsigned short *rawDest = (unsigned short *)rawData;
    switch (format)
    {
    case TF_RGBA_8888:
        for (unsigned int p = 0; p < numPixels; p++, srcData += 4)
        {
            *rawDest++ =
                ((srcData[0] & 0xf0) << 8) | ((srcData[1] & 0xf0) << 4) | (srcData[2] & 0xf0) | (srcData[3] >> 4);
        }
        break;
    case TF_RGB_888:
        for (unsigned int p = 0; p < numPixels; p++, srcData += 3)
        {
            *rawDest++ = ((srcData[0] & 0xf8) << 8) | ((srcData[1] & 0xfc) << 3) | (srcData[2] >> 3);
        }
        break;
    case TF_RGB_565:
    case TF_RGBA_5551:
    case TF_RGBA_4444:
        memcpy(rawData, srcData, numPixels * 2);
        break;
    case TF_DXT1:
    case TF_DXT1A:
    case TF_DXT3:
    case TF_DXT5:
    {
#ifdef GTASA_LIBRW_RASTER
        LibrwDecodeDXT(DxtFormat(format), w, h, srcData, GetTextureSize(w, h, format), rawData, size_t(w) * h * 2, 2);
#else
        void *toFree = ConvertDXTToRaw16(srcData, format, w, h);
        memcpy(rawData, toFree, numPixels * 2);
        free(toFree);
#endif
        break;
    }
    default:
        break;
    }
}

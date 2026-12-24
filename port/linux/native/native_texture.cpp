// PC's native textures (D3D8 and D3D9), read into the driver's rasters and written back.
#include "native.h"
#include "raster.h"
extern "C" {
#include "../librw/txd_abi.h"
}
#include <cstring>
#include <vector>

namespace {
// The chunk's STRUCT, before the palette and the levels.
struct Header {
    RwUInt32 platform, filterAddressing;
    char name[32], mask[32];
    RwUInt32 format, d3dFormat;
    RwUInt16 width, height;
    RwUInt8 depth, levels, type, flags; // flags: D3D9 1 alpha, 2 cube; D3D8 the DXT number.
};
static_assert(sizeof(Header) == 88, "PC's native texture");
enum { A8R8G8B8 = 21, X8R8G8B8 = 22, P8 = 41, DXT1 = 0x31545844, DXT3 = 0x33545844, DXT5 = 0x35545844 };

RwUInt32 levelSize(LibrwNativeFormat format, unsigned w, unsigned h)
{
    return format == LIBRW_RGBA8 ? w * h * 4 : LibrwDxtBytes(format, w, h);
}

bool uploadLevel(RwRaster *r, LibrwNativeMip mip, bool bgra)
{
    RwUInt8 *rgba = NULL;
    if (mip.format == LIBRW_RGBA8 && !mip.level && !LibrwRasterKeepBase(r, mip.pixels, mip.bytes)) return false;
    if (bgra) {
        if (!(rgba = static_cast<RwUInt8 *>(rwMalloc(mip.bytes, rw::MEMDUR_FUNCTION | rwID_TEXTURE)))) return false;
        const RwUInt8 *in = static_cast<const RwUInt8 *>(mip.pixels);
        for (RwUInt32 i = 0; i < mip.bytes; i += 4) {
            rgba[i] = in[i + 2];
            rgba[i + 1] = in[i + 1];
            rgba[i + 2] = in[i];
            rgba[i + 3] = mip.levels > 1 || LibrwRasterData(r)->alpha ? in[i + 3] : 255;
        }
        mip.pixels = rgba;
    }
    RwvkTexture *texture = LibrwActiveDevice()->raster.uploadNative(LibrwRasterData(r)->tex, &mip);
    rwFree(rgba);
    if (texture) LibrwRasterSetTexture(r, texture);
    return texture != NULL;
}
// D3D8's levels go through the raster's own conversion.
bool writeLevel(RwRaster *r, const LibrwNativeMip &mip, bool luminance)
{
    RwUInt8 *out = RwRasterLock(r, mip.level, rwRASTERLOCKWRITE | rwRASTERLOCKNOFETCH);
    if (!out) return false;
    const bool fits = size_t(r->stride) * r->height == size_t(mip.bytes) * (luminance ? 4 : 1);
    if (fits && luminance)
        for (RwUInt32 i = 0; i < mip.bytes; ++i) {
            memset(out + 4 * i, static_cast<const RwUInt8 *>(mip.pixels)[i], 3);
            out[4 * i + 3] = 255;
        }
    else if (fits) memcpy(out, mip.pixels, mip.bytes);
    RwRasterUnlock(r);
    return fits;
}

RwRaster *decode(const Header &h, const RwUInt8 *data, RwUInt32 length)
{
    const bool d3d9 = h.platform == rwID_PCD3D9, swapped = h.d3dFormat == A8R8G8B8 || h.d3dFormat == X8R8G8B8;
    LibrwNativeFormat format = LIBRW_RGBA8;
    int pixel, bytes = 4;
    if (d3d9) {
        const bool alpha = (h.flags & 1) || h.d3dFormat == A8R8G8B8 || h.d3dFormat == DXT3 || h.d3dFormat == DXT5;
        pixel = alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888;
        if (h.flags & 2) return NULL;
        if (h.d3dFormat == DXT1) format = alpha ? LIBRW_DXT1A : LIBRW_DXT1;
        else if (h.d3dFormat == DXT3) format = LIBRW_DXT3;
        else if (h.d3dFormat == DXT5) format = LIBRW_DXT5;
        else if (!swapped && h.depth != 32) return NULL;
    } else {
        if (h.flags || (h.format & (rwRASTERFORMATPAL4 | rwRASTERFORMATPAL8))) return NULL;
        pixel = h.format & rwRASTERFORMATPIXELFORMATMASK;
        if (!pixel) pixel = rwRASTERFORMAT8888;
        else if (pixel == rwRASTERFORMATLUM8) bytes = 1;
        else if (pixel != rwRASTERFORMAT888 && pixel != rwRASTERFORMAT8888) bytes = 2;
    }
    RwRaster *r = RwRasterCreate(h.width, h.height, h.depth, rwRASTERTYPETEXTURE | (h.levels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                 (bytes == 1 ? int(rwRASTERFORMAT888) : pixel));
    const void *block = NULL;
    for (unsigned level = 0; r && level < h.levels; ++level) {
        const unsigned w = h.width >> level ? h.width >> level : 1, height = h.height >> level ? h.height >> level : 1;
        const RwUInt32 size = d3d9 ? levelSize(format, w, height) : w * height * bytes;
        RwUInt32 stored = 0;
        if (length >= 4) memcpy(&stored, data, 4);
        LibrwNativeMip mip = {format, w, height, level, h.levels, size, data + 4};
        // The game's files leave out compressed levels with a side under 4. The blocks above stand for them.
        const bool absent = !stored && level && format != LIBRW_RGBA8 && (w < 4 || height < 4);
        if (absent) mip.pixels = block;
        if (!size || (!absent && (stored != size || size > length - 4)) ||
            !(d3d9 ? uploadLevel(r, mip, swapped) : writeLevel(r, mip, bytes == 1))) {
            RwRasterDestroy(r);
            return NULL;
        }
        block = mip.pixels;
        data += stored + 4;
        length -= stored + 4;
    }
    return r;
}

// 256 colours, red first, and each level's numbers: how ps2import keeps the console's textures (docs/ps2-picture.md).
RwRaster *decodePaletted(Header h, const RwUInt8 *data, RwUInt32 length)
{
    RwUInt32 palette[256];
    if (h.flags & ~1 || length < sizeof(palette)) return NULL;
    memcpy(palette, data, sizeof(palette));
    for (RwUInt32 &c : palette) c = (c & 0xff00ff00) | (c >> 16 & 0xff) | (c & 0xff) << 16;
    const RwUInt8 *in = data + sizeof(palette), *end = data + length;
    std::vector<RwUInt8> levels;
    for (unsigned level = 0; level < h.levels; ++level) {
        const RwUInt32 size = (h.width >> level ? h.width >> level : 1) * (h.height >> level ? h.height >> level : 1);
        RwUInt32 stored;
        if (end - in < 4) return NULL;
        memcpy(&stored, in, 4);
        in += 4;
        if (stored != size || size > RwUInt32(end - in)) return NULL;
        size_t to = levels.size();
        levels.resize(to + 4 + size * 4);
        const RwUInt32 bytes = size * 4;
        memcpy(&levels[to], &bytes, 4);
        for (RwUInt32 i = 0; i < size; ++i) memcpy(&levels[to + 4 + i * 4], &palette[in[i]], 4);
        in += size;
    }
    h.d3dFormat = h.flags & 1 ? A8R8G8B8 : X8R8G8B8;
    h.depth = 32;
    return decode(h, levels.data(), RwUInt32(levels.size()));
}

RwTexture *read(const RwUInt8 *chunk, RwUInt32 size)
{
    RwUInt32 type, length;
    Header h;
    if (size < rwCHUNKHEADERSIZE + sizeof(h)) return NULL;
    memcpy(&type, chunk, 4);
    memcpy(&length, chunk + 4, 4);
    memcpy(&h, chunk + rwCHUNKHEADERSIZE, sizeof(h));
    if (type != rwID_STRUCT || length < sizeof(h) || length > size - rwCHUNKHEADERSIZE || !h.width || !h.height ||
        !h.levels || h.levels > 16 || (h.platform != rwID_PCD3D9 && h.platform != rwID_PCD3D8)) return NULL;
    const bool paletted = h.platform == rwID_PCD3D9 && h.d3dFormat == P8;
    const RwUInt8 *data = chunk + rwCHUNKHEADERSIZE + sizeof(h);
    RwRaster *r = paletted ? decodePaletted(h, data, length - sizeof(h)) : decode(h, data, length - sizeof(h));
    if (!r) return NULL;
    h.name[31] = h.mask[31] = 0;
    RwTexture *t = RwTextureCreate(r);
    RwTextureSetName(t, h.name);
    RwTextureSetMaskName(t, h.mask);
    t->filterAddressing = h.filterAddressing & (rwTEXTUREFILTERMODEMASK | rwTEXTUREADDRESSINGMASK);
    return t;
}

// What the game keeps of a raster is its base level, so that is what it can write.
RwUInt32 structSize(const RwTexture *t)
{
    const RwRaster *r = t->raster;
    const RwInt32 format = r ? RwRasterGetFormat(r) & ~(rwRASTERFORMATMIPMAP | rwRASTERFORMATAUTOMIPMAP) : 0;
    if (!r || !r->cpPixels || r->cType != rwRASTERTYPETEXTURE || (r->privateFlags & rwRASTERPIXELLOCKED) ||
        (format != rwRASTERFORMAT888 && format != rwRASTERFORMAT8888)) return 0;
    return sizeof(Header) + 4 + r->stride * r->height;
}
void write(RwStream *s, const RwTexture *t)
{
    const RwRaster *r = t->raster;
    const bool alpha = LibrwRasterData(r)->alpha;
    Header h = {};
    h.platform = rwID_PCD3D9;
    h.filterAddressing = t->filterAddressing;
    memcpy(h.name, t->name, 32);
    memcpy(h.mask, t->mask, 32);
    h.format = alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888;
    h.d3dFormat = alpha ? A8R8G8B8 : X8R8G8B8;
    h.width = r->width;
    h.height = r->height;
    h.depth = 32;
    h.levels = 1;
    h.type = rwRASTERTYPETEXTURE;
    h.flags = alpha;
    const RwUInt32 bytes = r->stride * r->height;
    RwStreamWriteChunkHeader(s, rwID_STRUCT, structSize(t));
    RwStreamWrite(s, &h, sizeof(h));
    RwStreamWrite(s, &bytes, 4);
    RwStreamWrite(s, r->cpPixels, bytes);
}
RwUInt32 nativeSize(const RwTexture *t)
{
    return structSize(t) + 2 * rwCHUNKHEADERSIZE + rw::Texture::s_plglist.streamGetSize(const_cast<RwTexture *>(t));
}
}

NATIVE RwTexture *LibrwReadNativeTexture(RwStream *s, RwUInt32 size, RwBool)
{
    if (s->type == rwSTREAMMEMORY) {
        const RwUInt8 *chunk = s->Type.memory.memBlock + s->Type.memory.position;
        return RwStreamSkip(s, size) ? read(chunk, size) : NULL;
    }
    RwUInt8 *chunk = static_cast<RwUInt8 *>(rwMalloc(size, rw::MEMDUR_FUNCTION | rwID_TEXTURE));
    RwTexture *t = chunk && RwStreamRead(s, chunk, size) == size ? read(chunk, size) : NULL;
    rwFree(chunk);
    return t;
}

NATIVE RwUInt32 RwTexDictionaryStreamGetSize(const RwTexDictionary *d)
{
    RwUInt32 size = 2 * rwCHUNKHEADERSIZE + 4 + rw::TexDictionary::s_plglist.streamGetSize(const_cast<RwTexDictionary *>(d));
    FORLIST(link, const_cast<rw::TexDictionary *>(lib(d))->textures) {
        const RwTexture *t = game(rw::Texture::fromDict(link));
        if (!structSize(t)) return 0;
        size += rwCHUNKHEADERSIZE + nativeSize(t);
    }
    return size;
}
NATIVE const RwTexDictionary *RwTexDictionaryStreamWrite(const RwTexDictionary *d, RwStream *s)
{
    const RwUInt32 size = RwTexDictionaryStreamGetSize(d);
    if (!size || !RwStreamWriteChunkHeader(s, rwID_TEXDICTIONARY, size)) return NULL;
    rw::TexDictionary *dict = const_cast<rw::TexDictionary *>(lib(d));
    const RwUInt16 header[2] = {RwUInt16(dict->count()), rwID_PCD3D9};
    RwStreamWriteChunkHeader(s, rwID_STRUCT, sizeof(header));
    RwStreamWrite(s, header, sizeof(header));
    FORLIST(link, dict->textures) {
        RwTexture *t = game(rw::Texture::fromDict(link));
        RwStreamWriteChunkHeader(s, rwID_TEXTURENATIVE, nativeSize(t));
        write(s, t);
        rw::Texture::s_plglist.streamWrite(lib(s), t);
    }
    rw::TexDictionary::s_plglist.streamWrite(lib(s), dict);
    return d;
}

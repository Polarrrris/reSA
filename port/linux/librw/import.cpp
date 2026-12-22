#include "ui.h"
#include "../platform/platform.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#ifdef GTASA_LIBRW_RASTER
#include "txd_abi.h"
#else
// Registry-off still uses the legacy driver and raster extension.
#include "RWMBR/SDK/gl2toes2/stubbedgl.h"
#include "RWMBR/SDK/driver/mbr/baintogl.h"
#include "RWMBR/SDK/rq/RQTexture.h"

// The same format mapping used by RWMBR's native D3D9 reader in texcreate.cpp.
RQTextureFormat d3dToRQ(RwUInt32 format, RwUInt8 flags);

namespace {
bool upload(void *context, const UiMip &mip)
{
    const RQTextureFormat format = d3dToRQ(mip.format, mip.alpha);
    if (RQTexture::GetTextureSize(mip.width, mip.height, format) != mip.bytes)
        return false;
    RwRaster *raster = RwRasterCreate(mip.width, mip.height, 32, rwRASTERTYPETEXTURE |
                                      (mip.alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
    if (!raster)
        return false;
    auto *ext = RASTEREXTFROMRASTER(raster);
    ext->alpha = mip.alpha;
    ext->cube = 0;
    ext->dxtFormat = mip.format;
    if (!ext->tex)
        ext->tex = RQTexture::Create(format, mip.width, mip.height, false);
    if (!ext->tex) {
        RwRasterDestroy(raster);
        return false;
    }
    ext->tex->SetWrap(WM_Repeat, WM_Repeat);
    // Both GL and Vulkan queue copies or flush before UploadMip returns.
    ext->tex->UploadMip(0, mip.pixels);
    ext->tex->SetMipMode(MM_None);
    RwTexture *tex = RwTextureCreate(raster);
    if (!tex) {
        RwRasterDestroy(raster);
        return false;
    }
    RwTextureSetName(tex, mip.name);
    RwTextureSetMaskName(tex, mip.mask);
    // RwTextureGtaStreamRead promotes nearest to linear on these one-level textures.
    RwTextureSetFilterMode(tex, rwFILTERLINEAR);
    RwTextureSetAddressingU(tex, (mip.filterAddressing & rwTEXTUREADDRESSINGUMASK) >> 8);
    RwTextureSetAddressingV(tex, (mip.filterAddressing & rwTEXTUREADDRESSINGVMASK) >> 12);
    RwTexDictionaryAddTexture(static_cast<RwTexDictionary *>(context), tex);
    return true;
}

struct WorldTexture {
    RwRaster *raster = nullptr;
    RwTexture *texture = nullptr;
    ~WorldTexture()
    {
        if (texture)
            RwTextureDestroy(texture);
        else if (raster)
            RwRasterDestroy(raster);
    }
};

bool uploadWorld(void *context, const UiMip &mip, unsigned level, unsigned levels)
{
    auto &dst = *static_cast<WorldTexture *>(context);
    const RQTextureFormat format = d3dToRQ(mip.format, mip.alpha);
    if (RQTexture::GetTextureSize(mip.width, mip.height, format) != mip.bytes)
        return false;
    if (!level) {
        dst.raster = RwRasterCreate(mip.width, mip.height, 32, rwRASTERTYPETEXTURE |
                                    (levels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                    (mip.alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
        if (!dst.raster)
            return false;
        auto *ext = RASTEREXTFROMRASTER(dst.raster);
        ext->alpha = mip.alpha;
        ext->cube = 0;
        ext->dxtFormat = mip.format;
        if (!ext->tex)
            ext->tex = RQTexture::Create(format, mip.width, mip.height, levels > 1);
        if (!ext->tex)
            return false;
        ext->tex->SetWrap(WM_Repeat, WM_Repeat);
    }
    auto *ext = RASTEREXTFROMRASTER(dst.raster);
    if (format == TF_RGBA_8888) {
        // Leave the CPU lock image in D3D9 byte order. Only the render
        // queue's copy is RGBA, matching the native texcreate.cpp path.
        if (level == 0 && (dst.raster->privateFlags & rwRASTERMAINTAINCPU)) {
            if (!dst.raster->cpPixels)
                dst.raster->cpPixels = static_cast<RwUInt8 *>(malloc(mip.bytes));
            if (!dst.raster->cpPixels)
                return false;
            memcpy(dst.raster->cpPixels, mip.pixels, mip.bytes);
        }
        auto *rgba = static_cast<uint8_t *>(malloc(mip.bytes));
        if (!rgba)
            return false;
        const auto *src = static_cast<const uint8_t *>(mip.pixels);
        for (uint32_t i = 0; i < mip.bytes; i += 4) {
            rgba[i] = src[i + 2];
            rgba[i + 1] = src[i + 1];
            rgba[i + 2] = src[i];
            rgba[i + 3] = src[i + 3];
        }
        ext->tex->UploadMip(level, rgba);
        free(rgba);
    } else {
        ext->tex->UploadMip(level, mip.pixels);
    }
    if (level + 1 != levels)
        return true;
    ext->tex->SetMipMode(levels == 1 ? MM_None : MM_LinearLinear);
    dst.texture = RwTextureCreate(dst.raster);
    if (!dst.texture)
        return false;
    RwTextureSetName(dst.texture, mip.name);
    RwTextureSetMaskName(dst.texture, mip.mask);
    // TxdLoad.cpp still applies the game's filter promotion and anisotropy.
    RwTextureSetFilterMode(dst.texture, mip.filterAddressing & rwTEXTUREFILTERMODEMASK);
    RwTextureSetAddressingU(dst.texture, (mip.filterAddressing & rwTEXTUREADDRESSINGUMASK) >> 8);
    RwTextureSetAddressingV(dst.texture, (mip.filterAddressing & rwTEXTUREADDRESSINGVMASK) >> 12);
    return true;
}
} // namespace

// Called after RW has validated the STRUCT version and read the platform ID.
// Only advance the original stream on success, leaving extensions and the
// two-stage streaming loader's saved offset under the game's control.
int PortLibrwWorldTexture(RwStream *stream, void *out, RwUInt32 length, RwInt32 chunkSize)
{
    static const char *setting = getenv("GTASA_LIBRW_WORLD");
    static const bool enabled = setting && !strcmp(setting, "1");
    if (!enabled || stream->type != rwSTREAMMEMORY)
        return 0;
    const RwStreamMemory &mem = stream->Type.memory;
    if (!mem.memBlock || mem.position < 16 || mem.position > mem.nSize || length < 4 ||
        length - 4 > mem.nSize - mem.position || chunkSize < 12 || length > unsigned(chunkSize - 12))
        return -1;
    WorldTexture dst;
    const int levels = LibrwReadWorld(mem.memBlock + (mem.position - 16), length + 12, &dst, uploadWorld);
    if (levels <= 0) {
        if (levels < 0)
            fprintf(stderr, "librw-world: invalid native texture or failed upload\n");
        return levels;
    }
    if (!dst.texture || !RwStreamSkip(stream, length - 4))
        return -1;
    static bool traced[3];
    const unsigned kind = levels > 1 ? 1 : RASTEREXTFROMRASTER(dst.raster)->dxtFormat <= 22 ? 2 : 0;
    if (!traced[kind] && getenv("GTASA_PORT_TRACE")) {
        const char *labels[] = {"single", "mip chain", "BGRA"};
        fprintf(stderr, "librw-world: streamed %s (%s, %d %s)\n", RwTextureGetName(dst.texture),
                labels[kind], levels, levels == 1 ? "level" : "levels");
        traced[kind] = true;
    }
    *static_cast<RwTexture **>(out) = dst.texture;
    dst.texture = nullptr;
    dst.raster = nullptr;
    return levels;
}

#endif

RwTexDictionary *PortLibrwUiDictionary(const char *filename)
{
    const char *enable = getenv("GTASA_LIBRW_UI");
    if (!enable || strcmp(enable, "1"))
        return nullptr;
    const char *base = filename;
    for (const char *s = filename; *s; ++s)
        if (*s == '/' || *s == '\\')
            base = s + 1;
    static const char *names[] = {"loadscs.txd", "hud.txd", "fonts.txd", "fronten1.txd", "fronten2.txd",
                                  "fronten3.txd", "fronten_pc.txd", "pcbtns.txd"};
    for (const char *name : names) {
        if (strcasecmp(name, base))
            continue;
#ifdef GTASA_LIBRW_RASTER
        int count = 0;
        RwTexDictionary *dict = LibrwImportUi(ResolvePath(filename).c_str(), &count);
#else
        RwTexDictionary *dict = RwTexDictionaryCreate();
        int count = dict ? LibrwReadUi(ResolvePath(filename).c_str(), dict, upload) : 0;
        if (dict && !count) RwTexDictionaryDestroy(dict);
#endif
        if (count) {
            fprintf(stderr, "librw-ui: %s -> %d compressed textures, RWMBR upload\n", name, count);
            return dict;
        }
        fprintf(stderr, "librw-ui: %s -> native fallback\n", name);
        break;
    }
    return nullptr;
}

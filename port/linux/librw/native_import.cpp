#include "native_import.h"
#include "txd_abi.h"
#include "ui.h"
#include <cstdio>

namespace {
// The UI and world fast paths only admit DXT1/3 here. Single-level BGRA
// already uses the managed raster path before the world parser is called.
bool compressed(void *context, const UiMip &src, unsigned level, unsigned levels)
{
    RwRaster *&raster = *static_cast<RwRaster **>(context);
    LibrwNativeFormat format;
    if (src.format == nativeDXT1) format = src.alpha ? LIBRW_DXT1A : LIBRW_DXT1;
    else if (src.format == nativeDXT3) format = LIBRW_DXT3;
    else return false;
    if (!level) {
        raster = RwRasterCreate(src.width, src.height, 32, rwRASTERTYPETEXTURE |
                                (levels > 1 ? rwRASTERFORMATMIPMAP : 0) |
                                (src.alpha ? rwRASTERFORMAT8888 : rwRASTERFORMAT888));
        if (!raster) return false;
        LibrwRasterState *state = LibrwRasterData(raster);
        state->alpha = src.alpha;
        state->dxtFormat = RwUInt8(src.format);
    }
    const LibrwNativeMip mip = {format, unsigned(src.width), unsigned(src.height), level, levels,
                                src.bytes, src.pixels};
    return LibrwUploadLevel(raster, &mip);
}

bool addUi(void *dict, const UiMip &src)
{
    RwRaster *raster = nullptr;
    if (!compressed(&raster, src, 0, 1)) {
        if (raster) RwRasterDestroy(raster);
        return false;
    }
    RwTexture *texture = RwTextureCreate(raster);
    if (!texture) {
        RwRasterDestroy(raster);
        return false;
    }
    RwTextureSetName(texture, src.name);
    RwTextureSetMaskName(texture, src.mask);
    texture->filterAddressing = (src.filterAddressing & rwTEXTUREADDRESSINGMASK) | rwFILTERLINEAR;
    RwTexDictionaryAddTexture(static_cast<RwTexDictionary *>(dict), texture);
    return true;
}
} // namespace

RwTexDictionary *LibrwImportUi(const char *path, int *count)
{
    if (!count) return nullptr;
    *count = 0;
    if (!path) return nullptr;
    RwTexDictionary *dict = RwTexDictionaryCreate();
    if (!dict) return nullptr;
    *count = LibrwReadUi(path, dict, addUi);
    if (*count) return dict;
    RwTexDictionaryDestroy(dict);
    return nullptr;
}

int LibrwImportWorld(const RwUInt8 *chunk, RwUInt32 length, RwRaster **out)
{
    RwRaster *raster = nullptr;
    int levels = LibrwReadWorld(chunk, length, &raster, compressed);
    if (levels <= 0 || !raster) {
        if (raster) RwRasterDestroy(raster);
        if (levels) std::fprintf(stderr, "librw-world: invalid native texture or failed upload\n");
        return levels ? -1 : 0;
    }
    *out = raster;
    return levels;
}

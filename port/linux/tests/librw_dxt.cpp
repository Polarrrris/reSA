#include "RWMBR/SDK/rq/RQTexture.h"
#include "dxt.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

void *ConvertDXTToRaw8888(const void *, RQTextureFormat, unsigned, unsigned);
void *ConvertDXTToRaw16(const void *, RQTextureFormat, unsigned, unsigned);

static LibrwNativeFormat DxtFormat(RQTextureFormat f)
{
    return f == TF_DXT1 ? LIBRW_DXT1 : f == TF_DXT1A ? LIBRW_DXT1A : f == TF_DXT3 ? LIBRW_DXT3 : LIBRW_DXT5;
}

int main()
{
    std::mt19937 rng(843);
    unsigned cases = 0;
    for (RQTextureFormat f : {TF_DXT1, TF_DXT1A, TF_DXT3, TF_DXT5}) {
        auto format = DxtFormat(f);
        assert(!LibrwDxtBytes(format, 0, 1) && !LibrwDxtBytes(format, UINT32_MAX, UINT32_MAX));
        for (unsigned h = 1; h <= 13; ++h) for (unsigned w = 1; w <= 17; ++w) {
            const unsigned pw = (w + 3) & ~3u, ph = (h + 3) & ~3u;
            const size_t bytes = pw * ph / (f <= TF_DXT1A ? 2 : 1);
            assert(bytes == LibrwDxtBytes(format, w, h));
            std::vector<uint8_t> src(bytes + 1);
            for (unsigned trial = 0; trial < 16; ++trial) {
                for (auto &v : src) v = trial > 1 ? uint8_t(rng()) : trial * 255;
                const auto before = src;
                for (unsigned bpp : {2u, 4u}) {
                    size_t size = w*h*bpp;
                    std::vector<uint8_t> dst(size + 2, 0x5a);
                    const auto untouched = dst;
                    auto decode = [&](size_t length, size_t capacity, unsigned pixelBytes) {
                        return LibrwDecodeDXT(format, w, h, src.data()+1, length, dst.data()+1, capacity, pixelBytes);
                    };
                    assert(!decode(bytes-1, size, bpp) && !decode(bytes+1, size, bpp));
                    assert(!decode(bytes, size-1, bpp) && !decode(bytes, size, 3));
                    assert(dst == untouched);
                    assert(decode(bytes, size, bpp));
                    assert(dst.front() == 0x5a && dst.back() == 0x5a && src == before);
                    // The legacy decoder is safe only on whole blocks. Crop its padded rows.
                    auto reference = bpp == 2 ? ConvertDXTToRaw16 : ConvertDXTToRaw8888;
                    auto *expected = static_cast<uint8_t *>(reference(src.data()+1, f, pw, ph));
                    assert(expected);
                    for (unsigned y = 0; y < h; ++y)
                        assert(!memcmp(dst.data()+1+y*w*bpp, expected+y*pw*bpp, w*bpp));
                    free(expected);
                    ++cases;
                }
            }
        }
    }
    uint8_t block[8] = {}, pixel[4] = {};
    assert(!LibrwDecodeDXT(LIBRW_RGBA8, 1, 1, block, 8, pixel, 4, 4));
    assert(!LibrwDecodeDXT(LIBRW_DXT1, 1, 1, nullptr, 8, pixel, 4, 4));
    assert(!LibrwDecodeDXT(LIBRW_DXT1, 1, 1, block, 8, nullptr, 4, 4));
    printf("%u packed and RGBA8 DXT levels matched cropped reference rows\n", cases);
}

#include "vkmaterial.h"
#include "vkpass.h"
#include "RWMBR/SDK/rq/RQTexture.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

void *ConvertDXTToRaw8888(const void *, RQTextureFormat, unsigned, unsigned);

int main()
{
    VkImageBlit blit = {};
    const int32_t flipped[] = {0, 0, 800, 480, 0, 240, 400, 0};
    assert(rwvkClipBlit(flipped, {640, 480}, {400, 240}, &blit));
    assert(blit.srcOffsets[1].x == 640 && blit.dstOffsets[1].x == 320);
    assert(blit.dstOffsets[0].y == 240 && !blit.dstOffsets[1].y && blit.dstOffsets[1].z == 1);
    const int32_t reverse[] = {64, 0, 0, 16, -8, 0, 24, 16};
    assert(rwvkClipBlit(reverse, {64, 16}, {16, 16}, &blit));
    assert(blit.srcOffsets[0].x == 48 && blit.srcOffsets[1].x == 16);
    const int32_t outside[] = {-20, 1, -1, 5, 3, 2, 4, 9};
    assert(!rwvkClipBlit(outside, {32, 32}, {32, 32}, &blit));
    const int32_t huge[] = {INT32_MIN, 0, INT32_MAX, 1, INT32_MIN, 0, INT32_MAX, 1};
    assert(rwvkClipBlit(huge, {32, 1}, {16, 1}, &blit));
    assert(blit.srcOffsets[1].x == 16 && blit.dstOffsets[1].x == 16);
    assert(!rwvkClipBlit(huge, {UINT32_MAX, 1}, {16, 1}, &blit));
    std::mt19937 rng(877);
    unsigned blocks = 0;
    for (unsigned f = TF_DXT1; f <= TF_DXT5; ++f)
    {
        unsigned char src[128], dst[512];
        size_t bytes = f <= TF_DXT1A ? 64 : 128;
        for (unsigned trial = 0; trial < 2048; ++trial)
        {
            for (auto &v : src) v = trial > 1 ? static_cast<unsigned char>(rng()) : trial * 255;
            void *reference = ConvertDXTToRaw8888(src, RQTextureFormat(f), 16, 8);
            assert(reference);
            assert(!rwvkPixels(f, 16, 8, true, src, bytes - 1, dst, sizeof(dst)));
            assert(!rwvkPixels(f, 16, 8, true, src, bytes, dst, sizeof(dst) - 1));
            assert(rwvkPixels(f, 16, 8, true, src, bytes, dst, sizeof(dst)));
            assert(!memcmp(reference, dst, sizeof(dst)));
            free(reference);
            blocks += 8;
        }
    }
    std::vector<uint16_t> packed(65536);
    for (unsigned i = 0; i < 65536; ++i) packed[i] = uint16_t(i);
    std::vector<unsigned char> rgba(65536 * 4);
    const unsigned bits[][4] = {{5, 6, 5, 0}, {5, 5, 5, 1}, {4, 4, 4, 4}};
    for (unsigned f = TF_RGB_565; f <= TF_RGBA_4444; ++f)
    {
        assert(rwvkPixels(f, 256, 256, true, packed.data(), 131072, rgba.data(), rgba.size()));
        for (unsigned i = 0; i < 65536; ++i)
        {
            unsigned shift = 16;
            for (unsigned j = 0; j < 4; ++j)
            {
                auto n = bits[f - TF_RGB_565][j];
                shift -= n;
                auto mask = (1u << n) - 1;
                auto expected = n ? (255 * ((i >> shift) & mask) + mask / 2) / mask : 255;
                assert(rgba[4 * i + j] == expected);
            }
        }
    }
    printf("%u compressed blocks and 196608 packed colors matched\n", blocks);
}

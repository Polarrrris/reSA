// BC blocks converted to ASTC 4x4, decoded by astcenc, against what the hardware makes of the BC ones.
#include "vkmaterial.h"
#include "ext/astcenc/astcenc.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

namespace {
void rgb(unsigned c, int *out)
{
    out[0] = int((c >> 11) << 3 | c >> 13);
    out[1] = int(((c >> 5) & 63) << 2 | ((c >> 9) & 3));
    out[2] = int((c & 31) << 3 | (c & 31) >> 2);
    out[3] = 255;
}

void decode(unsigned format, const uint8_t *src, int out[16][4])
{
    const bool bc1 = format < 9;
    const uint8_t *s = src + (bc1 ? 0 : 8);
    const unsigned a = s[0] | s[1] << 8, b = s[2] | s[3] << 8;
    const bool three = bc1 && a <= b;
    int color[4][4];
    rgb(a, color[0]);
    rgb(b, color[1]);
    for (int i = 0; i < 3; ++i) {
        const int x = color[0][i], y = color[1][i];
        color[2][i] = three ? (x + y) / 2 : (2 * x + y) / 3;
        color[3][i] = three ? 0 : (x + 2 * y) / 3;
    }
    color[2][3] = 255;
    color[3][3] = three && format == 8 ? 0 : 255;
    int alpha[8] = {src[0], src[1], 0, 0, 0, 0, 0, 255};
    uint64_t bits = 0;
    const int d = alpha[0] > alpha[1] ? 7 : 5;
    for (int i = 1; i < d; ++i) alpha[i + 1] = ((d - i) * alpha[0] + i * alpha[1]) / d;
    for (int i = 0; i < 6; ++i) bits |= uint64_t(src[2 + i]) << (8 * i);
    for (int i = 0; i < 16; ++i) {
        memcpy(out[i], color[(s[4 + i / 4] >> (2 * (i % 4))) & 3], sizeof(out[i]));
        if (format == 9) out[i][3] = ((src[i / 2] >> (4 * (i % 2))) & 15) * 17;
        if (format == 10) out[i][3] = alpha[(bits >> (3 * i)) & 7];
    }
}
}

int main()
{
    astcenc_config config;
    astcenc_context *context = nullptr;
    assert(!astcenc_config_init(ASTCENC_PRF_LDR, 4, 4, 1, ASTCENC_PRE_FAST, ASTCENC_FLG_DECOMPRESS_ONLY, &config));
    assert(!astcenc_context_alloc(&config, 1, &context, nullptr));
    const astcenc_swizzle plain = {ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    std::mt19937 rng(877);
    const unsigned blocks = 8192;
    // As random blocks come, with one alpha, with one color, and with ordered endpoints (four colors).
    for (unsigned format = 7; format <= 10; ++format)
        for (int kind = 0; kind < 4; ++kind) {
            const unsigned size = format < 9 ? 8 : 16;
            std::vector<uint8_t> src(blocks * size), astc(blocks * 16), pixels(blocks * 64);
            for (uint8_t &v : src) v = uint8_t(rng());
            for (unsigned i = 0; i < blocks; ++i) {
                uint8_t *p = &src[i * size], *color = p + size - 8;
                if (kind == 1 && format == 9) memset(p, 0x11 * (i & 15), 8);
                if (kind == 1 && format == 10) p[1] = p[0], memset(p + 2, 0, 6);
                if (kind == 2) memset(color + 4, 0x55 * (i & (format == 7 ? 1 : 3)), 4);
                if (kind == 3 && (color[0] | color[1] << 8) <= (color[2] | color[3] << 8))
                    std::swap(color[0], color[2]), std::swap(color[1], color[3]);
            }
            assert(!rwvkAstc(format, blocks * 4, 4, src.data(), src.size() - 1, astc.data(), astc.size()));
            assert(!rwvkAstc(format, blocks * 4, 4, src.data(), src.size(), astc.data(), astc.size() - 1));
            assert(rwvkAstc(format, blocks * 4, 4, src.data(), src.size(), astc.data(), astc.size()));
            void *slice = pixels.data();
            astcenc_image image = {blocks * 4, 4, 1, ASTCENC_TYPE_U8, &slice};
            assert(!astcenc_decompress_image(context, astc.data(), astc.size(), &image, &plain, 0));
            astcenc_decompress_reset(context);
            int most[2] = {};
            for (unsigned i = 0; i < blocks; ++i) {
                const uint8_t *p = &src[i * size];
                int want[16][4];
                decode(format, p, want);
                // Black among other colors is only approximated, and clear texels have no color.
                const bool black = format == 7 && (p[0] | p[1] << 8) <= (p[2] | p[3] << 8);
                for (int t = 0; t < 16; ++t) {
                    const uint8_t *got = &pixels[(size_t(t / 4) * blocks * 4 + i * 4 + t % 4) * 4];
                    for (int c = 0; c < 3 && !black && want[t][3]; ++c) most[0] = std::max(most[0], abs(got[c] - want[t][c]));
                    most[1] = std::max(most[1], abs(got[3] - want[t][3]));
                }
            }
            printf("format %u, kind %d: color within %d, alpha within %d\n", format, kind, most[0], most[1]);
            assert(most[0] <= (format < 9 || kind == 1 ? 2 : 5));
            assert(most[1] <= (format < 9 || kind == 1 ? 0 : kind == 2 ? 13 : 45));
        }
    astcenc_context_free(context);
}

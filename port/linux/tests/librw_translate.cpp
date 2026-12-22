#include <cstdio>
#include <cstring>
#include <set>
#ifdef RWVK_VALIDATE_SPIRV
#include <spirv-tools/libspirv.hpp>
#endif
#include "RWMBR/SDK/rq/RenderQueue.h"
#include "RWMBR/SDK/rq/RQShader.h"
#include "RWMBR/SDK/rq/vulkan/RQVKGLSL.h"
#include "translate.h"

bool RQCaps[RQC_MAXCAP];
int RQMaxBones = 128;
extern const char *contrastVShader, *contrastPShader, *gradingPShader, *blurPShader, *shadowResolvePShader;

static std::set<std::pair<bool, std::string>> compiled;
static bool compile(const std::string &source, bool vertex)
{
    if (!compiled.emplace(vertex, source).second) return true;
    auto check = [](void *, const uint32_t *code, size_t words) -> bool {
#ifdef RWVK_VALIDATE_SPIRV
        static spvtools::SpirvTools validator(SPV_ENV_VULKAN_1_3);
        return validator.Validate(code, words);
#else
        return words >= 5 && code[0] == 0x07230203u;
#endif
    };
    return rwvkCompile(source.c_str(), vertex, check, nullptr);
}

// Probe every emitted name in both ID spaces, in reverse order. The native
// translator supplies independent offsets, including cross-stage duplicates.
static bool bindings(const char *p, const char *v, const VKGLSL &native)
{
    std::vector<const char *> names = {"MissingSlot"};
    for (auto it = native.uniforms.rbegin(); it != native.uniforms.rend(); ++it)
        names.push_back(it->name.c_str());
    const auto n = uint32_t(names.size());
    std::vector<int> vo(n, -2), vs(n, -2), mo(n, -2), ms(n, -2);
    RwvkBindings out = {{names.data(), vo.data(), vs.data(), n}, {names.data(), mo.data(), ms.data(), n}, 42, 42, 42};
    VKGLSL result;
    if (!LibrwTranslate(p, v, result, &out) || !result.uniforms.empty() || result.vertex != native.vertex ||
        result.pixel != native.pixel || result.attributeMask != native.attributeMask ||
        result.samplerMask != native.samplerMask || out.paddedBytes != ((native.blockSize + 15u) & ~15u) ||
        vo[0] != -1 || mo[0] != -1 || vs[0] || ms[0]) return false;
    int bones = -1;
    unsigned capacity = 0;
    for (unsigned i = 1; i < n; ++i) {
        const auto &f = native.uniforms[n - 1 - i];
        if (f.arraySize && f.type == "vec4" && f.name == "Bones") {
            bones = int(f.offset);
            capacity = f.arraySize;
        }
        int vector = 0, matrix = 0;
        if (!f.arraySize) {
            const char *types[] = {"float", "vec2", "vec3", "vec4"};
            for (int j = 0; j < 4; ++j) if (f.type == types[j]) vector = j + 1;
            if (f.type == "mat3") matrix = 9;
            if (f.type == "mat4") matrix = 16;
        }
        if (vs[i] != vector || ms[i] != matrix || vo[i] != (vector ? int(f.offset) : -1) ||
            mo[i] != (matrix ? int(f.offset) : -1)) return false;
    }
    return out.bonesOffset == bones && out.bonesCapacity == capacity;
}

static bool invalidBindings()
{
    const char *name = "Test";
    int offset = 87, size = 5;
    RwvkBindings out = {{&name, &offset, &size, 1}, {}, 9, 12, 96};
    VKGLSL result;
    const char *empty = "void main(){}";
    if (LibrwTranslate(empty, "uniform vec4 Test[134217728]; void main(){}", result, &out)) return false;
    name = nullptr;
    if (LibrwTranslate(empty, empty, result, &out)) return false;
    if (offset != 87 || size != 5 || out.bonesOffset != 9 || out.bonesCapacity != 12 || out.paddedBytes != 96)
        return false;
    name = "Test";
    return LibrwTranslate(empty, empty, result, &out) && offset == -1 && !size && !out.paddedBytes &&
           out.bonesOffset == -1 && !out.bonesCapacity;
}

static bool compare(const char *p, const char *v)
{
    VKGLSL a, b;
    vk::TranslateGLSL(p, v, a);
    if (!LibrwTranslate(p, v, b) || a.vertex != b.vertex || a.pixel != b.pixel || a.blockSize != b.blockSize ||
        a.samplerMask != b.samplerMask || a.attributeMask != b.attributeMask || a.uniforms.size() != b.uniforms.size())
        return false;
    for (size_t i = 0; i < a.uniforms.size(); ++i)
    {
        const auto &x = a.uniforms[i], &y = b.uniforms[i];
        if (x.name != y.name || x.type != y.type || x.offset != y.offset || x.arraySize != y.arraySize)
            return false;
    }
    return bindings(p, v, a) && compile(b.vertex, true) && compile(b.pixel, false);
}

int main()
{
    if (!invalidBindings()) return 6;
    unsigned flags, count = 0;
    while (scanf("%x", &flags) == 1)
    {
        const char *p, *v;
        RQShader::BuildSource(flags, &p, &v);
        if (!compare(p, v))
        {
            fprintf(stderr, "Translation mismatch at flags %08x\n", flags);
            return 1;
        }
        ++count;
    }
    const char *effects[] = {contrastPShader, gradingPShader, blurPShader, shadowResolvePShader};
    for (auto effect : effects)
        if (!compare(effect, contrastVShader)) return 2;
    if (!compile(vk::presentVertex, true) || !compile(vk::presentPixel, false) ||
        !compile(vk::presentFxaaPixel, false) || !compile(vk::presentSmoothPixel, false) ||
        !compile(vk::presentSmoothFxaaPixel, false)) return 5;
#ifdef RWVK_VALIDATE_SPIRV
    printf("%zu distinct stages validated with SPIRV-Tools for Vulkan 1.3\n", compiled.size());
#else
    printf("%zu distinct stages compiled; SPIRV-Tools unavailable\n", compiled.size());
#endif
    VKGLSL out;
    if (LibrwTranslate("void main(){}", "uniform mat4 x[4294967295]; void main(){}", out)) return 3;
    printf("%u flag combinations and 4 effects matched, including uniform slots, bone ranges and both stages\n", count);
    return count ? 0 : 4;
}

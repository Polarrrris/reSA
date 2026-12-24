// The mesh shaders against the emulator's generated ones: the same random draw side by side in one target.
// Run explicitly on a sandboxed Vulkan 1.3 device; not a host-only CTest.
#include "RWMBR/SDK/rq/RenderQueue.h"
#include "RWMBR/SDK/rq/RQShader.h"
#include "RWMBR/SDK/rq/vulkan/RQVKGLSL.h"
#include "RWMBR/SDK/gl2toes2/ImplShaderDefaults.h"
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include "vkpass.h"
#include "vkmaterial.h"
#include "vkmesh.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

bool RQCaps[RQC_MAXCAP];
int RQMaxBones = 128;

static void ok(VkResult r) { if (r != VK_SUCCESS) { fprintf(stderr, "Vulkan error %d\n", r); abort(); } }
static uint32_t seed = 1;
static float rnd(float lo = 0, float hi = 1)
{
    seed = seed * 1664525 + 1013904223;
    return lo + (hi - lo) * (seed >> 8) / 16777216.f;
}

static VkShaderModule compile(VkDevice device, const std::string &source, bool vertex)
{
    static const bool ready = glslang::InitializeProcess();
    const auto stage = vertex ? EShLangVertex : EShLangFragment;
    const char *text = source.c_str();
    glslang::TShader shader(stage);
    shader.setStrings(&text, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, stage, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_3);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_6);
    const auto rules = EShMessages(EShMsgSpvRules | EShMsgVulkanRules);
    glslang::TProgram program;
    const bool parsed = ready && shader.parse(GetDefaultResources(), 450, false, rules);
    program.addShader(&shader);
    if (!parsed || !program.link(rules)) { fprintf(stderr, "%s\n", shader.getInfoLog()); abort(); }
    std::vector<unsigned> words;
    glslang::GlslangToSpv(*program.getIntermediate(stage), words);
    VkShaderModule module;
    ok(rwvkModule(device, words.data(), words.size() * 4, &module));
    return module;
}

// The emulator's bits (RQShader.h) as the mesh shader's.
static uint32_t meshFlags(unsigned old)
{
    static const struct { unsigned from, to; } bits[] = {
        {0x1, RWVK_MESH_ALPHA_TEST}, {0x2, RWVK_MESH_LIT}, {0x20, RWVK_MESH_TEXTURED}, {0x400, RWVK_MESH_FOG},
        {0x80, RWVK_MESH_SKIN3}, {0x100, RWVK_MESH_SKIN4}, {0x2000000, RWVK_MESH_TEXTURE_MATRIX},
        {0x8000000, RWVK_MESH_ENV_NORMAL}, {0x10000000, RWVK_MESH_ENV_TEXCOORD}, {0x20000000, RWVK_MESH_SPECULAR},
        {0x40000000, RWVK_MESH_MATERIAL_COLOR}};
    uint32_t f = 0;
    for (const auto &b : bits) if (old & b.from) f |= b.to;
    if (old & 2) {
        f |= (old >> 13 & 7) << RWVK_MESH_LIGHT_SHIFT;
        if (old & 8) f |= old & 0x80000000u ? RWVK_MESH_COLOR_AMBIENT : RWVK_MESH_COLOR_EMISSIVE;
        if (old & 8 && !(old & 0x200000)) f |= RWVK_MESH_VERTEX_COLOR;
    } else if (!(old & 0x200000)) f |= RWVK_MESH_VERTEX_COLOR;
    return f;
}

struct Vertex { float pos[3], uv[2], normal[3], color[4], weights[4], bonesF[4]; uint32_t bones[4]; float uv1[2]; };
struct Block { RwvkMeshBlock b; float bones[RWVK_MESH_BONE_ROWS][4]; };

static void rotation(float *m, float move)
{
    float q[4], n = 0;
    for (float &v : q) { v = rnd(-1, 1); n += v * v; }
    for (float &v : q) v /= sqrtf(n);
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float r[16] = {1-2*(y*y+z*z), 2*(x*y+z*w), 2*(x*z-y*w), 0, 2*(x*y-z*w), 1-2*(x*x+z*z), 2*(y*z+x*w), 0,
                         2*(x*z+y*w), 2*(y*z-x*w), 1-2*(x*x+y*y), 0, rnd(-move, move), rnd(-move, move), rnd(-move, move), 1};
    memcpy(m, r, sizeof(r));
}

static void randomize(Block &k, uint32_t flags)
{
    memset(&k, 0, sizeof(k));
    auto fill = [](float *v, int n, float lo, float hi) { for (int i = 0; i < n; ++i) v[i] = rnd(lo, hi); };
    RwvkMeshBlock &b = k.b;
    b.projection[0] = 1.2f; b.projection[5] = 1.6f; b.projection[8] = .05f; b.projection[9] = -.03f;
    b.projection[10] = -1.02f; b.projection[11] = -1; b.projection[14] = -.4f;
    rotation(b.world, .3f);
    rotation(b.view, .3f);
    b.view[14] -= 3;
    fill(b.ambientLight, 3, 0, 1); b.alphaRef = rnd(0, .4f);
    fill(b.emissive, 4, 0, .3f); fill(b.ambient, 4, 0, .5f); fill(b.diffuse, 4, 0, 1);
    b.emissive[3] = 0; // The light's limit stays at 1, as in the generated shaders; only the PS2 look raises it.
    for (int i = 0; i < 7; ++i) { fill(b.lightDirection[i], 3, -1, 1); fill(b.lightColor[i], 3, 0, .6f); }
    b.fogStart = 1.5f; b.fogScale = rnd(.1f, .6f);
    fill(b.fogColor, 3, 0, 1); fill(b.materialColor, 4, .2f, 1); fill(b.globalColor, 4, 0, 1);
    fill(b.textureU, 3, -1, 1); fill(b.textureV, 3, -1, 1);
    fill(b.env.u, 4, -1, 1); fill(b.env.v, 4, -1, 1);
    b.env.w[3] = rnd(.5f, 2);
    fill(b.env.combine, 3, 0, 1); b.env.combine[3] = floorf(rnd(0, 8.99f));
    fill(b.specularDirection, 3, -1, 1); b.specularAmbient = rnd(0, .5f);
    fill(b.specularColor, 3, 0, 1); b.specularDiffuse = rnd(); b.specularPower = rnd(1, 30);
    if (flags & RWVK_MESH_SKIN)
        for (unsigned bone = 0; bone < RWVK_MESH_BONES; ++bone) {
            float m[16];
            rotation(m, .2f);
            for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) k.bones[bone * 3 + r][c] = m[c * 4 + r];
        }
}

// The emulator's uniforms by name.
static std::vector<unsigned char> oldBlock(const VKGLSL &g, const Block &k)
{
    std::vector<unsigned char> out((g.blockSize + 15) & ~15u);
    const RwvkMeshBlock &b = k.b;
    const float spec[3] = {b.specularAmbient, b.specularDiffuse, b.specularPower};
    const float fog[3] = {b.fogStart, b.fogStart + 1 / b.fogScale, b.fogScale}, eye[3] = {};
    std::map<std::string, const void *> from = {
        {"ProjMatrix", b.projection}, {"ViewMatrix", b.view}, {"ObjMatrix", b.world}, {"AmbientLightColor", b.ambientLight},
        {"MaterialEmissive", b.emissive}, {"MaterialAmbient", b.ambient}, {"MaterialDiffuse", b.diffuse},
        {"FogDistances", fog}, {"FogColor", b.fogColor}, {"PCMaterialColor", b.materialColor}, {"PCEnvU", b.env.u},
        {"PCEnvV", b.env.v}, {"PCEnvW", b.env.w}, {"PCEnvCombine", b.env.combine}, {"PCSpecDirection", b.specularDirection},
        {"PCSpecColor", b.specularColor}, {"PCSpecLight", spec}, {"AlphaTestRef", &b.alphaRef}, {"CameraPosition", eye},
        {"Bones", k.bones}};
    for (int i = 0; i < 7; ++i) {
        const std::string light = "DirLight" + (i ? std::to_string(i + 1) : "");
        from[light + "Direction"] = b.lightDirection[i];
        from[light + "DiffuseColor"] = b.lightColor[i];
    }
    float texture[12] = {}; // A mat3's columns are padded.
    for (int i = 0; i < 3; ++i) { texture[i * 4] = b.textureU[i]; texture[i * 4 + 1] = b.textureV[i]; }
    from["NormalMatrix"] = texture;
    const std::map<std::string, size_t> sizes = {{"float", 4}, {"vec2", 8}, {"vec3", 12}, {"vec4", 16}, {"mat3", 48}, {"mat4", 64}};
    for (const auto &u : g.uniforms) {
        const auto at = from.find(u.name);
        if (at == from.end() || !sizes.count(u.type)) {
            fprintf(stderr, "Unknown uniform %s %s\n", u.type.c_str(), u.name.c_str());
            abort();
        }
        memcpy(&out[u.offset], at->second, sizes.at(u.type) * (u.arraySize ? u.arraySize : 1));
    }
    return out;
}

int main()
{
    VkApplicationInfo app = {};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ii = {};
    ii.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ii.pApplicationInfo = &app;
    VkInstance instance;
    ok(vkCreateInstance(&ii, nullptr, &instance));
    uint32_t n = 1;
    VkPhysicalDevice physical;
    vkEnumeratePhysicalDevices(instance, &n, &physical);
    assert(n);
    float priority = 1;
    VkDeviceQueueCreateInfo qi = {};
    qi.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qi.queueCount = 1; // Family 0 draws on every desktop driver.
    qi.pQueuePriorities = &priority;
    VkPhysicalDeviceVulkan13Features features = {};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    features.dynamicRendering = VK_TRUE;
    features.shaderDemoteToHelperInvocation = VK_TRUE; // SPIR-V 1.6's discard. The game's device has it on.
    VkDeviceCreateInfo di = {};
    di.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.pNext = &features;
    const char *extension = VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME;
    di.enabledExtensionCount = 1;
    di.ppEnabledExtensionNames = &extension;
    VkDevice device;
    ok(vkCreateDevice(physical, &di, nullptr, &device));
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);
    RwvkGpu *g = nullptr;
    RwvkSlot slots[2] = {};
    ok(rwvkGpuOpen(instance, physical, device, queue, 0, 2, slots, &g));
    VkDescriptorSetLayout set;
    VkPipelineLayout layout;
    ok(rwvkGpuLayout(g, &set, &layout));
    RwvkWorld *world = rwvkWorldOpen(physical, device);
    ok(rwvkGpuBegin(g, 0));
    VkCommandBuffer cmd = slots[0].draw;
    const auto push = PFN_vkCmdPushDescriptorSetKHR(vkGetDeviceProcAddr(device, "vkCmdPushDescriptorSetKHR"));

    enum { SIZE = 24 };
    VkImageCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.extent = {SIZE * 2, SIZE, 1};
    info.format = VK_FORMAT_R8G8B8A8_UNORM;
    info.mipLevels = info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                 VK_IMAGE_USAGE_SAMPLED_BIT;
    RwvkImage target = {}, textures[2] = {};
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &target));
    rwvkInitTarget(cmd, target.image, false);
    info.extent = {4, 4, 1};
    VkDescriptorImageInfo samplers[2] = {};
    VkSamplerCreateInfo si = {};
    si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    VkSampler sampler;
    ok(vkCreateSampler(device, &si, nullptr, &sampler));
    ok(rwvkGpuUploadBegin(g));
    for (int t = 0; t < 2; ++t) {
        ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &textures[t]));
        uint8_t texels[64];
        for (int i = 0; i < 64; ++i) texels[i] = uint8_t(rnd(i % 4 == 3 ? 120 : 0, 256));
        RwvkSlice slice = {};
        VkBufferImageCopy copy = {};
        ok(rwvkStageMip(g, 0, {4, 4}, 0, false, texels, sizeof(texels), &slice, &copy));
        VkImageLayout state = VK_IMAGE_LAYOUT_UNDEFINED;
        bool rendering = false;
        ok(rwvkGpuWriteMip(g, textures[t].image, slice.buffer, &copy, false, &state, &rendering));
        samplers[t] = {sampler, textures[t].sampled, state};
    }

    const struct { uint32_t location; VkFormat oldFormat, newFormat; uint32_t offset; } inputs[] = {
        {0, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, pos)},
        {1, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv)},
        {2, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
        {3, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)},
        {4, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, weights)},
        {5, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32B32A32_UINT, offsetof(Vertex, bones)},
        {7, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv1)}};
    VkPipelineRasterizationStateCreateInfo raster = {};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.lineWidth = 1;
    VkPipelineDepthStencilStateCreateInfo depth = {};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    VkPipelineColorBlendAttachmentState blend = {};
    blend.colorWriteMask = 15;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;
    VkPipelineRenderingCreateInfo rendering = {};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &info.format;

    std::vector<unsigned> variants(kDefaultShaderFlags, kDefaultShaderFlags + sizeof(kDefaultShaderFlags) / 4);
    // Every light count, both skins and all of stage 1's sources, beyond what a play-through met.
    for (unsigned lights = 0; lights < 8; ++lights)
        for (unsigned stage : {0u, 0x8000000u, 0x10000000u, 0x20000000u, 0x30000000u})
            for (unsigned skin : {0u, 0x80u, 0x100u}) variants.push_back(0x200432 | lights << 13 | stage | skin);
    unsigned failed = 0, tests = 0;
    unsigned long long covered = 0, edges = 0;
    std::vector<VkPipeline> used;
    for (size_t v = 0; v < variants.size(); ++v) {
        const unsigned old = variants[v];
        const uint32_t flags = meshFlags(old);
        const char *ps, *vs;
        RQShader::BuildSource(old, &ps, &vs);
        VKGLSL glsl;
        vk::TranslateGLSL(ps, vs, glsl);
        RwvkProgram programs[2] = {};
        programs[0].vertex = compile(device, glsl.vertex, true);
        programs[0].fragment = compile(device, glsl.pixel, false);
        assert(rwvkWorldMesh(world, flags, &programs[1]));
        const uint32_t masks[2] = {glsl.attributeMask, flags & RWVK_MESH_SKIN ? RWVK_MESH_SKIN_INPUTS : RWVK_MESH_INPUTS};
        VkPipeline pipelines[2];
        for (int side = 0; side < 2; ++side) {
            const VkVertexInputBindingDescription binding = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
            VkVertexInputAttributeDescription attributes[7];
            uint32_t count = 0;
            for (const auto &in : inputs)
                if (masks[side] >> in.location & 1)
                    attributes[count++] = {in.location, 0, side ? in.newFormat : in.oldFormat,
                                           in.location == 5 && !side ? uint32_t(offsetof(Vertex, bonesF)) : in.offset};
            VkPipelineVertexInputStateCreateInfo input = {};
            input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            input.vertexBindingDescriptionCount = 1;
            input.pVertexBindingDescriptions = &binding;
            input.vertexAttributeDescriptionCount = count;
            input.pVertexAttributeDescriptions = attributes;
            const RwvkPipeline state = {layout, VK_NULL_HANDLE, &rendering, programs[side].vertex, programs[side].fragment,
                                        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_SAMPLE_COUNT_1_BIT, &input, &raster,
                                        &depth, &blend, &dynamic};
            ok(rwvkCreatePipeline(device, VK_NULL_HANDLE, &state, &pipelines[side]));
            used.push_back(pipelines[side]);
        }
        vkDestroyShaderModule(device, programs[0].vertex, nullptr);
        vkDestroyShaderModule(device, programs[0].fragment, nullptr);
        for (int round = 0; round < 3; ++round, ++tests) {
            Block block;
            randomize(block, flags);
            Vertex vertices[9] = {};
            for (Vertex &x : vertices) {
                for (float &f : x.pos) f = rnd(-1.6f, 1.6f);
                for (float &f : x.uv) f = rnd(-1, 1);
                for (float &f : x.uv1) f = rnd(-1, 1);
                for (float &f : x.normal) f = rnd(-1, 1);
                for (int i = 0; i < 4; ++i) {
                    x.color[i] = flags & RWVK_MESH_VERTEX_COLOR ? rnd() : block.b.globalColor[i];
                    x.weights[i] = rnd(0, flags & RWVK_MESH_SKIN3 ? .33f : .25f);
                    x.bonesF[i] = float(x.bones[i] = uint32_t(rnd(0, 127.9f)));
                }
            }
            RwvkSlice slice = {};
            ok(rwvkGpuSlice(g, sizeof(vertices), 16, &slice));
            memcpy(slice.mapped, vertices, sizeof(vertices));
            const auto oldData = oldBlock(glsl, block);
            RwvkUniformSlice uniforms[2] = {};
            ok(rwvkGpuUniform(g, oldData.data(), oldData.size(), true, &uniforms[0]));
            ok(rwvkGpuUniform(g, &block, flags & RWVK_MESH_SKIN ? size_t(RWVK_MESH_SKIN_BLOCK) : sizeof(block.b), true,
                              &uniforms[1]));
            rwvkTransition(cmd, target.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
            rwvkBeginTarget(cmd, {SIZE * 2, SIZE}, target.sampled, VK_NULL_HANDLE, false);
            const float clear[] = {0, 0, 0, 0};
            rwvkClearTarget(cmd, {SIZE * 2, SIZE}, nullptr, clear, 0, 0, 0);
            const VkDeviceSize offset = slice.offset;
            vkCmdBindVertexBuffers(cmd, 0, 1, &slice.buffer, &offset);
            for (int side = 0; side < 2; ++side) {
                const VkViewport view = {float(side * SIZE), 0, SIZE, SIZE, 0, 1};
                const VkRect2D area = {{side * SIZE, 0}, {SIZE, SIZE}};
                vkCmdSetViewport(cmd, 0, 1, &view);
                vkCmdSetScissor(cmd, 0, 1, &area);
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines[side]);
                VkWriteDescriptorSet w[3] = {};
                for (int i = 0; i < 3; ++i) {
                    w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                    w[i].dstBinding = i;
                    w[i].descriptorCount = 1;
                    w[i].descriptorType = i ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                    w[i].pImageInfo = i ? &samplers[i - 1] : nullptr;
                    w[i].pBufferInfo = i ? nullptr : &uniforms[side].descriptor;
                }
                push(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 3, w);
                vkCmdDraw(cmd, 9, 1, 0, 0);
            }
            vkCmdEndRendering(cmd);
            static uint8_t read[SIZE][SIZE * 2][4];
            ok(rwvkReadPixels(g, target.image, VK_IMAGE_LAYOUT_GENERAL, info.format, {SIZE * 2, SIZE},
                              {{0, 0}, {SIZE * 2, SIZE}}, read));
            unsigned bad = 0, worst = 0;
            for (int y = 0; y < SIZE; ++y)
                for (int x = 0; x < SIZE; ++x) {
                    unsigned error = 0;
                    for (int c = 0; c < 4; ++c) error = std::max(error, unsigned(abs(read[y][x][c] - read[y][x + SIZE][c])));
                    covered += memcmp(read[y][x], clear, 4) != 0;
                    // Different arithmetic may move an edge or an alpha test by a pixel.
                    if (error > 2) { ++bad; worst = std::max(worst, error); }
                }
            edges += bad;
            if (bad > 4) {
                fprintf(stderr, "variant %08x (%05x) round %d stage %g: %u pixels differ, by up to %u\n", old, flags, round,
                        block.b.env.combine[3], bad, worst);
                ++failed;
            }
        }
    }
    ok(rwvkGpuSubmit(g, VK_NULL_HANDLE, false));
    ok(vkDeviceWaitIdle(device));
    for (VkPipeline p : used) vkDestroyPipeline(device, p, nullptr);
    vkDestroySampler(device, sampler, nullptr);
    rwvkGpuReleaseImage(g, target.image);
    for (auto &t : textures) rwvkGpuReleaseImage(g, t.image);
    rwvkWorldClose(world, nullptr);
    rwvkGpuClose(g, nullptr);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);
    printf("%zu shader pairs, %u draws, %llu covered pixels, %llu edge differences, %u failures\n", variants.size(), tests,
           covered, edges, failed);
    return failed || covered < tests * 20ull;
}

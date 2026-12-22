// Run explicitly on a sandboxed Vulkan 1.3 device; not a host-only CTest.
#include "vkpass.h"
#include "vkmaterial.h"
#include "vkscreen.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>

static void ok(VkResult result) { assert(result == VK_SUCCESS); }

static void checkCompiler(VkPhysicalDevice physical, VkDevice device)
{
    const char *vs = "#version 450\nvoid main(){gl_Position=vec4(0,0,0,1);}";
    const char *fs = "#version 450\nlayout(location=0) out vec4 c;void main(){c=vec4(1);}";
    struct Files { std::vector<uint32_t> vertex, pixel; unsigned writes = 0; } files;
    RwvkShaderCache io = {};
    io.user = &files;
    io.load = [](void *ctx, uint64_t key, const uint32_t **words, size_t *bytes) {
        auto &f = *static_cast<Files *>(ctx);
        auto &src = key == (1 ^ 0x7277766b31332d31ULL) ? f.vertex : f.pixel;
        *words = src.data();
        *bytes = src.size() * sizeof(uint32_t);
        return !src.empty();
    };
    io.store = [](void *ctx, uint64_t key, const uint32_t *words, size_t bytes) {
        auto &f = *static_cast<Files *>(ctx);
        auto &dst = key == (1 ^ 0x7277766b31332d31ULL) ? f.vertex : f.pixel;
        dst.assign(words, words + bytes / sizeof(uint32_t));
        ++f.writes;
    };
    assert(!rwvkBuildStage(device, "", true, 1, &io));
    for (unsigned i = 0; i < 3; ++i) {
        auto *world = rwvkWorldOpen(physical, device);
        RwvkProgram a = {}, b = {};
        if (i == 2) files.pixel.resize(1); // A truncated cache entry must be rebuilt.
        assert(rwvkBuildProgram(world, vs, fs, 1, 2, &io, &a));
        assert(rwvkBuildProgram(world, vs, fs, 1, 2, &io, &b));
        assert(a.id && a.id == b.id && a.vertex == b.vertex && a.fragment == b.fragment);
        assert(io.hits == (i == 0 ? 0u : i == 1 ? 2u : 3u));
        assert(io.compiles == (i == 2 ? 3u : 2u) && files.writes == io.compiles);
        rwvkWorldClose(world, nullptr);
    }
}

static void checkTransfers(RwvkGpu *g, VkCommandBuffer cmd, VkImageCreateInfo info)
{
    RwvkImage snapshot = {}, texture = {};
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &snapshot));
    ok(rwvkGpuSetTarget(g, snapshot.image, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE));
    info.usage &= ~VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.mipLevels = 2;
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &texture));
    VkImageLayout state = VK_IMAGE_LAYOUT_UNDEFINED;
    bool rendering = false, resolve = false;
    auto write = [&](unsigned level, uint8_t value, bool used) {
        uint8_t bytes[64];
        memset(bytes, value, sizeof(bytes));
        RwvkSlice slice = {};
        VkBufferImageCopy copy = {};
        ok(rwvkStageMip(g, 0, {4, 4}, level, false, bytes, sizeof(bytes) >> (2 * level), &slice, &copy));
        ok(rwvkGpuWriteMip(g, texture.image, slice.buffer, &copy, used, &state, &rendering));
    };
    auto expect = [&](VkImage image, VkImageLayout layout, uint32_t expected) {
        uint32_t pixels[16] = {};
        ok(rwvkReadPixels(g, image, layout, info.format, {4, 4}, {{0, 0}, {4, 4}}, pixels));
        for (auto pixel : pixels) assert(pixel == expected);
    };
    write(0, 0x11, false);
    write(1, 0x22, false);
    write(0, 0x33, false);
    assert(state == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    expect(texture.image, state, 0x33333333u);
    // A split restarts the upload batch, even though the frame ring survives.
    write(0, 0x44, false);
    rwvkTransition(cmd, texture.image, VK_IMAGE_ASPECT_COLOR_BIT, state, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    rwvkTransition(cmd, snapshot.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy copy = {};
    copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.extent = {4, 4, 1};
    vkCmdCopyImage(cmd, texture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, snapshot.image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    rwvkTransition(cmd, texture.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, state);
    rwvkTransition(cmd, snapshot.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_GENERAL);
    ok(rwvkGpuBeginTarget(g, snapshot.image, false, &resolve));
    rendering = true;
    write(0, 0x66, true);
    assert(!rendering && state == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    expect(snapshot.image, VK_IMAGE_LAYOUT_GENERAL, 0x44444444u);
    expect(texture.image, state, 0x66666666u);
    rwvkGpuReleaseImage(g, snapshot.image);
    rwvkGpuReleaseImage(g, texture.image);
    puts("Mip overwrite, split batch and draw-ordered snapshot passed");
}

static void checkTargets(RwvkGpu *g, VkPhysicalDevice physical, VkCommandBuffer cmd, VkImageCreateInfo info)
{
    RwvkImage parent = {}, child = {}, depth = {};
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &parent));
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &child));
    auto d = info;
    d.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    d.format = VK_FORMAT_D24_UNORM_S8_UINT;
    VkImageFormatProperties caps;
    if (vkGetPhysicalDeviceImageFormatProperties(physical, d.format, d.imageType, d.tiling, d.usage, 0, &caps) != VK_SUCCESS)
        d.format = VK_FORMAT_D32_SFLOAT_S8_UINT;
    const auto aspects = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    ok(rwvkGpuImage(g, &d, aspects, nullptr, &depth));
    ok(rwvkGpuSetTarget(g, parent.image, depth.image, VK_NULL_HANDLE, VK_NULL_HANDLE));
    ok(rwvkGpuSetTarget(g, child.image, VK_NULL_HANDLE, parent.image, VK_NULL_HANDLE));
    assert(rwvkGpuSetTarget(g, child.image, depth.image, parent.image, VK_NULL_HANDLE) != VK_SUCCESS);
    assert(rwvkGpuHasDepth(g, child.image));
    // Simulate a color format replacement and retirement of both old views.
    RwvkImage replacement = {};
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &replacement));
    ok(rwvkGpuSetTarget(g, replacement.image, VK_NULL_HANDLE, child.image, VK_NULL_HANDLE));
    rwvkGpuReleaseImage(g, child.image);
    rwvkGpuReleaseImage(g, parent.image);
    child = replacement;
    assert(rwvkGpuHasDepth(g, child.image));
    rwvkInitTarget(cmd, depth.image, true);
    rwvkTransition(cmd, child.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    bool resolve = true;
    ok(rwvkGpuBeginTarget(g, child.image, false, &resolve));
    assert(!resolve);
    const float blue[] = {0, 0, 1, 1};
    rwvkClearTarget(cmd, {4, 4}, nullptr, blue, aspects, 0.5f, 7);
    vkCmdEndRendering(cmd);
    uint32_t bluePixel = 0;
    ok(rwvkReadPixels(g, child.image, VK_IMAGE_LAYOUT_GENERAL, info.format, {4, 4}, {{0, 0}, {1, 1}}, &bluePixel));
    assert(bluePixel == 0xffff0000u);
    rwvkGpuReleaseImage(g, depth.image);
    assert(!rwvkGpuHasDepth(g, child.image));
    assert(rwvkGpuBeginTarget(g, child.image, false, &resolve) != VK_SUCCESS);
    info.usage &= ~VK_IMAGE_USAGE_SAMPLED_BIT;
    if (vkGetPhysicalDeviceImageFormatProperties(physical, info.format, info.imageType, info.tiling, info.usage,
                                                  0, &caps) == VK_SUCCESS && (caps.sampleCounts & VK_SAMPLE_COUNT_4_BIT)) {
        RwvkImage ms = {};
        info.samples = VK_SAMPLE_COUNT_4_BIT;
        ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &ms));
        ok(rwvkGpuSetTarget(g, child.image, VK_NULL_HANDLE, VK_NULL_HANDLE, ms.image));
        rwvkTransition(cmd, ms.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        ok(rwvkGpuBeginTarget(g, child.image, false, &resolve));
        assert(resolve);
        const float green[] = {0, 1, 0, 1};
        rwvkClearTarget(cmd, {4, 4}, nullptr, green, 0, 0, 0);
        vkCmdEndRendering(cmd);
        rwvkResolve(cmd, ms.image, child.image, {4, 4});
        uint32_t pixel = 0;
        ok(rwvkReadPixels(g, child.image, VK_IMAGE_LAYOUT_GENERAL, info.format, {4, 4}, {{0, 0}, {1, 1}}, &pixel));
        assert(pixel == 0xff00ff00u);
        rwvkGpuReleaseImage(g, ms.image);
        puts("4x MSAA target selection and resolve passed");
    }
    rwvkGpuReleaseImage(g, child.image);
    puts("Shared depth and retired attachment rejection passed");
}

static void checkPacing()
{
    RwvkPacing p = {22, 21, 16683333, 0, 1, 30, true, true};
    auto plan = rwvkPlanPresent(&p);
    assert(plan.slots == 2 && plan.target == 33366666 && plan.waitId == p.id);
    p.limit = 25;
    plan = rwvkPlanPresent(&p);
    assert(!plan.slots && !plan.target && plan.waitId == p.previous);
    p.previous = 0;
    assert(rwvkPlanPresent(&p).waitId == p.id);
    p.limit = 60;
    p.refresh = 8333333;
    assert(rwvkPlanPresent(&p).slots == 2);
    p.refresh = UINT64_MAX;
    assert(!rwvkPlanPresent(&p).slots);
    p.wait = false;
    assert(!rwvkPlanPresent(&p).waitId);
    assert(rwvkGpuPresentPaced(nullptr, 0, &p, &plan) == VK_ERROR_INITIALIZATION_FAILED);
}

// Every screen program, through the same submitter as the game, on a 4x4 target.
static struct {
    VkCommandBuffer cmd;
    VkPipeline pipeline;
    VkPipelineLayout layout;
    VkDescriptorBufferInfo uniform;
    VkDescriptorImageInfo texture;
    PFN_vkCmdPushDescriptorSetKHR push;
    bool textured;
} screen;

static VkCommandBuffer prepareScreen(VkPrimitiveTopology topology, const RwvkIm2DLayout *layout)
{
    assert(topology == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN && layout->stride == RWVK_SCREEN_VERTEX);
    vkCmdBindPipeline(screen.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, screen.pipeline);
    VkWriteDescriptorSet w[2] = {};
    w[0].sType = w[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w[0].descriptorCount = w[1].descriptorCount = 1;
    w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    w[0].pBufferInfo = &screen.uniform;
    w[1].dstBinding = 1;
    w[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w[1].pImageInfo = &screen.texture;
    screen.push(screen.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, screen.layout, 0, screen.textured ? 2 : 1, w);
    return screen.cmd;
}

static void checkScreen(RwvkGpu *g, RwvkWorld *world, VkDevice device, VkCommandBuffer cmd, VkPipelineLayout layout,
                        const VkImageCreateInfo &info)
{
    RwvkProgram program = {}, again = {};
    assert(!rwvkWorldScreen(world, RWVK_SCREEN_VARIANTS, &program) && !rwvkWorldScreen(nullptr, 0, &program));
    RwvkImage target = {}, texture = {};
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &target));
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &texture));
    rwvkInitTarget(cmd, target.image, false);
    rwvkInitTarget(cmd, texture.image, false);
    auto clear = [&](const RwvkImage &image, const float *color) {
        rwvkTransition(cmd, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
        rwvkBeginTarget(cmd, {4, 4}, image.sampled, VK_NULL_HANDLE, false);
        rwvkClearTarget(cmd, {4, 4}, nullptr, color, 0, 0, 0);
        vkCmdEndRendering(cmd);
        rwvkTransition(cmd, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    };
    const float texel[] = {1, 0, 1, 0.6f};
    clear(texture, texel);
    VkSamplerCreateInfo si = {};
    si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    VkSampler sampler;
    ok(vkCreateSampler(device, &si, nullptr, &sampler));
    screen.cmd = cmd;
    screen.layout = layout;
    screen.texture = {sampler, texture.sampled, VK_IMAGE_LAYOUT_GENERAL};
    screen.push = PFN_vkCmdPushDescriptorSetKHR(vkGetDeviceProcAddr(device, "vkCmdPushDescriptorSetKHR"));
    assert(screen.push);

    VkVertexInputBindingDescription bindings[3] = {{0, 28, VK_VERTEX_INPUT_RATE_VERTEX},
                                                   {3, 28, VK_VERTEX_INPUT_RATE_VERTEX},
                                                   {1, 28, VK_VERTEX_INPUT_RATE_VERTEX}};
    VkVertexInputAttributeDescription attributes[3] = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
                                                       {3, 3, VK_FORMAT_R8G8B8A8_UNORM, 0},
                                                       {1, 1, VK_FORMAT_R32G32_SFLOAT, 0}};
    VkPipelineRasterizationStateCreateInfo raster = {};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.lineWidth = 1;
    VkPipelineDepthStencilStateCreateInfo depth = {};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    VkPipelineColorBlendAttachmentState color = {};
    color.colorWriteMask = 15;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;
    VkPipelineRenderingCreateInfo rendering = {};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &info.format;

    // PC vertices: the top left 3x2 pixels, one half pixel up and left as D3D9 puts them. ARGB 0x80402010.
    struct Vertex { float x, y, z, rhw; uint32_t argb; float u, v; } v[4] = {};
    for (unsigned i = 0; i < 4; ++i) {
        v[i].x = i > 1 ? 2.5f : -.5f;
        v[i].y = i == 1 || i == 2 ? 1.5f : -.5f;
        v[i].z = i & 1 ? -3.f : 7.f; // Outside the clip range, and still drawn.
        v[i].argb = 0x80402010;
    }
    const uint16_t order[] = {0, 1, 2, 3};
    VkPipeline pipelines[RWVK_SCREEN_VARIANTS] = {};
    struct { unsigned flags; float ref, fog; uint8_t rgba[4]; bool drawn; } const cases[] = {
        {0, 1.f, 0, {0x40, 0x20, 0x10, 0x80}, true}, // No test, so the threshold is ignored.
        {1, 1.f, 0, {0x40, 0, 0x10, 77}, true},
        {2, .4f, 0, {0x40, 0x20, 0x10, 0x80}, true},
        {2, .6f, 0, {}, false},
        {3, .2f, 0, {0x40, 0, 0x10, 77}, true},
        {3, .4f, 0, {}, false}, // Only the product with the texture fails.
        {0, 1.f, 1, {0, 0xff, 0, 0x80}, true}, // Fog leaves alpha alone.
        {1, 1.f, .25f, {0x30, 0x40, 0x0c, 77}, true}};
    unsigned n = 0;
    for (const auto &c : cases) {
        ok(rwvkWorldScreen(world, c.flags, &program) ? VK_SUCCESS : VK_ERROR_UNKNOWN);
        assert(rwvkWorldScreen(world, c.flags, &again) && again.id == program.id && again.vertex == program.vertex);
        if (!pipelines[c.flags]) {
            VkPipelineVertexInputStateCreateInfo input = {};
            input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
            input.vertexBindingDescriptionCount = input.vertexAttributeDescriptionCount = c.flags & 1 ? 3 : 2;
            input.pVertexBindingDescriptions = bindings;
            input.pVertexAttributeDescriptions = attributes;
            const RwvkPipeline state = {layout, VK_NULL_HANDLE, &rendering, program.vertex, program.fragment,
                                        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN, VK_SAMPLE_COUNT_1_BIT, &input, &raster,
                                        &depth, &color, &dynamic};
            ok(rwvkCreatePipeline(device, VK_NULL_HANDLE, &state, &pipelines[c.flags]));
        }
        const float white[] = {1, 1, 1, 1};
        clear(target, white);
        const float bias = .5f - 1.f / 128;
        const RwvkScreenBlock block = {{.5f, -.5f, 1.f - 1.f / 1048576, 0},
                                       {.5f * (bias - 2), -.5f * (bias - 2), 1.f / 2097152, 0},
                                       {0, 1, 0, c.fog}, c.ref, {}};
        RwvkUniformSlice cache = {};
        ok(rwvkGpuUniform(g, &block, sizeof(block), true, &cache));
        screen.uniform = cache.descriptor;
        screen.pipeline = pipelines[c.flags];
        screen.textured = c.flags & 1;
        RwvkSlice slice = {};
        const bool indexed = n++ & 1;
        const VkDeviceSize bytes = sizeof(v) + (indexed ? sizeof(order) : 0);
        ok(rwvkGpuSlice(g, bytes, 16, &slice));
        rwvkBeginTarget(cmd, {4, 4}, target.sampled, VK_NULL_HANDLE, false);
        const VkViewport view = {0, 0, 4, 4, 0, 1};
        const VkRect2D area = {{0, 0}, {4, 4}};
        vkCmdSetViewport(cmd, 0, 1, &view);
        vkCmdSetScissor(cmd, 0, 1, &area);
        const RwvkIm2DBatch batch = {5, v, sizeof(v), indexed ? order : nullptr, indexed ? 4u : 0u,
                                     indexed ? uint32_t(sizeof(order)) : 0u, slice.buffer, slice.offset, bytes,
                                     slice.mapped, prepareScreen};
        assert(rwvkSubmitIm2D(&batch));
        vkCmdEndRendering(cmd);
        uint8_t read[16][4] = {};
        ok(rwvkReadPixels(g, target.image, VK_IMAGE_LAYOUT_GENERAL, info.format, {4, 4}, {{0, 0}, {4, 4}}, read));
        for (unsigned i = 0; i < 16; ++i) {
            const bool covered = c.drawn && i % 4 < 3 && i / 4 >= 2; // Row zero is the bottom one.
            for (unsigned k = 0; k < 4; ++k) {
                const int expected = covered ? c.rgba[k] : 255, error = int(read[i][k]) - expected;
                if (error < -1 || error > 1) {
                    fprintf(stderr, "screen case %u pixel %u channel %u: %d, expected %d\n", n - 1, i, k, read[i][k],
                            expected);
                    assert(false);
                }
            }
        }
    }
    for (auto pipeline : pipelines) vkDestroyPipeline(device, pipeline, nullptr);
    vkDestroySampler(device, sampler, nullptr);
    rwvkGpuReleaseImage(g, target.image);
    rwvkGpuReleaseImage(g, texture.image);
    puts("Eight screen draws: four programs, coverage, alpha test and fog passed");
}

int main()
{
    checkPacing();
    VkApplicationInfo app = {};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ii = {};
    ii.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ii.pApplicationInfo = &app;
    VkInstance instance;
    ok(vkCreateInstance(&ii, nullptr, &instance));
    uint32_t n = 0;
    ok(vkEnumeratePhysicalDevices(instance, &n, nullptr));
    assert(n);
    std::vector<VkPhysicalDevice> devices(n);
    ok(vkEnumeratePhysicalDevices(instance, &n, devices.data()));
    VkPhysicalDevice physical = devices[0];
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, families.data());
    uint32_t family = 0;
    while (family < n && !(families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++family;
    assert(family < n);
    float priority = 1.f;
    VkDeviceQueueCreateInfo qi = {};
    qi.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qi.queueFamilyIndex = family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkPhysicalDeviceDynamicRenderingFeatures dynamic = {};
    dynamic.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES;
    dynamic.dynamicRendering = VK_TRUE;
    VkDeviceCreateInfo di = {};
    di.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.pNext = &dynamic;
    const char *extension = VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME;
    di.enabledExtensionCount = 1;
    di.ppEnabledExtensionNames = &extension;
    VkDevice device;
    ok(vkCreateDevice(physical, &di, nullptr, &device));
    checkCompiler(physical, device);
    VkQueue queue;
    vkGetDeviceQueue(device, family, 0, &queue);
    RwvkGpu *g = nullptr;
    RwvkSlot slots[2] = {};
    ok(rwvkGpuOpen(instance, physical, device, queue, family, 2, slots, &g));
    VkDescriptorSetLayout set;
    VkPipelineLayout layout;
    ok(rwvkGpuLayout(g, &set, &layout));
    assert(set && layout);
    assert(rwvkGpuLayout(g, &set, &layout) == VK_ERROR_INITIALIZATION_FAILED);
    uint32_t imageIndex = 0;
    assert(rwvkGpuAcquire(g, &imageIndex) == VK_ERROR_INITIALIZATION_FAILED);
    assert(rwvkGpuPresent(g, 0, nullptr) == VK_ERROR_INITIALIZATION_FAILED);
    auto *world = rwvkWorldOpen(physical, device);
    assert(world && slots[0].fence != slots[1].fence);
    RwvkSlice a, b, large;
    RwvkUniformSlice cache = {};
    VkPhysicalDeviceProperties limits;
    vkGetPhysicalDeviceProperties(physical, &limits);
    uint32_t block[8] = {1, 2, 3, 4};
    auto uniform = [&](bool dirty) { return rwvkGpuUniform(g, block, sizeof(block), dirty, &cache); };
    assert(uniform(false) != VK_SUCCESS);
    assert(rwvkGpuSlice(g, 1, 1, &a) != VK_SUCCESS);
    assert(rwvkGpuBegin(g, 2) != VK_SUCCESS);
    ok(rwvkGpuBegin(g, 0));
    assert(rwvkGpuBegin(g, 1) != VK_SUCCESS);
    assert(rwvkGpuAcquire(g, &imageIndex) == VK_ERROR_OUT_OF_DATE_KHR);
    RwvkPresent missing = {};
    assert(rwvkFinishFrame(g, world, &missing) == VK_ERROR_INITIALIZATION_FAILED);
    assert(rwvkGpuSubmit(g, slots[0].acquire, false) == VK_ERROR_INITIALIZATION_FAILED);
    assert(rwvkGpuSlice(g, 1, 0, &a) != VK_SUCCESS);
    ok(rwvkGpuSlice(g, 13, 1, &a));
    memset(a.mapped, 0xab, 13);
    ok(rwvkGpuSlice(g, 16, 256, &b));
    assert(b.buffer == a.buffer && b.offset == 256);
    assert(rwvkGpuUniform(g, block, 0, true, &cache) != VK_SUCCESS);
    assert(rwvkGpuUniform(g, block, SIZE_MAX, true, &cache) != VK_SUCCESS);
    ok(uniform(false));
    const auto first = cache.descriptor;
    assert(first.buffer == a.buffer && first.range == sizeof(block) && !a.offset);
    assert(first.offset >= b.offset + 16 && !(first.offset % limits.limits.minUniformBufferOffsetAlignment));
    const auto *base = static_cast<const unsigned char *>(a.mapped);
    assert(!memcmp(base + first.offset, block, sizeof(block)));
    ok(uniform(false));
    assert(cache.descriptor.offset == first.offset);
    block[0] = 8;
    ok(uniform(true));
    const auto changedBlock = cache.descriptor;
    assert(changedBlock.buffer == a.buffer && changedBlock.offset >= first.offset + first.range);
    assert(!memcmp(base + changedBlock.offset, block, sizeof(block)) && memcmp(base + first.offset, block, sizeof(block)));
    assert(rwvkGpuUniform(g, nullptr, sizeof(block), true, &cache) != VK_SUCCESS);
    assert(cache.descriptor.offset == changedBlock.offset);
    ok(rwvkGpuUploadBegin(g));
    uint16_t indices[] = {0, 1, 2};
    VkBuffer index;
    ok(rwvkGpuStatic(g, world, indices, sizeof(indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, slots[0].upload, &index));
    VkImageCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.extent = {4, 4, 1};
    info.format = VK_FORMAT_R8G8B8A8_UNORM;
    info.mipLevels = info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    RwvkImage image = {};
    VkComponentMapping swizzle = {};
    swizzle.a = VK_COMPONENT_SWIZZLE_ONE;
    ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, &swizzle, &image));
    assert(image.sampled && image.attachment && image.sampled != image.attachment);
    RwvkSlice pixels = {};
    VkBufferImageCopy upload = {};
    uint8_t data[64];
    memset(data, 0x55, sizeof(data));
    assert(rwvkStageMip(g, 0, {4, 4}, 0, false, data, 63, &pixels, &upload) != VK_SUCCESS);
    assert(rwvkStageMip(g, 0, {4, 4}, 3, false, data, 4, &pixels, &upload) != VK_SUCCESS);
    assert(rwvkStageMip(g, 0, {4, 4}, 32, false, data, 4, &pixels, &upload) != VK_SUCCESS);
    ok(rwvkStageMip(g, 7, {8, 4}, 2, true, data, 8, &pixels, &upload));
    assert(upload.imageExtent.width == 2 && upload.imageExtent.height == 1 && upload.imageSubresource.mipLevel == 2);
    assert(upload.bufferRowLength == 4 && upload.bufferImageHeight == 4 && upload.bufferOffset == pixels.offset);
    ok(rwvkStageMip(g, 0, {4, 4}, 0, false, data, sizeof(data), &pixels, &upload));
    assert(!upload.bufferRowLength && !upload.bufferImageHeight && !memcmp(pixels.mapped, data, sizeof(data)));
    memset(data, 0, sizeof(data));
    VkImageLayout imageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    bool rendering = false, resolve = true;
    auto bad = upload;
    bad.imageExtent.height++;
    assert(rwvkGpuWriteMip(g, image.image, pixels.buffer, &bad, false, &imageLayout, &rendering) != VK_SUCCESS);
    assert(imageLayout == VK_IMAGE_LAYOUT_UNDEFINED && !rendering);
    ok(rwvkGpuWriteMip(g, image.image, pixels.buffer, &upload, false, &imageLayout, &rendering));
    assert(imageLayout == VK_IMAGE_LAYOUT_GENERAL);
    ok(rwvkGpuSetTarget(g, image.image, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE));
    const auto cmd = slots[0].draw;
    const float red[] = {1, 0, 0, 1};
    const int32_t clip[] = {-1, 1, 3, 2};
    ok(rwvkGpuBeginTarget(g, image.image, true, &resolve));
    assert(!resolve && !rwvkGpuHasDepth(g, image.image));
    rwvkClearTarget(cmd, {4, 4}, clip, red, 0, 0, 0);
    vkCmdEndRendering(cmd);
    uint32_t read[16] = {};
    assert(rwvkReadPixels(g, image.image, VK_IMAGE_LAYOUT_GENERAL, info.format, {4, 4},
                          {{1, 0}, {4, 4}}, read) == VK_ERROR_INITIALIZATION_FAILED);
    ok(rwvkReadPixels(g, image.image, VK_IMAGE_LAYOUT_GENERAL, info.format, {4, 4}, {{0, 0}, {4, 4}}, read));
    for (unsigned i = 0; i < 16; ++i)
    {
        const bool changed = i % 4 < 2 && (i / 4 == 1 || i / 4 == 2);
        assert(read[i] == (changed ? 0xff0000ffu : 0x55555555u));
    }
    ok(uniform(false));
    assert(cache.descriptor.buffer == changedBlock.buffer && cache.descriptor.offset == changedBlock.offset);
    ok(rwvkGpuSlice(g, 128, 256, &b));
    assert(b.offset >= pixels.offset + 64 && static_cast<unsigned char *>(a.mapped)[12] == 0xab);
    ok(rwvkGpuSlice(g, (8u << 20) + 16, 16, &large));
    assert(large.buffer != a.buffer && !large.offset);
    ok(rwvkFinishFrame(g, world, nullptr));
    assert(rwvkFinishFrame(g, world, nullptr) != VK_SUCCESS);
    // Deleted between submissions: the next slot has no outstanding fence and
    // must not be allowed to release the previous slot's resources.
    rwvkGpuReleaseImage(g, image.image);
    rwvkGpuReleaseBuffer(g, index, false);
    assert(uniform(false) != VK_SUCCESS);
    ok(rwvkGpuBegin(g, 1));
    ok(uniform(false));
    assert(cache.descriptor.buffer != changedBlock.buffer && !cache.descriptor.offset);
    RwvkGpuStats stats = {};
    rwvkGpuCounters(g, &stats);
    assert(stats.freedBuffers == 1 && !stats.freedImages);
    ok(rwvkGpuSubmit(g, VK_NULL_HANDLE, false));
    ok(rwvkGpuBegin(g, 0));
    rwvkGpuCounters(g, &stats);
    assert(stats.freedBuffers == 2 && stats.freedImages == 1 && stats.waits == 2);
    ok(rwvkGpuSlice(g, 32, 8, &b));
    assert(a.buffer == b.buffer && b.offset == 0);
    checkTransfers(g, cmd, info);
    checkTargets(g, physical, cmd, info);
    checkScreen(g, world, device, cmd, layout, info);
    info.format = VK_FORMAT_R16G16B16A16_UNORM;
    VkFormatProperties props;
    vkGetPhysicalDeviceFormatProperties(physical, info.format, &props);
    const auto need = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                      VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((props.optimalTilingFeatures & need) == need) {
        RwvkImage wide = {};
        ok(rwvkGpuImage(g, &info, VK_IMAGE_ASPECT_COLOR_BIT, nullptr, &wide));
        rwvkInitTarget(cmd, wide.image, false);
        // Avoid the 0.5 UNORM tie: 32767 and 32768 round to different 8-bit values.
        const float fractions[] = {0.f, 1.f / 3.f, 2.f / 3.f, 1.f};
        rwvkTransition(cmd, wide.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
        rwvkBeginTarget(cmd, {4, 4}, wide.sampled, VK_NULL_HANDLE, false);
        rwvkClearTarget(cmd, {4, 4}, nullptr, fractions, 0, 0, 0);
        vkCmdEndRendering(cmd);
        uint8_t pixel[4] = {};
        ok(rwvkReadPixels(g, wide.image, VK_IMAGE_LAYOUT_GENERAL, info.format, {4, 4}, {{1, 1}, {1, 1}}, pixel));
        assert(pixel[0] == 0 && pixel[1] == 85 && pixel[2] == 170 && pixel[3] == 255);
        rwvkGpuReleaseImage(g, wide.image);
        puts("Wide target readback passed");
    }
    ok(rwvkGpuSubmit(g, VK_NULL_HANDLE, false));
    ok(vkDeviceWaitIdle(device));
    rwvkWorldClose(world, nullptr);
    rwvkGpuClose(g, &stats);
    assert(stats.freedBuffers == stats.buffers && stats.images == stats.freedImages && stats.uploads == 6);
    vkDestroyDevice(device, nullptr);
    vkDestroyInstance(instance, nullptr);
    puts("Vulkan pixels, scissor, ring growth, split submits and two-slot retirement passed");
}

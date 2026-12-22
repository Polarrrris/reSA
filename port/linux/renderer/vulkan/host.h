// The render thread's Vulkan host: one device and window, two frames in flight. The librw fork owns the
// memory, frames, swapchain and modules; this picks the device and keeps what the game's commands need.
//
// Images keep OpenGL's row order: the first row is the bottom one, viewports and rectangles count from it,
// and counter-clockwise front faces are Vulkan's clockwise ones. Only the swap turns the picture over.
#pragma once
#include "vkmaterial.h"
#include "vkpass.h"
#include "vkstream.h"
#include <string>
#include <vector>

struct PortTarget;

namespace vk {
struct Image {
    VkImage image;
    VkImageView view;
    VkFormat format;
    VkImageAspectFlags aspect;
    VkImageLayout layout;
    uint32_t width, height, mips;
    bool drawnTo;      // Since the last barrier: sampling it needs one.
    bool sampled;      // Since it was last drawn to: drawing waits for those reads.
    uint32_t recorded; // The last frame whose commands use it.
};
struct Program {
    VkShaderModule vertex, fragment;
    uint32_t id, inputs, samplers; // Masks of input locations and texture slots.
    std::string name;              // Finds its pipelines in the list on disk.
};

extern VkPhysicalDevice physicalDevice;
extern VkDevice device;
extern VkPhysicalDeviceProperties properties;
extern VkPhysicalDeviceFeatures features;
extern VkFormat depthFormat;
extern VkPipelineLayout pipelineLayout;
extern VkPipelineCache pipelineCache;
extern PFN_vkCmdPushDescriptorSetKHR pushDescriptors;
extern RwvkGpu *gpu;
extern RwvkStream *stream; // From the queue's opening to the device's end.
extern uint32_t frameSerial;
extern bool trace; // $GTASA_PORT_TRACE

RwvkWorld *World();
unsigned long long Nanoseconds();
void Require(bool valid, const char *operation);

// device.cpp
bool Open();                    // Or says why not, through PortRendererFailed.
VkCommandBuffer Cmd();          // Begins the frame at its first command.
void BeginRendering();          // On the selected target.
void EndRendering();            // For transfers and barriers.
RwvkSlice Allocate(VkDeviceSize bytes, VkDeviceSize alignment); // For this frame's commands.
void Transition(Image &, VkImageLayout);
bool CreateImage(Image &, uint32_t width, uint32_t height, uint32_t mips, VkFormat, VkImageUsageFlags, VkImageAspectFlags,
                 const VkComponentMapping *swizzle = NULL, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
void DestroyImage(Image &);     // After the frames that use it.
void WriteMip(Image &, VkBuffer, const VkBufferImageCopy &);
bool CreateStaticBuffer(VkBuffer *, const void *, VkDeviceSize, VkBufferUsageFlags);
void DestroyBuffer(VkBuffer);
Image &BackBuffer();            // Its resolve, up to date after ResolveBack.
void ResolveBack();
VkSampleCountFlagBits BackSamples();
VkFormat ColorFormat();         // The back buffer's and the targets', for every pipeline.

// texture.cpp
extern PortTarget *currentTarget; // NULL: the back buffer.
extern uint64_t textureBytes;     // What the textures' levels take, for the trace.
extern uint32_t textureCount;
Image &TargetColor();
void OpenTextures();
void PrepareTextures(uint32_t slots); // Before the rendering that samples them.
void TextureDescriptor(uint32_t slot, VkDescriptorImageInfo &);
void SetTargetFormat(VkFormat);

// pipelines.cpp
void InvalidateState();         // A new command buffer.
const RwvkRenderState &State();
// Binds the pipeline for the target, the dynamic state, the block and the textures.
bool PrepareDraw(const Program &, VkPrimitiveTopology, const uint32_t *strides, const VkFormat *formats,
                 const VkDescriptorBufferInfo &block);
// Makes a new program's listed pipelines on a thread of their own.
void WarmPipelines(const Program &);
void WarmDrain();
void WarmStop();
bool PipelineEntryValid(const char *line);

// cache.cpp: the pipeline cache and the pipelines' list, in the port's cache folder.
void OpenCache();
void SaveCache(int frame, bool force);
void CloseCache();
void NotePipeline(const std::string &entry);
const std::vector<std::string> &ListedPipelines();

// draw.cpp
void CloseDraws(); // Before the world closes.

// What the stream calls.
RwvkRenderState *RenderState(bool dynamic);
void BindTexture(const RwvkTextureBinding *);
void DrawScreen(const RwvkScreen *);
void DrawMesh(const RwvkMesh *, uint32_t changed);
void PrepareMesh(uint32_t flags);
bool UploadGeometry(const RwvkGeometry *);
void ReleaseGeometry(void *);
void *NewGeometry(); // Either thread: an empty handle.
void InitTexture(void *);
void UploadMip(const RwvkMip *);
void CopyBack(const RwvkBlitRect *);
void CreateTarget(void *);
void SelectTarget(void *);
void SetViewport(const RwvkViewport *);
void Clear(const RwvkClear *);
void Present();
void Readback(const RwvkReadback *);
} // namespace vk

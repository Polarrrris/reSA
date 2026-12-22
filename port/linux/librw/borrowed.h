#pragma once
#include <stdlib.h>
#include <string.h>
#include "vkborrow.h"

inline bool LibrwVulkanRequested()
{
#ifdef GTASA_LIBRW_ONLY_VULKAN
    return true;
#else
    static const char *value = getenv("GTASA_LIBRW_VK");
    static const bool requested = value && !strcmp(value, "1");
    return requested;
#endif
}

#include "vkworld.h"
#include "vkpass.h"
namespace vk {
extern RwvkGpu *borrowedGpu;
bool BuildLibrwProgram(const char *, const char *, uint64_t, uint64_t, RwvkProgram *);
}
inline bool LibrwGraphicsRequested()
{
#ifdef GTASA_LIBRW_ONLY_VULKAN
    return true;
#else
    static const char *value = getenv("GTASA_LIBRW_GRAPHICS");
    static const bool enabled = value && !strcmp(value, "1");
    return LibrwVulkanRequested() && enabled;
#endif
}

// Render queue thread only, except after it and the warm-up worker have joined.
RwvkWorld *PortLibrwWorld();
void PortLibrwWorldClose();

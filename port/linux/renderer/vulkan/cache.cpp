// Two files in the port's cache folder, under vulkan/:
//  - pipelines-<vendor>-<device>-<uuid>.bin, the driver's own pipeline cache for this device and driver build;
//  - programs.txt, the pipelines the draws made (pipelines.cpp), a line each with its check. The same on every
//    device. A line that isn't one of ours is dropped.
// $GTASA_PORT_VULKAN_CACHE=0 turns both off.
#include "host.h"
#include "pipeline_defaults.h"
#include "../../platform/platform.h"
#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vk {
VkPipelineCache pipelineCache;

static bool enabled, grown;
static int savedFrame;
static std::string cachePath, listPath;
static std::vector<std::string> listed; // Sorted.
static const char HEADER[] = "gtasa-pc rwvk pipelines 1";
static const size_t LIMIT = 4096;

static uint32_t Check(const std::string &entry)
{
    uint32_t hash = 2166136261u; // FNV-1a
    for (const char *at = HEADER; *at; ++at) hash = (hash ^ uint8_t(*at)) * 16777619u;
    for (char c : entry) hash = (hash ^ uint8_t(c)) * 16777619u;
    return hash;
}

static bool Entry(const char *line, std::string &entry)
{
    const size_t length = strlen(line);
    if (length < 10 || line[length - 9] != ' ') return false;
    for (size_t i = length - 8; i < length; ++i)
        if (!isxdigit(uint8_t(line[i]))) return false;
    entry.assign(line, length - 9);
    return strtoul(line + length - 8, NULL, 16) == Check(entry) && PipelineEntryValid(entry.c_str());
}

// Under another name first, so a crash never leaves half a file.
template <class F> static void Replace(const std::string &path, F write)
{
    char suffix[32];
    snprintf(suffix, sizeof(suffix), ".tmp-%d", int(getpid()));
    const std::string partial = path + suffix;
    FILE *file = fopen(partial.c_str(), "wb");
    if (!file) return;
    write(file);
    const bool ok = !ferror(file);
    if (fclose(file) || !ok || rename(partial.c_str(), path.c_str())) unlink(partial.c_str());
}

static std::vector<uint8_t> Load(const std::string &path)
{
    std::vector<uint8_t> data;
    if (FILE *file = fopen(path.c_str(), "rb")) {
        uint8_t part[65536];
        while (const size_t n = fread(part, 1, sizeof(part), file)) data.insert(data.end(), part, part + n);
        fclose(file);
    }
    VkPipelineCacheHeaderVersionOne h;
    if (data.size() < sizeof(h)) return std::vector<uint8_t>();
    memcpy(&h, data.data(), sizeof(h));
    // The driver should check this itself.
    if (h.headerSize < sizeof(h) || h.headerVersion != VK_PIPELINE_CACHE_HEADER_VERSION_ONE || h.vendorID != properties.vendorID ||
        h.deviceID != properties.deviceID || memcmp(h.pipelineCacheUUID, properties.pipelineCacheUUID, VK_UUID_SIZE))
        data.clear();
    return data;
}

static void LoadList()
{
    for (const char *entry : defaultPipelines)
        if (PipelineEntryValid(entry)) listed.push_back(entry);
    bool current = false;
    size_t dropped = 0;
    if (FILE *file = fopen(listPath.c_str(), "r")) {
        char line[512];
        std::string entry;
        current = fgets(line, sizeof(line), file) && !strncmp(line, HEADER, strlen(HEADER));
        while (current && fgets(line, sizeof(line), file)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!*line) continue;
            if (listed.size() < LIMIT && Entry(line, entry)) listed.push_back(entry);
            else ++dropped;
        }
        fclose(file);
    }
    std::sort(listed.begin(), listed.end());
    listed.erase(std::unique(listed.begin(), listed.end()), listed.end());
    if (dropped) fprintf(stderr, "rwvk: %zu damaged lines dropped from %s\n", dropped, listPath.c_str());
    if (!current || dropped)
        Replace(listPath, [](FILE *file) {
            fprintf(file, "%s\n", HEADER);
            for (const std::string &entry : listed) fprintf(file, "%s %08x\n", entry.c_str(), Check(entry));
        });
}

void OpenCache()
{
    const char *setting = getenv("GTASA_PORT_VULKAN_CACHE");
    enabled = !setting || atoi(setting);
    std::vector<uint8_t> data;
    if (enabled) {
        const std::string folder = std::string(PortCacheDirectory()) + "/vulkan";
        mkdir(folder.c_str(), 0755);
        char name[64];
        snprintf(name, sizeof(name), "/pipelines-%04x-%04x-", properties.vendorID, properties.deviceID);
        cachePath = folder + name;
        for (uint8_t byte : properties.pipelineCacheUUID) {
            snprintf(name, sizeof(name), "%02x", byte);
            cachePath += name;
        }
        cachePath += ".bin";
        data = Load(cachePath);
        listPath = folder + "/programs.txt";
        LoadList();
    }
    VkPipelineCacheCreateInfo info = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = data.size();
    info.pInitialData = data.data();
    if (vkCreatePipelineCache(device, &info, NULL, &pipelineCache) != VK_SUCCESS) {
        info.initialDataSize = 0;
        if (vkCreatePipelineCache(device, &info, NULL, &pipelineCache) != VK_SUCCESS) pipelineCache = VK_NULL_HANDLE;
    }
    if (trace) fprintf(stderr, "rwvk: pipeline cache %zu bytes, %zu pipelines listed\n", data.size(), listed.size());
}

const std::vector<std::string> &ListedPipelines() { return listed; }

void NotePipeline(const std::string &entry)
{
    grown = true;
    if (!enabled || listed.size() >= LIMIT) return;
    const auto at = std::lower_bound(listed.begin(), listed.end(), entry);
    if (at != listed.end() && *at == entry) return;
    listed.insert(at, entry);
    if (FILE *file = fopen(listPath.c_str(), "a")) {
        fprintf(file, "%s %08x\n", entry.c_str(), Check(entry));
        fclose(file);
    }
}

void SaveCache(int frame, bool force)
{
    if (!enabled || !pipelineCache || !grown || (!force && frame - savedFrame < 300)) return;
    const unsigned long long start = Nanoseconds();
    size_t size = 0;
    if (vkGetPipelineCacheData(device, pipelineCache, &size, NULL) != VK_SUCCESS || !size) return;
    std::vector<uint8_t> data(size);
    if (vkGetPipelineCacheData(device, pipelineCache, &size, data.data()) != VK_SUCCESS) return;
    Replace(cachePath, [&](FILE *file) { fwrite(data.data(), 1, size, file); });
    grown = false;
    savedFrame = frame;
    PortRateAdd(portRateCacheSaveTime, Nanoseconds() - start);
}

void CloseCache()
{
    SaveCache(0, true);
    if (pipelineCache) vkDestroyPipelineCache(device, pipelineCache, NULL);
    pipelineCache = VK_NULL_HANDLE;
}
} // namespace vk

#pragma once
// The Vulkan side of render/gpu.h: uploads new textures and buffers, replays the shown frame on its own targets and
// scales its picture onto the display's target. One renderer at a time owns the display's hooks (this or vk_gs).
#include <cstdint>
#include <filesystem>

namespace fsw::vkgpu {
bool init();  // after vk::init; false without a device
void shutdown();
// Before init(): the file that keeps the driver's compiled pipelines between runs (empty: none).
void setPipelineCache(const std::filesystem::path& file);
void savePipelineCache();  // now, not only at the end (a phone may close a program in the background)
// How the scene is drawn; from the next frame on.
struct Options {
    int samples = 1;     // of a pixel at edges: 1, 2, 4, 8, at most what the device has
    int anisotropy = 1;  // of textures with mip levels: 1 as the game says, up to 16
    int targetFps = 0;   // dynamic resolution: the rate it keeps, 0 off
    int minimumScale = 50, firstScale = 100;
    bool operator==(const Options&) const = default;
};
void configure(const Options& options);
int maxSamples();  // after init()
// Dynamic resolution: the display reports the GPU's time of each picture, the game asks how many per cent of the size to
// draw the next frame's scene with
bool dynamicResolution();
void recordRenderTime(float seconds);
int renderScale();
struct Stats {
    uint32_t draws = 0, passes = 0, pipelines = 0, pipelinesMade = 0, pipelineBinds = 0, textureSets = 0, textureBinds = 0;
    uint64_t textureBytes = 0, bufferBytes = 0;
};
Stats lastFrameStats();
}  // namespace fsw::vkgpu

#pragma once
// The native Vulkan display: instance, device, swapchain and the frame loop. Each frame renders into an off-screen
// colour target the size of the window (or of --size when headless), then copies it to the swapchain image and
// presents. Now it draws:
//   - the PS2 display picture (the frame buffer the game shows: SplashScreen's loading picture) scaled into the
//     centred 4:3 rectangle of the target (pillar- / letter-boxed, never stretched);
//   - the debug overlay (Dear ImGui draw data) with a small pipeline of its own.
// The GS-style renderer that follows plugs in between the two as passes on the same target (beginFrame /
// endFrame keep the target in a known layout; renderer passes record into the frame's command buffer).
// Headless (`window == nullptr`): no surface and no swapchain; with a Vulkan device the target is still rendered
// (screenshots work), without one the display is null and every call is a no-op.
#include <SDL.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct ImDrawData;

namespace fsw::vk {
struct Options {
    SDL_Window* window = nullptr;  // null: headless
    int width = 1280, height = 720;  // the target size when headless
    bool vsync = true;
    bool vr = false;
    double shape = 0;  // width / height of the picture, 0: the window's
};

bool init(const Options& options);
void shutdown();
bool isNull();                 // no device: nothing is drawn
const std::string& deviceName();
void setVsync(bool enabled);
void resize(int width, int height);  // the window's drawable size changed
void targetSize(int* width, int* height);
// A picture of another shape than the window stands in its middle with black beside it; targetSize is the picture's.
void setShape(double shape);
struct Part {
    float x = 0, y = 0, width = 1, height = 1;  // of the window, 0 to 1
};
Part picturePart();

// The picture the PS2 display shows (RGBA8, row after row). Null pixels: none (black).
void setDisplayPicture(const uint32_t* rgba, int width, int height);
// PSMCT16 (1-5-5-5 ABGR) -> RGBA8, alpha 0xff (the display ignores the frame buffer's alpha).
std::vector<uint32_t> convertPSMCT16(const uint16_t* pixels, int count);
// The centred 4:3 rectangle in a target of the given size: x, y, w, h.
void displayRect(int targetW, int targetH, int* x, int* y, int* w, int* h);

// Renders and presents one frame; `overlay` may be null. Returns false when the device was lost.
// For a timed present, record and submit early and wait just before handing the image to the swapchain.
bool frame(ImDrawData* overlay, double workMs = 0, std::chrono::steady_clock::time_point presentAt = {});
// Waits until the headset wants its next picture (openxr.h next): the time that the next frame() shows, in seconds of
// steady_clock. 0: no headset session is running.
double nextHeadsetFrame();
double headsetRefresh();  // from one of its pictures to the next, in seconds
struct FrameTiming {
    double fps = 0, frameMs = 0, recordMs = 0, waitMs = 0, gpuMs = -1, cpuMs = 0;
};
FrameTiming timing();
// Headset sessions write what their frames cost to the log every five seconds (platform/headset_costs.h). A measured
// run instead counts them under states of its own (1 .. 7, -1: not at all; 0 again after it) and has a line written
// for each; the head and the hands stand still meanwhile.
void measureCosts(int state);
void reportCosts(int state, const char* label);
// The same for whoever wants to know afterwards, in a file of its own (platform/headset_log.h). `session`: what is written above its lines
void logHeadset(const std::filesystem::path& file, const std::string& session);
void noteHeadset(const std::string& text);
// Writes the last rendered target as PNG. False when the display is null or the write failed.
bool screenshot(const std::filesystem::path& file);
bool copyPicture(std::vector<uint8_t>& rgba, int* width, int* height);  // the same into memory (development)
// Headset sessions (development): the next frame's eyes as NAME-left.png and NAME-right.png
void saveEyes(const char* name);
void copyEyes(std::vector<uint8_t>* to);  // or their pixels into memory, the left eye's first
int headsetFrames();  // the frames begun so far (openxr.h frames)
void setOverlayFont(const unsigned char* rgba, int width, int height);  // the ImGui font atlas
}  // namespace fsw::vk

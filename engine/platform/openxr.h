#pragma once
#include <vulkan/vulkan.h>
#include <cstdint>
namespace fsw::xr {
bool start();
VkResult instance(const VkInstanceCreateInfo&, VkInstance*);
VkPhysicalDevice physical(VkInstance);
VkResult device(VkPhysicalDevice, const VkDeviceCreateInfo&, VkDevice*);
// `layers`: the device draws both eyes in one pass, so they may share one swapchain image with a layer for each
void bind(VkInstance, VkPhysicalDevice, VkDevice, uint32_t family, bool layers);
void stop();
void targetSize(int& width, int& height);
// Waits until the headset wants its next frame: the time that the game's motion is drawn for (platform/frame_pacer.h
// HeadsetClock, seconds of steady_clock), 0 without a running session. begin() starts that frame, or waits itself.
double next();
double refresh();  // the display period of that frame, in seconds
int begin();
int heat();  // the headset is getting too warm: 1 warns, 2 works more slowly already
void stand(bool on);  // development (runtime/main.cpp FSW_DEV_HOLD): the head and the hands stay where they are
int frames();  // development: the frames begun so far, which FSW_DEV_XR_HEAD counts
// The image an eye is drawn to: a layer of `image`, whose `view` shows all its layers. RGBA8 images are drawn to
// directly, others receive a copy (view null).
struct EyeImage {
    VkImage image{};
    VkImageView view{};
    int width = 0, height = 0;
    uint32_t layer = 0;
};
EyeImage acquire(int eye);
// Whether the frame that begin() started stays black: its list was made before anybody knew where in the world the head is
bool dark();
// Whether this frame's eyes can share a pass (else each gets its own: no layers, or displays that do not face the same
// way), and the image for both; stereo::second is set until release().
bool together();
EyeImage acquireBoth();
void release(bool last);  // `last`: the frame's last eye
void end(bool rendered, int width = 0, int height = 0);  // drawn of the image for both eyes (0: all of it)
bool capture();
int captureFrame();
// The frame begin() started: when the headset shows it and its display period (ns, 0 without one), and how long
// begin() and acquire() waited for the runtime since the last call (ms).
struct FrameClock {
    int64_t display = 0, period = 0;
    double waitedMs = 0;
};
FrameClock frameClock();
} // namespace fsw::xr

#pragma once
// Access to the display's Vulkan device for the renderer passes (vk_gs) that draw on the display's target. Not for
// game code: the game talks to engine/render (display list, textures), the backend to this.
#include <vulkan/vulkan.h>

namespace fsw::vk::internal {

// SafeHouse TileGpuOf vendor list. The same chips ship on several operating systems.
constexpr bool tileVendor(uint32_t vendor) {
    switch (vendor) {
    case 0x5143: case 0x13b5: case 0x1010: case 0x106b: case 0x14e4: return true;
    default: return false;
    }
}

// Frames in flight: the CPU records frame N + 1 while the GPU still draws frame N. Everything the CPU writes for a
// frame (command buffers, host-visible buffers, descriptor pools, query pools) exists once per slot; the GPU side
// runs the frames one after the other as before (each frame's commands start behind a full barrier on the previous
// one). FSW_VK_FRAMES=1 keeps one frame in flight (the earlier behaviour, for comparisons).
constexpr uint32_t kMaxFramesInFlight = 2;

struct Context {
    uint32_t slot = 0;    // the frame slot being recorded (0 .. kMaxFramesInFlight - 1); its previous use has finished
    uint32_t queueFamily = 0;
    bool tiler = false;
    bool picture = false;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkFormat targetFormat = VK_FORMAT_R8G8B8A8_UNORM;
    VkImage targetImage = VK_NULL_HANDLE;  // usable as a transfer source
    VkImageView targetView = VK_NULL_HANDLE;
    int targetW = 0, targetH = 0;
};
// Null when the display is null (no device).
const Context* context();
uint32_t memoryType(uint32_t typeBits, VkMemoryPropertyFlags want);

// Called by frame(): `prepare` first in the frame's command buffer (after the fence of the frame that last used this
// slot: the slot's buffers, pools and the resources retired in it are free; the other slot's frame may still run on
// the GPU), `draw` after the display picture with the target in COLOR_ATTACHMENT_OPTIMAL (leave it so), `release`
// before the device or the target goes away (shutdown, resize).
struct Hooks {
    // Only when no display picture is active. The first draw pass clears its own colour.
    bool (*clearsColour)() = nullptr;
    void (*prepare)(VkCommandBuffer cmd) = nullptr;
    void (*draw)(VkCommandBuffer cmd) = nullptr;
    void (*release)(bool deviceGoing) = nullptr;
};
enum class Pass { Upload, Scene, Effect, Remap, Output };
void endPass(VkCommandBuffer cmd, Pass pass);
void setHooks(const Hooks& hooks);

}  // namespace fsw::vk::internal

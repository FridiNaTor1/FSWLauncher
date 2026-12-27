#include "dev_switch.h"
#include "platform/frame_profile.h"
#include "platform/frame_pacer.h"
#include "platform/eye_scale.h"
#include "platform/headset_costs.h"
#include "platform/headset_log.h"
#include "platform/power_state.h"
#include "platform/vk_display.h"
#include "platform/openxr.h"
#include "platform/xr_preferences.h"
#include "platform/debug_overlay.h"
#include "render/stereo.h"
#include "platform/vk_gpu.h"
#include "platform/vk_gs.h"
#include "render/display_list.h"
#include <chrono>
#include <cmath>

#include <SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <deque>
#include <future>
#include <mutex>
#include <thread>
#include <vector>
#ifdef __ANDROID__
#include <sys/resource.h>
#include <unistd.h>
#endif

#include "imgui.h"
#include "platform/log.h"
#include "platform/vk_internal.h"
#include "stb_image_write.h"

namespace fsw::vk {
namespace {
const uint32_t kOverlayVert[] = {
#include "overlay.vert.inc"
};
const uint32_t kOverlayFrag[] = {
#include "overlay.frag.inc"
};

// VK_KHR_portability_subset's features, as Vulkan's registry numbers and lists them. Declared here because the headers
// don't agree on it: a beta header in some versions, in none of the files of the SDK that the release is built with.
constexpr const char* kPortabilitySubset = "VK_KHR_portability_subset";
struct PortabilitySubset {
    VkStructureType sType = static_cast<VkStructureType>(1000163000);
    void* pNext = nullptr;
    VkBool32 constantAlphaColorBlendFactors = 0, events = 0, imageViewFormatReinterpretation = 0, imageViewFormatSwizzle = 0,
             imageView2DOn3DImage = 0, multisampleArrayImage = 0, mutableComparisonSamplers = 0, pointPolygons = 0,
             samplerMipLodBias = 0, separateStencilMaskRef = 0, shaderSampleRateInterpolationFunctions = 0,
             tessellationIsolines = 0, tessellationPointMode = 0, triangleFans = 0, vertexAttributeAccessBeyondStride = 0;
};

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    int width = 0, height = 0;
    uint32_t layers = 1;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
};
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
};

using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;

constexpr uint32_t maxQueries = 128;
// One frame in flight's own objects (internal::kMaxFramesInFlight): what the CPU writes while recording it
struct Slot {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkCommandBuffer rest = VK_NULL_HANDLE;  // what follows an inserted one
    std::vector<VkCommandBuffer> parts;     // in the order of the submission
    VkFence fence = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE;
    VkQueryPool timestamps = VK_NULL_HANDLE;
    uint32_t queries = 0;
    internal::Pass passes[maxQueries]{};
    Buffer vertices, indices;  // the overlay's
    bool submitted = false;    // the fence belongs to a submission (its queries hold results)
    Clock::time_point begin{};  // FSW_DEV_LATENCY: when its frame() started
    uint64_t watched = 0;       // FSW_DEV_LATENCY: the watcher's number of its last submission
    int eyes = 0;               // both of a headset's eyes in one pass: at this size (eye_scale.h)
    int costs = -1;             // headset: where its GPU time counts (measureCosts), and whether it ends its frame
    bool lastView = true;
};

// FSW_DEV_LATENCY=1 (development): the time from the start of frame() (the input poll and the game update come
// before it, the same in every mode) until the GPU has finished that frame, taken by a thread that waits on each
// submission's fence; median / 95th percentile / largest in the perf line. Presentation after that is the
// swapchain's (FIFO with vsync) and not part of it.
struct LatencyWatch {
    bool enabled = false;
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<std::pair<VkFence, Clock::time_point>> pending;
    std::vector<double> ms;
    uint64_t queued = 0, done = 0;
    bool stop = false;
    std::thread thread;
};
LatencyWatch gLatency;

// The frames of a headset session (headset_costs.h)
struct Headset {
    static constexpr int states = 12;
    HeadsetCosts costs[states];
    int state = 0;
    int views = 0;
    int64_t display = 0, period = 0;
    double waitedMs = 0, recordMs = 0;           // of the frame being made
    double gpuMs = 0, pass[HeadsetCosts::passes]{};  // of the frame whose queries are being read
    double clock = 0;                                // the GPU's
    unsigned pipelines = 0;                          // made until the last frame
    double cpuMs = 0;                                // of the last frame
    Clock::time_point since{};
} gHeadset;
HeadsetLog gHeadsetLog(gpuClock, platform::powerState);
struct State {
    Slot slots[internal::kMaxFramesInFlight];
    uint32_t inFlight = internal::kMaxFramesInFlight, slot = 0;
    Clock::time_point previous{};
    double timestampMs = 0;
    uint64_t timestampMask = 0;
    Clock::time_point start{};
    unsigned frames = 0, gpuSamples = 0;
    double workMs = 0, recordMs = 0, waitMs = 0, gpuMs = 0;
    FrameTiming timing;
    bool null = true;
    bool tiler = false, depthResolve = false, multiview = false, indirect = false, joined = false, fans = true;
    std::string deviceName = "none";
    SDL_Window* window = nullptr;
    bool vsync = true;
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t queueFamily = 0;
    VkQueue queue = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    // screenshots' readback (after every frame in flight has finished)
    VkCommandBuffer readbackCmd = VK_NULL_HANDLE;
    VkFence readbackFence = VK_NULL_HANDLE;
    // swapchain
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkFormat swapFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D swapExtent{};
    std::vector<VkImage> swapImages;
    std::vector<VkSemaphore> rendered;  // per swapchain image
    bool swapDirty = false;
    bool surfaceLost = false;
    // the target, and in a headset the one with a layer for each eye (made when the runtime's image cannot be drawn to)
    Image target, pair;
    xr::EyeImage both;  // the image being drawn for both eyes in one pass
    int eyes = 100;     // at which part of its size (internal::shrink)
    EyeScale eyeScale;
    int targetW = 1280, targetH = 720;
    int windowW = 0, windowH = 0;  // what it is shown in (setShape)
    double shape = 0;
    VkRenderPass overlayPass = VK_NULL_HANDLE;
    VkFramebuffer overlayFramebuffer = VK_NULL_HANDLE;
    // the display picture
    Image picture;
    Buffer pictureStaging;
    bool pictureDirty = false;
    bool pictureShown = false;
    // overlay
    Image font;
    Buffer fontStaging;
    bool fontDirty = false;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    bool rendered_once = false;
};
State s;
internal::Hooks gHooks;

void latencyStart() {
    const char* v = fsw::DevSwitch("FSW_DEV_LATENCY");
    gLatency.enabled = v && *v && *v != '0';
    if (!gLatency.enabled) return;
    gLatency.stop = false;
    gLatency.queued = gLatency.done = 0;
    gLatency.thread = std::thread([] {
        std::unique_lock lock(gLatency.mutex);
        for (;;) {
            gLatency.cv.wait(lock, [] { return gLatency.stop || !gLatency.pending.empty(); });
            if (gLatency.pending.empty()) return;
            const auto [fence, begin] = gLatency.pending.front();
            gLatency.pending.pop_front();
            lock.unlock();
            vkWaitForFences(s.device, 1, &fence, VK_TRUE, UINT64_MAX);
            const double ms = Milliseconds(Clock::now() - begin).count();
            lock.lock();
            gLatency.ms.push_back(ms);
            ++gLatency.done;
            gLatency.cv.notify_all();
        }
    });
}
void latencyStop() {
    if (!gLatency.thread.joinable()) return;
    {
        std::lock_guard lock(gLatency.mutex);
        gLatency.stop = true;
    }
    gLatency.cv.notify_all();
    gLatency.thread.join();
    gLatency.pending.clear();
}
void latencyWatch(Slot& slot) {
    if (!gLatency.enabled) return;
    std::lock_guard lock(gLatency.mutex);
    gLatency.pending.emplace_back(slot.fence, slot.begin);
    slot.watched = ++gLatency.queued;
    gLatency.cv.notify_all();
}
// Before the slot's fence is reset: the watcher must be done waiting on it.
void latencyDone(const Slot& slot) {
    if (!gLatency.enabled) return;
    std::unique_lock lock(gLatency.mutex);
    gLatency.cv.wait(lock, [&] { return gLatency.done >= slot.watched; });
}
std::string latencyReport() {
    std::lock_guard lock(gLatency.mutex);
    if (gLatency.ms.empty()) return {};
    std::vector<double>& v = gLatency.ms;
    std::sort(v.begin(), v.end());
    char text[96];
    std::snprintf(text, sizeof text, ", latency %.2f / %.2f / %.2f ms", v[v.size() / 2], v[v.size() * 95 / 100], v.back());
    v.clear();
    return text;
}
internal::Context gContext;

uint32_t memoryType(uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(s.physical, &props);
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (props.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

// readback: prefer host-cached memory (reading uncached / write-combined memory byte by byte takes seconds)
bool makeBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage, bool readback = false) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    if (vkCreateBuffer(s.device, &bi, nullptr, &b.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(s.device, b.buffer, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    const VkMemoryPropertyFlags host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    ai.memoryTypeIndex = readback ? memoryType(req.memoryTypeBits, host | VK_MEMORY_PROPERTY_HOST_CACHED_BIT) : UINT32_MAX;
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = memoryType(req.memoryTypeBits, host);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(s.device, &ai, nullptr, &b.memory) != VK_SUCCESS) return false;
    vkBindBufferMemory(s.device, b.buffer, b.memory, 0);
    vkMapMemory(s.device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped);
    b.size = size;
    return true;
}

void freeBuffer(Buffer& b) {
    if (b.buffer) vkDestroyBuffer(s.device, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(s.device, b.memory, nullptr);
    b = Buffer{};
}

bool makeImage(Image& img, int w, int h, VkImageUsageFlags usage, uint32_t layers = 1) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {uint32_t(w), uint32_t(h), 1};
    ii.mipLevels = 1;
    ii.arrayLayers = layers;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(s.device, &ii, nullptr, &img.image) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(s.device, img.image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = memoryType(req.memoryTypeBits, 0);
    if (vkAllocateMemory(s.device, &ai, nullptr, &img.memory) != VK_SUCCESS) return false;
    vkBindImageMemory(s.device, img.image, img.memory, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.image;
    vi.viewType = layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers};
    if (vkCreateImageView(s.device, &vi, nullptr, &img.view) != VK_SUCCESS) return false;
    img.layers = layers;
    img.width = w;
    img.height = h;
    img.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    return true;
}

void freeImage(Image& img) {
    if (img.view) vkDestroyImageView(s.device, img.view, nullptr);
    if (img.image) vkDestroyImage(s.device, img.image, nullptr);
    if (img.memory) vkFreeMemory(s.device, img.memory, nullptr);
    img = Image{};
}

void barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, uint32_t layer = 0, uint32_t layers = 1) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, layer, layers};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &b);
}
void transition(VkCommandBuffer cmd, Image& img, VkImageLayout to) {
    if (img.layout == to) return;
    barrier(cmd, img.image, img.layout, to, 0, img.layers);
    img.layout = to;
}

void upload(VkCommandBuffer cmd, Image& img, Buffer& staging, VkImageLayout finalLayout) {
    transition(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy c{};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {uint32_t(img.width), uint32_t(img.height), 1};
    vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    transition(cmd, img, finalLayout);
}

void destroySwapchain() {
    for (VkSemaphore sem : s.rendered) vkDestroySemaphore(s.device, sem, nullptr);
    s.rendered.clear();
    s.swapImages.clear();
    if (s.swapchain) vkDestroySwapchainKHR(s.device, s.swapchain, nullptr);
    s.swapchain = VK_NULL_HANDLE;
}

// The window went away meanwhile (Android): the next frame asks for the new one's surface
bool windowGone(VkResult r) {
    if (r != VK_ERROR_SURFACE_LOST_KHR && r != VK_ERROR_NATIVE_WINDOW_IN_USE_KHR) return false;
    s.surfaceLost = s.swapDirty = true;
    return true;
}

bool createSwapchain() {
    if (!s.surface) return true;
    VkSurfaceCapabilitiesKHR caps;
    if (windowGone(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(s.physical, s.surface, &caps))) return true;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        log::print("vulkan: the surface cannot be a copy destination");
        return false;
    }
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(s.physical, s.surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(s.physical, s.surface, &n, formats.data());
    // UNORM: the game's colours are already display values (no sRGB encode on the way out)
    VkSurfaceFormatKHR chosen = formats.empty() ? VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR} : formats[0];
    for (const auto& f : formats)
        if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) &&
            f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen = f;
            break;
        }
    vkGetPhysicalDeviceSurfacePresentModesKHR(s.physical, s.surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(s.physical, s.surface, &n, modes.data());
    VkPresentModeKHR present = VK_PRESENT_MODE_FIFO_KHR;
    if (!s.vsync) {
        for (VkPresentModeKHR want : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR})
            if (std::find(modes.begin(), modes.end(), want) != modes.end()) {
                present = want;
                break;
            }
    }
    int w, h;
    SDL_Vulkan_GetDrawableSize(s.window, &w, &h);
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) extent = {uint32_t(std::max(w, 1)), uint32_t(std::max(h, 1))};
    extent.width = std::clamp(extent.width, caps.minImageExtent.width, caps.maxImageExtent.width);
    extent.height = std::clamp(extent.height, caps.minImageExtent.height, caps.maxImageExtent.height);
    if (extent.width == 0 || extent.height == 0) return true;  // minimised: no swapchain until it has a size
    uint32_t count = std::max(caps.minImageCount + 1, 2u);
    if (caps.maxImageCount) count = std::min(count, caps.maxImageCount);
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = s.surface;
    ci.minImageCount = count;
    ci.imageFormat = chosen.format;
    ci.imageColorSpace = chosen.colorSpace;
    ci.imageExtent = extent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = caps.currentTransform;
#ifdef __ANDROID__
    // The blit uses SDL window coordinates. Let Android rotate to the panel orientation.
    if (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)
        ci.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
#endif
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                                                                         : VkCompositeAlphaFlagBitsKHR(caps.supportedCompositeAlpha & -caps.supportedCompositeAlpha);
    ci.presentMode = present;
    ci.clipped = VK_TRUE;
    if (const VkResult r = vkCreateSwapchainKHR(s.device, &ci, nullptr, &s.swapchain); r != VK_SUCCESS) {
        s.swapchain = VK_NULL_HANDLE;
        if (windowGone(r)) return true;
        log::print("vulkan: cannot create the swapchain (%d)", int(r));
        return false;
    }
    vkGetSwapchainImagesKHR(s.device, s.swapchain, &n, nullptr);
    s.swapImages.resize(n);
    vkGetSwapchainImagesKHR(s.device, s.swapchain, &n, s.swapImages.data());
    s.rendered.resize(n);
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (auto& sem : s.rendered) vkCreateSemaphore(s.device, &si, nullptr, &sem);
    s.swapFormat = chosen.format;
    s.swapExtent = extent;
    static const char* kModeNames[] = {"immediate", "mailbox", "fifo", "fifo-relaxed"};
    log::print("vulkan: swapchain %ux%u, %u images, format %d, present %s", extent.width, extent.height, n,
               int(chosen.format), int(present) < 4 ? kModeNames[present] : "?");
    return true;
}

void destroyTarget() {
    if (gHooks.release && s.device) gHooks.release(false);
    freeImage(s.pair);
    if (s.overlayFramebuffer) vkDestroyFramebuffer(s.device, s.overlayFramebuffer, nullptr);
    s.overlayFramebuffer = VK_NULL_HANDLE;
    freeImage(s.target);
}

bool createTarget() {
    if (!makeImage(s.target, s.targetW, s.targetH,
                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        return false;
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = s.overlayPass;
    fi.attachmentCount = 1;
    fi.pAttachments = &s.target.view;
    fi.width = uint32_t(s.targetW);
    fi.height = uint32_t(s.targetH);
    fi.layers = 1;
    return vkCreateFramebuffer(s.device, &fi, nullptr, &s.overlayFramebuffer) == VK_SUCCESS;
}

VkShaderModule shader(const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = bytes;
    ci.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    vkCreateShaderModule(s.device, &ci, nullptr, &m);
    return m;
}

bool createOverlayPipeline() {
    VkAttachmentDescription a{};
    a.format = VK_FORMAT_R8G8B8A8_UNORM;
    a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    a.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &a;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    if (vkCreateRenderPass(s.device, &rp, nullptr, &s.overlayPass) != VK_SUCCESS) return false;

    VkSamplerCreateInfo sa{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sa.magFilter = sa.minFilter = VK_FILTER_LINEAR;
    sa.addressModeU = sa.addressModeV = sa.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sa.maxLod = 1;
    vkCreateSampler(s.device, &sa, nullptr, &s.sampler);
    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, &s.sampler};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 1;
    dl.pBindings = &binding;
    vkCreateDescriptorSetLayout(s.device, &dl, nullptr, &s.setLayout);
    VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = 1;
    dp.poolSizeCount = 1;
    dp.pPoolSizes = &ps;
    vkCreateDescriptorPool(s.device, &dp, nullptr, &s.descriptorPool);
    VkDescriptorSetAllocateInfo da{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    da.descriptorPool = s.descriptorPool;
    da.descriptorSetCount = 1;
    da.pSetLayouts = &s.setLayout;
    vkAllocateDescriptorSets(s.device, &da, &s.set);
    VkPushConstantRange pc{VK_SHADER_STAGE_VERTEX_BIT, 0, 16};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &s.setLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pc;
    vkCreatePipelineLayout(s.device, &pl, nullptr, &s.pipelineLayout);

    VkShaderModule vs = shader(kOverlayVert, sizeof kOverlayVert), fs = shader(kOverlayFrag, sizeof kOverlayFrag);
    VkPipelineShaderStageCreateInfo stages[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                                 {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs;
    stages[1].pName = "main";
    VkVertexInputBindingDescription vb{0, sizeof(ImDrawVert), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription va[3] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(ImDrawVert, pos))},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(ImDrawVert, uv))},
        {2, 0, VK_FORMAT_R8G8B8A8_UNORM, uint32_t(offsetof(ImDrawVert, col))},
    };
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = 1;
    vi.pVertexBindingDescriptions = &vb;
    vi.vertexAttributeDescriptionCount = 3;
    vi.pVertexAttributeDescriptions = va;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cb{};
    cb.blendEnable = VK_TRUE;
    cb.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    cb.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cb.colorBlendOp = VK_BLEND_OP_ADD;
    cb.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cb.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cb.alphaBlendOp = VK_BLEND_OP_ADD;
    cb.colorWriteMask = 0xf;
    VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    bs.attachmentCount = 1;
    bs.pAttachments = &cb;
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vi;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &bs;
    gp.pDynamicState = &ds;
    gp.layout = s.pipelineLayout;
    gp.renderPass = s.overlayPass;
    const bool ok = vkCreateGraphicsPipelines(s.device, VK_NULL_HANDLE, 1, &gp, nullptr, &s.pipeline) == VK_SUCCESS;
    vkDestroyShaderModule(s.device, vs, nullptr);
    vkDestroyShaderModule(s.device, fs, nullptr);
    return ok;
}

// Waits until every submitted frame has finished on the GPU.
void waitFrames() {
    VkFence fences[internal::kMaxFramesInFlight];
    uint32_t n = 0;
    for (const Slot& slot : s.slots)
        if (slot.fence) fences[n++] = slot.fence;
    if (n) vkWaitForFences(s.device, n, fences, VK_TRUE, UINT64_MAX);
}

void drawOverlay(VkCommandBuffer cmd, ImDrawData* d, Slot& slot) {
    if (!d || d->TotalVtxCount == 0 || !s.font.image || s.font.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) return;
    const VkDeviceSize vbytes = VkDeviceSize(d->TotalVtxCount) * sizeof(ImDrawVert);
    const VkDeviceSize ibytes = VkDeviceSize(d->TotalIdxCount) * sizeof(ImDrawIdx);
    Buffer &vertices = slot.vertices, &indices = slot.indices;  // this slot's previous frame has finished with them
    if (vertices.size < vbytes) {
        freeBuffer(vertices);
        if (!makeBuffer(vertices, vbytes * 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return;
    }
    if (indices.size < ibytes) {
        freeBuffer(indices);
        if (!makeBuffer(indices, ibytes * 2, VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) return;
    }
    auto* vdst = static_cast<ImDrawVert*>(vertices.mapped);
    auto* idst = static_cast<ImDrawIdx*>(indices.mapped);
    for (int n = 0; n < d->CmdListsCount; ++n) {
        const ImDrawList* l = d->CmdLists[n];
        std::memcpy(vdst, l->VtxBuffer.Data, size_t(l->VtxBuffer.Size) * sizeof(ImDrawVert));
        std::memcpy(idst, l->IdxBuffer.Data, size_t(l->IdxBuffer.Size) * sizeof(ImDrawIdx));
        vdst += l->VtxBuffer.Size;
        idst += l->IdxBuffer.Size;
    }
    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rb.renderPass = s.overlayPass;
    rb.framebuffer = s.overlayFramebuffer;
    rb.renderArea.extent = {uint32_t(s.targetW), uint32_t(s.targetH)};
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipelineLayout, 0, 1, &s.set, 0, nullptr);
    VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &vertices.buffer, &zero);
    vkCmdBindIndexBuffer(cmd, indices.buffer, 0, sizeof(ImDrawIdx) == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
    VkViewport v{0, 0, float(s.targetW), float(s.targetH), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &v);
    const float scale[2] = {2.0f / d->DisplaySize.x, 2.0f / d->DisplaySize.y};
    const float push[4] = {scale[0], scale[1], -1.0f - d->DisplayPos.x * scale[0], -1.0f - d->DisplayPos.y * scale[1]};
    vkCmdPushConstants(cmd, s.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof push, push);
    // the overlay is laid out in target pixels (DisplaySize = target size, FramebufferScale 1)
    int vofs = 0, iofs = 0;
    for (int n = 0; n < d->CmdListsCount; ++n) {
        const ImDrawList* l = d->CmdLists[n];
        for (const ImDrawCmd& c : l->CmdBuffer) {
            if (c.UserCallback) continue;
            const float x0 = std::max(c.ClipRect.x - d->DisplayPos.x, 0.0f), y0 = std::max(c.ClipRect.y - d->DisplayPos.y, 0.0f);
            const float x1 = std::min(c.ClipRect.z - d->DisplayPos.x, float(s.targetW)),
                        y1 = std::min(c.ClipRect.w - d->DisplayPos.y, float(s.targetH));
            if (x1 <= x0 || y1 <= y0) continue;
            VkRect2D sc{{int32_t(x0), int32_t(y0)}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
            vkCmdSetScissor(cmd, 0, 1, &sc);
            vkCmdDrawIndexed(cmd, c.ElemCount, 1, c.IdxOffset + uint32_t(iofs), int32_t(c.VtxOffset) + vofs, 0);
        }
        vofs += l->VtxBuffer.Size;
        iofs += l->IdxBuffer.Size;
    }
    vkCmdEndRenderPass(cmd);
}
}  // namespace

// The largest picture of the wanted shape in a window
static void fitTarget(int& width, int& height) {
    if (s.shape > 0) {
        const int w = width, h = height;
        width = std::min(w, int(std::lround(h * s.shape)));
        height = std::min(h, int(std::lround(w / s.shape)));
    }
    width = std::max(width, 16);
    height = std::max(height, 16);
}

bool init(const Options& o) {
    s = State{};
    s.window = o.window;
    s.vsync = o.vsync;
    s.targetW = std::max(o.width, 16);
    s.targetH = std::max(o.height, 16);
    std::vector<const char*> exts;
    if (s.window) {
        unsigned n = 0;
        SDL_Vulkan_GetInstanceExtensions(s.window, &n, nullptr);
        exts.resize(n);
        SDL_Vulkan_GetInstanceExtensions(s.window, &n, exts.data());
    }
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Full Spectrum Warrior";
    app.pEngineName = "FSWLauncher";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ii{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ii.pApplicationInfo = &app;
#ifdef __APPLE__
    // SDL supplies the Metal surface extensions. The Vulkan loader hides
    // portability drivers such as MoltenVK unless the instance opts in.
    exts.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
    exts.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
    ii.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif
    ii.enabledExtensionCount = uint32_t(exts.size());
    ii.ppEnabledExtensionNames = exts.data();
    if (o.vr) xr::start();
    if (xr::instance(ii, &s.instance) != VK_SUCCESS) {
        if (o.vr) { xr::stop(); auto flat = o; flat.vr = false; return init(flat); }
        log::print("vulkan: no instance: null display");
        s.instance = VK_NULL_HANDLE;
        return !s.window;  // headless runs go on without a device
    }
    if (s.window && !SDL_Vulkan_CreateSurface(s.window, s.instance, &s.surface)) {
        log::print("vulkan: no surface (%s)", SDL_GetError());
        return false;
    }
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(s.instance, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    vkEnumeratePhysicalDevices(s.instance, &n, devices.data());
    auto headsetGPU = xr::physical(s.instance);
    int best = -1;
    for (VkPhysicalDevice d : devices) {
        if (headsetGPU && d != headsetGPU) continue;
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qs(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
        for (uint32_t q = 0; q < qn; ++q) {
            if (!(qs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            VkBool32 present = VK_TRUE;
            if (s.surface) vkGetPhysicalDeviceSurfaceSupportKHR(d, q, s.surface, &present);
            if (!present) continue;
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(d, &p);
            const int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
                              : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                              : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
            if (score > best) {
                best = score;
                s.physical = d;
                s.queueFamily = q;
                s.deviceName = p.deviceName;
                s.timestampMs = p.limits.timestampPeriod * 1e-6;
                const unsigned bits = qs[q].timestampValidBits;
                s.timestampMask = bits ? UINT64_MAX >> (64 - bits) : 0;
            }
            break;
        }
    }
    if (!s.physical) {
        if (o.vr) { shutdown(); auto flat = o; flat.vr = false; return init(flat); }
        log::print("vulkan: no usable device%s", s.window ? "" : ": null display");
        return !s.window;
    }
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = s.queueFamily;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    const char* deviceExts[4]{};
    uint32_t deviceExtCount = 0;
    if (s.surface) deviceExts[deviceExtCount++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    // Not every driver has all of Vulkan (MoltenVK on Metal): one that says so with this extension tells what it leaves out,
    // and is asked for everything it does have.
    PortabilitySubset subset;
    bool partial = false;
    {
        uint32_t count = 0;
        vkEnumerateDeviceExtensionProperties(s.physical, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> supported(count);
        vkEnumerateDeviceExtensionProperties(s.physical, nullptr, &count, supported.data());
        const auto has = [&](const char* name) {
            return std::any_of(supported.begin(), supported.end(),
                               [&](const auto& e) { return !std::strcmp(e.extensionName, name); });
        };
        partial = has(kPortabilitySubset);
        if (partial) {
            deviceExts[deviceExtCount++] = kPortabilitySubset;  // mandatory where it is listed
            VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &subset};
            vkGetPhysicalDeviceFeatures2(s.physical, &features);
        }
        s.fans = !partial || subset.triangleFans;
        if (fsw::DevSwitch("FSW_DEV_NO_FANS")) s.fans = false;
        if (!s.fans) log::print("vulkan: triangle fans as lists");
        s.depthResolve = o.vr && has(VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME) && has(VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME);
        if (s.depthResolve) {
            deviceExts[deviceExtCount++] = VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME;
            deviceExts[deviceExtCount++] = VK_KHR_DEPTH_STENCIL_RESOLVE_EXTENSION_NAME;
        }
    }
    // Both eyes in one pass (stereo::second): core in Vulkan 1.1, still a feature to ask for. FSW_VR_ONE_PASS=0 / 1
    // overrides the choice, which is on for the headsets' own tile GPUs.
    VkPhysicalDeviceMultiviewFeatures multiview{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
    if (o.vr) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(s.physical, &props);
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &multiview};
        if (props.apiVersion >= VK_API_VERSION_1_1) vkGetPhysicalDeviceFeatures2(s.physical, &features);
        const char* wish = std::getenv("FSW_VR_ONE_PASS");
        s.multiview = multiview.multiview && (wish && *wish ? *wish != '0' : internal::tileVendor(props.vendorID) || fsw::DevSwitch("FSW_DEV_QUEST"));
        multiview = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
        multiview.multiview = s.multiview;
    }
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    if (s.multiview) di.pNext = &multiview;
    if (partial) subset.pNext = const_cast<void*>(di.pNext), di.pNext = &subset;
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = deviceExtCount;
    di.ppEnabledExtensionNames = deviceExts;
    VkPhysicalDeviceFeatures available{}, enabled{};
    vkGetPhysicalDeviceFeatures(s.physical, &available);
    enabled.samplerAnisotropy = available.samplerAnisotropy;
    enabled.textureCompressionBC = available.textureCompressionBC;
    enabled.sampleRateShading = available.sampleRateShading;  // vk_gpu
    enabled.independentBlend = available.independentBlend;  // separate write mask and blend for the frame's alpha copy
    s.indirect = available.multiDrawIndirect && available.drawIndirectFirstInstance;
    enabled.multiDrawIndirect = enabled.drawIndirectFirstInstance = s.indirect;
    di.pEnabledFeatures = &enabled;
    if (xr::device(s.physical, di, &s.device) != VK_SUCCESS) {
        if (o.vr) { shutdown(); auto flat = o; flat.vr = false; return init(flat); }
        log::print("vulkan: cannot create the device");
        return false;
    }
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(s.physical, &props);
    s.tiler = internal::tileVendor(props.vendorID) || fsw::DevSwitch("FSW_DEV_QUEST");
    if (const char* value = std::getenv("FSW_VK_TILER")) {
        if (!std::strcmp(value, "0")) s.tiler = false;
        if (!std::strcmp(value, "1")) s.tiler = true;
    }
    xr::dynamicEyesOffered = s.tiler;
    log::print("vulkan: tile GPU path %s", s.tiler ? "on" : "off");
    // Several objects in one indirect call: a gain on a desktop. A headset's GPU (Adreno 740) took twice as long for them as
    // for direct draws, so mobile chips get those. FSW_VK_INDIRECT=0 / 1 forces either.
    s.joined = !s.tiler && !fsw::Handheld();
    if (const char* value = std::getenv("FSW_VK_INDIRECT"); value && *value) s.joined = *value != '0';
    log::print("vulkan: %s", s.indirect && s.joined ? "joined draws" : "direct draws");
    if (const char* value = std::getenv("FSW_VK_FRAMES"))
        s.inFlight = std::clamp<uint32_t>(uint32_t(std::atoi(value)), 1, internal::kMaxFramesInFlight);
    bool timestamps = s.timestampMask != 0;
    for (uint32_t i = 0; timestamps && i < s.inFlight; ++i) {
        VkQueryPoolCreateInfo query{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        query.queryType = VK_QUERY_TYPE_TIMESTAMP;
        query.queryCount = profile::enabled ? maxQueries : 2;
        if (vkCreateQueryPool(s.device, &query, nullptr, &s.slots[i].timestamps) != VK_SUCCESS) {
            s.slots[i].timestamps = VK_NULL_HANDLE;
            timestamps = false;
        }
    }
    if (!timestamps)
        for (Slot& slot : s.slots) {
            if (slot.timestamps) vkDestroyQueryPool(s.device, slot.timestamps, nullptr);
            slot.timestamps = VK_NULL_HANDLE;
        }
    log::print("vulkan: vendor %04x device %04x driver %08x API %u.%u timestamps %s, %u frames in flight",
               props.vendorID, props.deviceID, props.driverVersion, VK_VERSION_MAJOR(props.apiVersion),
               VK_VERSION_MINOR(props.apiVersion), timestamps ? "on" : "unavailable", s.inFlight);
    vkGetDeviceQueue(s.device, s.queueFamily, 0, &s.queue);
    xr::bind(s.instance, s.physical, s.device, s.queueFamily, s.multiview);
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pi.queueFamilyIndex = s.queueFamily;
    vkCreateCommandPool(s.device, &pi, nullptr, &s.pool);
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = s.pool;
    ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ca.commandBufferCount = 1;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (uint32_t i = 0; i < s.inFlight; ++i) {
        Slot& slot = s.slots[i];
        vkAllocateCommandBuffers(s.device, &ca, &slot.cmd);
        vkAllocateCommandBuffers(s.device, &ca, &slot.rest);
        vkCreateFence(s.device, &fi, nullptr, &slot.fence);
        vkCreateSemaphore(s.device, &si, nullptr, &slot.acquired);
    }
    vkAllocateCommandBuffers(s.device, &ca, &s.readbackCmd);
    vkCreateFence(s.device, &fi, nullptr, &s.readbackFence);
    if (s.window) {
        int w, h;
        SDL_Vulkan_GetDrawableSize(s.window, &w, &h);
        s.targetW = w;
        s.targetH = h;
    }
    s.shape = o.shape;
    s.windowW = s.targetW;
    s.windowH = s.targetH;
    fitTarget(s.targetW, s.targetH);
    if (stereo::enabled) xr::targetSize(s.targetW,s.targetH);
    if (!createOverlayPipeline() || !createTarget() || !createSwapchain()) {
        log::print("vulkan: setup failed");
        return false;
    }
    s.null = false;
    latencyStart();
    log::print("vulkan: device %s, target %dx%d%s", s.deviceName.c_str(), s.targetW, s.targetH, s.window ? "" : " (headless)");
    return true;
}

void shutdown() {
    gHeadsetLog.close();
    if (s.device) vkDeviceWaitIdle(s.device);
    xr::stop();
    if (s.device) {
        latencyStop();
        if (gHooks.release) gHooks.release(true);
        destroySwapchain();
        destroyTarget();
        freeImage(s.picture);
        freeImage(s.font);
        freeBuffer(s.pictureStaging);
        freeBuffer(s.fontStaging);
        for (Slot& slot : s.slots) {
            freeBuffer(slot.vertices);
            freeBuffer(slot.indices);
            if (slot.acquired) vkDestroySemaphore(s.device, slot.acquired, nullptr);
            if (slot.timestamps) vkDestroyQueryPool(s.device, slot.timestamps, nullptr);
            if (slot.fence) vkDestroyFence(s.device, slot.fence, nullptr);
        }
        if (s.readbackFence) vkDestroyFence(s.device, s.readbackFence, nullptr);
        if (s.pipeline) vkDestroyPipeline(s.device, s.pipeline, nullptr);
        if (s.pipelineLayout) vkDestroyPipelineLayout(s.device, s.pipelineLayout, nullptr);
        if (s.descriptorPool) vkDestroyDescriptorPool(s.device, s.descriptorPool, nullptr);
        if (s.setLayout) vkDestroyDescriptorSetLayout(s.device, s.setLayout, nullptr);
        if (s.sampler) vkDestroySampler(s.device, s.sampler, nullptr);
        if (s.overlayPass) vkDestroyRenderPass(s.device, s.overlayPass, nullptr);
        if (s.pool) vkDestroyCommandPool(s.device, s.pool, nullptr);
        vkDestroyDevice(s.device, nullptr);
    }
    if (s.surface) vkDestroySurfaceKHR(s.instance, s.surface, nullptr);
    if (s.instance) vkDestroyInstance(s.instance, nullptr);
    s = State{};
}

bool isNull() { return s.null; }

// (whole blocks of pixels, never less than asked for)
static int eyePart(int size) { return s.eyes < EyeScale::full ? std::min(size, (size * s.eyes / 100 + 15) & ~15) : size; }
namespace internal {
// Reserve the last query for frame completion even on unusually long lists.
void endPass(VkCommandBuffer cmd, Pass pass) {
    Slot& slot = s.slots[s.slot];
    if (!profile::enabled || !slot.timestamps || slot.queries >= maxQueries - 1) return;
    slot.passes[slot.queries] = pass;
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, slot.timestamps, slot.queries++);
}

const Context* context() {
    if (s.null || !s.device) return nullptr;
    gContext.slot = s.slot;
    gContext.queueFamily = s.queueFamily;
    gContext.tiler = s.tiler;
    gContext.depthResolve = s.depthResolve;
    gContext.picture = s.pictureShown && s.picture.image;
    gContext.physical = s.physical;
    gContext.device = s.device;
    gContext.targetFormat = VK_FORMAT_R8G8B8A8_UNORM;
    gContext.targetImage = s.target.image;
    gContext.targetView = s.target.view;
    gContext.targetW = s.targetW;
    gContext.targetH = s.targetH;
    gContext.multiview = s.multiview;
    gContext.indirect = s.indirect;
    gContext.joined = s.joined;
    gContext.fans = s.fans;
    gContext.views = 1;
    gContext.imageW = s.targetW;
    gContext.imageH = s.targetH;
    if (s.both.image) {
        gContext.views = 2;
        gContext.targetImage = s.both.view ? s.both.image : s.pair.image;
        gContext.targetView = s.both.view ? s.both.view : s.pair.view;
        gContext.imageW = s.both.width;
        gContext.imageH = s.both.height;
        gContext.targetW = eyePart(s.both.width);
        gContext.targetH = eyePart(s.both.height);
    }
    return &gContext;
}
int eyePercent() {
    if (devSwitches & 0x2000000) return EyeScale::least;
    // (a held picture is measured at its full size)
    if (!s.tiler || !xr::preferences.dynamicEyes || gHeadset.state || (devSwitches & 0x1000000)) return EyeScale::full;
    constexpr int warm[] = {EyeScale::full, 85, EyeScale::least};
    return std::min(s.eyeScale.percent(), warm[xr::heat()]);
}
void shrink(int percent) { s.eyes = percent; }
uint32_t memoryType(uint32_t bits, VkMemoryPropertyFlags want) { return fsw::vk::memoryType(bits, want); }
void inBackground() {
#ifdef __ANDROID__  // (SDL changes nothing there)
    setpriority(PRIO_PROCESS, id_t(gettid()), 10);
#else
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
#endif
}
VkCommandBuffer insert(VkCommandBuffer made) {
    Slot& slot = s.slots[s.slot];
    if (slot.parts.size() != 1) return VK_NULL_HANDLE;  // (once in a frame)
    vkEndCommandBuffer(slot.cmd);
    vkResetCommandBuffer(slot.rest, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(slot.rest, &bi);
    slot.parts = {slot.cmd, made, slot.rest};
    return slot.rest;
}
void setHooks(const Hooks& hooks) { gHooks = hooks; }
const Hooks& hooks() { return gHooks; }
}  // namespace internal
const std::string& deviceName() { return s.deviceName; }

void targetSize(int* width, int* height) {
    *width = s.targetW;
    *height = s.targetH;
}

void setVsync(bool enabled) {
    if (s.vsync != enabled) s.swapDirty = true;
    s.vsync = enabled;
}

void setShape(double shape) {
    if (s.shape == shape) return;
    s.shape = shape;
    resize(s.windowW, s.windowH);
}

Part picturePart() {
    if (s.null || stereo::enabled || s.windowW <= 0 || s.windowH <= 0) return {};
    const float w = std::min(float(s.targetW) / float(s.windowW), 1.0f), h = std::min(float(s.targetH) / float(s.windowH), 1.0f);
    return {(1 - w) / 2, (1 - h) / 2, w, h};
}

void resize(int width, int height) {
    if (s.null || width <= 0 || height <= 0) return;
    vkDeviceWaitIdle(s.device);
    s.windowW = width;
    s.windowH = height;
    fitTarget(width, height);
    if (stereo::enabled) xr::targetSize(width,height);
    if (width != s.targetW || height != s.targetH) {
        destroyTarget();
        s.targetW = width;
        s.targetH = height;
        createTarget();
    }
    destroySwapchain();
    createSwapchain();
}

// Android gives an app that comes back from behind another one a new window. What was made for the old one stays black.
static void renewSurface() {
    vkDeviceWaitIdle(s.device);
    destroySwapchain();
    if (s.surface) vkDestroySurfaceKHR(s.instance, s.surface, nullptr);
    s.surface = VK_NULL_HANDLE;
    s.surfaceLost = !SDL_Vulkan_CreateSurface(s.window, s.instance, &s.surface);  // no window yet: with a later frame
}

std::vector<uint32_t> convertPSMCT16(const uint16_t* pixels, int count) {
    std::vector<uint32_t> out(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const uint16_t v = pixels[i];
        // 5 -> 8 bits as the GS expands PSMCT16 (value << 3)
        const uint32_t r = (v & 0x1fu) << 3, g = ((v >> 5) & 0x1fu) << 3, b = ((v >> 10) & 0x1fu) << 3;
        out[size_t(i)] = r | g << 8 | b << 16 | 0xff000000u;
    }
    return out;
}

void displayRect(int tw, int th, int* x, int* y, int* w, int* h) {
    // 4:3: pillar-box on wide targets, letter-box on tall ones
    if (int64_t(tw) * 3 >= int64_t(th) * 4) {
        *h = th;
        *w = int((int64_t(th) * 4 + 1) / 3);
    } else {
        *w = tw;
        *h = int((int64_t(tw) * 3 + 2) / 4);
    }
    *x = (tw - *w) / 2;
    *y = (th - *h) / 2;
}

void setDisplayPicture(const uint32_t* rgba, int width, int height) {
    if (s.null) return;
    if (!rgba) {
        s.pictureShown = false;
        return;
    }
    if (s.picture.width != width || s.picture.height != height) {
        vkDeviceWaitIdle(s.device);
        freeImage(s.picture);
        freeBuffer(s.pictureStaging);
        if (!makeImage(s.picture, width, height, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT) ||
            !makeBuffer(s.pictureStaging, VkDeviceSize(width) * height * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
            return;
    } else {
        waitFrames();  // the staging buffer may be in use
    }
    std::memcpy(s.pictureStaging.mapped, rgba, size_t(width) * height * 4);
    s.pictureDirty = true;
    s.pictureShown = true;
}

void setOverlayFont(const unsigned char* rgba, int width, int height) {
    if (s.null) return;
    vkDeviceWaitIdle(s.device);
    freeImage(s.font);
    freeBuffer(s.fontStaging);
    if (!makeImage(s.font, width, height, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT) ||
        !makeBuffer(s.fontStaging, VkDeviceSize(width) * height * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
        return;
    std::memcpy(s.fontStaging.mapped, rgba, size_t(width) * height * 4);
    s.fontDirty = true;
    VkDescriptorImageInfo info{s.sampler, s.font.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = s.set;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &info;
    vkUpdateDescriptorSets(s.device, 1, &w, 0, nullptr);
}

static bool needsNewSwapchain(VkResult result) {
#ifdef __ANDROID__
    // Android reports SUBOPTIMAL on every frame when the compositor rotates the
    // image. SDL size events already rebuild the swapchain on window changes.
    return result == VK_ERROR_OUT_OF_DATE_KHR;
#else
    return result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR;
#endif
}

FrameTiming timing() { return s.timing; }

// `target`: the headset image to draw (none: the window alone), with stereo::second set both its layers in one pass;
// `mirror`: the frame's last picture, the one that the window shows as well
static bool submit(ImDrawData* overlay, double workMs, Clock::time_point presentAt, const xr::EyeImage& target = {},
                   bool mirror = true) {
    if (s.null) {
        // No upload pass will consume the retired handles on a null display.
        render::Textures().takeDestroyed();
        render::Meshes().takeDestroyed();
        return true;
    }
    const auto begin = Clock::now();
    const VkImage eye = target.image;
    if (s.start == Clock::time_point{}) s.start = begin;
    // The slot's previous frame (two frames back with two in flight) must have finished: its command buffer, buffers,
    // descriptor pools and queries are reused now. The other slot's frame may still be on the GPU.
    Slot& slot = s.slots[s.slot];
    standstill::at("the GPU: the picture before the last");
    vkWaitForFences(s.device, 1, &slot.fence, VK_TRUE, UINT64_MAX);
    standstill::at("recording");
    if (eye) gHeadset.waitedMs += Milliseconds(Clock::now() - begin).count();
    latencyDone(slot);
    double gpu[5]{};
    // Read that submission's queries only after its normal fence. No profiling stall.
    if (slot.timestamps && slot.submitted) {
        uint64_t ticks[maxQueries];
        if (vkGetQueryPoolResults(s.device, slot.timestamps, 0, slot.queries, sizeof ticks, ticks, sizeof(uint64_t),
                                  VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            const double ms = double((ticks[slot.queries - 1] - ticks[0]) & s.timestampMask) * s.timestampMs;
            if (vkgs::dynamicResolution()) vkgs::recordRenderTime(float(ms * 0.001));
            if (vkgpu::dynamicResolution()) vkgpu::recordRenderTime(float(ms * 0.001));
            if (profile::enabled)
                for (uint32_t i = 1; i < slot.queries; ++i)
                    gpu[int(slot.passes[i])] += double((ticks[i] - ticks[i - 1]) & s.timestampMask) * s.timestampMs;
            s.gpuMs += ms;
            ++s.gpuSamples;
            if (slot.eyes) s.eyeScale.measured(ms, slot.eyes, double(gHeadset.period) * 1e-6);
            if (slot.costs >= 0) {
                auto& h = gHeadset;
                h.gpuMs += ms;
                for (int i = 0; i < HeadsetCosts::passes; ++i) h.pass[i] += gpu[i];
                if (slot.lastView) {
                    auto& costs = h.costs[slot.costs];
                    costs.gpu.push_back(float(h.gpuMs));
                    costs.cycles += h.gpuMs * h.clock;
                    if (slot.eyes) ++costs.eyes[slot.eyes];
                    for (int i = 0; i < HeadsetCosts::passes; ++i) costs.pass[i] += h.pass[i], h.pass[i] = 0;
                    h.gpuMs = 0;
                }
            }
        }
    }
    slot.costs = -1;
    slot.eyes = 0;
    s.eyes = EyeScale::full;
    if (s.surfaceLost) renewSurface();
    if (s.swapDirty && !s.surfaceLost) {
        s.swapDirty = false;
        resize(s.windowW, s.windowH);
    }
    uint32_t imageIndex = UINT32_MAX;
    // The compositor sets the pace in XR. An occluded, slower or suspended
    // desktop mirror must never make xrEndFrame miss its display interval.
    bool showWindow = mirror && s.swapchain && !s.both.view;
    if (eye && fsw::Handheld()) showWindow = false;
    if (showWindow) {
        const VkResult r = vkAcquireNextImageKHR(s.device, s.swapchain, eye ? 0 : UINT64_MAX,
                                                 slot.acquired, VK_NULL_HANDLE, &imageIndex);
        if (eye && (r == VK_NOT_READY || r == VK_TIMEOUT)) {
            imageIndex = UINT32_MAX;
        } else if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) {
            s.swapDirty = true;
            windowGone(r);
            imageIndex = UINT32_MAX;
        } else if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
            log::print("vulkan: acquire failed (%d)", int(r));
            return r != VK_ERROR_DEVICE_LOST;
        } else if (needsNewSwapchain(r)) {
            s.swapDirty = true;
        }
    }
    vkResetFences(s.device, 1, &slot.fence);
    slot.begin = begin;
    VkCommandBuffer cmd = slot.cmd;
    slot.parts = {cmd};
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    const auto recording = Clock::now();
    if (s.inFlight > 1) {
        // The GPU runs the frames one after the other, as with one frame in flight: everything this frame does waits
        // for everything the previous one did (the target, depth, effect targets and textures are shared by both).
        VkMemoryBarrier all{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        all.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        all.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &all, 0,
                             nullptr, 0, nullptr);
    }
    if (slot.timestamps) {
        slot.queries = 1;
        vkCmdResetQueryPool(cmd, slot.timestamps, 0, profile::enabled ? maxQueries : 2);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, slot.timestamps, 0);
    }
    if (gHooks.prepare) gHooks.prepare(cmd);
    if (s.pictureDirty) {
        upload(cmd, s.picture, s.pictureStaging, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        s.pictureDirty = false;
    }
    if (s.fontDirty) {
        upload(cmd, s.font, s.fontStaging, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        s.fontDirty = false;
    }
    Image& canvas = s.both.image ? s.pair : s.target;
    const bool direct = s.both.view;  // nothing between the passes and the runtime's image
    if (!s.both.image && (s.pictureShown || !gHooks.clearsColour || !gHooks.clearsColour())) {
        transition(cmd, s.target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue black{{0, 0, 0, 1}};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd, s.target.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    }
    if (!s.both.image && s.pictureShown && s.picture.image) {
        int x, y, w, h;
        displayRect(s.targetW, s.targetH, &x, &y, &w, &h);
        VkImageBlit b{};
        b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[1] = {s.picture.width, s.picture.height, 1};
        b.dstOffsets[0] = {x, y, 0};
        b.dstOffsets[1] = {x + w, y + h, 1};
        vkCmdBlitImage(cmd, s.picture.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s.target.image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    }
    if (gHooks.draw) {
        if (!direct) transition(cmd, canvas, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        internal::endPass(cmd, internal::Pass::Upload);
        gHooks.draw(cmd);
        cmd = slot.parts.back();
    }
    if (overlay && overlay->TotalVtxCount > 0 && !s.both.image) {
        transition(cmd, s.target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        drawOverlay(cmd, overlay, slot);
    }
    if (!direct) transition(cmd, canvas, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (eye && !direct) {
        const uint32_t layers = canvas.layers;
        barrier(cmd, eye, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, target.layer, layers);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,layers};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,target.layer,layers};
        blit.srcOffsets[1] = {canvas.width,canvas.height,1};
        blit.dstOffsets[1] = {target.width,target.height,1};
        vkCmdBlitImage(cmd, canvas.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, eye,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        barrier(cmd, eye, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, target.layer, layers);
    }
    if (imageIndex != UINT32_MAX) {
        VkImage swap = s.swapImages[imageIndex];
        barrier(cmd, swap, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageBlit b{};
        b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcSubresource.baseArrayLayer = canvas.layers - 1;  // (of both eyes the right one, as with a pass for each)
        b.srcOffsets[1] = {s.both.image ? eyePart(canvas.width) : canvas.width, s.both.image ? eyePart(canvas.height) : canvas.height, 1};
        const Part part = picturePart();
        const auto place = [&](float x, float y) {
            return VkOffset3D{int32_t(std::lround(x * float(s.swapExtent.width))), int32_t(std::lround(y * float(s.swapExtent.height))), 0};
        };
        b.dstOffsets[0] = place(part.x, part.y);
        b.dstOffsets[1] = place(part.x + part.width, part.y + part.height);
        b.dstOffsets[1].z = 1;
        if (part.width < 1 || part.height < 1) {
            const VkClearColorValue black{{0, 0, 0, 1}};
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(cmd, swap, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
            barrier(cmd, swap, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        }
        vkCmdBlitImage(cmd, canvas.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, swap, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &b, VK_FILTER_NEAREST);
        barrier(cmd, swap, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    }
    if (slot.timestamps) {
        slot.passes[slot.queries] = internal::Pass::Output;
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, slot.timestamps, slot.queries++);
    }
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    si.commandBufferCount = uint32_t(slot.parts.size());
    si.pCommandBuffers = slot.parts.data();
    if (imageIndex != UINT32_MAX) {
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &slot.acquired;
        si.pWaitDstStageMask = &waitStage;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &s.rendered[imageIndex];
    }
    const auto submitted = std::chrono::steady_clock::now();
    standstill::at("submit");
    if (vkQueueSubmit(s.queue, 1, &si, slot.fence) != VK_SUCCESS) {
        log::print("vulkan: submit failed");
        return false;
    }
    const auto queued = Clock::now();
    standstill::at("after the submit");
    slot.submitted = true;
    if (eye) {
        slot.eyes = s.both.image ? s.eyes : 0;
        slot.costs = gHeadset.state;
        slot.lastView = mirror;
        gHeadset.recordMs += Milliseconds(queued - recording).count();
    }
    latencyWatch(slot);
    if ((vkgs::dynamicResolution() || vkgpu::dynamicResolution()) && !slot.timestamps) {
        // Measure completion separately from present blocking and the PAL tick pacer.
        if (vkWaitForFences(s.device, 1, &slot.fence, VK_TRUE, UINT64_MAX) != VK_SUCCESS) return false;
        const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - submitted).count();
        if (vkgs::dynamicResolution()) vkgs::recordRenderTime(seconds);
        if (vkgpu::dynamicResolution()) vkgpu::recordRenderTime(seconds);
    }
    s.rendered_once = true;
    s.slot = (s.slot + 1) % s.inFlight;
    Clock::duration pacing{};
    if (presentAt != Clock::time_point{}) {
        static FramePacer timer;
        const auto start = Clock::now();
        timer.WaitUntil(presentAt);
        pacing = Clock::now() - start;
    }
    if (imageIndex != UINT32_MAX) {
        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &s.rendered[imageIndex];
        pi.swapchainCount = 1;
        pi.pSwapchains = &s.swapchain;
        pi.pImageIndices = &imageIndex;
        const VkResult r = vkQueuePresentKHR(s.queue, &pi);
        if (windowGone(r) || needsNewSwapchain(r)) s.swapDirty = true;
    }
    const auto end = Clock::now();
    if (profile::enabled) {
        using namespace profile;
        const auto stats = vkgs::lastFrameStats();
        log::print("profile: frame %.4f tick %.4f script %.4f decisions %.4f soldier %.4f list %.4f poses %.4f "
                   "cull %.4f light %.4f shadow %.4f particles %.4f audio %.4f video %.4f record %.4f submit %.4f "
                   "wait %.4f upload %.4f scene %.4f fx %.4f remap %.4f output %.4f draws %u sets %u lanes %u discard %u "
                   "pipelines %u vertices %u objects %u hidden %u finer %u walls %.4f volumes %u behind %u "
                   "pairs %.4f placing %.4f casting %.4f mission %d",
                   Milliseconds(end - (s.previous == Clock::time_point{} ? begin : s.previous)).count(),
                   ms[Tick], ms[Script], ms[Decisions], ms[Soldier], ms[List], ms[Poses], ms[Cull], ms[Lighting],
                   ms[Shadows], ms[Particles], ms[Audio], ms[Video], Milliseconds(submitted - recording).count(),
                   Milliseconds(queued - submitted).count(), Milliseconds(recording - begin + (end - queued - pacing)).count(),
                   gpu[0], gpu[1], gpu[2], gpu[3], gpu[4], stats.draws, stats.textureSets, stats.lanes,
                   stats.discardDraws, stats.pipelines, stats.vertices, stats.objects, stats.hidden, stats.finer, stats.hiddenMs,
                   stats.volumes, stats.volumesBehind, ms[Pairs], ms[Placing], ms[Casting], missionTick);
        s.previous = end;
        for (double& value : ms) value = 0;
    }
    if (s.frames || s.timing.fps > 0) s.workMs += workMs;
    s.recordMs += Milliseconds(queued - recording).count();
    s.waitMs += Milliseconds(recording - begin + (end - queued - pacing)).count();
    const double elapsed = Milliseconds(end - s.start).count();
    if (mirror && ++s.frames >= 2 && elapsed >= 2000) {
        const double n = s.frames;
        s.start = end;
        s.timing = {1000 * n / elapsed, elapsed / n, s.recordMs / s.frames, s.waitMs / s.frames,
                    s.gpuSamples ? s.gpuMs / s.gpuSamples : -1, (s.workMs + s.recordMs) / n};
        const auto& t = s.timing;
        const auto stats = vkgs::lastFrameStats();
        log::print("perf: %.2f fps %.2f ms, CPU record+submit %.2f, fence+WSI %.2f, GPU %.2f ms, %u draws %u effects %u texture sets, "
                   "%u discard, %u pipelines%s",
                   t.fps, t.frameMs, t.recordMs, t.waitMs, t.gpuMs, stats.draws, stats.effects, stats.textureSets,
                   stats.discardDraws, stats.pipelines, latencyReport().c_str());
        s.frames = s.gpuSamples = 0;
        s.workMs = s.recordMs = s.waitMs = s.gpuMs = 0;
    }
    return true;
}

// One layer of an image that the last frame drew: its pixels (RGBA) behind what `pixels` has already
static bool readPicture(std::vector<uint8_t>& pixels, VkImage image, VkImageLayout layout, uint32_t layer, int width, int height) {
    waitFrames();
    Buffer readback;
    if (!makeBuffer(readback, VkDeviceSize(width) * height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) return false;
    VkCommandBuffer cmd = s.readbackCmd;
    vkResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    barrier(cmd, image, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layer);
    VkBufferImageCopy c{};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1};
    c.imageExtent = {uint32_t(width), uint32_t(height), 1};
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &c);
    if (layout != VK_IMAGE_LAYOUT_UNDEFINED) barrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout, layer);
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkResetFences(s.device, 1, &s.readbackFence);
    vkQueueSubmit(s.queue, 1, &si, s.readbackFence);
    vkWaitForFences(s.device, 1, &s.readbackFence, VK_TRUE, UINT64_MAX);
    const size_t first = pixels.size(), size = size_t(width) * height * 4;
    pixels.resize(first + size);
    std::memcpy(pixels.data() + first, readback.mapped, size);
    freeBuffer(readback);
    for (size_t i = first + 3; i < pixels.size(); i += 4) pixels[i] = 255;  // the display has no alpha, a viewer of the file does
    return true;
}
// The same as PNG
static bool writePicture(const std::filesystem::path& file, const std::vector<uint8_t>& pixels, int width, int height) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    stbi_write_png_compression_level = 4;  // (stb's default 8 takes seconds for a 4K frame)
    const bool ok = stbi_write_png(file.string().c_str(), width, height, 4, pixels.data(), width * 4) != 0;
    if (ok) log::print("screenshot: %s (%dx%d)", file.string().c_str(), width, height);
    return ok;
}
static bool savePicture(const std::filesystem::path& file, VkImage image, VkImageLayout layout, uint32_t layer, int width,
                        int height) {
    std::vector<uint8_t> pixels;
    return readPicture(pixels, image, layout, layer, width, height) && writePicture(file, pixels, width, height);
}

// The development captures of a headset's eyes: FSW_DEV_XR_FRAMES, FSW_DEV_XR_CAPTURE, or the next frame (saveEyes)
std::string eyeCapture;
void saveEyes(const char* name) { eyeCapture = name; }
static std::vector<uint8_t>* eyeCopy;
void copyEyes(std::vector<uint8_t>* to) { eyeCopy = to; }
static void saveEye(int eye, bool last, VkImage image, VkImageLayout layout, uint32_t layer, int width, int height) {
    if (eyeCopy) {
        readPicture(*eyeCopy, image, layout, layer, width, height);
        if (last) eyeCopy = nullptr;
        return;
    }
    const char* side = eye ? "-right.png" : "-left.png";
    std::string name;
    if (!eyeCapture.empty()) name = eyeCapture + side;
    else if (const int n = xr::captureFrame()) name = "xr-" + std::to_string(n) + side;
    else if (xr::capture()) name = std::string("xr") + side;
    if (last) eyeCapture.clear();
    if (name.empty()) return;
    // (written beside the game: whoever is moving his hands in the picture goes on)
    static std::vector<std::future<void>> writing;
    std::erase_if(writing, [](const auto& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
    if (std::vector<uint8_t> pixels; readPicture(pixels, image, layout, layer, width, height))
        writing.push_back(std::async(std::launch::async, [name, pixels = std::move(pixels), width, height] { writePicture(name, pixels, width, height); }));
}

// Both eyes in one pass, into the runtime's image or through `pair` when that cannot be drawn to or a window mirrors it
// (`image` is left with the size that was drawn of it)
static bool drawTogether(xr::EyeImage& image, double workMs, bool* ok) {
    static const bool noMirror = fsw::Handheld() || fsw::DevSwitch("FSW_DEV_XR_DIRECT");  // (a headset's own window shows nothing)
    if (s.swapchain && !noMirror) image.view = VK_NULL_HANDLE;
    if (!image.view && (s.pair.width != image.width || s.pair.height != image.height)) {
        waitFrames();
        if (gHooks.release) gHooks.release(false);
        freeImage(s.pair);
        if (!makeImage(s.pair, image.width, image.height, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 2))
            return false;
    }
    s.both = image;
    *ok = submit(nullptr, workMs, {}, image);
    if (const auto* drawn = internal::context()) image.width = drawn->targetW, image.height = drawn->targetH;
    s.both = {};
    if (!*ok) return false;
    for (int i = 0; i < 2; ++i) {
        if (image.view) saveEye(i, i == 1, image.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, uint32_t(i), image.width, image.height);
        else saveEye(i, i == 1, s.pair.image, s.pair.layout, uint32_t(i), image.width, image.height);
    }
    return true;
}

void reportCosts(int state, const char* label) {
    auto& costs = gHeadset.costs[state];
    if (!costs.cpu.empty()) log::print("%s: %s", label, costs.text(double(gHeadset.period) * 1e-6).c_str());
    costs.clear();
}
void measureCosts(int state) {
    auto& h = gHeadset;
    xr::stand(state != 0);
    h.state = std::min(state, Headset::states - 1);
    h.display = 0;
    if (state) return;
    h.costs[0].clear();
    h.since = Clock::now();
}

void logHeadset(const std::filesystem::path& file, const std::string& session) { gHeadsetLog.open(file, session); }
void noteHeadset(const std::string& text) { gHeadsetLog.note(text); }
// What was counted since the last line of the logs
static void logCosts() {
    auto& h = gHeadset;
    if (h.costs[0].interval.size() > 9)
        gHeadsetLog.row(h.views > 1 ? "world" : "theatre", profile::missionTick, h.costs[0].row(double(h.period) * 1e-6), xr::heat(), h.pipelines);
    reportCosts(0, h.views > 1 ? "headset" : "headset theatre");
}

// The frame that just ended, `begin` .. now, with `workMs` of game before it
static void countFrame(int views, double workMs, Clock::time_point begin) {
    auto& h = gHeadset;
    const auto now = Clock::now();
    const auto clock = xr::frameClock();
    h.waitedMs += clock.waitedMs;
    double step = h.display && clock.display > h.display ? double(clock.display - h.display) * 1e-6 : 0;
    const double cpu = workMs + std::max(0., Milliseconds(now - begin).count() - h.waitedMs), record = h.recordMs;
    const unsigned pipelines = vkgs::lastFrameStats().pipelines;
    if (const long shown = clock.period ? std::lround(step * 1e6 / double(clock.period)) : 0; shown > 3 && !h.state && views > 1 && h.views > 1)
        gHeadsetLog.stood(profile::missionTick, shown, cpu, h.cpuMs, pipelines - std::min(pipelines, h.pipelines));
    if (step > 1000) step = 0;  // (nobody wore it)
    h.pipelines = pipelines, h.cpuMs = cpu;
    h.display = clock.display;
    h.period = clock.period;
    h.waitedMs = h.recordMs = 0;
    h.clock = gHeadsetLog.clock();
    if (profile::enabled && clock.period)
        log::print("shown: %ld refreshes after the last picture, work %.3f ms, GPU clock %.0f MHz, eyes %d %%%s",
                   std::lround(step * 1e6 / double(clock.period)), cpu, h.clock, views > 1 ? internal::eyePercent() : 100, xr::dark() ? ", black" : "");
    if (views != h.views && !h.state) {  // the theatre screen and the world are different work
        logCosts();
        h.since = now;
    } else if (h.state >= 0) {
        h.costs[h.state].frame(views == h.views ? step : 0, double(clock.period) * 1e-6, cpu, record);
    }
    h.views = views;
    if (h.state || Milliseconds(now - h.since).count() < 5000) return;
    h.since = now;
    logCosts();
}

double nextHeadsetFrame() { return stereo::enabled ? xr::next() : 0; }
double headsetRefresh() { return stereo::enabled ? xr::refresh() : 0; }
int headsetFrames() { return stereo::enabled ? xr::frames() : 0; }
bool frame(ImDrawData* overlay, double workMs, Clock::time_point presentAt) {
    const auto begin = Clock::now();
    const int views = stereo::enabled ? xr::begin() : 0;
    if (!views) return submit(overlay, workMs, presentAt);
    // One that stays black is drawn all the same: what the change of screens costs is paid with it.
    const bool dark = xr::dark();
    bool rendered = true, ok = true;
    if (views == 2 && xr::together() && !(devSwitches & 1) && !s.pictureShown && gHooks.together && gHooks.together()) {
        auto image = xr::acquireBoth();
        rendered = image.image && drawTogether(image, workMs, &ok);
        if (image.image) xr::release(true);
        xr::end(rendered && ok && !dark, image.width, image.height);
        countFrame(views, workMs, begin);
        return ok;
    }
    for (int i = 0; i < views; ++i) {
        const auto image = xr::acquire(i);
        if (!image.image) { rendered = false; break; }
        ok = submit(stereo::current ? nullptr : overlay, i ? 0 : workMs, {}, image, i == views - 1);
        xr::release(i == views - 1);
        if (!ok) break;
        saveEye(i, i == views - 1, s.target.image, s.target.layout, 0, s.targetW, s.targetH);
    }
    xr::end(rendered && ok && !dark);
    countFrame(views, workMs, begin);
    return ok;
}

bool screenshot(const std::filesystem::path& file) {
    if (s.null || !s.rendered_once) return false;
    return savePicture(file, s.target.image, s.target.layout, 0, s.targetW, s.targetH);
}

bool copyPicture(std::vector<uint8_t>& rgba, int* width, int* height) {
    rgba.clear();
    *width = s.targetW, *height = s.targetH;
    return !s.null && s.rendered_once && readPicture(rgba, s.target.image, s.target.layout, 0, s.targetW, s.targetH);
}
}  // namespace fsw::vk

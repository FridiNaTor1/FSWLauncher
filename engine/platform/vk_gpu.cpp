#include "platform/vk_gpu.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <unordered_map>

#include "platform/dynamic_scale.h"
#include "platform/log.h"
#include "platform/vk_internal.h"
#include "render/gpu.h"

namespace fsw::vkgpu {
namespace {
namespace vi = vk::internal;
using namespace gpu;

constexpr uint32_t kFrames = vi::kMaxFramesInFlight;
constexpr VkDeviceSize kBlock = 64 << 20, kArena = 32 << 20;
constexpr uint32_t kQuads = 16384, kFan = 1024, kQueries = 256;
constexpr VkDeviceSize kUniformRange[kUniformBlocks] = {1024, 1024, 1024, 2304};
constexpr VkMemoryPropertyFlags kHost = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

// Free ranges of a block, joined again when they are given back.
class Ranges {
public:
    explicit Ranges(VkDeviceSize size = 0) { if (size) free_[0] = size; }
    bool Take(VkDeviceSize size, VkDeviceSize align, VkDeviceSize& at) {
        for (auto it = free_.begin(); it != free_.end(); ++it) {
            const VkDeviceSize start = (it->first + align - 1) / align * align, end = it->first + it->second;
            if (start + size > end) continue;
            const VkDeviceSize first = it->first;
            free_.erase(it);
            if (start > first) free_[first] = start - first;
            if (start + size < end) free_[start + size] = end - start - size;
            at = start;
            return true;
        }
        return false;
    }
    void Give(VkDeviceSize at, VkDeviceSize size) {
        auto next = free_.lower_bound(at);
        if (next != free_.end() && at + size == next->first) size += next->second, next = free_.erase(next);
        if (next != free_.begin()) {
            auto before = std::prev(next);
            if (before->first + before->second == at) { before->second += size; return; }
        }
        free_[at] = size;
    }

private:
    std::map<VkDeviceSize, VkDeviceSize> free_;
};

struct Memory { VkDeviceMemory memory = VK_NULL_HANDLE; Ranges ranges; uint32_t type = 0; VkDeviceSize size = 0; };
struct Piece { int block = -1; VkDeviceSize at = 0, size = 0; };

struct HostBuffer { VkBuffer buffer = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; uint8_t* data = nullptr; VkDeviceSize size = 0; };
struct Arena { VkBuffer buffer = VK_NULL_HANDLE; Piece memory; Ranges ranges; };

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE, attachment = VK_NULL_HANDLE;
    Piece memory;
    TextureInfo info;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    bool expand = false;  // the device has no block compression: decoded at the upload
    int samples = 1;
};
// Anti-aliasing: a target of the scene is drawn on this in its place, from the moment a frame clears it until something
// else is written into it. It goes into the texture itself when that is read.
struct Twin {
    Image image;
    bool live = false;   // what is drawn on the target goes here
    bool newer = false;  // than the texture
};
struct Buffer { int arena = -1; VkDeviceSize at = 0, size = 0; };

struct PipelineKey {
    State state;
    Handle program;
    uint16_t layout;
    uint16_t pass;  // kHasDepth, the samples, which stage has the copy of the screen (ProgramInfo::perSample)
    bool operator==(const PipelineKey& o) const { return !std::memcmp(this, &o, sizeof *this); }
};
static_assert(sizeof(PipelineKey) == 24);
struct SetKey {
    std::array<Handle, kTextures> texture;
    std::array<uint32_t, kTextures> sampler;
    bool operator==(const SetKey& o) const { return texture == o.texture && sampler == o.sampler; }
};
struct Hash {
    template <class T>
    size_t operator()(const T& key) const {
        uint32_t words[sizeof(T) / 4];
        std::memcpy(words, &key, sizeof words);
        uint64_t h = 0xcbf29ce484222325;
        for (uint32_t w : words) h = (h ^ w) * 0x100000001b3, h ^= h >> 29;
        return size_t(h);
    }
};

// What the drawing of a frame depends on and changes, besides the frame
struct ImageState {
    VkImageLayout layout, twin;
    bool live, newer;
    bool operator==(const ImageState&) const = default;
};
// A frame's commands, recorded once for all its pictures: only the constants and corners differ between two of them, and those
// lie in the slot's buffers.
struct Recorded {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    uint64_t number = 0, epoch = 0;  // 0: none
    VkBuffer uniforms = VK_NULL_HANDLE, vertices = VK_NULL_HANDLE;
    size_t constants = 0;
    std::vector<ImageState> before, after;
    std::vector<uint32_t> queried;
    Stats stats;
};

struct Slot {
    HostBuffer uniforms, vertices;
    Recorded recorded;
    VkDescriptorSet uniformSet = VK_NULL_HANDLE;
    VkQueryPool queries = VK_NULL_HANDLE;
    std::vector<uint32_t> queried;
    std::vector<HostBuffer> staging;
    std::vector<Image> images;                // retired: free once this slot's frame is done
    std::vector<Buffer> buffers;
    std::vector<VkFramebuffer> framebuffers;
    std::vector<VkDescriptorSet> sets;
    std::vector<VkDescriptorSet> pictureSets;
    std::vector<VkSampler> samplers;
};

struct Module { VkShaderModule vertex = VK_NULL_HANDLE, fragment = VK_NULL_HANDLE; };

struct WholePass { VkRenderPass pass = VK_NULL_HANDLE; VkPipelineLayout layout = VK_NULL_HANDLE; VkPipeline pipeline = VK_NULL_HANDLE; };
enum { kDepthResolve, kDepthScale, kEasu, kWholePasses };

struct State_ {
    VkDevice device = VK_NULL_HANDLE;
    bool registered = false, blocks = false, fans = true;
    float anisotropy = 1;
    int sampleLimit = 1;
    Options options;                          // in use
    // What fills a whole target from one picture: a multisampled depth buffer into its texture, a depth
    // buffer into one of another size, a smaller picture made larger
    WholePass filters[kWholePasses];
    VkDescriptorSetLayout pictureLayout = VK_NULL_HANDLE;
    VkDescriptorPool picturePool = VK_NULL_HANDLE;
    VkSampler pictureSampler = VK_NULL_HANDLE;
    std::map<VkImageView, VkFramebuffer> filterTargets;
    std::map<VkImageView, VkDescriptorSet> pictureSets;
    std::vector<VkDescriptorSet> freePictureSets;
    VkFormat depthFormat = VK_FORMAT_D24_UNORM_S8_UINT;
    std::vector<Memory> memory[2];  // buffers, images
    std::vector<Arena> arenas;
    std::vector<Image> images;
    std::vector<Twin> twins;                  // by the texture; one without an image has none
    std::vector<Buffer> buffers;
    std::vector<Module> modules;
    std::map<const uint32_t*, VkShaderModule> perSample;
    bool sampleShading = false;
    VkPipelineLayout samplesLayout = VK_NULL_HANDLE;  // pipelineLayout and the samples of the screen's copy
    Image noSamples;
    std::unordered_map<PipelineKey, VkPipeline, Hash> pipelines;
    std::unordered_map<SetKey, VkDescriptorSet, Hash> sets;
    std::unordered_map<uint32_t, VkSampler> samplers;
    std::map<std::pair<VkImageView, VkImageView>, VkFramebuffer> framebuffers;
    std::map<uint32_t, VkRenderPass> passes;
    std::vector<VkDescriptorPool> pools;
    std::vector<VkDescriptorSet> freeSets;
    VkDescriptorPool uniformPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout uniformLayout = VK_NULL_HANDLE, textureLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipelineCache cache = VK_NULL_HANDLE;
    HostBuffer missing;  // the constants of inputs a vertex layout does not have
    Buffer quads;  // the indices of quads as triangles, then those of a fan
    Image white, black;  // 2D, cube: what an empty stage shows
    Slot slots[kFrames];
    Stats stats;
    VkCommandPool commands = VK_NULL_HANDLE;  // Recorded::cmd
    uint64_t epoch = 1;                       // another one when something that recorded commands may use goes away
    uint64_t number = 0;                      // the shown frame
    int pictures = 0, picturesBefore = 0;     // of it, and of the one before
};
State_ g;
Options wanted;
DynamicScale scale;
std::filesystem::path cacheFile;

bool Check(VkResult r, const char* what) {
    if (r != VK_SUCCESS) log::print("vk_gpu: %s failed (%d)", what, int(r));
    return r == VK_SUCCESS;
}

// ---- memory ----
Piece Allocate(const VkMemoryRequirements& req, bool image) {
    uint32_t type = vi::memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type == UINT32_MAX) type = vi::memoryType(req.memoryTypeBits, 0);
    std::vector<Memory>& blocks = g.memory[image];
    Piece p;
    p.size = req.size;
    for (size_t i = 0; i < blocks.size(); ++i)
        if (blocks[i].type == type && blocks[i].ranges.Take(req.size, req.alignment, p.at)) {
            p.block = int(i);
            return p;
        }
    Memory m;
    m.type = type, m.size = std::max(kBlock, req.size), m.ranges = Ranges(m.size);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = m.size, ai.memoryTypeIndex = type;
    if (!Check(vkAllocateMemory(g.device, &ai, nullptr, &m.memory), "device memory")) return p;
    m.ranges.Take(req.size, req.alignment, p.at);
    p.block = int(blocks.size());
    blocks.push_back(std::move(m));
    return p;
}
void Free(const Piece& p, bool image) { if (p.block >= 0) g.memory[image][size_t(p.block)].ranges.Give(p.at, p.size); }

HostBuffer MakeHost(VkDeviceSize size, VkBufferUsageFlags usage) {
    HostBuffer b;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size, bi.usage = usage;
    if (!Check(vkCreateBuffer(g.device, &bi, nullptr, &b.buffer), "buffer")) return b;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g.device, b.buffer, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size, ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, kHost);
    if (!Check(vkAllocateMemory(g.device, &ai, nullptr, &b.memory), "host memory")) return b;
    vkBindBufferMemory(g.device, b.buffer, b.memory, 0);
    void* data = nullptr;
    vkMapMemory(g.device, b.memory, 0, VK_WHOLE_SIZE, 0, &data);
    b.data = static_cast<uint8_t*>(data), b.size = size;
    return b;
}
void FreeHost(HostBuffer& b) {
    if (b.buffer) vkDestroyBuffer(g.device, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(g.device, b.memory, nullptr);
    b = {};
}

Buffer TakeBuffer(VkDeviceSize size) {
    Buffer b;
    b.size = std::max<VkDeviceSize>(size, 4);
    for (size_t i = 0; i < g.arenas.size(); ++i)
        if (g.arenas[i].ranges.Take(b.size, 16, b.at)) { b.arena = int(i); return b; }
    Arena a;
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = std::max(kArena, b.size);
    bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (!Check(vkCreateBuffer(g.device, &bi, nullptr, &a.buffer), "buffer")) return b;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g.device, a.buffer, &req);
    a.memory = Allocate(req, false);
    if (a.memory.block < 0) { vkDestroyBuffer(g.device, a.buffer, nullptr); return b; }
    vkBindBufferMemory(g.device, a.buffer, g.memory[0][size_t(a.memory.block)].memory, a.memory.at);
    a.ranges = Ranges(bi.size);
    a.ranges.Take(b.size, 16, b.at);
    b.arena = int(g.arenas.size());
    g.arenas.push_back(std::move(a));
    return b;
}

// ---- images ----
VkFormat ImageFormat(const TextureInfo& info, bool& expand) {
    expand = false;
    switch (info.format) {
    case Format::RGBA8: return VK_FORMAT_R8G8B8A8_UNORM;
    case Format::BGRA8: return VK_FORMAT_B8G8R8A8_UNORM;
    case Format::Depth: return g.depthFormat;
    default: break;
    }
    if (!g.blocks) { expand = true; return VK_FORMAT_R8G8B8A8_UNORM; }
    return info.format == Format::BC1 ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK
           : info.format == Format::BC2 ? VK_FORMAT_BC2_UNORM_BLOCK : VK_FORMAT_BC3_UNORM_BLOCK;
}

bool MakeImage(Image& img, const TextureInfo& info, int samples = 1) {
    img = {};
    img.info = info;
    img.samples = samples;
    img.format = ImageFormat(info, img.expand);
    const bool depth = info.format == Format::Depth;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = info.shape == Shape::Volume ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ii.flags = info.shape == Shape::Cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    ii.format = img.format;
    ii.extent = {uint32_t(info.width), uint32_t(info.height), info.shape == Shape::Volume ? uint32_t(info.depth) : 1u};
    ii.mipLevels = uint32_t(info.levels);
    ii.arrayLayers = info.shape == Shape::Cube ? 6 : 1;
    ii.samples = VkSampleCountFlagBits(samples);
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (depth) ii.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    else if (info.target) ii.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (!Check(vkCreateImage(g.device, &ii, nullptr, &img.image), "image")) return false;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g.device, img.image, &req);
    img.memory = Allocate(req, true);
    if (img.memory.block < 0) return false;
    vkBindImageMemory(g.device, img.image, g.memory[1][size_t(img.memory.block)].memory, img.memory.at);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = img.image;
    vi.viewType = info.shape == Shape::Cube ? VK_IMAGE_VIEW_TYPE_CUBE : info.shape == Shape::Volume ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
    vi.format = img.format;
    vi.subresourceRange = {VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, ii.mipLevels, 0, ii.arrayLayers};
    if (!Check(vkCreateImageView(g.device, &vi, nullptr, &img.view), "view")) return false;
    if (info.target || depth) {
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.subresourceRange.levelCount = vi.subresourceRange.layerCount = 1;
        if (depth) vi.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        if (!Check(vkCreateImageView(g.device, &vi, nullptr, &img.attachment), "view")) return false;
    }
    return true;
}
void FreeImage(Image& img) {
    if (img.view) vkDestroyImageView(g.device, img.view, nullptr);
    if (img.attachment) vkDestroyImageView(g.device, img.attachment, nullptr);
    if (img.image) vkDestroyImage(g.device, img.image, nullptr);
    Free(img.memory, true);
    img = {};
}

void Transition(VkCommandBuffer cmd, Image& img, VkImageLayout to) {
    if (img.layout == to || !img.image) return;
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.oldLayout = img.layout, b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img.image;
    const bool depth = img.info.format == Format::Depth;
    b.subresourceRange = {VkImageAspectFlags(depth ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0,
                          VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    struct Use { VkPipelineStageFlags stage; VkAccessFlags read, write; };
    const auto use = [](VkImageLayout l) -> Use {
        switch (l) {
        case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
            return {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
            return {VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
        case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL: return {VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, 0};
        case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL: return {VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT};
        case VK_IMAGE_LAYOUT_UNDEFINED: return {VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, 0};
        default: return {VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, 0};
        }
    };
    const Use from = use(img.layout), next = use(to);
    b.srcAccessMask = from.write, b.dstAccessMask = next.read | next.write;
    vkCmdPipelineBarrier(cmd, from.stage, next.stage, 0, 0, nullptr, 0, nullptr, 1, &b);
    img.layout = to;
}
VkImageLayout ReadLayout(const Image& img) {
    return img.info.format == Format::Depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

// Frees the image once the slot's frame is done
void Retire(Slot& slot, Image& img) {
    ++g.epoch;
    for (auto it = g.framebuffers.begin(); it != g.framebuffers.end();) {
        const bool uses = img.attachment && (it->first.first == img.attachment || it->first.second == img.attachment);
        if (!uses) { ++it; continue; }
        slot.framebuffers.push_back(it->second);
        it = g.framebuffers.erase(it);
    }
    if (const auto it = g.filterTargets.find(img.attachment); img.attachment && it != g.filterTargets.end()) {
        slot.framebuffers.push_back(it->second);
        g.filterTargets.erase(it);
    }
    if (const auto it = g.pictureSets.find(img.view); img.view && it != g.pictureSets.end()) {
        slot.pictureSets.push_back(it->second);
        g.pictureSets.erase(it);
    }
    g.stats.textureBytes -= img.memory.size;
    slot.images.push_back(img);
    img = {};
}

// ---- uploads ----
void Upload(VkCommandBuffer cmd, Slot& slot) {
    Device& d = Get();
    for (Handle h : d.TakeDeadTextures()) {
        if (h >= g.images.size() || !g.images[h].image) continue;
        for (auto it = g.sets.begin(); it != g.sets.end();) {
            if (std::find(it->first.texture.begin(), it->first.texture.end(), h) == it->first.texture.end()) { ++it; continue; }
            slot.sets.push_back(it->second);
            it = g.sets.erase(it);
        }
        Retire(slot, g.images[h]);
        if (g.twins[h].image.image) Retire(slot, g.twins[h].image);
        g.twins[h] = {};
    }
    for (Handle h : d.TakeDeadBuffers()) {
        if (h >= g.buffers.size() || g.buffers[h].arena < 0) continue;
        g.stats.bufferBytes -= g.buffers[h].size;
        ++g.epoch;
        slot.buffers.push_back(g.buffers[h]);
        g.buffers[h] = {};
    }
    const std::vector<Handle> textures = d.TakeDirtyTextures(), buffers = d.TakeDirtyBuffers();
    if (textures.empty() && buffers.empty()) return;
    g.images.resize(d.Textures().size());
    g.twins.resize(d.Textures().size());
    g.buffers.resize(d.Buffers().size());

    // One staging buffer holds everything that is new in this frame.
    struct Job { Handle handle; VkDeviceSize at; };
    std::vector<Job> images, vertices;
    VkDeviceSize total = 0;
    const auto place = [&](VkDeviceSize size) {
        const VkDeviceSize at = (total + 15) / 16 * 16;
        total = at + size;
        return at;
    };
    for (Handle h : textures) {
        Device::TextureSlot& t = d.Textures()[h];
        t.dirty = false;
        if (!t.alive) continue;
        if (!g.images[h].image) {
            if (!MakeImage(g.images[h], t.info)) continue;
            g.stats.textureBytes += g.images[h].memory.size;
        }
        if (t.pixels.empty()) continue;
        if (g.images[h].expand) t.pixels = ExpandBlocks(t.info, t.pixels.data());
        images.push_back({h, place(t.pixels.size())});
    }
    for (Handle h : buffers) {
        Device::BufferSlot& b = d.Buffers()[h];
        b.dirty = false;
        if (!b.alive) continue;
        if (g.buffers[h].arena < 0) {
            g.buffers[h] = TakeBuffer(b.bytes);
            if (g.buffers[h].arena < 0) continue;
            g.stats.bufferBytes += g.buffers[h].size;
        }
        vertices.push_back({h, place(b.data.size())});
    }
    if (!total) return;
    HostBuffer staging = MakeHost(total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    if (!staging.data) return;
    slot.staging.push_back(staging);
    for (const Job& job : images) {
        Device::TextureSlot& t = d.Textures()[job.handle];
        Image& img = g.images[job.handle];
        std::memcpy(staging.data + job.at, t.pixels.data(), t.pixels.size());
        t.pixels.Taken();
        TextureInfo info = t.info;
        if (img.expand) info.format = Format::RGBA8;
        std::vector<VkBufferImageCopy> copies;
        VkDeviceSize at = job.at;
        for (uint32_t face = 0; face < (info.shape == Shape::Cube ? 6u : 1u); ++face)
            for (int level = 0; level < info.levels; ++level) {
                VkBufferImageCopy c{};
                c.bufferOffset = at;
                c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(level), face, 1};
                c.imageExtent = {uint32_t(std::max(info.width >> level, 1)), uint32_t(std::max(info.height >> level, 1)),
                                 info.shape == Shape::Volume ? uint32_t(std::max(info.depth >> level, 1)) : 1u};
                copies.push_back(c);
                at += LevelSize(info, level);
            }
        Transition(cmd, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyBufferToImage(cmd, staging.buffer, img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(copies.size()), copies.data());
        Transition(cmd, img, ReadLayout(img));
    }
    for (const Job& job : vertices) {
        Device::BufferSlot& b = d.Buffers()[job.handle];
        std::memcpy(staging.data + job.at, b.data.data(), b.data.size());
        const VkBufferCopy c{job.at, g.buffers[job.handle].at, b.data.size()};
        b.data.Taken();
        vkCmdCopyBuffer(cmd, staging.buffer, g.arenas[size_t(g.buffers[job.handle].arena)].buffer, 1, &c);
    }
    VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    m.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    m.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &m, 0, nullptr, 0, nullptr);
}

// ---- passes, pipelines, descriptors ----
enum { kClearColour = 1, kClearDepth = 2, kClearStencil = 4, kHasDepth = 8, kSamples = 16, kScreenStage = 256 };  // times the samples, the stage + 1
VkRenderPass Pass(uint32_t key) {
    VkRenderPass& pass = g.passes[key];
    if (pass) return pass;
    VkAttachmentDescription a[2]{};
    a[0].format = VK_FORMAT_R8G8B8A8_UNORM;
    a[0].samples = VkSampleCountFlagBits(key / kSamples);
    a[0].loadOp = key & kClearColour ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    a[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, a[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a[0].initialLayout = a[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    a[1] = a[0];
    a[1].format = g.depthFormat;
    a[1].loadOp = key & kClearDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    a[1].stencilLoadOp = key & kClearStencil ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    a[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
    a[1].initialLayout = a[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference colour{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1, sub.pColorAttachments = &colour;
    if (key & kHasDepth) sub.pDepthStencilAttachment = &depth;
    VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ci.attachmentCount = key & kHasDepth ? 2 : 1, ci.pAttachments = a;
    ci.subpassCount = 1, ci.pSubpasses = &sub;
    // Two passes on the same targets follow each other when something is copied in between or a texture has to be made
    // ready: attachment writes before attachment reads and writes.
    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.srcStageMask = dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep.dstAccessMask = dep.srcAccessMask | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    ci.dependencyCount = 1, ci.pDependencies = &dep;
    Check(vkCreateRenderPass(g.device, &ci, nullptr, &pass), "render pass");
    return pass;
}

VkFramebuffer FramebufferFor(const Image& colour, const Image* depth) {
    VkFramebuffer& fb = g.framebuffers[{colour.attachment, depth ? depth->attachment : VK_NULL_HANDLE}];
    if (fb) return fb;
    const VkImageView views[2] = {colour.attachment, depth ? depth->attachment : VK_NULL_HANDLE};
    VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    ci.renderPass = Pass((depth ? kHasDepth : 0) | uint32_t(colour.samples) * kSamples);
    ci.attachmentCount = depth ? 2 : 1, ci.pAttachments = views;
    ci.width = uint32_t(colour.info.width), ci.height = uint32_t(colour.info.height), ci.layers = 1;
    Check(vkCreateFramebuffer(g.device, &ci, nullptr, &fb), "framebuffer");
    return fb;
}

VkFormat AttributeFormat(Attribute a) {
    switch (a) {
    case Attribute::Float1: return VK_FORMAT_R32_SFLOAT;
    case Attribute::Float2: return VK_FORMAT_R32G32_SFLOAT;
    case Attribute::Float3: return VK_FORMAT_R32G32B32_SFLOAT;
    case Attribute::Float4: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case Attribute::Unorm8x4: return VK_FORMAT_R8G8B8A8_UNORM;
    case Attribute::Unorm8x4Bgra: return VK_FORMAT_B8G8R8A8_UNORM;
    case Attribute::Snorm8x4: return VK_FORMAT_R8G8B8A8_SNORM;
    case Attribute::Uint8x4: return VK_FORMAT_R8G8B8A8_UINT;
    case Attribute::Snorm16x2: return VK_FORMAT_R16G16_SNORM;
    case Attribute::Snorm16x4: return VK_FORMAT_R16G16B16A16_SNORM;
    }
    return VK_FORMAT_UNDEFINED;
}

VkShaderModule MakeModule(const uint32_t* code, size_t bytes) {
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = bytes, ci.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    Check(vkCreateShaderModule(g.device, &ci, nullptr, &m), "shader");
    return m;
}

bool IsPerSample(const ProgramInfo& program, uint16_t pass) {
    return program.perSample && pass % kScreenStage >= 2 * kSamples && g.samplesLayout;
}

VkPipeline PipelineFor(const PipelineKey& key) {
    VkPipeline& pipeline = g.pipelines[key];
    if (pipeline) return pipeline;
    const ProgramInfo& program = Get().Programs()[key.program];
    g.modules.resize(std::max(g.modules.size(), Get().Programs().size()));
    Module& module = g.modules[key.program];
    if (!module.vertex) {
        // Programs that differ only in their constants share the modules.
        for (size_t i = 1; i < g.modules.size() && !module.vertex; ++i)
            if (g.modules[i].vertex && Get().Programs()[i].vertex == program.vertex && Get().Programs()[i].fragment == program.fragment)
                module = g.modules[i];
        if (!module.vertex)
            module = {MakeModule(program.vertex, program.vertexBytes), MakeModule(program.fragment, program.fragmentBytes)};
    }
    std::vector<VkSpecializationMapEntry> entries;
    std::vector<int32_t> constants = program.constants;
    for (uint32_t i = 0; i < constants.size(); ++i) entries.push_back({i, i * 4, 4});
    VkShaderModule perSample = VK_NULL_HANDLE;
    if (IsPerSample(program, key.pass)) {
        VkShaderModule& made = g.perSample[program.perSample];
        if (!made) made = MakeModule(program.perSample, program.perSampleBytes);
        perSample = made;
        entries.push_back({kScreenStageConstant, uint32_t(constants.size() * 4), 4});
        constants.push_back(int(key.pass / kScreenStage) - 1);
    }
    const VkSpecializationInfo spec{uint32_t(entries.size()), entries.data(), entries.size() * 4, constants.data()};
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (int i = 0; i < 2; ++i) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = !i ? module.vertex : perSample ? perSample : module.fragment;
        stages[i].pName = "main";
        stages[i].pSpecializationInfo = &spec;
    }
    const VertexLayout& layout = Get().Layouts()[key.layout];
    std::vector<VkVertexInputBindingDescription> bindings;
    std::vector<VkVertexInputAttributeDescription> attributes;
    for (uint32_t i = 0; i < 2; ++i)
        if (layout.stride[i]) bindings.push_back({i, layout.stride[i], VK_VERTEX_INPUT_RATE_VERTEX});
    bindings.push_back({2, 0, VK_VERTEX_INPUT_RATE_VERTEX});
    for (uint32_t location = 0; location < program.inputs.size(); ++location) {
        const auto* found = std::find_if(layout.input.begin(), layout.input.begin() + layout.count,
                                         [&](const VertexLayout::Input& in) { return in.location == location; });
        if (found != layout.input.begin() + layout.count) {
            attributes.push_back({location, found->stream, AttributeFormat(found->format), found->offset});
        } else {
            const Missing m = program.inputs[location];
            attributes.push_back({location, 2, m == Missing::Integer ? VK_FORMAT_R32G32B32A32_UINT : VK_FORMAT_R32G32B32A32_SFLOAT,
                                  m == Missing::One ? 16u : 0u});
        }
    }
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertex.vertexBindingDescriptionCount = uint32_t(bindings.size()), vertex.pVertexBindingDescriptions = bindings.data();
    vertex.vertexAttributeDescriptionCount = uint32_t(attributes.size()), vertex.pVertexAttributeDescriptions = attributes.data();
    const State& s = key.state;
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    constexpr VkPrimitiveTopology topology[] = {
        VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    assembly.topology = topology[int(s.topology)];
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    // Clockwise on the screen is the front, as in Direct3D (the viewport is turned over, so the names agree).
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.cullMode = s.cull == Cull::Clockwise ? VK_CULL_MODE_FRONT_BIT : s.cull == Cull::CounterClockwise ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    raster.depthBiasEnable = VK_TRUE;
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VkSampleCountFlagBits(key.pass / kSamples % kSamples);
    samples.sampleShadingEnable = perSample != VK_NULL_HANDLE, samples.minSampleShading = 1;
    const bool hasDepth = key.pass & kHasDepth;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable = hasDepth && s.depthTest;
    depth.depthWriteEnable = hasDepth && s.depthTest && s.depthWrite;
    depth.depthCompareOp = VkCompareOp(s.depthFunc);
    depth.stencilTestEnable = hasDepth && s.stencil;
    depth.front = {VkStencilOp(s.stencilFail), VkStencilOp(s.stencilPass), VkStencilOp(s.stencilDepthFail), VkCompareOp(s.stencilFunc),
                   uint8_t(~s.stencilKeep), uint8_t(~s.stencilKeep), 0};
    depth.back = depth.front;
    if (s.cull == Cull::Count)
        depth.front.failOp = VkStencilOp(Opposite(s.stencilFail)), depth.front.passOp = VkStencilOp(Opposite(s.stencilPass)),
        depth.front.depthFailOp = VkStencilOp(Opposite(s.stencilDepthFail));
    VkPipelineColorBlendAttachmentState target{};
    target.blendEnable = s.blend;
    target.srcColorBlendFactor = target.srcAlphaBlendFactor = VkBlendFactor(s.source);
    target.dstColorBlendFactor = target.dstAlphaBlendFactor = VkBlendFactor(s.destination);
    target.colorBlendOp = target.alphaBlendOp = VkBlendOp(s.blendOp);
    target.colorWriteMask = s.writeMask;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1, blend.pAttachments = &target;
    constexpr VkDynamicState dynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS,
                                          VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = uint32_t(std::size(dynamic)), dyn.pDynamicStates = dynamic;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.stageCount = 2, ci.pStages = stages;
    ci.pVertexInputState = &vertex, ci.pInputAssemblyState = &assembly, ci.pViewportState = &viewport;
    ci.pRasterizationState = &raster, ci.pMultisampleState = &samples, ci.pDepthStencilState = &depth;
    ci.pColorBlendState = &blend, ci.pDynamicState = &dyn;
    ci.layout = perSample ? g.samplesLayout : g.pipelineLayout;
    ci.renderPass = Pass(key.pass % kScreenStage);
    if (!Check(vkCreateGraphicsPipelines(g.device, g.cache, 1, &ci, nullptr, &pipeline), program.name.c_str())) pipeline = VK_NULL_HANDLE;
    ++g.stats.pipelinesMade;
    return pipeline;
}

VkSampler SamplerFor(uint32_t key) {
    VkSampler& sampler = g.samplers[key];
    if (sampler) return sampler;
    const Sampler s = Sampler::FromKey(key);
    const auto address = [](Address a) {
        return a == Address::Wrap ? VK_SAMPLER_ADDRESS_MODE_REPEAT : a == Address::Mirror ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
               : a == Address::Clamp ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    };
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ci.minFilter = s.minify > Filter::Point ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    ci.magFilter = s.magnify > Filter::Point ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    ci.mipmapMode = s.mip > Filter::Point ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = address(s.u), ci.addressModeV = address(s.v), ci.addressModeW = address(s.w);
    ci.mipLodBias = s.lodBias / 16.0f;
    ci.minLod = s.firstLevel;
    ci.maxLod = s.mip == Filter::None ? float(s.firstLevel) : VK_LOD_CLAMP_NONE;
    const int anisotropy = std::max(int(s.anisotropy), s.mip != Filter::None ? g.options.anisotropy : 1);
    if (anisotropy > 1 && g.anisotropy > 1 && s.minify > Filter::Point) {
        ci.anisotropyEnable = VK_TRUE;
        ci.maxAnisotropy = std::min(float(anisotropy), g.anisotropy);
    }
    ci.borderColor = s.whiteBorder ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    Check(vkCreateSampler(g.device, &ci, nullptr, &sampler), "sampler");
    return sampler;
}

VkDescriptorSet AllocateSet() {
    if (!g.freeSets.empty()) {
        const VkDescriptorSet set = g.freeSets.back();
        g.freeSets.pop_back();
        return set;
    }
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorSetCount = 1, ai.pSetLayouts = &g.textureLayout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    for (auto it = g.pools.rbegin(); it != g.pools.rend(); ++it) {
        ai.descriptorPool = *it;
        if (vkAllocateDescriptorSets(g.device, &ai, &set) == VK_SUCCESS) return set;
    }
    constexpr uint32_t kSets = 1024;
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSets * kTextures};
    VkDescriptorPoolCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    ci.maxSets = kSets, ci.poolSizeCount = 1, ci.pPoolSizes = &size;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    if (!Check(vkCreateDescriptorPool(g.device, &ci, nullptr, &pool), "descriptor pool")) return set;
    g.pools.push_back(pool);
    ai.descriptorPool = pool;
    Check(vkAllocateDescriptorSets(g.device, &ai, &set), "descriptor set");
    return set;
}

Image* ImageOf(Handle h) { return h && h < g.images.size() && g.images[h].image ? &g.images[h] : nullptr; }

VkDescriptorSet SetFor(const Draw& d) {
    const SetKey key{d.texture, d.sampler};
    VkDescriptorSet& set = g.sets[key];
    if (set) return set;
    set = AllocateSet();
    if (!set) return set;
    VkDescriptorImageInfo info[kTextures];
    for (int i = 0; i < kTextures; ++i) {
        const Image* img = ImageOf(d.texture[size_t(i)]);
        if (!img) img = i == kTextures - 1 ? &g.black : &g.white;
        info[i] = {SamplerFor(d.sampler[size_t(i)]), img->view, ReadLayout(*img)};
    }
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set, w.descriptorCount = kTextures, w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, w.pImageInfo = info;
    vkUpdateDescriptorSets(g.device, 1, &w, 0, nullptr);
    return set;
}

// ---- replay ----
// True: the buffer is a new one. Its handle doesn't tell: the driver may give the number of the freed one again.
bool Stream(HostBuffer& b, const Bytes& data, VkDeviceSize spare, VkBufferUsageFlags usage) {
    const VkDeviceSize need = data.size() + spare;
    const bool grow = b.size < need;
    if (grow) {
        FreeHost(b);
        b = MakeHost(std::max<VkDeviceSize>(need * 3 / 2, 1 << 20), usage);
    }
    if (b.data && !data.empty()) std::memcpy(b.data, data.data(), data.size());
    return grow;
}

// A set with one picture, by the pictureLayout
VkDescriptorSet PictureSet(const Image& img) {
    VkDescriptorSet& set = g.pictureSets[img.view];
    if (set) return set;
    if (!g.freePictureSets.empty()) {
        set = g.freePictureSets.back();
        g.freePictureSets.pop_back();
    } else {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = g.picturePool, ai.descriptorSetCount = 1, ai.pSetLayouts = &g.pictureLayout;
        if (!Check(vkAllocateDescriptorSets(g.device, &ai, &set), "descriptor set")) return VK_NULL_HANDLE;
    }
    const VkDescriptorImageInfo info{g.pictureSampler, img.view, ReadLayout(img)};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set, w.descriptorCount = 1, w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, w.pImageInfo = &info;
    vkUpdateDescriptorSets(g.device, 1, &w, 0, nullptr);
    return set;
}

// Outside of a pass
void RunFilter(VkCommandBuffer cmd, int which, Image& from, Image& to) {
    const WholePass& f = g.filters[which];
    if (!f.pipeline) return;
    Transition(cmd, from, ReadLayout(from));
    Transition(cmd, to, which != kEasu ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkFramebuffer& fb = g.filterTargets[to.attachment];
    if (!fb) {
        VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        ci.renderPass = f.pass, ci.attachmentCount = 1, ci.pAttachments = &to.attachment;
        ci.width = uint32_t(to.info.width), ci.height = uint32_t(to.info.height), ci.layers = 1;
        if (!Check(vkCreateFramebuffer(g.device, &ci, nullptr, &fb), "framebuffer")) return;
    }
    const VkDescriptorSet set = PictureSet(from);
    if (!set) return;
    VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    bi.renderPass = f.pass, bi.framebuffer = fb, bi.renderArea.extent = {uint32_t(to.info.width), uint32_t(to.info.height)};
    vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, f.pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, f.layout, 0, 1, &set, 0, nullptr);
    const float scale[2] = {float(from.info.width) / float(to.info.width), float(from.info.height) / float(to.info.height)};
    vkCmdPushConstants(cmd, f.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof scale, scale);
    const VkViewport v{0, 0, float(to.info.width), float(to.info.height), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &v);
    vkCmdSetScissor(cmd, 0, 1, &bi.renderArea);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
}

const uint32_t kWholeVert[] = {
#include "whole.vert.inc"
};
const uint32_t kDepthResolveFrag[] = {
#include "depth_resolve.frag.inc"
};
const uint32_t kDepthScaleFrag[] = {
#include "depth_scale.frag.inc"
};
const uint32_t kEasuFrag[] = {
#include "easu.frag.inc"
};

// Made when it is needed for the first time
bool MakeFilter(int which) {
    WholePass& f = g.filters[which];
    if (f.pipeline) return true;
    const bool isDepth = which != kEasu;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkDescriptorSetLayoutBinding b{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 1, li.pBindings = &b;
    constexpr uint32_t kSets = 64;  // of the scene's targets, one for each window of the split screen, some of them retired
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSets};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = kSets, pi.poolSizeCount = 1, pi.pPoolSizes = &size;
    if (!g.pictureSampler && !Check(vkCreateSampler(g.device, &si, nullptr, &g.pictureSampler), "sampler")) return false;
    if (!g.pictureLayout && !Check(vkCreateDescriptorSetLayout(g.device, &li, nullptr, &g.pictureLayout), "set layout")) return false;
    if (!g.picturePool && !Check(vkCreateDescriptorPool(g.device, &pi, nullptr, &g.picturePool), "descriptor pool")) return false;
    const VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(float[2])};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1, pl.pSetLayouts = &g.pictureLayout, pl.pushConstantRangeCount = 1, pl.pPushConstantRanges = &push;
    const VkImageLayout layout = isDepth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentDescription a{};
    a.format = isDepth ? g.depthFormat : VK_FORMAT_R8G8B8A8_UNORM, a.samples = VK_SAMPLE_COUNT_1_BIT;
    a.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout = a.finalLayout = layout;
    const VkAttachmentReference ref{0, layout};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    if (isDepth) sub.pDepthStencilAttachment = &ref;
    else sub.colorAttachmentCount = 1, sub.pColorAttachments = &ref;
    VkRenderPassCreateInfo ri{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ri.attachmentCount = 1, ri.pAttachments = &a, ri.subpassCount = 1, ri.pSubpasses = &sub;
    if (!f.layout && !Check(vkCreatePipelineLayout(g.device, &pl, nullptr, &f.layout), "pipeline layout")) return false;
    if (!f.pass && !Check(vkCreateRenderPass(g.device, &ri, nullptr, &f.pass), "render pass")) return false;

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT, stages[0].module = MakeModule(kWholeVert, sizeof kWholeVert);
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = which == kDepthResolve ? MakeModule(kDepthResolveFrag, sizeof kDepthResolveFrag)
                       : which == kDepthScale ? MakeModule(kDepthScaleFrag, sizeof kDepthScaleFrag)
                                              : MakeModule(kEasuFrag, sizeof kEasuFrag);
    stages[0].pName = stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable = depth.depthWriteEnable = isDepth, depth.depthCompareOp = VK_COMPARE_OP_ALWAYS;
    VkPipelineColorBlendAttachmentState target{};
    target.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = isDepth ? 0 : 1, blend.pAttachments = &target;
    constexpr VkDynamicState dynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2, dyn.pDynamicStates = dynamic;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.stageCount = 2, ci.pStages = stages;
    ci.pVertexInputState = &vertex, ci.pInputAssemblyState = &assembly, ci.pViewportState = &viewport;
    ci.pRasterizationState = &raster, ci.pMultisampleState = &samples, ci.pDepthStencilState = &depth;
    ci.pColorBlendState = &blend, ci.pDynamicState = &dyn;
    ci.layout = f.layout, ci.renderPass = f.pass;
    if (!Check(vkCreateGraphicsPipelines(g.device, g.cache, 1, &ci, nullptr, &f.pipeline), "filter")) f.pipeline = VK_NULL_HANDLE;
    for (const auto& stage : stages) vkDestroyShaderModule(g.device, stage.module, nullptr);
    return f.pipeline != VK_NULL_HANDLE;
}

class Replay {
public:
    // `constants`: where those of the kept draws are in the slot's uniforms
    Replay(VkCommandBuffer cmd, Slot& slot, const Frame& frame, uint32_t constants)
        : cmd(cmd), slot(slot), frame(frame), whole(Get().Kept(), constants) {}

    void Run() {
        if (g.noSamples.image) Transition(cmd, g.noSamples, ReadLayout(g.noSamples));
        for (size_t i = 0; i < frame.commands.size(); ++i) {
            const Command& c = frame.commands[i];
            switch (c.kind) {
            case Command::SetTarget:
                Flush(i);
                End();
                colour = ImageOf(c.colour), depth = ImageOf(c.depth);
                colourTwin = colour ? &g.twins[c.colour] : nullptr, depthTwin = depth ? &g.twins[c.depth] : nullptr;
                viewport = part = {};
                if (c.colour == copied) copied = 0;
                break;
            case Command::Viewport: viewport = c.rect, part = c.source, viewportDirty = true; break;
            case Command::Clear: Clear(c); break;
            case Command::Copy:
                Flush(i);
                End();
                Copy(c);
                break;
            case Command::DrawIndexed:
                if (Begin(i)) Submit(frame.draws[c.index]);
                break;
            case Command::DrawKept:
                for (uint32_t k = 0; k < c.count && Begin(i); ++k) Submit(whole(frame.kept[c.index + k]));
                break;
            case Command::BeginQuery:
                if (c.index < kQueries && Begin(i)) {
                    vkCmdBeginQuery(cmd, slot.queries, c.index, 0);
                    slot.queried.push_back(c.index);
                    query = true;
                }
                break;
            case Command::EndQuery:
                if (query) vkCmdEndQuery(cmd, slot.queries, c.index);
                query = false;
                break;
            case Command::Turn: break;  // (gone by then)
            }
        }
        Flush(frame.commands.size());
        End();
        Resolve(frame.present);
    }

private:
    // What was drawn with several samples goes into the texture. Outside of a pass
    void Resolve(Handle h) {
        if (!h || h >= g.twins.size() || !g.twins[h].newer) return;
        Twin& t = g.twins[h];
        Image& to = g.images[h];
        t.newer = false;
        if (to.info.format == Format::Depth) { RunFilter(cmd, kDepthResolve, t.image, to); return; }  // (its first sample; the stencil stays behind)
        Transition(cmd, t.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        Transition(cmd, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageResolve r{};
        r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        r.extent = {uint32_t(to.info.width), uint32_t(to.info.height), 1};
        vkCmdResolveImage(cmd, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    }
    // The target's own image is written again
    void Leave(Handle h) { Resolve(h); if (h && h < g.twins.size()) g.twins[h].live = false; }

    // On which images the next pass draws: the twins from a clear of the whole target on
    void Choose() {
        onColour = colour, onDepth = depth;
        const auto scene = [](const Image* i) { return !i || i->info.scene; };
        const bool several = g.options.samples > 1 && scene(colour) && scene(depth);
        const bool starts = several && pending & kClearColour && (!depth || pending & kClearDepth);
        const bool goesOn = several && colourTwin->live && (!depth || depthTwin->live);
        const auto make = [](const Image* image, Twin* twin) {
            if (!image) return true;
            if (!twin->image.image) {
                if (!MakeImage(twin->image, image->info, g.options.samples)) { FreeImage(twin->image); return false; }
                g.stats.textureBytes += twin->image.memory.size;
            }
            return twin->live = true;
        };
        if (!goesOn && !(starts && make(colour, colourTwin) && make(depth, depthTwin))) {
            Leave(Handle(colourTwin - g.twins.data()));
            if (depth) Leave(Handle(depthTwin - g.twins.data()));
            return;
        }
        if (!goesOn && depth && !(pending & kClearStencil)) pending |= kClearStencil, clear.stencil = 0;  // the texture's own stays behind
        onColour = &colourTwin->image, colourTwin->newer = true;
        if (depth) onDepth = &depthTwin->image, depthTwin->newer = true;
    }

    // Everything the pass reads is made ready before it begins; a texture that only later turns out to be a target
    // that was just drawn to ends the pass once more.
    void Prepare(size_t from) {
        const auto ready = [&](const Draw& d) {
            for (Handle h : d.texture)
                if (Image* img = ImageOf(h); img && img != colour && img != depth) {
                    Resolve(h);
                    Transition(cmd, *img, ReadLayout(*img));
                }
        };
        for (size_t i = from; i < frame.commands.size() && frame.commands[i].kind != Command::SetTarget && frame.commands[i].kind != Command::Copy; ++i) {
            const Command& c = frame.commands[i];
            if (c.kind == Command::DrawIndexed) ready(frame.draws[c.index]);
            if (c.kind == Command::DrawKept)
                for (uint32_t k = 0; k < c.count; ++k) ready(whole(frame.kept[c.index + k]));
        }
    }

    bool Begin(size_t at) {
        if (active) return true;
        if (!colour || !colour->attachment) return false;
        Prepare(at);
        Choose();
        Transition(cmd, *onColour, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if (depth) Transition(cmd, *onDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        passKey = uint16_t((depth ? kHasDepth : 0) | onColour->samples * kSamples);
        VkClearValue values[2]{};
        for (int i = 0; i < 4; ++i) values[0].color.float32[i] = float(clear.clearColour >> (8 * i) & 255) / 255.0f;
        values[1].depthStencil = {clear.clearDepth, clear.stencil};
        VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        bi.renderPass = Pass((pending & (depth ? 7u : 1u)) | passKey);
        bi.framebuffer = FramebufferFor(*onColour, onDepth);
        bi.renderArea.extent = {uint32_t(colour->info.width), uint32_t(colour->info.height)};
        bi.clearValueCount = depth ? 2 : 1, bi.pClearValues = values;
        vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
        pending = 0;
        active = viewportDirty = true;
        pipeline = VK_NULL_HANDLE, set = VK_NULL_HANDLE, indexBuffer = VK_NULL_HANDLE, samplesSet.reset();
        vertexBuffer[0] = vertexBuffer[1] = VK_NULL_HANDLE;
        uniform.fill(~0u);
        reference = -1, stencil = -1, blendColour = -1, bias = {1e9f, 1e9f};
        const VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd, 2, 1, &g.missing.buffer, &zero);
        ++g.stats.passes;
        return true;
    }
    void End() {
        if (active) vkCmdEndRenderPass(cmd);
        active = false;
    }
    void Flush(size_t at) { if (pending) Begin(at); }  // a clear nobody drew after

    void Clear(const Command& c) {
        if (!active && c.rect == Rect{}) {
            if (c.mask & 1) clear.clearColour = c.clearColour;
            if (c.mask & 2) clear.clearDepth = c.clearDepth;
            if (c.mask & 4) clear.stencil = c.stencil;
            pending |= c.mask;
            return;
        }
        if (!Begin(frame.commands.size())) return;
        VkClearAttachment a[2]{};
        uint32_t n = 0;
        if (c.mask & 1) {
            a[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            for (int i = 0; i < 4; ++i) a[n].clearValue.color.float32[i] = float(c.clearColour >> (8 * i) & 255) / 255.0f;
            ++n;
        }
        if (depth && c.mask & 6) {
            a[n].aspectMask = VkImageAspectFlags((c.mask & 2 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (c.mask & 4 ? VK_IMAGE_ASPECT_STENCIL_BIT : 0));
            a[n].clearValue.depthStencil = {c.clearDepth, c.stencil};
            ++n;
        }
        VkClearRect r{};
        r.rect = Clip(c.rect), r.layerCount = 1;
        if (n && r.rect.extent.width && r.rect.extent.height) vkCmdClearAttachments(cmd, n, a, 1, &r);
    }

    VkRect2D Clip(Rect r) const {
        if (r == Rect{}) r = {0, 0, colour->info.width, colour->info.height};
        const int x0 = std::clamp(r.x, 0, colour->info.width), y0 = std::clamp(r.y, 0, colour->info.height);
        const int x1 = std::clamp(r.x + r.w, x0, colour->info.width), y1 = std::clamp(r.y + r.h, y0, colour->info.height);
        return {{x0, y0}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
    }

    void Copy(const Command& c) {
        Image *from = ImageOf(c.colour), *to = ImageOf(c.depth);
        if (!from || !to || from == to) return;
        const bool samples = c.samples && g.twins[c.colour].live && CopySamples(g.twins[c.colour].image, g.twins[c.depth], *to);
        if (samples || copied == c.depth) copied = samples ? c.depth : 0;
        Resolve(c.colour);
        Leave(c.depth);
        if (from->info.format == Format::Depth || to->info.format == Format::Depth) {
            if (from->info.format == to->info.format && MakeFilter(kDepthScale)) RunFilter(cmd, kDepthScale, *from, *to);
            return;
        }
        if (c.sharp && to->attachment && MakeFilter(kEasu)) { RunFilter(cmd, kEasu, *from, *to); return; }
        Transition(cmd, *from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        Transition(cmd, *to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const Rect a = c.source == Rect{} ? Rect{0, 0, from->info.width, from->info.height} : c.source;
        const Rect b = c.rect == Rect{} ? Rect{0, 0, to->info.width, to->info.height} : c.rect;
        VkImageBlit blit{};
        blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[0] = {a.x, a.y, 0}, blit.srcOffsets[1] = {a.x + a.w, a.y + a.h, 1};
        blit.dstOffsets[0] = {b.x, b.y, 0}, blit.dstOffsets[1] = {b.x + b.w, b.y + b.h, 1};
        vkCmdBlitImage(cmd, from->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       a.w == b.w && a.h == b.h ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    }

    // The samples of a target into the twin of its copy, which is never drawn on
    bool CopySamples(Image& from, Twin& twin, const Image& to) {
        if (!g.samplesLayout || twin.live || from.info.width != to.info.width || from.info.height != to.info.height) return false;
        if (!twin.image.image) {
            if (!MakeImage(twin.image, to.info, from.samples)) { FreeImage(twin.image); return false; }
            g.stats.textureBytes += twin.image.memory.size;
        }
        Transition(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        Transition(cmd, twin.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy copy{};
        copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {uint32_t(to.info.width), uint32_t(to.info.height), 1};
        vkCmdCopyImage(cmd, from.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, twin.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        Transition(cmd, twin.image, ReadLayout(twin.image));
        return true;
    }

    bool BindVertices(uint32_t binding, Handle h, uint32_t offset) {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize at = offset;
        if (h == kStream) {
            buffer = slot.vertices.buffer;
        } else if (h && h < g.buffers.size() && g.buffers[h].arena >= 0) {
            buffer = g.arenas[size_t(g.buffers[h].arena)].buffer, at += g.buffers[h].at;
        }
        if (!buffer) return false;
        if (vertexBuffer[binding] != buffer || vertexAt[binding] != at) {
            vkCmdBindVertexBuffers(cmd, binding, 1, &buffer, &at);
            vertexBuffer[binding] = buffer, vertexAt[binding] = at;
        }
        return true;
    }

    void Submit(const Draw& d) {
        for (Handle h : d.texture)
            if (Image* img = ImageOf(h); img && (img->layout != ReadLayout(*img) || g.twins[h].newer)) {
                if (img == colour || img == depth) return;  // reads what it draws to: the game copies first
                End();
                Resolve(h);
                Transition(cmd, *img, ReadLayout(*img));
                Begin(frame.commands.size());
            }
        const VertexLayout& layout = Get().Layouts()[d.layout];
        for (uint32_t i = 0; i < 2; ++i)
            if (layout.stride[i] && !BindVertices(i, d.vertices[i], d.vertexOffset[i])) return;
        PipelineKey key{d.state, d.program, d.layout, passKey};
        // Without fans in the driver: a list. Not everywhere, a corner's rounding is another one then (a few pixels, by 3 of 255).
        const bool fan = !g.fans && d.state.topology == Topology::Fan && !d.indices && d.count > 2 && d.count - 2 <= kFan;
        if (fan || key.state.topology == Topology::Quads) key.state.topology = Topology::Triangles;
        if (const auto& program = Get().Programs()[d.program]; IsPerSample(program, passKey)) {
            const auto stage = std::find(d.texture.begin(), d.texture.end(), copied);
            const bool reads = copied && stage != d.texture.end();
            if (reads) key.pass += uint16_t((stage - d.texture.begin() + 1) * kScreenStage);
            const VkDescriptorSet samples = PictureSet(reads ? g.twins[copied].image : g.noSamples);
            if (!samples) return;
            if (samples != samplesSet)
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.samplesLayout, 2, 1, &samplesSet.emplace(samples), 0, nullptr);
        }
        if (!pipeline || !(key == pipelineKey)) {
            const VkPipeline p = PipelineFor(key);
            if (!p) return;
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
            pipeline = p, pipelineKey = key;
            ++g.stats.pipelineBinds;
        }
        if (d.uniform != uniform) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.pipelineLayout, 0, 1, &slot.uniformSet, kUniformBlocks, d.uniform.data());
            uniform = d.uniform;
        }
        const VkDescriptorSet textures = SetFor(d);
        if (textures != set) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.pipelineLayout, 1, 1, &textures, 0, nullptr);
            set = textures;
            ++g.stats.textureBinds;
        }
        if (reference != d.alphaReference) {
            const float value = d.alphaReference;
            vkCmdPushConstants(cmd, g.pipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &value);
            reference = d.alphaReference;
        }
        if (stencil != d.stencilReference) vkCmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, uint32_t(stencil = d.stencilReference));
        if (bias[0] != d.depthBias || bias[1] != d.slopeBias) {
            vkCmdSetDepthBias(cmd, d.depthBias, 0, d.slopeBias);
            bias = {d.depthBias, d.slopeBias};
        }
        if (blendColour != d.blendColour) {
            float c[4];
            for (int i = 0; i < 4; ++i) c[i] = float(d.blendColour >> (8 * i) & 255) / 255.0f;
            vkCmdSetBlendConstants(cmd, c);
            blendColour = d.blendColour;
        }
        if (viewportDirty) {
            const Rect r = viewport == Rect{} ? Rect{0, 0, colour->info.width, colour->info.height} : viewport;
            const VkViewport v{float(r.x), float(r.y + r.h), float(r.w), -float(r.h), 0, 1};
            const VkRect2D whole = Clip(r), some = Clip(part);
            VkRect2D scissor;
            scissor.offset = {std::max(whole.offset.x, some.offset.x), std::max(whole.offset.y, some.offset.y)};
            const auto size = [](int32_t a, uint32_t as, int32_t b, uint32_t bs, int32_t from) { return uint32_t(std::max(std::min(a + int32_t(as), b + int32_t(bs)) - from, 0)); };
            scissor.extent = {size(whole.offset.x, whole.extent.width, some.offset.x, some.extent.width, scissor.offset.x),
                              size(whole.offset.y, whole.extent.height, some.offset.y, some.extent.height, scissor.offset.y)};
            vkCmdSetViewport(cmd, 0, 1, &v);
            vkCmdSetScissor(cmd, 0, 1, &scissor);
            viewportDirty = false;
        }
        ++g.stats.draws;
        if (d.state.topology == Topology::Quads && !d.indices) {
            BindIndices(g.arenas[size_t(g.quads.arena)].buffer, g.quads.at);
            for (uint32_t done = 0; done + 4 <= d.count; done += kQuads * 4)
                vkCmdDrawIndexed(cmd, std::min(d.count - done, kQuads * 4) / 4 * 6, 1, 0, int32_t(d.first + done), 0);
        } else if (fan) {
            BindIndices(g.arenas[size_t(g.quads.arena)].buffer, g.quads.at);
            vkCmdDrawIndexed(cmd, (d.count - 2) * 3, 1, kQuads * 6, int32_t(d.first), 0);
        } else if (d.indices) {
            if (d.indices == kStream) {
                BindIndices(slot.vertices.buffer, 0);
            } else {
                if (d.indices >= g.buffers.size() || g.buffers[d.indices].arena < 0) return;
                BindIndices(g.arenas[size_t(g.buffers[d.indices].arena)].buffer, g.buffers[d.indices].at);
            }
            vkCmdDrawIndexed(cmd, d.count, 1, d.first, 0, 0);
        } else {
            vkCmdDraw(cmd, d.count, 1, d.first, 0);
        }
    }
    void BindIndices(VkBuffer buffer, VkDeviceSize at) {
        if (indexBuffer == buffer && indexAt == at) return;
        vkCmdBindIndexBuffer(cmd, buffer, at, VK_INDEX_TYPE_UINT16);
        indexBuffer = buffer, indexAt = at;
    }

    VkCommandBuffer cmd;
    Slot& slot;
    const Frame& frame;
    Unfold whole;
    Image *colour = nullptr, *depth = nullptr;      // the target
    Twin *colourTwin = nullptr, *depthTwin = nullptr;
    Image *onColour = nullptr, *onDepth = nullptr;  // what the pass draws on
    uint16_t passKey = 0;
    Handle copied = 0;                              // the copy of the target whose twin has the samples
    std::optional<VkDescriptorSet> samplesSet;
    bool active = false, viewportDirty = true, query = false;
    uint32_t pending = 0;
    Command clear{Command::Clear};
    Rect viewport, part;
    VkPipeline pipeline = VK_NULL_HANDLE;
    PipelineKey pipelineKey{};
    VkDescriptorSet set = VK_NULL_HANDLE;
    std::array<uint32_t, kUniformBlocks> uniform{};
    VkBuffer vertexBuffer[2]{}, indexBuffer = VK_NULL_HANDLE;
    VkDeviceSize vertexAt[2]{}, indexAt = 0;
    int reference = -1, stencil = -1;
    int64_t blendColour = -1;
    std::array<float, 2> bias{};
};

void Prepare(VkCommandBuffer cmd) {
    Slot& slot = g.slots[vi::context()->slot];
    for (HostBuffer& b : slot.staging) FreeHost(b);
    for (Image& i : slot.images) FreeImage(i);
    for (const Buffer& b : slot.buffers) g.arenas[size_t(b.arena)].ranges.Give(b.at, b.size);
    for (VkFramebuffer f : slot.framebuffers) vkDestroyFramebuffer(g.device, f, nullptr);
    slot.staging.clear(), slot.images.clear(), slot.buffers.clear(), slot.framebuffers.clear();
    g.freeSets.insert(g.freeSets.end(), slot.sets.begin(), slot.sets.end());  // nothing uses them any more: written anew
    slot.sets.clear();
    g.freePictureSets.insert(g.freePictureSets.end(), slot.pictureSets.begin(), slot.pictureSets.end());
    slot.pictureSets.clear();
    for (VkSampler s : slot.samplers) vkDestroySampler(g.device, s, nullptr);
    slot.samplers.clear();
    for (uint32_t n : slot.queried) {
        uint64_t samples = 0;
        if (vkGetQueryPoolResults(g.device, slot.queries, n, 1, sizeof samples, &samples, sizeof samples, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
            Get().SetQueryResult(n, samples);
    }
    slot.queried.clear();
    vkCmdResetQueryPool(cmd, slot.queries, 0, kQueries);
    if (g.white.layout == VK_IMAGE_LAYOUT_UNDEFINED) {
        const VkClearColorValue values[2] = {{{1, 1, 1, 1}}, {{0, 0, 0, 0}}};
        int n = 0;
        for (Image* img : {&g.white, &g.black}) {
            Transition(cmd, *img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VK_REMAINING_ARRAY_LAYERS};
            vkCmdClearColorImage(cmd, img->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &values[n++], 1, &all);
            Transition(cmd, *img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        HostBuffer staging = MakeHost(kQuads * 12 + kFan * 6, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        uint16_t* out = reinterpret_cast<uint16_t*>(staging.data);
        for (uint32_t q = 0; q < kQuads; ++q)
            for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) *out++ = uint16_t(q * 4 + k);
        for (uint32_t t = 0; t < kFan; ++t)
            for (uint32_t k : {t + 1, t + 2, 0u}) *out++ = uint16_t(k);
        const VkBufferCopy c{0, g.quads.at, kQuads * 12 + kFan * 6};
        vkCmdCopyBuffer(cmd, staging.buffer, g.arenas[size_t(g.quads.arena)].buffer, 1, &c);
        slot.staging.push_back(staging);
        VkMemoryBarrier m{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        m.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, m.dstAccessMask = VK_ACCESS_INDEX_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &m, 0, nullptr, 0, nullptr);
    }
    Upload(cmd, slot);
}

bool MakeSamplesLayout() {
    if (g.samplesLayout || !g.sampleShading) return g.samplesLayout;
    const VkDescriptorSetLayout layouts[3] = {g.uniformLayout, g.textureLayout, g.pictureLayout};
    const VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 3, pl.pSetLayouts = layouts, pl.pushConstantRangeCount = 1, pl.pPushConstantRanges = &push;
    return Check(vkCreatePipelineLayout(g.device, &pl, nullptr, &g.samplesLayout), "pipeline layout");
}

void UseOptions(Slot& slot) {
    Options now = wanted;
    now.samples = int(std::bit_floor(unsigned(std::clamp(now.samples, 1, g.sampleLimit))));
    if (now.samples > 1 && !MakeFilter(kDepthResolve)) now.samples = g.sampleLimit = 1;
    if (now.anisotropy != g.options.anisotropy) {
        for (auto& [k, set] : g.sets) slot.sets.push_back(set);
        for (auto& [k, sampler] : g.samplers) slot.samplers.push_back(sampler);
        g.sets.clear(), g.samplers.clear();
        ++g.epoch;
    }
    if (now.samples != g.options.samples) {
        if (g.noSamples.image) Retire(slot, g.noSamples);
        for (Twin& t : g.twins) {  // every frame begins with a clear: nothing of the last one is needed
            if (t.image.image) Retire(slot, t.image);
            t = {};
        }
    }
    if (now.samples > 1 && !g.noSamples.image && MakeSamplesLayout()) {
        TextureInfo one;
        one.target = true;
        if (MakeImage(g.noSamples, one, now.samples)) g.stats.textureBytes += g.noSamples.memory.size;
        else FreeImage(g.noSamples);
    }
    g.options = now;
}

std::vector<ImageState> States() {
    std::vector<ImageState> states;
    states.reserve(g.images.size() + 1);
    for (size_t i = 0; i < g.images.size(); ++i) states.push_back({g.images[i].layout, g.twins[i].image.layout, g.twins[i].live, g.twins[i].newer});
    states.push_back({g.noSamples.layout, VK_IMAGE_LAYOUT_UNDEFINED, false, false});
    return states;
}

void SetStates(const std::vector<ImageState>& states) {
    for (size_t i = 0; i < g.images.size(); ++i)
        g.images[i].layout = states[i].layout, g.twins[i].image.layout = states[i].twin, g.twins[i].live = states[i].live, g.twins[i].newer = states[i].newer;
    g.noSamples.layout = states.back().layout;
}

// A display far above the steps' rate shows many pictures of one frame: from four on its commands are kept. Null: they weren't
VkCommandBuffer Keep(Slot& slot, const Frame& frame, uint32_t constants) {
    static const bool wished = [] { const char* value = std::getenv("FSW_VK_KEEP"); return !value || *value != '0'; }();
    constexpr int kMany = 4;
    if (!wished || g.picturesBefore < kMany || vi::context()->views > 1) return VK_NULL_HANDLE;
    Recorded& r = slot.recorded;
    if (!r.cmd) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, pool.queueFamilyIndex = vi::context()->queueFamily;
        if (!g.commands && !Check(vkCreateCommandPool(g.device, &pool, nullptr, &g.commands), "command pool")) return VK_NULL_HANDLE;
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = g.commands, ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = 1;
        if (!Check(vkAllocateCommandBuffers(g.device, &ai, &r.cmd), "command buffer")) return r.cmd = VK_NULL_HANDLE;
    }
    std::vector<ImageState> now = States();
    if (r.number == frame.number && r.epoch == g.epoch && r.uniforms == slot.uniforms.buffer && r.vertices == slot.vertices.buffer &&
        r.constants == constants && r.before == now) {
        SetStates(r.after);
        slot.queried = r.queried;
        const Stats stats = g.stats;
        g.stats = r.stats;
        g.stats.textureBytes = stats.textureBytes, g.stats.bufferBytes = stats.bufferBytes, g.stats.pipelinesMade = 0;
        return r.cmd;
    }
    vkResetCommandBuffer(r.cmd, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    vkBeginCommandBuffer(r.cmd, &bi);
    Replay(r.cmd, slot, frame, constants).Run();
    vkEndCommandBuffer(r.cmd);
    r.number = frame.number, r.epoch = g.epoch;
    r.uniforms = slot.uniforms.buffer, r.vertices = slot.vertices.buffer, r.constants = constants;
    r.before = std::move(now), r.after = States();
    r.queried = slot.queried, r.stats = g.stats;
    return r.cmd;
}

void DrawFrame(VkCommandBuffer cmd) {
    const vi::Context* ctx = vi::context();
    Slot& slot = g.slots[ctx->slot];
    const Frame& frame = Get().Shown();
    const Stats kept = g.stats;
    g.stats = {};
    g.stats.textureBytes = kept.textureBytes, g.stats.bufferBytes = kept.bufferBytes;
    // Behind the frame's constants those that last
    const Bytes& lasting = Get().Kept().constants;
    const size_t at = (frame.uniforms.size() + 255) & ~size_t(255);
    const bool moved = Stream(slot.uniforms, frame.uniforms, 4096 + 256 + lasting.size(), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    if (slot.uniforms.data && !frame.kept.empty() && !lasting.empty()) std::memcpy(slot.uniforms.data + at, lasting.data(), lasting.size());
    Stream(slot.vertices, frame.vertices, 256, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    if (moved) {
        VkDescriptorBufferInfo info[kUniformBlocks];
        for (int i = 0; i < kUniformBlocks; ++i) info[i] = {slot.uniforms.buffer, 0, kUniformRange[i]};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = slot.uniformSet, w.descriptorCount = kUniformBlocks, w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, w.pBufferInfo = info;
        vkUpdateDescriptorSets(g.device, 1, &w, 0, nullptr);
    }
    UseOptions(slot);
    if (slot.uniforms.data && slot.vertices.data) Get().BlendInto(slot.uniforms.data, slot.vertices.data);
    if (g.number != frame.number) g.picturesBefore = std::exchange(g.pictures, 0), g.number = frame.number;
    ++g.pictures;
    if (const VkCommandBuffer kept = Keep(slot, frame, uint32_t(at))) cmd = vi::insert(kept);
    else Replay(cmd, slot, frame, uint32_t(at)).Run();
    vi::endPass(cmd, vi::Pass::Scene);
    if (Image* picture = ImageOf(frame.present)) {
        Transition(cmd, *picture, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        Image target;  // the display's image: only its layout is ours for a moment
        target.image = ctx->targetImage, target.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        Transition(cmd, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageBlit blit{};
        blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {picture->info.width, picture->info.height, 1};
        blit.dstOffsets[1] = {ctx->targetW, ctx->targetH, 1};
        const bool same = picture->info.width == ctx->targetW && picture->info.height == ctx->targetH;
        vkCmdBlitImage(cmd, picture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       same ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        Transition(cmd, target, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    g.stats.pipelines = uint32_t(g.pipelines.size()), g.stats.textureSets = uint32_t(g.sets.size());
}

void SavePipelineCache() {
    if (cacheFile.empty() || !g.cache) return;
    size_t size = 0;
    vkGetPipelineCacheData(g.device, g.cache, &size, nullptr);
    std::vector<char> data(size);
    if (!size || vkGetPipelineCacheData(g.device, g.cache, &size, data.data()) != VK_SUCCESS) return;
    std::error_code ec;
    std::filesystem::create_directories(cacheFile.parent_path(), ec);
    std::ofstream(cacheFile, std::ios::binary).write(data.data(), std::streamsize(size));
}

void Release(bool deviceGoing) {
    if (!deviceGoing || !g.device) return;  // nothing here has the size of the display's target
    vkDeviceWaitIdle(g.device);
    SavePipelineCache();
    for (Slot& s : g.slots) {
        for (HostBuffer& b : s.staging) FreeHost(b);
        for (Image& i : s.images) FreeImage(i);
        for (VkFramebuffer f : s.framebuffers) vkDestroyFramebuffer(g.device, f, nullptr);
        FreeHost(s.uniforms), FreeHost(s.vertices);
        if (s.queries) vkDestroyQueryPool(g.device, s.queries, nullptr);
        for (VkSampler sampler : s.samplers) vkDestroySampler(g.device, sampler, nullptr);
    }
    for (Image& i : g.images) FreeImage(i);
    for (Twin& t : g.twins) FreeImage(t.image);
    FreeImage(g.white), FreeImage(g.black), FreeImage(g.noSamples);
    if (g.samplesLayout) vkDestroyPipelineLayout(g.device, g.samplesLayout, nullptr);
    FreeHost(g.missing);
    if (g.commands) vkDestroyCommandPool(g.device, g.commands, nullptr);
    for (auto& [k, f] : g.filterTargets) vkDestroyFramebuffer(g.device, f, nullptr);
    for (WholePass& f : g.filters) {
        if (f.pipeline) vkDestroyPipeline(g.device, f.pipeline, nullptr);
        if (f.layout) vkDestroyPipelineLayout(g.device, f.layout, nullptr);
        if (f.pass) vkDestroyRenderPass(g.device, f.pass, nullptr);
    }
    if (g.picturePool) vkDestroyDescriptorPool(g.device, g.picturePool, nullptr);
    if (g.pictureLayout) vkDestroyDescriptorSetLayout(g.device, g.pictureLayout, nullptr);
    if (g.pictureSampler) vkDestroySampler(g.device, g.pictureSampler, nullptr);
    for (auto& [k, f] : g.framebuffers) vkDestroyFramebuffer(g.device, f, nullptr);
    for (auto& [k, p] : g.pipelines) if (p) vkDestroyPipeline(g.device, p, nullptr);
    for (auto& [k, s] : g.samplers) vkDestroySampler(g.device, s, nullptr);
    std::vector<VkShaderModule> modules;
    for (Module& m : g.modules) modules.push_back(m.vertex), modules.push_back(m.fragment);
    for (auto& [code, m] : g.perSample) modules.push_back(m);
    std::sort(modules.begin(), modules.end());
    modules.erase(std::unique(modules.begin(), modules.end()), modules.end());
    for (VkShaderModule m : modules) if (m) vkDestroyShaderModule(g.device, m, nullptr);
    for (auto& [k, p] : g.passes) vkDestroyRenderPass(g.device, p, nullptr);
    for (VkDescriptorPool p : g.pools) vkDestroyDescriptorPool(g.device, p, nullptr);
    if (g.uniformPool) vkDestroyDescriptorPool(g.device, g.uniformPool, nullptr);
    if (g.pipelineLayout) vkDestroyPipelineLayout(g.device, g.pipelineLayout, nullptr);
    if (g.uniformLayout) vkDestroyDescriptorSetLayout(g.device, g.uniformLayout, nullptr);
    if (g.textureLayout) vkDestroyDescriptorSetLayout(g.device, g.textureLayout, nullptr);
    if (g.cache) vkDestroyPipelineCache(g.device, g.cache, nullptr);
    for (Arena& a : g.arenas) vkDestroyBuffer(g.device, a.buffer, nullptr);
    for (auto& list : g.memory) for (Memory& m : list) vkFreeMemory(g.device, m.memory, nullptr);
    g = {};
}

bool CreateObjects(const vi::Context& c) {
    VkPhysicalDeviceFeatures features{};
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceFeatures(c.physical, &features);
    vkGetPhysicalDeviceProperties(c.physical, &properties);
    g.blocks = features.textureCompressionBC;
    g.fans = c.fans;
    g.anisotropy = features.samplerAnisotropy ? properties.limits.maxSamplerAnisotropy : 1;
    for (VkFormat f : {VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT}) {
        VkFormatProperties p;
        vkGetPhysicalDeviceFormatProperties(c.physical, f, &p);
        g.depthFormat = f;
        if (p.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) break;
    }
    g.sampleShading = features.sampleRateShading;
    // Anti-aliasing: what every target of the scene takes, its depth also read by a shader
    const VkPhysicalDeviceLimits& l = properties.limits;
    VkSampleCountFlags counts = l.framebufferColorSampleCounts & l.framebufferDepthSampleCounts & l.framebufferStencilSampleCounts &
                                l.sampledImageDepthSampleCounts;
    for (const auto& [f, usage] : {std::pair<VkFormat, VkImageUsageFlags>{VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT},
                                   {g.depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT}}) {
        VkImageFormatProperties p{};
        const VkResult r = vkGetPhysicalDeviceImageFormatProperties(c.physical, f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &p);
        counts &= r == VK_SUCCESS ? p.sampleCounts : 0;
    }
    g.sampleLimit = 1;
    while (g.sampleLimit < 8 && counts & VkSampleCountFlags(g.sampleLimit * 2)) g.sampleLimit *= 2;
    Get().SetUniformAlignment(std::max(uint32_t(properties.limits.minUniformBufferOffsetAlignment), 64u));
    VkDescriptorSetLayoutBinding b[kTextures]{};
    for (uint32_t i = 0; i < kUniformBlocks; ++i)
        b[i] = {i, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = kUniformBlocks, li.pBindings = b;
    if (!Check(vkCreateDescriptorSetLayout(g.device, &li, nullptr, &g.uniformLayout), "set layout")) return false;
    for (uint32_t i = 0; i < kTextures; ++i)
        b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    li.bindingCount = kTextures;
    if (!Check(vkCreateDescriptorSetLayout(g.device, &li, nullptr, &g.textureLayout), "set layout")) return false;
    const VkDescriptorSetLayout layouts[2] = {g.uniformLayout, g.textureLayout};
    const VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 2, pl.pSetLayouts = layouts, pl.pushConstantRangeCount = 1, pl.pPushConstantRanges = &push;
    if (!Check(vkCreatePipelineLayout(g.device, &pl, nullptr, &g.pipelineLayout), "pipeline layout")) return false;
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, kFrames * kUniformBlocks};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = kFrames, pi.poolSizeCount = 1, pi.pPoolSizes = &size;
    if (!Check(vkCreateDescriptorPool(g.device, &pi, nullptr, &g.uniformPool), "descriptor pool")) return false;
    for (Slot& s : g.slots) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = g.uniformPool, ai.descriptorSetCount = 1, ai.pSetLayouts = &g.uniformLayout;
        if (!Check(vkAllocateDescriptorSets(g.device, &ai, &s.uniformSet), "descriptor set")) return false;
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_OCCLUSION, qi.queryCount = kQueries;
        if (!Check(vkCreateQueryPool(g.device, &qi, nullptr, &s.queries), "query pool")) return false;
    }
    std::vector<char> data;
    if (std::ifstream in(cacheFile, std::ios::binary); !cacheFile.empty() && in) data.assign(std::istreambuf_iterator<char>(in), {});
    VkPipelineCacheCreateInfo pc{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    pc.initialDataSize = data.size(), pc.pInitialData = data.data();
    if (vkCreatePipelineCache(g.device, &pc, nullptr, &g.cache) != VK_SUCCESS) g.cache = VK_NULL_HANDLE;
    g.missing = MakeHost(32, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    if (!g.missing.data) return false;
    const float ones[4] = {1, 1, 1, 1};
    std::memset(g.missing.data, 0, 16);
    std::memcpy(g.missing.data + 16, ones, 16);
    g.quads = TakeBuffer(kQuads * 12 + kFan * 6);
    TextureInfo one;
    if (!MakeImage(g.white, one)) return false;
    one.shape = Shape::Cube;
    if (!MakeImage(g.black, one)) return false;
    log::print("vk_gpu: textures %s, depth %s", g.blocks ? "block compressed" : "expanded to RGBA",
               g.depthFormat == VK_FORMAT_D24_UNORM_S8_UINT ? "24 bit" : "32 bit float");
    return g.quads.arena >= 0;
}
}  // namespace

void setPipelineCache(const std::filesystem::path& file) { cacheFile = file; }
void savePipelineCache() {
    if (g.registered && g.cache) SavePipelineCache();
}

bool init() {
    const vi::Context* c = vi::context();
    if (!c) return false;
    g.device = c->device;
    if (!CreateObjects(*c)) {
        log::print("vk_gpu: cannot create the renderer objects");
        Release(true);
        return false;
    }
    vi::Hooks h;
    h.prepare = Prepare, h.draw = DrawFrame, h.release = Release;
    vi::setHooks(h);
    g.registered = true;
    return true;
}

void shutdown() {
    if (!g.registered) return;
    vi::setHooks({});
    Release(true);
}

void configure(const Options& options) {
    if (options.targetFps != wanted.targetFps || options.minimumScale != wanted.minimumScale || options.firstScale != wanted.firstScale)
        scale.Begin(std::max(options.firstScale, options.minimumScale));
    wanted = options;
}
void recordRenderTime(float seconds) {
    if (wanted.targetFps) scale.Record(seconds, wanted.targetFps, wanted.minimumScale);
}
bool dynamicResolution() { return wanted.targetFps != 0; }
int renderScale() { return scale.percent; }
int maxSamples() { return g.sampleLimit; }

Stats lastFrameStats() { return g.stats; }

}  // namespace fsw::vkgpu

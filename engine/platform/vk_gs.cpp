#include "platform/vk_gs.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <tuple>
#include <deque>
#include <vector>

#include "platform/fs_util.h"
#include "platform/log.h"
#include "platform/vk_internal.h"
#include "render/compact_texture.h"
#include "render/workers.h"
#include "render/mesh_batch.h"
#include "render/frame_layout.h"
#include "render/draw_state.h"
#include "render/fs_effects.h"
#include "render/blur_kernel.h"
#include "render/mesh_uniforms.h"

namespace fsw::vkgs {
namespace {
using namespace fsw::render;
namespace vi = fsw::vk::internal;

VideoOptions video;
float poseFraction = 1;
int renderPercent = 100, samples = 0;
float renderSeconds = 0, maxAnisotropy = 1;
// Tile GPUs: the lossless compact textures (render/compact_texture.h: palette indices, 16-bit colour) go to the
// device as the RGBA they decode to, sampled by the texture unit (gs.frag's mode 0) instead of gs.frag's per-texel
// palette lookups and manual filtering. The CPU copies stay compact. FSW_VK_EXPAND=0 / 1 overrides.
bool expandTextures = false;
int sampleLimit = 1;  // the most MSAA samples the frame's attachments (and FSBLUR's depth sampling) support

struct PushConstants {
    float map[4];
    float fogcol[4];
    float region[4];
    float lod[4];  // MipLod: K, 2^L, max level (a vec4: before texSize to keep the std430 offsets equal)
    float texSize[2];
    int32_t flags, tfx, atst, aref;
    int32_t mesh, sampling;  // mesh draws: index of the draw's MeshUniforms
};
static_assert(sizeof(PushConstants) == 96, "push constant layout");
struct RemapConstants {
    int32_t rect[4];
    int32_t display[2];
    int32_t controls[2];
    int32_t outputSize[4];
    int32_t sourceRect[4];
    int32_t outputRect[4];
    int32_t dither[4];  // row y: the four entries as signed bytes, column x in bits 8x..8x+7
};
static_assert(sizeof(RemapConstants) == 96, "remap push constant layout");
// fx.vert / fx.frag (full-screen effect passes)
struct FxConstants {
    float colour[4];
    float params[4];  // FIX folded into the pixel, output bias, Z
    int32_t mode[4];  // FxMode, flags, alpha test, alpha reference
};
static_assert(sizeof(FxConstants) == 48, "fx push constant layout");
enum : int32_t { FX_TCC = 1, FX_FRAME_SOURCE = 2, FX_FRAME_TARGET = 4, FX_FOLD_FIX = 8, FX_LINEAR = 16, FX_HALF = 32 };
// fx_blur.frag ([display] fx_separable)
struct BlurConstants {
    float rect[4];
    float weights[4];  // z: fx.vert's Z (FxConstants::params[2]), 0
    float axis[4];
    float pairWeights[4];
    float pairOffsets[4];
};
static_assert(sizeof(BlurConstants) == 80, "fx_blur push constant layout");
struct FxVertex {
    float x, y, u, v;
};
enum : int32_t { F_TEXTURED = 1, F_TCC = 2, F_FOG = 4, F_ATEST = 8, F_INVERT = 16, F_REGION_U = 32, F_REGION_V = 64,
                 F_REPEAT_U = 128, F_REPEAT_V = 256, F_LOD_FIXED = 512, F_MIPMAP = 1024, F_MIP_NEAREST = 2048, F_GRADIENTS = 4096,
                 F_COVERAGE = 8192, F_SAMPLES_SHIFT = 14 };

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    void* mapped = nullptr;
};
struct GpuTexture {
    struct Binding {
        VkSampler sampler;
        VkDescriptorSet set;
    };
    // per frame slot: the sets come from that slot's descriptor pool (Frame::pool) of `generation`
    std::vector<Binding> bindings[vi::kMaxFramesInFlight];
    uint64_t generation[vi::kMaxFramesInFlight]{};
    Buffer colours;
    unsigned stride = 4;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    int width = 0, height = 0, levels = 0;
    uint64_t version = 0;
    bool ready = false;
    uint8_t minAlpha = 0;  // the lowest alpha of any texel of any level, as gs.frag reads it (0..255)
};

// a MeshStore buffer on the device: vertices (+ indices)
struct GpuMesh {
    bool rigid = false;
    VkIndexType indexType = VK_INDEX_TYPE_UINT32;
    VkBuffer vertices = VK_NULL_HANDLE, indices = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory = VK_NULL_HANDLE, indexMemory = VK_NULL_HANDLE;
    bool ready = false;
};

// A render target of the full-screen effects (render/fs_effects.h FxTargetDesc) at the output's resolution
struct FxTarget {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    int width = 0, height = 0;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
};

struct Lane {
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer buffer = VK_NULL_HANDLE;
    Stats stats;
    bool ok = false;
};

// What the CPU writes while recording one frame, once per frame slot (vi::kMaxFramesInFlight): reused only after the
// fence of the frame that last used the slot, so the frame still on the GPU keeps its own.
struct Frame {
    uint32_t index = 0;
    Lane lanes[maxThreads];
    VkDescriptorPool pool = VK_NULL_HANDLE;
    uint32_t poolSets = 0, allocated = 0;
    uint64_t generation = 0;  // State::generation when `pool` was last reset or made (GpuTexture::generation)
    VkDescriptorSet palette = VK_NULL_HANDLE, remapSet = VK_NULL_HANDLE, meshSet = VK_NULL_HANDLE;
    Buffer vertices, listIndices, staging, meshStaging, meshUniforms, bones, fxVertices;
    VkDescriptorPool fxPool = VK_NULL_HANDLE;
    uint32_t fxPoolSets = 0;
    // textures and meshes destroyed or replaced while this slot was recorded: the other slot's frame may still draw
    // with them; freed when this slot comes round again (its fence has passed by then, and the other's before it)
    std::vector<GpuTexture> deadTextures;
    std::vector<GpuMesh> deadMeshes;
};

struct State {
    Frame frames[vi::kMaxFramesInFlight];
    bool registered = false;
    VkDevice device = VK_NULL_HANDLE;
    // The frame's render passes: colour (the target or `frame`), the whole alpha (`alpha`), depth. `pass` starts a
    // frame (depth and alpha cleared), `passLoad` continues it after a full-screen effect, `passFx` runs effect
    // passes on the frame (depth read-only: tested by the sprites and sampled by FSBLUR). All three are compatible:
    // the pipelines and framebuffers are shared.
    VkRenderPass pass = VK_NULL_HANDLE, passLoad = VK_NULL_HANDLE, passFx = VK_NULL_HANDLE;
    VkRenderPass clearPass = VK_NULL_HANDLE, clearOnlyPass = VK_NULL_HANDLE;
    // MSAA (VideoOptions::msaa): the same five passes at `passSamples` samples. Colour and alpha are drawn into
    // `msColour` / `msAlpha` and resolved into the target or `frame` and `alpha` as each pass ends (attachments 3 and
    // 4), so everything that samples the frame between passes reads the resolved picture; depth (and the stencil
    // count) is the multisampled `depth` itself (FSBLUR samples its sample 0: fx.frag FSW_MS_DEPTH). `msCopyPass`
    // brings a picture already on the target into `msColour` at the frame's start.
    VkRenderPass msPass = VK_NULL_HANDLE, msPassLoad = VK_NULL_HANDLE, msPassFx = VK_NULL_HANDLE;
    VkRenderPass msClearPass = VK_NULL_HANDLE, msClearOnlyPass = VK_NULL_HANDLE, msCopyPass = VK_NULL_HANDLE;
    int passSamples = 0;
    int fbSamples = 1;  // the framebuffer's sample count (1: no MSAA)
    VkImage msColour = VK_NULL_HANDLE, msAlpha = VK_NULL_HANDLE;
    VkDeviceMemory msColourMemory = VK_NULL_HANDLE, msAlphaMemory = VK_NULL_HANDLE;
    VkImageView msColourView = VK_NULL_HANDLE, msAlphaView = VK_NULL_HANDLE;
    VkFramebuffer msCopyFramebuffer = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkImageView framebufferView = VK_NULL_HANDLE;
    int fbW = 0, fbH = 0;
    VkImage depth = VK_NULL_HANDLE;
    VkDeviceMemory depthMemory = VK_NULL_HANDLE;
    VkImageView depthView = VK_NULL_HANDLE;
    // Depth + stencil for shadows (prefer sampleable D24S8 on tilers, fall back to D32S8 or D32 alone
    // and the stencil draws are left out); `depthSampleView` the depth aspect alone (FSBLUR samples it)
    VkFormat depthFormat = VK_FORMAT_D32_SFLOAT;
    bool stencil = false;
    VkImageView depthSampleView = VK_NULL_HANDLE;
    // the frame's whole alpha byte (A / 255) next to the colour attachment's min(A, 0x80) / 0x80
    VkImage alpha = VK_NULL_HANDLE;
    VkDeviceMemory alphaMemory = VK_NULL_HANDLE;
    VkImageView alphaView = VK_NULL_HANDLE, alphaSampleView = VK_NULL_HANDLE;
    VkFormat alphaFormat = VK_FORMAT_R8_UNORM;
    // RGBREMAP (render/display_remap.h): GS draws of a Remap16 frame go into `frame` (the PSMCT32 target), the remap
    // pass writes the target from it
    VkImage frame = VK_NULL_HANDLE;
    VkDeviceMemory frameMemory = VK_NULL_HANDLE;
    VkImageView frameView = VK_NULL_HANDLE;
    VkFramebuffer frameFramebuffer = VK_NULL_HANDLE, remapFramebuffer = VK_NULL_HANDLE;
    VkRenderPass remapPass = VK_NULL_HANDLE;
    VkPipelineLayout remapLayout = VK_NULL_HANDLE;
    VkPipeline remapPipeline = VK_NULL_HANDLE;
    VkShaderModule remapVert = VK_NULL_HANDLE, remapFrag = VK_NULL_HANDLE;
    VkSampler remapSampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE, meshSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkShaderModule vert = VK_NULL_HANDLE, frag = VK_NULL_HANDLE, meshVert = VK_NULL_HANDLE, fragMs = VK_NULL_HANDLE;
    std::map<uint64_t, VkPipeline> pipelines;
    // The driver's compiled pipelines and the keys drawn so far, kept between runs (setPipelineCache): the keys are
    // created again at start, so a mission's first frames find their pipelines (tile GPUs compile at creation)
    VkPipelineCache cache = VK_NULL_HANDLE;
    std::map<uint32_t, VkSampler> samplers;
    // Native store IDs are compact and reused. Growing the tables at the
    // back must preserve pointers in the current upload batch.
    std::deque<GpuTexture> textures;
    std::deque<GpuMesh> meshes;
    uint32_t liveTextures = 0;
    uint64_t generation = 1;  // counts descriptor pool resets of every slot
    GpuTexture white, sceneColour;
    // full-screen effects
    VkRenderPass fxTargetPass = VK_NULL_HANDLE;
    VkDescriptorSetLayout fxSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout fxLayout = VK_NULL_HANDLE, fxBlurLayout = VK_NULL_HANDLE;
    VkShaderModule fxVert = VK_NULL_HANDLE, fxFrag = VK_NULL_HANDLE, fxPcFrag = VK_NULL_HANDLE, fxMsFrag = VK_NULL_HANDLE,
                   fxBlurFrag = VK_NULL_HANDLE;
    VkSampler fxLinear = VK_NULL_HANDLE, fxNearest = VK_NULL_HANDLE;
    std::map<uint32_t, VkPipeline> fxPipelines;
    std::vector<FxTarget> fxTargets;
    bool depthSampled = false;  // the depth format sampleable (FSBLUR's depth pass)
    int remapBypass = 0;
    Stats stats;
};
State g;
Frame* fr = &g.frames[0];  // the slot being recorded (prepare / draw)

bool makeBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    if (vkCreateBuffer(g.device, &bi, nullptr, &b.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g.device, b.buffer, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(g.device, &ai, nullptr, &b.memory) != VK_SUCCESS) return false;
    vkBindBufferMemory(g.device, b.buffer, b.memory, 0);
    vkMapMemory(g.device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped);
    b.size = size;
    return true;
}
void freeBuffer(Buffer& b) {
    if (b.buffer) vkDestroyBuffer(g.device, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(g.device, b.memory, nullptr);
    b = Buffer{};
}
bool ensureBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage) {
    if (b.size >= size) return true;
    freeBuffer(b);
    VkDeviceSize n = 1 << 16;
    while (n < size) n <<= 1;
    return makeBuffer(b, n, usage);
}

bool makeDeviceBuffer(VkBuffer* buf, VkDeviceMemory* mem, VkDeviceSize size, VkBufferUsageFlags usage) {
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vkCreateBuffer(g.device, &bi, nullptr, buf) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(g.device, *buf, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, 0);
    if (vkAllocateMemory(g.device, &ai, nullptr, mem) != VK_SUCCESS) return false;
    vkBindBufferMemory(g.device, *buf, *mem, 0);
    return true;
}
void freeMesh(GpuMesh& m) {
    if (m.vertices) vkDestroyBuffer(g.device, m.vertices, nullptr);
    if (m.indices) vkDestroyBuffer(g.device, m.indices, nullptr);
    if (m.vertexMemory) vkFreeMemory(g.device, m.vertexMemory, nullptr);
    if (m.indexMemory) vkFreeMemory(g.device, m.indexMemory, nullptr);
    m = GpuMesh{};
}

void freeTexture(GpuTexture& t) {
    freeBuffer(t.colours);
    if (t.view) vkDestroyImageView(g.device, t.view, nullptr);
    if (t.image) vkDestroyImage(g.device, t.image, nullptr);
    if (t.memory) vkFreeMemory(g.device, t.memory, nullptr);
    t = GpuTexture{};
}
bool makeTexture(GpuTexture& t, int w, int h, int levels, const CompactTexture& compact = {}) {
    t.stride = compact.stride;
    if (!compact.palette.empty() || &t == &g.white) {
        // The white fallback also supplies a valid descriptor for direct colour.
        size_t size = std::max<size_t>(4, compact.palette.size() * 4);
        if (!makeBuffer(t.colours, size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) || !t.colours.mapped) return false;
        if (!compact.palette.empty()) std::memcpy(t.colours.mapped, compact.palette.data(), size);
    }
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = t.stride == 1 ? VK_FORMAT_R8_UNORM : t.stride == 2 ? VK_FORMAT_R8G8_UNORM : VK_FORMAT_R8G8B8A8_UNORM;
    ii.extent = {uint32_t(w), uint32_t(h), 1};
    ii.mipLevels = uint32_t(levels);
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (vkCreateImage(g.device, &ii, nullptr, &t.image) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g.device, t.image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, 0);
    if (vkAllocateMemory(g.device, &ai, nullptr, &t.memory) != VK_SUCCESS) return false;
    vkBindImageMemory(g.device, t.image, t.memory, 0);
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = t.image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = ii.format;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, uint32_t(levels), 0, 1};
    if (vkCreateImageView(g.device, &vci, nullptr, &t.view) != VK_SUCCESS) return false;
    t.width = w;
    t.height = h;
    t.levels = levels;
    return true;
}

// the aspects of the depth buffer (layout transitions of a depth / stencil image take both)
VkImageAspectFlags depthAspects() {
    return VK_IMAGE_ASPECT_DEPTH_BIT | (g.stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
}

void imageBarrier(VkCommandBuffer cmd, VkImage image, int levels, VkImageLayout from, VkImageLayout to,
                  VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, 0, uint32_t(levels), 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &b);
}

// --- pipelines ---------------------------------------------------------------------------------------------------
VkBlendFactor toVk(BlendFactor f) {
    switch (f) {
    case BlendFactor::Zero: return VK_BLEND_FACTOR_ZERO;
    case BlendFactor::One: return VK_BLEND_FACTOR_ONE;
    case BlendFactor::SrcAlpha: return VK_BLEND_FACTOR_SRC_ALPHA;
    case BlendFactor::OneMinusSrcAlpha: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case BlendFactor::DstAlpha: return VK_BLEND_FACTOR_DST_ALPHA;
    case BlendFactor::OneMinusDstAlpha: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case BlendFactor::Constant: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case BlendFactor::OneMinusConstant: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    }
    return VK_BLEND_FACTOR_ONE;
}
VkBlendOp toVk(BlendOp o) {
    return o == BlendOp::Subtract ? VK_BLEND_OP_SUBTRACT : o == BlendOp::ReverseSubtract ? VK_BLEND_OP_REVERSE_SUBTRACT : VK_BLEND_OP_ADD;
}
VkCompareOp toVk(CompareOp c) {
    switch (c) {
    case CompareOp::Never: return VK_COMPARE_OP_NEVER;
    case CompareOp::Less: return VK_COMPARE_OP_LESS;
    case CompareOp::LessOrEqual: return VK_COMPARE_OP_LESS_OR_EQUAL;
    case CompareOp::Equal: return VK_COMPARE_OP_EQUAL;
    case CompareOp::GreaterOrEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
    case CompareOp::Greater: return VK_COMPARE_OP_GREATER;
    case CompareOp::NotEqual: return VK_COMPARE_OP_NOT_EQUAL;
    default: return VK_COMPARE_OP_ALWAYS;
    }
}

struct PipelineKey {
    BlendDesc blend;
    uint32_t writeMask = 0xf;  // R G B A
    CompareOp depth = CompareOp::Always;
    bool depthWrite = false;
    Topology topology = Topology::Triangles;
    bool rigid = false;
    bool mesh = false;  // the mesh vertex format and shader (DrawKind::Mesh)
    CullMode cull = CullMode::None;
    StencilMode stencil = StencilMode::Off;
    int samples = 1;  // 1, 2, 4, 8
    // gs.frag's specialisation constants: kTest (the program can discard), kGeneral (the whole pixel pipeline)
    bool test = true, general = true;
    uint64_t pack() const {
        return uint64_t(blend.enable) | uint64_t(blend.src) << 1 | uint64_t(blend.dst) << 4 | uint64_t(blend.op) << 7 |
               uint64_t(writeMask) << 9 | uint64_t(depth) << 13 | uint64_t(depthWrite) << 16 | uint64_t(topology) << 17 |
               uint64_t(mesh) << 18 | uint64_t(cull) << 19 | uint64_t(stencil) << 21 |
               uint64_t(samples > 1 ? std::countr_zero(unsigned(samples)) : 0) << 24 | uint64_t(rigid) << 27 |
               uint64_t(test) << 28 | uint64_t(general) << 29;
    }
    static PipelineKey unpack(uint64_t v) {
        PipelineKey k;
        k.blend.enable = v & 1;
        k.blend.src = BlendFactor(v >> 1 & 7);
        k.blend.dst = BlendFactor(v >> 4 & 7);
        k.blend.op = BlendOp(v >> 7 & 3);
        k.writeMask = uint32_t(v >> 9 & 15);
        k.depth = CompareOp(v >> 13 & 7);
        k.depthWrite = v >> 16 & 1;
        k.topology = Topology(v >> 17 & 1);
        k.mesh = v >> 18 & 1;
        k.cull = CullMode(v >> 19 & 3);
        k.stencil = StencilMode(v >> 21 & 7);
        k.samples = 1 << (v >> 24 & 7);
        k.rigid = v >> 27 & 1;
        k.test = v >> 28 & 1;
        k.general = v >> 29 & 1;
        return k;
    }
};

VkPipelineColorBlendAttachmentState alphaBlendState(const VkPipelineColorBlendAttachmentState& colour) {
    if (g.alphaFormat != VK_FORMAT_R8_UNORM) return colour;  // same state, sample A (ensureFramebuffer)
    VkPipelineColorBlendAttachmentState alpha{};
    if (colour.colorWriteMask & VK_COLOR_COMPONENT_A_BIT) alpha.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;
    return alpha;
}

unsigned pipelinesUnsaved = 0;  // pipelines made since the cache file was last written
VkPipeline pipelineFor(const PipelineKey& k, bool cachedOnly) {
    const uint64_t key = k.pack();
    auto it = g.pipelines.find(key);
    if (it != g.pipelines.end()) return it->second;
    if (cachedOnly) return VK_NULL_HANDLE;
    VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = k.mesh ? g.meshVert : g.vert;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = k.samples > 1 ? g.fragMs : g.frag;
    stages[1].pName = "main";
    const VkBool32 constants[2] = {k.test, k.general};
    const VkSpecializationMapEntry entries[2] = {{0, 0, sizeof(VkBool32)}, {1, sizeof(VkBool32), sizeof(VkBool32)}};
    const VkSpecializationInfo spec{2, entries, sizeof constants, constants};
    stages[1].pSpecializationInfo = &spec;
    const VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attrs[5] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, uint32_t(offsetof(Vertex, x))},
        {1, 0, VK_FORMAT_R8G8B8A8_UNORM, uint32_t(offsetof(Vertex, r))},
        {2, 0, VK_FORMAT_R32G32B32_SFLOAT, uint32_t(offsetof(Vertex, s))},
        {3, 0, VK_FORMAT_R8_UNORM, uint32_t(offsetof(Vertex, fog))},
        {4, 0, VK_FORMAT_R32_SFLOAT, uint32_t(offsetof(Vertex, w))}};
    const VkVertexInputBindingDescription meshBindings[2] = {{0, k.rigid ? uint32_t(offsetof(MeshVertex, bones)) : uint32_t(sizeof(MeshVertex)), VK_VERTEX_INPUT_RATE_VERTEX},
                                                             {1, 4, VK_VERTEX_INPUT_RATE_VERTEX}};
    const VkVertexInputAttributeDescription meshAttrs[8] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, uint32_t(offsetof(MeshVertex, pos))},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, uint32_t(offsetof(MeshVertex, normal))},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, uint32_t(offsetof(MeshVertex, uv))},
        {3, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(MeshVertex, uvLightmap))},
        {4, 0, VK_FORMAT_R32_UINT, uint32_t(offsetof(MeshVertex, flags))},
        {5, 0, VK_FORMAT_R8G8B8A8_UINT, k.rigid ? 0u : uint32_t(offsetof(MeshVertex, bones))},
        {6, 0, VK_FORMAT_R32G32_SFLOAT, k.rigid ? 0u : uint32_t(offsetof(MeshVertex, weights))},
        {7, 1, VK_FORMAT_R8G8B8A8_UINT, 0}};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = k.mesh ? 2 : 1;
    vin.pVertexBindingDescriptions = k.mesh ? meshBindings : &binding;
    vin.vertexAttributeDescriptionCount = k.mesh ? 8 : 5;
    vin.pVertexAttributeDescriptions = k.mesh ? meshAttrs : attrs;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = k.topology == Topology::Lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    // mesh triangles are wound so that the faces the original culls are clockwise on screen (scene/mesh_data.h)
    rs.cullMode = k.cull == CullMode::Back ? VK_CULL_MODE_BACK_BIT : k.cull == CullMode::Front ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VkSampleCountFlagBits(k.samples);
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = k.depth != CompareOp::Always || k.depthWrite;
    ds.depthWriteEnable = k.depthWrite;
    ds.depthCompareOp = toVk(k.depth);
    // the stencil shadows' count (render/draw_state.h StencilMode): wrapping increments / decrements, the low five
    // bits being the GS target's 5-bit channel
    if (k.stencil != StencilMode::Off) {
        VkStencilOpState so{};
        so.failOp = so.passOp = so.depthFailOp = VK_STENCIL_OP_KEEP;
        so.compareOp = VK_COMPARE_OP_ALWAYS;
        so.compareMask = so.writeMask = 0xff;
        switch (k.stencil) {
        case StencilMode::Set:
            so.failOp = so.passOp = so.depthFailOp = VK_STENCIL_OP_REPLACE;
            so.reference = 15;
            break;
        case StencilMode::Increment: so.passOp = VK_STENCIL_OP_INCREMENT_AND_WRAP; break;
        case StencilMode::Decrement: so.passOp = VK_STENCIL_OP_DECREMENT_AND_WRAP; break;
        default:  // TestShadow
            so.compareOp = VK_COMPARE_OP_EQUAL;
            so.compareMask = so.reference = 0x10;
            so.writeMask = 0;
            break;
        }
        ds.stencilTestEnable = VK_TRUE;
        ds.front = ds.back = so;
    }
    VkPipelineColorBlendAttachmentState att{};
    att.blendEnable = k.blend.enable;
    att.srcColorBlendFactor = toVk(k.blend.src);
    att.dstColorBlendFactor = toVk(k.blend.dst);
    att.colorBlendOp = toVk(k.blend.op);
    // the written alpha is the source alpha (the blend equation is colour only)
    att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    att.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    att.alphaBlendOp = VK_BLEND_OP_ADD;
    att.colorWriteMask = k.writeMask;
    // the whole alpha byte: written with A, never blended
    VkPipelineColorBlendAttachmentState atts[2] = {att, alphaBlendState(att)};
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 2;
    cb.pAttachments = atts;
    const VkDynamicState dyn[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 3;
    dy.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vin;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = g.layout;
    gp.renderPass = k.samples > 1 ? g.msPass : g.pass;
    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(g.device, g.cache, 1, &gp, nullptr, &p) != VK_SUCCESS) {
        log::print("vk_gs: pipeline 0x%llx failed", (unsigned long long)key);
        p = VK_NULL_HANDLE;
    }
    g.pipelines[key] = p;
    if (p) ++pipelinesUnsaved;
    return p;
}

// The pipeline cache file: "FSWPIPE1", the key count and keys (u64), the size of the driver's cache data and the
// data (Vulkan's own header: checked against this device, else dropped; the keys stay).
fs::path cacheFile;
std::vector<uint64_t> savedKeys;
constexpr char kCacheMagic[8] = {'F', 'S', 'W', 'P', 'I', 'P', 'E', '1'};

void loadPipelineCache(const VkPhysicalDeviceProperties& props) {
    std::vector<char> blob;
    savedKeys.clear();
    if (!cacheFile.empty()) {
        std::ifstream in(cacheFile, std::ios::binary);
        char magic[8]{};
        uint32_t count = 0, size = 0;
        if (in.read(magic, 8) && !std::memcmp(magic, kCacheMagic, 8) && in.read(reinterpret_cast<char*>(&count), 4) &&
            count < 65536) {
            savedKeys.resize(count);
            if (!in.read(reinterpret_cast<char*>(savedKeys.data()), std::streamsize(count) * 8)) savedKeys.clear();
            else if (in.read(reinterpret_cast<char*>(&size), 4) && size >= 32 && size < (64u << 20)) {
                blob.resize(size);
                if (!in.read(blob.data(), size)) blob.clear();
            }
        }
        // VkPipelineCacheHeaderVersionOne: length, version, vendor, device, pipelineCacheUUID
        uint32_t header[4];
        if (!blob.empty()) std::memcpy(header, blob.data(), 16);
        if (!blob.empty() && (header[1] != VK_PIPELINE_CACHE_HEADER_VERSION_ONE || header[2] != props.vendorID ||
                              header[3] != props.deviceID || std::memcmp(blob.data() + 16, props.pipelineCacheUUID, VK_UUID_SIZE)))
            blob.clear();
    }
    VkPipelineCacheCreateInfo ci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    ci.initialDataSize = blob.size();
    ci.pInitialData = blob.empty() ? nullptr : blob.data();
    if (vkCreatePipelineCache(g.device, &ci, nullptr, &g.cache) != VK_SUCCESS) {
        ci.initialDataSize = 0;
        ci.pInitialData = nullptr;
        if (vkCreatePipelineCache(g.device, &ci, nullptr, &g.cache) != VK_SUCCESS) g.cache = VK_NULL_HANDLE;
    }
    if (!cacheFile.empty())
        log::print("vk_gs: pipeline cache %s: %zu keys, %zu bytes of driver data", pathToUtf8(cacheFile).c_str(),
                   savedKeys.size(), blob.size());
}

void savePipelineCache() {
    if (cacheFile.empty() || !g.cache) return;
    std::vector<uint64_t> keys = savedKeys;
    for (const auto& [key, pipe] : g.pipelines)
        if (pipe && std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
    size_t size = 0;
    std::vector<char> blob;
    if (vkGetPipelineCacheData(g.device, g.cache, &size, nullptr) == VK_SUCCESS && size) {
        blob.resize(size);
        if (vkGetPipelineCacheData(g.device, g.cache, &size, blob.data()) != VK_SUCCESS) blob.clear();
        blob.resize(std::min(size, blob.size()));
    }
    std::error_code ec;
    fs::create_directories(cacheFile.parent_path(), ec);
    fs::path temporary = cacheFile;
    temporary += ".new";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        const uint32_t count = uint32_t(keys.size()), bytes = uint32_t(blob.size());
        out.write(kCacheMagic, 8);
        out.write(reinterpret_cast<const char*>(&count), 4);
        out.write(reinterpret_cast<const char*>(keys.data()), std::streamsize(keys.size()) * 8);
        out.write(reinterpret_cast<const char*>(&bytes), 4);
        out.write(blob.data(), std::streamsize(blob.size()));
        if (!out) return;
    }
    atomicReplace(temporary, cacheFile);
    pipelinesUnsaved = 0;
}

// The lowest alpha any texel of the upload can have after gs.frag's unpacking (RGBA bytes, a palette entry, or the
// 16-bit colour's alpha bit: 0 or 128)
uint8_t lowestAlpha(const TextureImage& img, const CompactTexture& data) {
    if (img.dynamic) return 0;
    unsigned low = 255;
    if (data.stride == 4) {
        for (const auto& level : img.levels)
            for (uint32_t c : level) low = std::min(low, unsigned(c >> 24));
    } else if (data.stride == 1) {
        for (uint32_t c : data.palette) low = std::min(low, unsigned(c >> 24));
    } else {
        low = 128;
        size_t at = 0;
        for (size_t l = 0; l < img.levels.size() && l < data.lengths.size() && low; ++l) {
            const size_t texels = size_t(std::max(1, img.width >> l)) * size_t(std::max(1, img.height >> l));
            for (size_t i = 0; i < texels && at + 2 * i + 1 < data.bytes.size(); ++i)
                if (!(data.bytes[at + 2 * i + 1] & 0x80)) { low = 0; break; }
            at += data.lengths[l];
        }
    }
    return uint8_t(low);
}

VkSampler samplerFor(const SamplerDesc& d, int levels, bool cachedOnly, bool compact) {
    const bool mip = d.mipmap && levels > 1;
    const int aniso = mip && !compact ? std::min(video.anisotropy, int(maxAnisotropy)) : 1;
    const int skip = mip ? std::clamp(video.mipSkip, 0, levels - 1) : 0;
    const uint32_t key = uint32_t(levels) << 24 | uint32_t(skip) << 8 | uint32_t(aniso) << 16 | uint32_t(video.filter) << 12 | uint32_t(d.mag) | uint32_t(d.min) << 1 | uint32_t(mip) << 2 | uint32_t(d.mipLinear) << 3 |
                         uint32_t(d.wrapU) << 4 | uint32_t(d.wrapV) << 6 | uint32_t(compact) << 14;
    auto it = g.samplers.find(key);
    if (it != g.samplers.end()) return it->second;
    if (cachedOnly) return VK_NULL_HANDLE;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = d.mag == Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    si.minFilter = d.min == Filter::Linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    if (video.filter && levels > 1)
        si.minFilter = si.magFilter = video.filter == 1 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    if (compact) si.minFilter = si.magFilter = VK_FILTER_NEAREST;
    si.anisotropyEnable = aniso > 1;
    si.maxAnisotropy = float(aniso);
    si.mipmapMode = d.mipLinear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    // REGION_* wraps are done in the shader on top of CLAMP (REGION_CLAMP) / REPEAT (REGION_REPEAT)
    auto mode = [](Wrap w) {
        return (w == Wrap::Repeat || w == Wrap::RegionRepeat) ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    };
    si.addressModeU = mode(d.wrapU);
    si.addressModeV = mode(d.wrapV);
    si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    // The level comes from the GS formula in the fragment shader (textureLod with draw_state.h MipLod), not from
    // derivatives: the sampler only supplies the filters and the level range.
    si.minLod = float(skip);
    si.maxLod = mip ? float(levels - 1) : 0.0f;
    VkSampler s = VK_NULL_HANDLE;
    vkCreateSampler(g.device, &si, nullptr, &s);
    g.samplers[key] = s;
    return s;
}

// --- resources ---------------------------------------------------------------------------------------------------
void freeFxTarget(FxTarget& t) {
    if (t.framebuffer) vkDestroyFramebuffer(g.device, t.framebuffer, nullptr);
    if (t.view) vkDestroyImageView(g.device, t.view, nullptr);
    if (t.image) vkDestroyImage(g.device, t.image, nullptr);
    if (t.memory) vkFreeMemory(g.device, t.memory, nullptr);
    t = FxTarget{};
}

// an image with its memory and a view (single level)
bool makeImage(VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, int w, int h, VkImage* image,
               VkDeviceMemory* memory, VkImageView* view, int samples = 1) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = format;
    ii.extent = {uint32_t(w), uint32_t(h), 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VkSampleCountFlagBits(samples);
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage;
    if (vkCreateImage(g.device, &ii, nullptr, image) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g.device, *image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, 0);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(g.device, &ai, nullptr, memory) != VK_SUCCESS) return false;
    vkBindImageMemory(g.device, *image, *memory, 0);
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = *image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = format;
    vci.subresourceRange = {aspect, 0, 1, 0, 1};
    return vkCreateImageView(g.device, &vci, nullptr, view) == VK_SUCCESS;
}

void destroyFramebuffer() {
    freeTexture(g.sceneColour);
    for (FxTarget& t : g.fxTargets) freeFxTarget(t);
    g.fxTargets.clear();
    if (g.alphaSampleView && g.alphaSampleView != g.alphaView) vkDestroyImageView(g.device, g.alphaSampleView, nullptr);
    g.alphaSampleView = VK_NULL_HANDLE;
    if (g.alphaView) vkDestroyImageView(g.device, g.alphaView, nullptr);
    if (g.alpha) vkDestroyImage(g.device, g.alpha, nullptr);
    if (g.alphaMemory) vkFreeMemory(g.device, g.alphaMemory, nullptr);
    g.alphaView = VK_NULL_HANDLE;
    g.alpha = VK_NULL_HANDLE;
    g.alphaMemory = VK_NULL_HANDLE;
    for (auto [image, memory, view] : {std::tie(g.msColour, g.msColourMemory, g.msColourView),
                                       std::tie(g.msAlpha, g.msAlphaMemory, g.msAlphaView)}) {
        if (view) vkDestroyImageView(g.device, view, nullptr);
        if (image) vkDestroyImage(g.device, image, nullptr);
        if (memory) vkFreeMemory(g.device, memory, nullptr);
        view = VK_NULL_HANDLE;
        image = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
    }
    if (g.msCopyFramebuffer) vkDestroyFramebuffer(g.device, g.msCopyFramebuffer, nullptr);
    g.msCopyFramebuffer = VK_NULL_HANDLE;
    if (g.framebuffer) vkDestroyFramebuffer(g.device, g.framebuffer, nullptr);
    if (g.frameFramebuffer) vkDestroyFramebuffer(g.device, g.frameFramebuffer, nullptr);
    if (g.remapFramebuffer) vkDestroyFramebuffer(g.device, g.remapFramebuffer, nullptr);
    if (g.frameView) vkDestroyImageView(g.device, g.frameView, nullptr);
    if (g.frame) vkDestroyImage(g.device, g.frame, nullptr);
    if (g.frameMemory) vkFreeMemory(g.device, g.frameMemory, nullptr);
    g.frameFramebuffer = g.remapFramebuffer = VK_NULL_HANDLE;
    g.frameView = VK_NULL_HANDLE;
    g.frame = VK_NULL_HANDLE;
    g.frameMemory = VK_NULL_HANDLE;
    if (g.depthSampleView && g.depthSampleView != g.depthView) vkDestroyImageView(g.device, g.depthSampleView, nullptr);
    g.depthSampleView = VK_NULL_HANDLE;
    if (g.depthView) vkDestroyImageView(g.device, g.depthView, nullptr);
    if (g.depth) vkDestroyImage(g.device, g.depth, nullptr);
    if (g.depthMemory) vkFreeMemory(g.device, g.depthMemory, nullptr);
    g.framebuffer = VK_NULL_HANDLE;
    g.depthView = VK_NULL_HANDLE;
    g.depth = VK_NULL_HANDLE;
    g.depthMemory = VK_NULL_HANDLE;
    g.framebufferView = VK_NULL_HANDLE;
}

bool ensureFramebuffer(const vi::Context& c, int samples) {
    if (g.framebuffer && g.framebufferView == c.targetView && g.fbW == c.targetW && g.fbH == c.targetH &&
        g.fbSamples == samples)
        return true;
    if (g.framebuffer) vkDeviceWaitIdle(g.device);  // the frame still in flight draws with the old attachments
    destroyFramebuffer();
    g.fbSamples = samples;
    const bool ms = samples > 1;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = g.depthFormat;
    ii.extent = {uint32_t(c.targetW), uint32_t(c.targetH), 1};
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VkSampleCountFlagBits(samples);
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | (g.depthSampled ? VK_IMAGE_USAGE_SAMPLED_BIT : 0);
    if (vkCreateImage(g.device, &ii, nullptr, &g.depth) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(g.device, g.depth, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = vi::memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(g.device, &ai, nullptr, &g.depthMemory) != VK_SUCCESS) return false;
    vkBindImageMemory(g.device, g.depth, g.depthMemory, 0);
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = g.depth;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = g.depthFormat;
    vci.subresourceRange = {depthAspects(), 0, 1, 0, 1};
    if (vkCreateImageView(g.device, &vci, nullptr, &g.depthView) != VK_SUCCESS) return false;
    g.depthSampleView = g.depthView;
    if (g.stencil) {
        vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (vkCreateImageView(g.device, &vci, nullptr, &g.depthSampleView) != VK_SUCCESS) return false;
    }
    if (!makeImage(g.alphaFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, c.targetW, c.targetH, &g.alpha, &g.alphaMemory, &g.alphaView))
        return false;
    // Without independentBlend both attachments must use the same blend and write mask. The shaders replicate
    // the whole alpha byte to RGBA, so keep its A (always replaced, never blended) and sample that as red.
    if (g.alphaFormat == VK_FORMAT_R8_UNORM) {
        g.alphaSampleView = g.alphaView;
    } else {
        vci.image = g.alpha;
        vci.format = g.alphaFormat;
        vci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        vci.components.r = VK_COMPONENT_SWIZZLE_A;
        if (vkCreateImageView(g.device, &vci, nullptr, &g.alphaSampleView) != VK_SUCCESS) return false;
    }
    if (ms && (!makeImage(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                          c.targetW, c.targetH, &g.msColour, &g.msColourMemory, &g.msColourView, samples) ||
               !makeImage(g.alphaFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                          c.targetW, c.targetH, &g.msAlpha, &g.msAlphaMemory, &g.msAlphaView, samples)))
        return false;
    // single-sampled: colour, alpha, depth; MSAA: the multisampled colour, alpha, depth, then the resolve targets
    const VkImageView views[5] = {ms ? g.msColourView : c.targetView, ms ? g.msAlphaView : g.alphaView, g.depthView,
                                  c.targetView, g.alphaView};
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = ms ? g.msPass : g.pass;
    fi.attachmentCount = ms ? 5 : 3;
    fi.pAttachments = views;
    // Direct frames always use the output. A supersampled scene can exceed it.
    fi.width = uint32_t(std::min(c.targetW, vi::context()->targetW));
    fi.height = uint32_t(std::min(c.targetH, vi::context()->targetH));
    fi.layers = 1;
    if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.framebuffer) != VK_SUCCESS) return false;
    // The remap and effects sample the resolved frame with sampler2D. Only msColour has multiple samples.
    if (!makeImage(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                   VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                   c.targetW, c.targetH, &g.frame, &g.frameMemory, &g.frameView))
        return false;
    const VkImageView frameViews[5] = {ms ? g.msColourView : g.frameView, ms ? g.msAlphaView : g.alphaView, g.depthView,
                                       g.frameView, g.alphaView};
    fi.width = uint32_t(c.targetW);
    fi.height = uint32_t(c.targetH);
    fi.pAttachments = frameViews;
    if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.frameFramebuffer) != VK_SUCCESS) return false;
    if (ms) {
        fi.renderPass = g.msCopyPass;
        fi.attachmentCount = 1;
        fi.pAttachments = &g.msColourView;
        if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.msCopyFramebuffer) != VK_SUCCESS) return false;
    }
    fi.renderPass = g.remapPass;
    fi.attachmentCount = 1;
    fi.pAttachments = &c.targetView;
    fi.width = uint32_t(vi::context()->targetW);
    fi.height = uint32_t(vi::context()->targetH);
    if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.remapFramebuffer) != VK_SUCCESS) return false;
    g.framebufferView = c.targetView;
    g.fbW = c.targetW;
    g.fbH = c.targetH;
    return true;
}

template <class ModuleFn>
bool createRemap(ModuleFn module) {
    VkAttachmentDescription at{};
    at.format = VK_FORMAT_R8G8B8A8_UNORM;
    at.samples = VK_SAMPLE_COUNT_1_BIT;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;  // every pixel is written
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    at.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &at;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    if (vkCreateRenderPass(g.device, &rp, nullptr, &g.remapPass) != VK_SUCCESS) return false;
    const VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(RemapConstants)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &g.setLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(g.device, &pl, nullptr, &g.remapLayout) != VK_SUCCESS) return false;
    static const uint32_t vertCode[] = {
#include "remap.vert.inc"
    };
    static const uint32_t fragCode[] = {
#include "remap.frag.inc"
    };
    if (!module(vertCode, sizeof vertCode, &g.remapVert) || !module(fragCode, sizeof fragCode, &g.remapFrag)) return false;
    VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = g.remapVert;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = g.remapFrag;
    stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState att{};
    att.colorWriteMask = 0xf;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &att;
    const VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2;
    dy.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vin;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = g.remapLayout;
    gp.renderPass = g.remapPass;
    if (vkCreateGraphicsPipelines(g.device, g.cache, 1, &gp, nullptr, &g.remapPipeline) != VK_SUCCESS) return false;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    return vkCreateSampler(g.device, &si, nullptr, &g.remapSampler) == VK_SUCCESS;
}

// The frame's render passes (State::pass / passLoad / passFx)
enum class Pass { Begin, Resume, Effect, Clear, ClearDiscard };
bool makeFramePass(Pass kind, VkRenderPass* out, int samples = 1) {
    const bool clear = kind == Pass::Clear || kind == Pass::ClearDiscard;
    const bool begin = kind == Pass::Begin || clear, fx = kind == Pass::Effect;
    const bool ms = samples > 1;
    VkAttachmentDescription at[5]{};
    for (auto& a : at) {
        a.samples = VkSampleCountFlagBits(samples);
        a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        a.initialLayout = a.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    at[0].format = VK_FORMAT_R8G8B8A8_UNORM;
    at[1].format = g.alphaFormat;
    at[2].format = g.depthFormat;
    if (g.stencil) {
        // the shadows' count lives from STENCIL::Activate's clear to its Draw, across effect passes in between
        at[2].stencilLoadOp = begin ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        at[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    const VkImageLayout depthLayout =
        fx ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    at[2].initialLayout = at[2].finalLayout = depthLayout;
    if (begin) {
        // the GS's Z buffer starts at 0 (farthest); the alpha copy at 0 (what is drawn this frame counts)
        at[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        at[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        at[2].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        at[2].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    if (clear) {
        at[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        at[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    if (kind == Pass::ClearDiscard) {
        // No later effect samples these attachments or resumes the stencil count.
        at[1].storeOp = at[2].storeOp = at[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        // (MSAA: nothing resumes the multisampled colour either; the picture is the resolved one)
        if (ms) at[0].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }
    // MSAA: the resolve targets (the target or the frame, the alpha copy), wholly written by the resolve
    for (int i = 3; i < 5; ++i) {
        at[i].samples = VK_SAMPLE_COUNT_1_BIT;
        at[i].format = at[i - 3].format;
        at[i].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        at[i].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    const VkAttachmentReference colourRefs[2] = {{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                                                 {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};
    const VkAttachmentReference resolveRefs[2] = {{3, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
                                                  {4, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};
    const VkAttachmentReference depthRef{2, depthLayout};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 2;
    sub.pColorAttachments = colourRefs;
    sub.pResolveAttachments = ms ? resolveRefs : nullptr;
    sub.pDepthStencilAttachment = &depthRef;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    // Consecutive frame passes may resolve again without sampling in between. Order the new layout
    // transitions and loads after the preceding stores, including both resolve destinations.
    VkSubpassDependency dep{};
    dep.srcSubpass = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass = 0;
    dep.srcStageMask = dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                                          VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep.dstAccessMask = dep.srcAccessMask | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    rp.dependencyCount = 1;
    rp.pDependencies = &dep;
    rp.attachmentCount = ms ? 5 : 3;
    rp.pAttachments = at;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    return vkCreateRenderPass(g.device, &rp, nullptr, out) == VK_SUCCESS;
}

// The MSAA passes at `samples` (recreated when the count changes, after the frames in flight have finished)
void destroyMsPasses() {
    for (VkRenderPass* p : {&g.msPass, &g.msPassLoad, &g.msPassFx, &g.msClearPass, &g.msClearOnlyPass, &g.msCopyPass}) {
        if (*p) vkDestroyRenderPass(g.device, *p, nullptr);
        *p = VK_NULL_HANDLE;
    }
    g.passSamples = 0;
}
bool ensureMsPasses(int samples) {
    if (g.passSamples == samples) return true;
    if (g.passSamples) vkDeviceWaitIdle(g.device);  // the frame still in flight may use them
    destroyMsPasses();
    if (!makeFramePass(Pass::Clear, &g.msClearPass, samples) || !makeFramePass(Pass::ClearDiscard, &g.msClearOnlyPass, samples) ||
        !makeFramePass(Pass::Begin, &g.msPass, samples) || !makeFramePass(Pass::Resume, &g.msPassLoad, samples) ||
        !makeFramePass(Pass::Effect, &g.msPassFx, samples))
        return false;
    // the picture copied in: the multisampled colour alone, every pixel written
    VkAttachmentDescription at{};
    at.format = VK_FORMAT_R8G8B8A8_UNORM;
    at.samples = VkSampleCountFlagBits(samples);
    at.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &at;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    if (vkCreateRenderPass(g.device, &rp, nullptr, &g.msCopyPass) != VK_SUCCESS) return false;
    g.passSamples = samples;
    return true;
}

template <class ModuleFn>
bool createFx(ModuleFn module) {
    // render targets: one RGBA attachment (alpha = the whole byte / 255), kept between passes
    VkAttachmentDescription at{};
    at.format = VK_FORMAT_R8G8B8A8_UNORM;
    at.samples = VK_SAMPLE_COUNT_1_BIT;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at.initialLayout = at.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &ref;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 1;
    rp.pAttachments = &at;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    if (vkCreateRenderPass(g.device, &rp, nullptr, &g.fxTargetPass) != VK_SUCCESS) return false;
    VkDescriptorSetLayoutBinding b[3];
    for (uint32_t i = 0; i < 3; ++i)
        b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 3;
    dl.pBindings = b;
    if (vkCreateDescriptorSetLayout(g.device, &dl, nullptr, &g.fxSetLayout) != VK_SUCCESS) return false;
    const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(FxConstants)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &g.fxSetLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(g.device, &pl, nullptr, &g.fxLayout) != VK_SUCCESS) return false;
    const VkPushConstantRange blurRange{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                                        sizeof(BlurConstants)};
    pl.pPushConstantRanges = &blurRange;
    if (vkCreatePipelineLayout(g.device, &pl, nullptr, &g.fxBlurLayout) != VK_SUCCESS) return false;
    static const uint32_t vertCode[] = {
#include "fx.vert.inc"
    };
    static const uint32_t fragCode[] = {
#include "fx.frag.inc"
    };
    static const uint32_t pcFragCode[] = {
#include "fx_pc.frag.inc"
    };
    static const uint32_t msFragCode[] = {
#include "fx_ms.frag.inc"
    };
    static const uint32_t blurFragCode[] = {
#include "fx_blur.frag.inc"
    };
    if (!module(vertCode, sizeof vertCode, &g.fxVert) || !module(fragCode, sizeof fragCode, &g.fxFrag) ||
        !module(pcFragCode, sizeof pcFragCode, &g.fxPcFrag) || !module(msFragCode, sizeof msFragCode, &g.fxMsFrag) ||
        !module(blurFragCode, sizeof blurFragCode, &g.fxBlurFrag))
        return false;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(g.device, &si, nullptr, &g.fxLinear) != VK_SUCCESS) return false;
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    if (vkCreateSampler(g.device, &si, nullptr, &g.fxNearest) != VK_SUCCESS) return false;
    // FSBLUR samples the depth buffer
    VkFormatProperties fp{};
    vkGetPhysicalDeviceFormatProperties(vi::context()->physical, g.depthFormat, &fp);
    g.depthSampled = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
    if (!g.depthSampled) log::print("vk_gs: the depth buffer cannot be sampled: FSBLUR's depth of field is left out");
    return true;
}

bool createObjects() {
    // the depth buffer's format: with a stencil aspect for the stencil shadows when the device has one
    {
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(vi::context()->physical, VK_FORMAT_D32_SFLOAT_S8_UINT, &fp);
        g.stencil = (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
        g.depthFormat = g.stencil ? VK_FORMAT_D32_SFLOAT_S8_UINT : VK_FORMAT_D32_SFLOAT;
        if (vi::context()->tiler || !g.stencil) {
            vkGetPhysicalDeviceFormatProperties(vi::context()->physical, VK_FORMAT_D24_UNORM_S8_UINT, &fp);
            constexpr auto required = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
            if ((fp.optimalTilingFeatures & required) == required) {
                g.stencil = true;
                g.depthFormat = VK_FORMAT_D24_UNORM_S8_UINT;
            }
        }
        log::print("vk_gs: depth format %d", int(g.depthFormat));
        if (!g.stencil) log::print("vk_gs: no D32 + stencil attachment: the stencil shadows are left out");
    }
    if (!makeFramePass(Pass::Clear, &g.clearPass) || !makeFramePass(Pass::ClearDiscard, &g.clearOnlyPass)) return false;
    if (!makeFramePass(Pass::Begin, &g.pass) || !makeFramePass(Pass::Resume, &g.passLoad) || !makeFramePass(Pass::Effect, &g.passFx)) return false;

    const VkDescriptorSetLayoutBinding b[] = {
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 2;
    dl.pBindings = b;
    if (vkCreateDescriptorSetLayout(g.device, &dl, nullptr, &g.setLayout) != VK_SUCCESS) return false;
    // set 1: the frame's mesh draw parameters and bone matrices (mesh.vert)
    const VkDescriptorSetLayoutBinding mb[2] = {
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}};
    dl.bindingCount = 2;
    dl.pBindings = mb;
    if (vkCreateDescriptorSetLayout(g.device, &dl, nullptr, &g.meshSetLayout) != VK_SUCCESS) return false;
    const VkDescriptorSetLayout sets[3] = {g.setLayout, g.meshSetLayout, g.setLayout};
    const VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(PushConstants)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 3;
    pl.pSetLayouts = sets;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(g.device, &pl, nullptr, &g.layout) != VK_SUCCESS) return false;
    auto module = [](const uint32_t* code, size_t bytes, VkShaderModule* out) {
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = bytes;
        mi.pCode = code;
        return vkCreateShaderModule(g.device, &mi, nullptr, out) == VK_SUCCESS;
    };
    static const uint32_t vertCode[] = {
#include "gs.vert.inc"
    };
    static const uint32_t fragCode[] = {
#include "gs.frag.inc"
    };
    static const uint32_t meshCode[] = {
#include "mesh.vert.inc"
    };
    static const uint32_t fragMsCode[] = {
#include "gs_ms.frag.inc"
    };
    if (!module(vertCode, sizeof vertCode, &g.vert) || !module(fragCode, sizeof fragCode, &g.frag) ||
        !module(meshCode, sizeof meshCode, &g.meshVert) || !module(fragMsCode, sizeof fragMsCode, &g.fragMs))
        return false;
    if (!createRemap(module) || !createFx(module)) return false;
    return makeTexture(g.white, 1, 1, 1);
}

void releaseAll(bool deviceGoing) {
    if (!g.device) return;
    destroyFramebuffer();
    if (!deviceGoing) return;
    savePipelineCache();
    if (g.cache) vkDestroyPipelineCache(g.device, g.cache, nullptr);
    g.cache = VK_NULL_HANDLE;
    for (Frame& frame : g.frames) {
        for (auto& lane : frame.lanes)
            if (lane.pool) vkDestroyCommandPool(g.device, lane.pool, nullptr);
        for (auto& t : frame.deadTextures) freeTexture(t);
        for (auto& m : frame.deadMeshes) freeMesh(m);
        for (Buffer* b : {&frame.vertices, &frame.listIndices, &frame.staging, &frame.meshUniforms, &frame.meshStaging,
                          &frame.bones, &frame.fxVertices})
            freeBuffer(*b);
        if (frame.pool) vkDestroyDescriptorPool(g.device, frame.pool, nullptr);
        if (frame.fxPool) vkDestroyDescriptorPool(g.device, frame.fxPool, nullptr);
    }
    for (auto& [k, p] : g.pipelines)
        if (p) vkDestroyPipeline(g.device, p, nullptr);
    g.pipelines.clear();
    for (auto& [k, smp] : g.samplers)
        if (smp) vkDestroySampler(g.device, smp, nullptr);
    g.samplers.clear();
    for (auto& t : g.textures) freeTexture(t);
    g.textures.clear();
    for (auto& m : g.meshes) freeMesh(m);
    g.meshes.clear();
    freeTexture(g.white);
    if (g.remapPipeline) vkDestroyPipeline(g.device, g.remapPipeline, nullptr);
    if (g.remapLayout) vkDestroyPipelineLayout(g.device, g.remapLayout, nullptr);
    if (g.remapPass) vkDestroyRenderPass(g.device, g.remapPass, nullptr);
    if (g.remapVert) vkDestroyShaderModule(g.device, g.remapVert, nullptr);
    if (g.remapFrag) vkDestroyShaderModule(g.device, g.remapFrag, nullptr);
    if (g.remapSampler) vkDestroySampler(g.device, g.remapSampler, nullptr);
    if (g.vert) vkDestroyShaderModule(g.device, g.vert, nullptr);
    if (g.frag) vkDestroyShaderModule(g.device, g.frag, nullptr);
    if (g.fragMs) vkDestroyShaderModule(g.device, g.fragMs, nullptr);
    if (g.meshVert) vkDestroyShaderModule(g.device, g.meshVert, nullptr);
    if (g.meshSetLayout) vkDestroyDescriptorSetLayout(g.device, g.meshSetLayout, nullptr);
    if (g.layout) vkDestroyPipelineLayout(g.device, g.layout, nullptr);
    if (g.setLayout) vkDestroyDescriptorSetLayout(g.device, g.setLayout, nullptr);
    if (g.clearPass) vkDestroyRenderPass(g.device, g.clearPass, nullptr);
    if (g.clearOnlyPass) vkDestroyRenderPass(g.device, g.clearOnlyPass, nullptr);
    if (g.pass) vkDestroyRenderPass(g.device, g.pass, nullptr);
    if (g.passLoad) vkDestroyRenderPass(g.device, g.passLoad, nullptr);
    if (g.passFx) vkDestroyRenderPass(g.device, g.passFx, nullptr);
    destroyMsPasses();
    for (auto& [k, p] : g.fxPipelines)
        if (p) vkDestroyPipeline(g.device, p, nullptr);
    if (g.fxLinear) vkDestroySampler(g.device, g.fxLinear, nullptr);
    if (g.fxNearest) vkDestroySampler(g.device, g.fxNearest, nullptr);
    if (g.fxVert) vkDestroyShaderModule(g.device, g.fxVert, nullptr);
    if (g.fxPcFrag) vkDestroyShaderModule(g.device, g.fxPcFrag, nullptr);
    if (g.fxFrag) vkDestroyShaderModule(g.device, g.fxFrag, nullptr);
    if (g.fxMsFrag) vkDestroyShaderModule(g.device, g.fxMsFrag, nullptr);
    if (g.fxBlurFrag) vkDestroyShaderModule(g.device, g.fxBlurFrag, nullptr);
    if (g.fxLayout) vkDestroyPipelineLayout(g.device, g.fxLayout, nullptr);
    if (g.fxBlurLayout) vkDestroyPipelineLayout(g.device, g.fxBlurLayout, nullptr);
    if (g.fxSetLayout) vkDestroyDescriptorSetLayout(g.device, g.fxSetLayout, nullptr);
    if (g.fxTargetPass) vkDestroyRenderPass(g.device, g.fxTargetPass, nullptr);
    g = State{};
    for (uint32_t i = 0; i < vi::kMaxFramesInFlight; ++i) g.frames[i].index = i;
    fr = &g.frames[0];
}

bool ensurePool(uint32_t sets) {
    // This slot's previous submission is fenced. Keep immutable texture bindings
    // until even the worst case for this list would exhaust the pool.
    if (fr->pool && sets <= fr->poolSets - fr->allocated) return true;
    fr->generation = ++g.generation;
    fr->allocated = 0;
    fr->palette = fr->remapSet = VK_NULL_HANDLE;
    if (fr->pool && fr->poolSets >= sets) {
        vkResetDescriptorPool(g.device, fr->pool, 0);
        return true;
    }
    if (fr->pool) vkDestroyDescriptorPool(g.device, fr->pool, nullptr);
    uint32_t n = 256;
    while (n < sets * 2) n <<= 1;
    const VkDescriptorPoolSize size[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, n},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, n + 3}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = n + 1;
    pi.poolSizeCount = 2;
    pi.pPoolSizes = size;
    if (vkCreateDescriptorPool(g.device, &pi, nullptr, &fr->pool) != VK_SUCCESS) {
        fr->pool = VK_NULL_HANDLE;
        fr->poolSets = 0;
        return false;
    }
    fr->poolSets = n;
    return true;
}

// Textures and meshes leaving the tables while a frame is recorded: the frame still on the GPU (the other slot's)
// may draw with them, so they are freed when this slot comes round again.
void retire(GpuTexture& t) {
    if (t.image || t.colours.buffer) fr->deadTextures.push_back(std::move(t));
    t = GpuTexture{};
}
void retire(GpuMesh& m) {
    if (m.vertices || m.indices) fr->deadMeshes.push_back(m);
    m = GpuMesh{};
}

// --- the hooks ---------------------------------------------------------------------------------------------------
void prepare(VkCommandBuffer cmd) {
    fr = &g.frames[vi::context()->slot];
    // This slot's previous frame has finished (and with it every earlier one): what it retired can go.
    for (GpuTexture& t : fr->deadTextures) freeTexture(t);
    fr->deadTextures.clear();
    for (GpuMesh& m : fr->deadMeshes) freeMesh(m);
    fr->deadMeshes.clear();
    TextureStore& store = Textures();
    store.prepareUploads(video.anisotropy <= 1);
    // Release idle bulk transfer buffers while retaining scratch for recurring small updates.
    for (TextureId id : store.takeDestroyed()) {
        if (id < g.textures.size() && g.textures[id].image) {
            retire(g.textures[id]);
            --g.liveTextures;
        }
    }
    MeshStore& meshStore = Meshes();
    for (MeshBufferId id : meshStore.takeDestroyed())
        if (id < g.meshes.size()) retire(g.meshes[id]);
    const DisplayList& list = GetDisplay().shown();
    // mesh buffers drawn for the first time: to the device
    {
        std::vector<MeshBufferId> todo;
        VkDeviceSize mbytes = 0;
        auto want = [&](MeshBufferId id) {
            if (!id) return;
            const MeshBuffer* mb = meshStore.get(id);
            if (!mb) return;
            if (id >= g.meshes.size()) g.meshes.resize(size_t(id) + 1);
            GpuMesh& gm = g.meshes[id];
            if (gm.ready) return;
            if (std::find(todo.begin(), todo.end(), id) != todo.end()) return;
            todo.push_back(id);
            mbytes += VkDeviceSize(mb->vertices.size()) + VkDeviceSize(mb->indices.size()) * 4 + 16;
        };
        for (const Draw& d : list.draws())
            if (d.kind == DrawKind::Mesh) want(d.mesh.geometry), want(d.mesh.colours);
        if (!mbytes && fr->meshStaging.size > (1 << 16)) freeBuffer(fr->meshStaging);
        if (mbytes && ensureBuffer(fr->meshStaging, mbytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
            uint8_t* dst = static_cast<uint8_t*>(fr->meshStaging.mapped);
            VkDeviceSize off = 0;
            for (auto id : todo) {
                auto* gm = &g.meshes[id];
                const auto* mb = meshStore.get(id);
                // Rigid meshes never read the last 12 bytes (bones and weights).
                // Keep the two unused attributes within the shortened stride.
                if (mb->vertices.size() % mb->stride) continue;
                gm->rigid = mb->stride == sizeof(MeshVertex);
                for (size_t i = 0; gm->rigid && i < mb->vertices.size(); i += mb->stride) {
                    uint32_t flags;
                    std::memcpy(&flags, mb->vertices.data() + i + offsetof(MeshVertex, flags), 4);
                    if (flags & 0x300) gm->rigid = false;
                }
                const size_t stride = gm->rigid ? offsetof(MeshVertex, bones) : mb->stride;
                const auto size = mb->vertices.size() / mb->stride * stride;
                if (!makeDeviceBuffer(&gm->vertices, &gm->vertexMemory, size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) continue;
                if (gm->rigid) {
                    for (size_t i = 0; i < size / stride; ++i)
                        std::memcpy(dst + off + i * stride, mb->vertices.data() + i * mb->stride, stride);
                } else std::memcpy(dst + off, mb->vertices.data(), size);
                VkBufferCopy c{off, 0, size};
                vkCmdCopyBuffer(cmd, fr->meshStaging.buffer, gm->vertices, 1, &c);
                off += (size + 15) & ~size_t(15);
                if (!mb->indices.empty()) {
                    const bool narrow = *std::max_element(mb->indices.begin(), mb->indices.end()) <= UINT16_MAX;
                    gm->indexType = narrow ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
                    const VkDeviceSize ib = (VkDeviceSize(mb->indices.size()) * (narrow ? 2 : 4) + 3) & ~VkDeviceSize(3);
                    if (!makeDeviceBuffer(&gm->indices, &gm->indexMemory, ib, VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) continue;
                    if (narrow) {
                        auto* indices = reinterpret_cast<uint16_t*>(dst + off);
                        for (uint32_t i : mb->indices) *indices++ = uint16_t(i);
                        if (mb->indices.size() & 1) *indices = 0;
                    } else std::memcpy(dst + off, mb->indices.data(), size_t(ib));
                    VkBufferCopy ci{off, 0, ib};
                    vkCmdCopyBuffer(cmd, fr->meshStaging.buffer, gm->indices, 1, &ci);
                    off += ib;
                }
                gm->ready = true;
                meshStore.uploaded(id);
            }
            VkMemoryBarrier mbar{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            mbar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            mbar.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &mbar, 0,
                                 nullptr, 0, nullptr);
        }
    }
    // uploads: new textures and new versions of dynamic ones
    struct Pending {
        GpuTexture* tex;
        const TextureImage* img;
        bool fresh;
        TextureId id;
        CompactTexture compact;
        std::vector<uint32_t> expanded;  // expandTextures: the compact levels decoded, one after the other
    };
    std::vector<Pending> pending;
    VkDeviceSize bytes = 0;
    if (!g.white.ready) bytes += 4;
    for (const Draw& d : list.draws()) for (TextureId id : {d.state.texture, d.state.secondTexture}) {
        if (!id) continue;
        const TextureImage* img = store.get(id);
        if (!img) continue;
        if (id >= g.textures.size()) g.textures.resize(size_t(id) + 1);
        GpuTexture& t = g.textures[id];
        if (t.ready && t.version == img->version) continue;
        bool listed = false;
        for (const Pending& p : pending) listed |= p.tex == &t;
        if (listed) continue;
        CompactTexture compact;
        if (!img->compact && (video.anisotropy <= 1 || img->levels.size() == 1)) compact.encode(*img);
        const auto& data = img->compact ? *img->compact : compact;
        const int levels = int(img->levels.size());
        std::vector<uint32_t> expanded;
        if (expandTextures && data.stride != 4) expanded = ExpandCompact(data, img->width, img->height, levels);
        bool fresh = false;
        if (!t.image || t.width != img->width || t.height != img->height || t.levels != levels ||
            t.stride != (expanded.empty() ? data.stride : 4u)) {
            if (t.image) --g.liveTextures;
            retire(t);
            if (!makeTexture(t, img->width, img->height, levels, expanded.empty() ? data : CompactTexture{})) {
                freeTexture(t);
                continue;
            }
            ++g.liveTextures;
            fresh = true;
        }
        if (!expanded.empty()) bytes += VkDeviceSize(expanded.size()) * 4;
        else bytes += data.bytes.size();
        if (data.stride == 4)
            for (const auto& l : img->levels) bytes += VkDeviceSize(l.size()) * 4;
        pending.push_back({&t, img, fresh, id, std::move(compact), std::move(expanded)});
    }
    if (!bytes && fr->staging.size > (1 << 16)) freeBuffer(fr->staging);
    if (bytes && ensureBuffer(fr->staging, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        uint8_t* dst = static_cast<uint8_t*>(fr->staging.mapped);
        VkDeviceSize off = 0;
        if (!g.white.ready) {
            const uint32_t white = 0xffffffffu;
            std::memcpy(dst, &white, 4);
            imageBarrier(cmd, g.white.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{};
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.imageExtent = {1, 1, 1};
            vkCmdCopyBufferToImage(cmd, fr->staging.buffer, g.white.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            imageBarrier(cmd, g.white.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            g.white.ready = true;
            off = 4;
        }
        for (const Pending& p : pending) {
            imageBarrier(cmd, p.tex->image, p.tex->levels, p.fresh ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            std::vector<VkBufferImageCopy> copies;
            const auto& data = p.img->compact ? *p.img->compact : p.compact;
            size_t src = 0;
            for (size_t l = 0; l < p.img->levels.size(); ++l) {
                const auto& px = p.img->levels[l];
                const size_t texels = size_t(std::max(1, p.img->width >> l)) * size_t(std::max(1, p.img->height >> l));
                size_t length = !p.expanded.empty() ? texels * 4 : data.stride == 4 ? px.size() * 4 : data.lengths[l];
                if (!p.expanded.empty()) std::memcpy(dst + off, p.expanded.data() + src / 4, length);
                else if (data.stride == 4) std::memcpy(dst + off, px.data(), length);
                else std::memcpy(dst + off, data.bytes.data() + src, length);
                src += length;
                VkBufferImageCopy c{};
                c.bufferOffset = off;
                c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(l), 0, 1};
                c.imageExtent = {uint32_t(std::max(1, p.img->width >> l)), uint32_t(std::max(1, p.img->height >> l)), 1};
                copies.push_back(c);
                off += length;
            }
            vkCmdCopyBufferToImage(cmd, fr->staging.buffer, p.tex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   uint32_t(copies.size()), copies.data());
            imageBarrier(cmd, p.tex->image, p.tex->levels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            p.tex->version = p.img->version;
            p.tex->minAlpha = lowestAlpha(*p.img, data);
            p.tex->ready = true;
            store.uploaded(p.id);
        }
    }
    const VkDeviceSize vbytes = VkDeviceSize(list.vertices().size()) * sizeof(Vertex);
    Vertex* vertices = nullptr;
    if (vbytes && ensureBuffer(fr->vertices, vbytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        std::memcpy(fr->vertices.mapped, list.vertices().data(), size_t(vbytes));
        vertices = static_cast<Vertex*>(fr->vertices.mapped);
    }
    const VkDeviceSize ibytes = VkDeviceSize(list.indices().size()) * sizeof(uint16_t);
    if (ibytes && ensureBuffer(fr->listIndices, ibytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
        std::memcpy(fr->listIndices.mapped, list.indices().data(), size_t(ibytes));
    ensurePool(2 * uint32_t(list.draws().size()) + 2);
    // the frame's mesh draw parameters and bone matrices (set 1)
    fr->meshSet = VK_NULL_HANDLE;
    if (!list.meshUniforms().empty() && fr->pool) {
        const VkDeviceSize ub = VkDeviceSize(list.meshUniforms().size()) * sizeof(MeshUniforms);
        const VkDeviceSize bb = std::max<VkDeviceSize>(64, VkDeviceSize(list.boneMatrices().size()) * 4);
        if (ensureBuffer(fr->meshUniforms, ub, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) &&
            ensureBuffer(fr->bones, bb, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)) {
            list.writePose(static_cast<MeshUniforms*>(fr->meshUniforms.mapped), static_cast<float*>(fr->bones.mapped),
                           GetDisplay().previous(), poseFraction, vertices);
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = fr->pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &g.meshSetLayout;
            if (fr->palette || vkAllocateDescriptorSets(g.device, &ai, &fr->palette) == VK_SUCCESS) {
                fr->meshSet = fr->palette;
                const VkDescriptorBufferInfo bi[2] = {{fr->meshUniforms.buffer, 0, VK_WHOLE_SIZE}, {fr->bones.buffer, 0, VK_WHOLE_SIZE}};
                VkWriteDescriptorSet w[2]{{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}, {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}};
                for (int i = 0; i < 2; ++i) {
                    w[i].dstSet = fr->meshSet;
                    w[i].dstBinding = uint32_t(i);
                    w[i].descriptorCount = 1;
                    w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                    w[i].pBufferInfo = &bi[i];
                }
                vkUpdateDescriptorSets(g.device, 2, w, 0, nullptr);
            } else {
                fr->meshSet = VK_NULL_HANDLE;
            }
        }
    }
}

// --- full-screen effects (render/fs_effects.h) ----------------------------------------------------------------------
struct FxPipelineKey {
    BlendDesc blend;
    uint32_t writeMask = 0xf;
    CompareOp depth = CompareOp::Always;
    bool frame = false;  // drawn on the frame (passFx) or on a render target (fxTargetPass)
    bool pcFilter = false;
    bool unseen = false; // FxPass::unseenOnly: the stencil count's bit 4 clear
    bool copyIn = false; // MSAA: the picture into the multisampled colour (msCopyPass)
    int samples = 1;     // MSAA: the frame's samples (the multisampled depth sampled, frame passes drawn at it)
    bool blur = false;   // fx_blur.frag: one axis of the separable PC filter
    uint32_t pack() const {
        return uint32_t(blend.enable) | uint32_t(blend.src) << 1 | uint32_t(blend.dst) << 4 | uint32_t(blend.op) << 7 |
               writeMask << 9 | uint32_t(depth) << 13 | uint32_t(frame) << 16 | uint32_t(unseen) << 17 |
               uint32_t(pcFilter) << 18 | uint32_t(copyIn) << 19 |
               uint32_t(samples > 1 ? std::countr_zero(unsigned(samples)) : 0) << 20 | uint32_t(blur) << 24;
    }
};

VkPipeline fxPipelineFor(const FxPipelineKey& k) {
    const uint32_t key = k.pack();
    auto it = g.fxPipelines.find(key);
    if (it != g.fxPipelines.end()) return it->second;
    VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = g.fxVert;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = k.blur       ? g.fxBlurFrag
                       : k.pcFilter ? g.fxPcFrag
                       : k.samples > 1 && !k.copyIn ? g.fxMsFrag : g.fxFrag;
    stages[1].pName = "main";
    const VkVertexInputBindingDescription binding{0, sizeof(FxVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attrs[2] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(FxVertex, x))},
                                                        {1, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(FxVertex, u))}};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = 1;
    vin.pVertexBindingDescriptions = &binding;
    vin.vertexAttributeDescriptionCount = 2;
    vin.pVertexAttributeDescriptions = attrs;
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VkSampleCountFlagBits(k.frame || k.copyIn ? k.samples : 1);
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = k.frame && k.depth != CompareOp::Always;
    ds.depthWriteEnable = VK_FALSE;
    ds.depthCompareOp = toVk(k.depth);
    if (k.unseen) {
        // CFogOfWar's DATE: the frame alpha STENCIL::Draw wrote is 0x80 exactly where the count's bit 4 is set
        VkStencilOpState so{};
        so.failOp = so.passOp = so.depthFailOp = VK_STENCIL_OP_KEEP;
        so.compareOp = VK_COMPARE_OP_EQUAL;
        so.compareMask = 0x10;
        so.reference = 0;
        so.writeMask = 0;
        ds.stencilTestEnable = VK_TRUE;
        ds.front = ds.back = so;
    }
    VkPipelineColorBlendAttachmentState atts[2]{};
    atts[0].blendEnable = k.blend.enable;
    atts[0].srcColorBlendFactor = toVk(k.blend.src);
    atts[0].dstColorBlendFactor = toVk(k.blend.dst);
    atts[0].colorBlendOp = toVk(k.blend.op);
    atts[0].srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    atts[0].dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    atts[0].alphaBlendOp = VK_BLEND_OP_ADD;
    atts[0].colorWriteMask = k.writeMask;
    atts[1] = alphaBlendState(atts[0]);
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = k.frame ? 2 : 1;
    cb.pAttachments = atts;
    const VkDynamicState dyn[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 3;
    dy.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vin;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = k.frame ? &ds : nullptr;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dy;
    gp.layout = k.blur ? g.fxBlurLayout : g.fxLayout;
    gp.renderPass = k.copyIn ? g.msCopyPass : !k.frame ? g.fxTargetPass : k.samples > 1 ? g.msPassFx : g.passFx;
    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(g.device, g.cache, 1, &gp, nullptr, &p) != VK_SUCCESS) {
        log::print("vk_gs: fx pipeline 0x%x failed", key);
        p = VK_NULL_HANDLE;
    }
    g.fxPipelines[key] = p;
    return p;
}

bool ensureFxTarget(size_t slot, int w, int h) {
    if (g.fxTargets.size() <= slot) g.fxTargets.resize(slot + 1);
    FxTarget& t = g.fxTargets[slot];
    if (t.image && t.width == w && t.height == h) return true;
    if (t.image) vkDeviceWaitIdle(g.device);  // the frame still in flight may use it
    freeFxTarget(t);
    if (!makeImage(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, w, h, &t.image, &t.memory, &t.view))
        return false;
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = g.fxTargetPass;
    fi.attachmentCount = 1;
    fi.pAttachments = &t.view;
    fi.width = uint32_t(w);
    fi.height = uint32_t(h);
    fi.layers = 1;
    if (vkCreateFramebuffer(g.device, &fi, nullptr, &t.framebuffer) != VK_SUCCESS) return false;
    t.width = w;
    t.height = h;
    t.layout = VK_IMAGE_LAYOUT_UNDEFINED;
    return true;
}

bool ensureFxPool(uint32_t sets) {
    if (fr->fxPool && fr->fxPoolSets >= sets) return true;
    if (fr->fxPool) vkDestroyDescriptorPool(g.device, fr->fxPool, nullptr);
    uint32_t n = 64;
    while (n < sets * 2) n <<= 1;
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, n * 3};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = n;
    pi.poolSizeCount = 1;
    pi.pPoolSizes = &size;
    if (vkCreateDescriptorPool(g.device, &pi, nullptr, &fr->fxPool) != VK_SUCCESS) {
        fr->fxPool = VK_NULL_HANDLE;
        fr->fxPoolSets = 0;
        return false;
    }
    fr->fxPoolSets = n;
    return true;
}

// Where a buffer of the original's (the frame, or a render target `w0` x `h0` covering it) lands in the image that
// stands for it here: the frame at the output's resolution, a render target over the same output at its fraction of
// the frame's density. `pos(x, y)` maps the original's continuous coordinates (pixel / texel k covers k..k + 1) to
// the image's.
struct FxSpace {
    float sx = 1, sy = 1;  // frame pixels per buffer pixel
    float w = 0, h = 0;    // the image's size
    void pos(const FrameLayout& l, float x, float y, float* ox, float* oy) const {
        FrameToOutput(l, x * sx, y * sy, ox, oy);
        *ox /= sx;
        *oy /= sy;
    }
};

// PcFilter's chain (render/fs_effects.cpp): the mask / transfer pass, `blurs` four-corner passes, the blended final
// pass. With [display] fx_separable it is drawn as three: the mask, the whole blur along X, the blur along Y with the
// final pass's blend (render/blur_kernel.h; the Vita's separableFilter).
bool pcFilterChain(const FxSetup& fx) {
    const auto& p = fx.passes;
    if (fx.effect != FsEffect::Bloom && fx.effect != FsEffect::FogOfWar) return false;
    if (p.size() < 3 || p.size() > 10 || p.back().target != 0 || (p.front().target != 1 && p.front().target != 2))
        return false;
    const bool bloom = fx.effect == FsEffect::Bloom;
    const auto blurMode = bloom ? FxMode::BloomBlur : FxMode::FowBlur;
    if (p.front().mode != (bloom ? FxMode::BloomMask : FxMode::FowTransfer) ||
        p.back().mode != (bloom ? FxMode::BloomFinal : FxMode::FowFinal))
        return false;
    for (size_t i = 1; i + 1 < p.size(); ++i)
        if (p[i].mode != blurMode || p[i].linear != (i == 1) || p[i].source != FxSource::Target) return false;
    return p[1].sourceTarget == p.front().target && p[1].target == 3 - p.front().target;
}

// The passes of one effect over the frame drawn so far. On entry the frame pass has ended (colour and alpha in
// COLOR_ATTACHMENT_OPTIMAL, depth in DEPTH_STENCIL_ATTACHMENT_OPTIMAL); they are left so.
// `base`: the first render-target slot of this effect (every effect of a frame has its own targets: a slot
// recreated at another size while an earlier effect's passes of the same command buffer still use it would free
// an image in use)
void drawEffect(VkCommandBuffer cmd, const vi::Context& c, const FrameLayout& lay, const FxSetup& fx, Buffer& vbuf,
                VkDeviceSize& vused, size_t base = 0) {
    const float W = float(c.targetW), H = float(c.targetH);
    const Viewport world = WorldViewport(lay);
    const auto pcFilter = [](FxMode mode) { return mode >= FxMode::BloomMask && mode <= FxMode::FowFinal; };
    // [display] fx_separable / half_bloom: passes 0 (the mask), 1 (the blur along X) and the last (along Y, blended
    // into the frame) of the chain; half_bloom draws the first two at half size in the top-left of their targets
    const bool separable = video.separable && pcFilterChain(fx);
    const bool half = separable && video.halfBloom && fx.effect == FsEffect::Bloom;
    const size_t lastPass = fx.passes.size() - 1;
    const render::BlurKernel kernel =
        separable ? render::BlurKernel::make(int(fx.passes.size()) - 2, fx.effect == FsEffect::Bloom ? 1.04f : 1.f)
                  : render::BlurKernel{};
    std::vector<FxSpace> spaces(fx.targets.size() + 1);
    spaces[0] = {1, 1, W, H};
    for (size_t i = 0; i < fx.targets.size(); ++i) {
        const FxTargetDesc& t = fx.targets[i];
        if (t.width <= 0 || t.height <= 0) return;
        FxSpace& sp = spaces[i + 1];
        sp.sx = kFrameWidth / float(t.width);
        sp.sy = kFrameHeight / float(t.height);
        const auto size = t.outputSize(c.targetW, c.targetH);
        sp.w = float(size.width);
        sp.h = float(size.height);
        if (!ensureFxTarget(base + i, int(sp.w), int(sp.h))) return;
    }
    // the quads: the GS covers the pixels whose sample point (integer coordinate) lies in [x0, x1) and samples the
    // texture coordinate interpolated there. Pixel p covers p..p + 1 of the image's space with its sample point at
    // p + 0.5, so the quad covers x0..x1 there and its texture coordinates move by half a pixel's step; texel k of
    // a source is its pixel k (centre k + 0.5)
    std::vector<FxVertex> verts;
    std::vector<std::pair<uint32_t, uint32_t>> ranges;
    for (const FxPass& p : fx.passes) {
        const uint32_t first = uint32_t(verts.size());
        if (p.target < 0 || size_t(p.target) >= spaces.size() || p.sourceTarget < 0 ||
            size_t(p.sourceTarget) >= spaces.size()) {
            ranges.push_back({first, 0});
            continue;
        }
        const FxSpace& dst = spaces[size_t(p.target)];
        const FxSpace& src = p.source == FxSource::Target ? spaces[size_t(p.sourceTarget)] : spaces[0];
        for (const FxQuad& q : p.quads) {
            if (q.x1 <= q.x0 || q.y1 <= q.y0) continue;
            const float dudx = (q.u1 - q.u0) / (q.x1 - q.x0), dvdy = (q.v1 - q.v0) / (q.y1 - q.y0);
            float x0, y0, x1, y1, u0, v0, u1, v1;
            dst.pos(lay, q.x0, q.y0, &x0, &y0);
            dst.pos(lay, q.x1, q.y1, &x1, &y1);
            if (pcFilter(p.mode)) {
                // The PC passes cover the whole view and use gl_FragCoord. Half-pixel
                // edges would rasterize one row earlier than the rounded world scissor.
                x0 = float(world.x);
                y0 = float(world.y);
                x1 = float(world.x + world.width);
                y1 = float(world.y + world.height);
            }
            src.pos(lay, q.u0 - 0.5f * dudx, q.v0 - 0.5f * dvdy, &u0, &v0);
            src.pos(lay, q.u1 - 0.5f * dudx, q.v1 - 0.5f * dvdy, &u1, &v1);
            x0 = x0 / dst.w * 2.0f - 1.0f, x1 = x1 / dst.w * 2.0f - 1.0f;
            y0 = y0 / dst.h * 2.0f - 1.0f, y1 = y1 / dst.h * 2.0f - 1.0f;
            u0 /= src.w, u1 /= src.w, v0 /= src.h, v1 /= src.h;
            const FxVertex a{x0, y0, u0, v0}, b{x1, y0, u1, v0}, cc{x0, y1, u0, v1}, d{x1, y1, u1, v1};
            verts.insert(verts.end(), {a, b, cc, b, d, cc});
        }
        ranges.push_back({first, uint32_t(verts.size()) - first});
    }
    const VkDeviceSize bytes = VkDeviceSize(verts.size()) * sizeof(FxVertex);
    if (vused + bytes > vbuf.size || !fr->fxPool) return;  // sized by draw()
    std::memcpy(static_cast<uint8_t*>(vbuf.mapped) + vused, verts.data(), size_t(bytes));
    const VkDeviceSize vbase = vused;
    vused += bytes;

    // layouts: the frame's colour / alpha are sampled or drawn, depth stays read-only for the whole effect
    VkImageLayout frameLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    auto frameTo = [&](VkImageLayout to) {
        if (frameLayout == to) return;
        imageBarrier(cmd, g.frame, 1, frameLayout, to);
        imageBarrier(cmd, g.alpha, 1, frameLayout, to);
        frameLayout = to;
    };
    auto targetTo = [&](FxTarget& t, VkImageLayout to) {
        if (t.layout == to) return;
        imageBarrier(cmd, t.image, 1, t.layout, to);
        t.layout = to;
    };
    imageBarrier(cmd, g.depth, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, depthAspects());
    for (size_t i = 0; i < fx.passes.size(); ++i) {
        const FxPass& p = fx.passes[i];
        if (ranges[i].second == 0) continue;
        if (separable && i >= 2 && i < lastPass) continue;  // in the two axis passes
        const bool axisPass = separable && (i == 1 || i == lastPass);
        const bool halfPass = half && i <= 1;
        const int sourceTarget = separable && i == lastPass ? fx.passes[1].target : p.sourceTarget;
        if (p.mode == FxMode::DepthAlpha && !g.depthSampled) continue;
        const bool toFrame = p.target == 0;
        if (toFrame && p.source == FxSource::Frame) continue;  // no effect samples what it draws
        if (!toFrame && p.source == FxSource::Target && p.sourceTarget == p.target) continue;
        // sources to shader-read, the destination to attachment
        FxTarget* srcT = p.source == FxSource::Target ? &g.fxTargets[base + size_t(sourceTarget - 1)] : nullptr;
        if (srcT) targetTo(*srcT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (p.source == FxSource::Frame) frameTo(VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        FxTarget* dstT = toFrame ? nullptr : &g.fxTargets[base + size_t(p.target - 1)];
        if (dstT) targetTo(*dstT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        else frameTo(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        // the pass's colour in the GS blend: "Cs x FIX (+ Cd)" computed in the shader (truncating), the lerp's
        // rounding brought down to the GS's truncation by a bias
        FxConstants pc{};
        for (int k = 0; k < 4; ++k) pc.colour[k] = float(p.colour[k]);
        int32_t flags = 0;
        if (p.texAlpha) flags |= FX_TCC;
        if (p.source == FxSource::Frame) flags |= FX_FRAME_SOURCE;
        if (toFrame) flags |= FX_FRAME_TARGET;
        FxPipelineKey key;
        key.blend = p.blend;
        if (p.linear) flags |= FX_LINEAR;
        if (halfPass) flags |= FX_HALF;
        key.writeMask = p.colourMask;
        key.depth = toFrame ? p.depthTest : CompareOp::Always;
        key.frame = toFrame;
        key.pcFilter = pcFilter(p.mode) && !axisPass;
        key.blur = axisPass;
        key.unseen = toFrame && p.unseenOnly && g.stencil;
        key.samples = g.fbSamples;
        const BlendDesc& b = p.blend;
        if (b.enable && b.op == BlendOp::Add && b.src == BlendFactor::Constant &&
            (b.dst == BlendFactor::Zero || b.dst == BlendFactor::One)) {
            flags |= FX_FOLD_FIX;
            pc.params[0] = b.constant * 128.0f;
            key.blend.src = BlendFactor::One;
            key.blend.constant = 1.0f;
            key.blend.enable = b.dst == BlendFactor::One;
        } else if (b.enable && b.op == BlendOp::Add && b.src == BlendFactor::OneMinusConstant &&
                   b.dst == BlendFactor::Constant && b.constant < 1.0f) {
            pc.params[1] = 0.49f / (1.0f - b.constant);
        }
        pc.params[2] = float(p.depthZ & 0xffffff) / 16777216.0f;
        pc.mode[0] = int32_t(p.mode);
        pc.mode[1] = flags;
        pc.mode[2] = int32_t(p.alphaTest);
        pc.mode[3] = int32_t(p.alphaRef);
        const VkPipeline pipe = fxPipelineFor(key);
        if (!pipe) continue;
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = fr->fxPool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &g.fxSetLayout;
        if (vkAllocateDescriptorSets(g.device, &ai, &set) != VK_SUCCESS) break;
        const VkSampler smp = p.linear || axisPass ? g.fxLinear : g.fxNearest;
        VkDescriptorImageInfo ii[3] = {
            {smp, g.white.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {smp, g.white.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {g.fxNearest, g.depthSampled ? g.depthSampleView : g.white.view,
             g.depthSampled ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
        if (srcT) ii[0].imageView = ii[1].imageView = srcT->view;
        if (p.source == FxSource::Frame) ii[0].imageView = g.frameView, ii[1].imageView = g.alphaSampleView;
        VkWriteDescriptorSet w[3];
        for (uint32_t k = 0; k < 3; ++k) {
            w[k] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w[k].dstSet = set;
            w[k].dstBinding = k;
            w[k].descriptorCount = 1;
            w[k].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            w[k].pImageInfo = &ii[k];
        }
        vkUpdateDescriptorSets(g.device, 3, w, 0, nullptr);
        const FxSpace& dsp = spaces[size_t(p.target)];
        VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rb.renderPass = toFrame ? (g.fbSamples > 1 ? g.msPassFx : g.passFx) : g.fxTargetPass;
        rb.framebuffer = toFrame ? g.frameFramebuffer : dstT->framebuffer;
        rb.renderArea.extent = {uint32_t(dsp.w), uint32_t(dsp.h)};
        vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
        const float scale = halfPass ? 0.5f : 1.0f;
        const VkViewport viewport{0, 0, dsp.w * scale, dsp.h * scale, 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        // the world view at half size (half_bloom): its pixels' halves, rounded outwards
        const VkRect2D halfWorld{{world.x / 2, world.y / 2},
                                 {uint32_t((world.x + world.width + 1) / 2 - world.x / 2),
                                  uint32_t((world.y + world.height + 1) / 2 - world.y / 2)}};
        const int left = int(lay.centreX - lay.outW * .5f);
        const int top = int(lay.centreY - lay.outH * .5f);
        VkRect2D clip{{int(left / dsp.sx), int(top / dsp.sy)}, {}};
        clip.extent.width = uint32_t(std::ceil((left + lay.outW) / dsp.sx)) - clip.offset.x;
        clip.extent.height = uint32_t(std::ceil((top + lay.outH) / dsp.sy)) - clip.offset.y;
        if (key.pcFilter || axisPass) {
            clip = {{world.x, world.y}, {uint32_t(world.width), uint32_t(world.height)}};
            if (halfPass) clip = halfWorld;
        }
        vkCmdSetScissor(cmd, 0, 1, &clip);
        if (p.mode == FxMode::BloomBlur || p.mode == FxMode::FowBlur) {
            // A split view owns only its scissor inside the full-size scratch image.
            pc.colour[0] = float(clip.offset.x);
            pc.colour[1] = float(clip.offset.y);
            pc.colour[2] = float(clip.offset.x + clip.extent.width - 1);
            pc.colour[3] = float(clip.offset.y + clip.extent.height - 1);
        }
        const float bc[4] = {key.blend.constant, key.blend.constant, key.blend.constant, key.blend.constant};
        vkCmdSetBlendConstants(cmd, bc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, axisPass ? g.fxBlurLayout : g.fxLayout, 0, 1,
                                &set, 0, nullptr);
        vkCmdBindVertexBuffers(cmd, 0, 1, &vbuf.buffer, &vbase);
        if (axisPass) {
            // the source: the view's part of the mask (pass 0) or of the X blur (pass 1), at half size with
            // half_bloom; kernel offsets in frame pixels
            const VkRect2D from = half ? halfWorld : VkRect2D{{world.x, world.y}, {uint32_t(world.width),
                                                                                 uint32_t(world.height)}};
            const bool vertical = i == lastPass;
            const float unit = half ? 0.5f : 1.0f;
            BlurConstants bcs{};
            bcs.rect[0] = float(from.offset.x) + 0.5f;
            bcs.rect[1] = float(from.offset.y) + 0.5f;
            bcs.rect[2] = float(from.offset.x + int(from.extent.width)) - 0.5f;
            bcs.rect[3] = float(from.offset.y + int(from.extent.height)) - 0.5f;
            bcs.axis[0] = vertical ? 0.0f : unit;
            bcs.axis[1] = vertical ? unit : 0.0f;
            bcs.axis[2] = vertical ? unit : 1.0f;
            bcs.axis[3] = vertical && fx.effect == FsEffect::Bloom ? 10.0f : 0.0f;
            bcs.weights[0] = kernel.weight[0];
            bcs.weights[1] = vertical ? kernel.gain : 1.0f;
            for (unsigned t = 0; t < 4 && 1 + 2 * t < kernel.taps; ++t) {
                bcs.pairWeights[t] = kernel.weight[1 + 2 * t];
                bcs.pairOffsets[t] = kernel.offset[1 + 2 * t];
            }
            vkCmdPushConstants(cmd, g.fxBlurLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               sizeof bcs, &bcs);
        } else {
            vkCmdPushConstants(cmd, g.fxLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc,
                               &pc);
        }
        vkCmdDraw(cmd, ranges[i].second, 1, ranges[i].first, 0);
        vkCmdEndRenderPass(cmd);
        vi::endPass(cmd, vi::Pass::Effect);
    }
    frameTo(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    imageBarrier(cmd, g.depth, 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                 VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, depthAspects());
}

// MSAA: the picture already in `frame` (the target's, copied at the frame's start) into the multisampled colour, every
// sample the pixel's value (fx.frag DECAL on the nearest texel), so that the frame pass draws over it as it would over
// the target. False when it cannot (the frame pass then clears).
bool copyIn(VkCommandBuffer cmd, const vi::Context& c, Buffer& vbuf, VkDeviceSize& vused) {
    const FxVertex v[6] = {{-1, -1, 0, 0}, {1, -1, 1, 0}, {-1, 1, 0, 1}, {1, -1, 1, 0}, {1, 1, 1, 1}, {-1, 1, 0, 1}};
    if (vused + sizeof v > vbuf.size || !fr->fxPool || !g.msCopyFramebuffer) return false;
    FxPipelineKey key;
    key.copyIn = true;
    key.samples = g.fbSamples;
    const VkPipeline pipe = fxPipelineFor(key);
    VkDescriptorSet set = VK_NULL_HANDLE;
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = fr->fxPool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &g.fxSetLayout;
    if (!pipe || vkAllocateDescriptorSets(g.device, &ai, &set) != VK_SUCCESS) return false;
    std::memcpy(static_cast<uint8_t*>(vbuf.mapped) + vused, v, sizeof v);
    const VkDeviceSize vbase = vused;
    vused += sizeof v;
    const VkDescriptorImageInfo ii[3] = {{g.fxNearest, g.frameView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                         {g.fxNearest, g.frameView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                         {g.fxNearest, g.white.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet w[3];
    for (uint32_t k = 0; k < 3; ++k) {
        w[k] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w[k].dstSet = set;
        w[k].dstBinding = k;
        w[k].descriptorCount = 1;
        w[k].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w[k].pImageInfo = &ii[k];
    }
    vkUpdateDescriptorSets(g.device, 3, w, 0, nullptr);
    imageBarrier(cmd, g.frame, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rb.renderPass = g.msCopyPass;
    rb.framebuffer = g.msCopyFramebuffer;
    rb.renderArea.extent = {uint32_t(c.targetW), uint32_t(c.targetH)};
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport viewport{0, 0, float(c.targetW), float(c.targetH), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &rb.renderArea);
    const float bc[4] = {1, 1, 1, 1};
    vkCmdSetBlendConstants(cmd, bc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.fxLayout, 0, 1, &set, 0, nullptr);
    vkCmdBindVertexBuffers(cmd, 0, 1, &vbuf.buffer, &vbase);
    FxConstants pc{};
    pc.mode[0] = 1;       // DECAL: the texel as it is
    pc.mode[1] = FX_TCC;  // with its alpha
    pc.mode[2] = 1;       // the alpha test always passes
    vkCmdPushConstants(cmd, g.fxLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
    vkCmdDraw(cmd, 6, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    imageBarrier(cmd, g.frame, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    return true;
}

// RGBREMAP::DoRemap: the frame through the 16-bit dithered display buffer onto the target.
void drawRemap(VkCommandBuffer cmd, const vi::Context& c, const FrameLayout& lay, Viewport source, Viewport dest) {
    if (g.remapBypass) {
        imageBarrier(cmd, g.frame, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        imageBarrier(cmd, c.targetImage, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy cp{};
        cp.srcSubresource = cp.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        cp.extent = {uint32_t(c.targetW), uint32_t(c.targetH), 1};
        vkCmdCopyImage(cmd, g.frame, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, c.targetImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &cp);
        imageBarrier(cmd, c.targetImage, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        imageBarrier(cmd, g.frame, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        return;
    }
    imageBarrier(cmd, g.frame, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    auto& set = fr->remapSet;
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = fr->pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &g.setLayout;
    if (!set && vkAllocateDescriptorSets(g.device, &ai, &set) != VK_SUCCESS) return;
    VkDescriptorImageInfo ii{g.remapSampler, g.frameView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(g.device, 1, &w, 0, nullptr);
    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rb.renderPass = g.remapPass;
    rb.framebuffer = g.remapFramebuffer;
    rb.renderArea.extent = {uint32_t(c.targetW), uint32_t(c.targetH)};
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport viewport{0, 0, float(c.targetW), float(c.targetH), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &rb.renderArea);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.remapPipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.remapLayout, 0, 1, &set, 0, nullptr);
    RemapConstants rc{};
    rc.rect[0] = int32_t(std::lround(lay.rectX));
    rc.rect[1] = int32_t(std::lround(lay.rectY));
    rc.rect[2] = std::max(1, int32_t(std::lround(lay.rectW)));
    rc.rect[3] = std::max(1, int32_t(std::lround(lay.rectH)));
    rc.outputSize[0] = c.targetW;
    rc.outputSize[1] = c.targetH;
    rc.sourceRect[0] = source.x;
    rc.sourceRect[1] = source.y;
    rc.sourceRect[2] = source.x + source.width;
    rc.sourceRect[3] = source.y + source.height;
    rc.outputRect[0] = dest.x;
    rc.outputRect[1] = dest.y;
    rc.outputRect[2] = dest.x + dest.width;
    rc.outputRect[3] = dest.y + dest.height;
    rc.controls[0] = video.brightness;
    rc.controls[1] = (video.tone == 1 ? 1 : 0) | (video.tone == 2 ? 32 : 0) | (video.fsr ? 4 : 0) |
                     (video.ps2Picture ? 8 : 0) |
                     (video.internalHeight && !video.fsr && !video.dynamic && !g.remapBypass ? 16 : 0);
    rc.display[0] = kDisplayWidth;
    rc.display[1] = kDisplayHeight;
    for (int y = 0; y < 4; ++y) {
        uint32_t row = 0;
        for (int x = 0; x < 4; ++x) row |= uint32_t(uint8_t(kDitherMatrix[y][x])) << (8 * x);
        rc.dither[y] = int32_t(row);
    }
    vkCmdPushConstants(cmd, g.remapLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof rc, &rc);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    vi::endPass(cmd, vi::Pass::Remap);
    imageBarrier(cmd, g.frame, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

Viewport viewFor(const DisplayList& list, const vi::Context& c, size_t index) {
    if (!list.split || index >= list.overlayStart) return {0, 0, c.targetW, c.targetH};
    return SplitViewport(c.targetW, c.targetH, list.splitLayout, index >= list.secondStart);
}

// Secondary commands can only read the caches. A newly visible material
// sends the pass through the inline path, populating the cache for next time.
bool recordRange(VkCommandBuffer cmd, const vi::Context* c, const DisplayList& list, size_t first, size_t end,
                 bool cachedOnly, Stats& st) {
    Viewport view{0, 0, c->targetW, c->targetH};
    VkViewport viewport{};
    FrameLayout lay{};
    const VkDeviceSize zero = 0;
    bool meshBound = false;
    VkDescriptorSet bound[3]{};
    VkPipeline boundPipeline = VK_NULL_HANDLE;
    VkRect2D lastScissor{};
    float lastBlend = 0;
    VkBuffer lastVertices = VK_NULL_HANDLE, lastColours = VK_NULL_HANDLE, lastIndices = VK_NULL_HANDLE;
    auto bindTexture = [&](unsigned slot, GpuTexture& texture, const SamplerDesc& desc) {
        const VkSampler sampler = samplerFor(desc, texture.levels, cachedOnly, texture.stride != 4);
        if (cachedOnly && !sampler) return false;
        auto& bindings = texture.bindings[fr->index];
        if (texture.generation[fr->index] != fr->generation) {
            if (cachedOnly) return false;
            bindings.clear();
            texture.generation[fr->index] = fr->generation;
        }
        VkDescriptorSet set = VK_NULL_HANDLE;
        for (const auto& b : bindings)
            if (b.sampler == sampler) { set = b.set; break; }
        if (!set) {
            if (cachedOnly) return false;
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = fr->pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &g.setLayout;
            if (vkAllocateDescriptorSets(g.device, &ai, &set) != VK_SUCCESS) return false;
            bindings.push_back({sampler, set});
            ++fr->allocated;
            ++st.textureSets;
            VkDescriptorImageInfo ii{sampler, texture.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            w.pImageInfo = &ii;
            VkDescriptorBufferInfo table{texture.colours.buffer ? texture.colours.buffer : g.white.colours.buffer,
                                         0, VK_WHOLE_SIZE};
            VkWriteDescriptorSet writes[2]{w, w};
            writes[1].dstBinding = 1;
            writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[1].pImageInfo = nullptr;
            writes[1].pBufferInfo = &table;
            vkUpdateDescriptorSets(g.device, 2, writes, 0, nullptr);
        }
        if (bound[slot] != set) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.layout, slot, 1, &set, 0, nullptr);
            bound[slot] = set;
        }
        return true;
    };
    for (size_t index = first; index < end; ++index) {
        const Draw& d = list.draws()[index];
        if (index == first || index == list.secondStart || index == list.overlayStart) {
            view = viewFor(list, *c, index);
            lay = ComputeFrameLayout(view.width, view.height);
            const int inset = video.ps2Picture ? 0 : SideBarWidth(lay);
            viewport = {float(view.x + inset), float(view.y), float(view.width - 2 * inset), float(view.height), 0, 1};
            vkCmdSetViewport(cmd, 0, 1, &viewport);
        }
        if (d.kind == DrawKind::Effect) continue;
        const DrawState& s = d.state;
        const GpuMesh* gm = nullptr;
        const GpuMesh* gc = nullptr;
        if (d.kind == DrawKind::Mesh) {
            if (d.mesh.geometry >= g.meshes.size() || d.mesh.colours >= g.meshes.size()) continue;
            gm = &g.meshes[d.mesh.geometry];
            gc = &g.meshes[d.mesh.colours];
            if (!gm->ready || !gm->indices || !gc->ready || !fr->meshSet) continue;
        } else if (!fr->vertices.buffer || d.count == 0 ||
                   (d.indexCount && (!fr->listIndices.buffer || d.firstIndex + d.indexCount > list.indices().size()))) {
            continue;
        }
        PipelineKey key;
        key.blend = s.blend;
        key.depth = s.depthTest;
        key.topology = d.topology;
        key.rigid = gm && gm->rigid;
        key.mesh = d.kind == DrawKind::Mesh;
        key.cull = s.cull;
        key.stencil = s.stencil;
        key.samples = g.fbSamples;
        if (s.stencil != StencilMode::Off && !g.stencil) continue;
        const bool wr = (s.colourMask & 1) != 0, wg = (s.colourMask & 2) != 0, wb = (s.colourMask & 4) != 0,
                   wa = (s.colourMask & 8) != 0;
        const AlphaTestPlan plan = PlanAlphaTest(s.alphaTest, s.alphaFail, s.depthWrite, wa);
        if (!key.blend.exact) ++st.inexactBlends;
        if (plan.passes == 2) ++st.alphaTestPasses2;
        // texture
        const TextureImage* img = s.texture ? Textures().get(s.texture) : nullptr;
        GpuTexture* tex = img && s.texture < g.textures.size() && g.textures[s.texture].ready
                              ? &g.textures[s.texture] : &g.white;
        if (s.texture == kSceneColour) {
            if (!g.sceneColour.image) continue;
            tex = &g.sceneColour;
        }
        const SamplerDesc& sd = s.sampler;
        if (!bindTexture(0, *tex, sd)) return false;
        // Set 2 must be valid even when this draw only samples set 0.
        if (s.secondTexture) {
            if (s.secondTexture >= g.textures.size() || !g.textures[s.secondTexture].ready) continue;
            if (!bindTexture(2, g.textures[s.secondTexture], sd)) return false;
        } else if (!bound[2] && !bindTexture(2, *tex, sd)) return false;
        if (gm) {
            if (!meshBound) {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.layout, 1, 1, &fr->meshSet, 0, nullptr);
                meshBound = true;
            }
            const VkBuffer vbs[2] = {gm->vertices, gc->vertices};
            const VkDeviceSize offs[2] = {0, 0};
            if (lastVertices != gm->vertices || lastColours != gc->vertices)
                vkCmdBindVertexBuffers(cmd, 0, 2, vbs, offs);
            if (lastIndices != gm->indices)
                vkCmdBindIndexBuffer(cmd, gm->indices, 0, gm->indexType);
            lastIndices = gm->indices;
            lastVertices = gm->vertices;
            lastColours = gc->vertices;
        } else if (lastVertices != fr->vertices.buffer) {
            lastVertices = fr->vertices.buffer;
            vkCmdBindVertexBuffers(cmd, 0, 1, &fr->vertices.buffer, &zero);
        }
        if (!gm && d.indexCount && lastIndices != fr->listIndices.buffer) {
            lastIndices = fr->listIndices.buffer;
            vkCmdBindIndexBuffer(cmd, fr->listIndices.buffer, 0, VK_INDEX_TYPE_UINT16);
        }
        // frame -> output mapping (+ half a pixel: pixel centres sit at integer frame coordinates)
        PushConstants pc{};
        const float ax = AnchorOffsetX(lay, s.anchor, list.hudAspect);
        pc.map[0] = lay.scaleX * 2.0f / viewport.width;
        pc.map[1] = lay.scaleY * 2.0f / float(view.height);
        pc.map[2] = ((ax + 0.5f - kFrameWidth * 0.5f) * lay.scaleX + viewport.width * 0.5f) * 2.0f / viewport.width - 1.0f;
        pc.map[3] = ((0.5f - kFrameHeight * 0.5f) * lay.scaleY + lay.centreY) * 2.0f / float(view.height) - 1.0f;
        pc.fogcol[0] = float(s.fogColour[0]);
        pc.fogcol[1] = float(s.fogColour[1]);
        pc.fogcol[2] = float(s.fogColour[2]);
        for (int i = 0; i < 4; ++i) pc.region[i] = s.region[i];
        pc.texSize[0] = float(tex->width);
        pc.texSize[1] = float(tex->height);
        int32_t flags = 0;
        // Compact sampling flags per layer, shared with gs.frag.
        auto sampling = [&](const GpuTexture& t) {
            if (t.stride == 4) return 0;
            const bool overrideFilter = video.filter && t.levels > 1;
            const bool mag = overrideFilter ? video.filter != 1 : sd.mag == Filter::Linear;
            const bool minify = overrideFilter ? video.filter != 1 : sd.min == Filter::Linear;
            const int skip = sd.mipmap ? std::clamp(video.mipSkip, 0, t.levels - 1) : 0;
            return int(t.stride) | int(mag) << 2 | int(minify) << 3 | int(sd.mipLinear) << 4 |
                   int(sd.mipmap) << 5 | skip << 6;
        };
        pc.sampling = sampling(*tex);
        if (s.secondTexture) pc.sampling |= sampling(g.textures[s.secondTexture]) << 16;
        if (s.texture == kSceneColour) {
            // gs.frag samples after camera interpolation, in pixels of the current render target.
            const auto world = WorldViewport(lay);
            pc.region[0] = float(view.x + world.x);
            pc.region[1] = float(view.y + world.y);
            pc.region[2] = float(world.width);
            pc.region[3] = float(world.height);
            flags |= F_TEXTURED;
        } else if (img && tex != &g.white) flags |= F_TEXTURED;
        if (s.texAlpha) flags |= F_TCC;
        if (s.fog) flags |= F_FOG;
        if (sd.wrapU == Wrap::RegionClamp || sd.wrapU == Wrap::RegionRepeat) flags |= F_REGION_U;
        if (sd.wrapV == Wrap::RegionClamp || sd.wrapV == Wrap::RegionRepeat) flags |= F_REGION_V;
        if (sd.wrapU == Wrap::RegionRepeat) flags |= F_REPEAT_U;
        if (sd.wrapV == Wrap::RegionRepeat) flags |= F_REPEAT_V;
        const MipLod& lod = s.lod;
        const float maxLevel = std::min(lod.maxLevel, float(std::max(0, tex->levels - 1)));
        pc.lod[0] = lod.k;
        pc.lod[1] = lod.lScale;
        pc.lod[2] = sd.mipmap ? maxLevel : 0.0f;
        if (lod.fixed) flags |= F_LOD_FIXED;
        if (sd.mipmap && tex->levels > 1) flags |= F_MIPMAP;
        if (lod.nearestLevel) flags |= F_MIP_NEAREST;
        if (lod.gradients || (video.anisotropy > 1 && maxAnisotropy > 1 && sd.mipmap)) flags |= F_GRADIENTS;
        pc.tfx = s.combine == TextureCombine::Standard ? int32_t(s.texFunc) : 3 + int32_t(s.combine);
        if (s.texture == kSceneColour) pc.tfx = 8;
        pc.atst = int32_t(s.alphaTest);
        pc.aref = int32_t(s.alphaRef);
        pc.mesh = int32_t(d.mesh.uniform);
        // gs.frag's variant: the whole pixel pipeline only for what needs it
        key.general = (flags & (F_REGION_U | F_REGION_V)) || pc.sampling || pc.tfx > 3;
        // The lowest alpha the draw's pixels can reach (gs.frag's texture function on the lowest vertex and texel
        // alpha; mesh colours are lit in mesh.vert: 0), so that a test which passes it needs no discard.
        unsigned lowAlpha = 0;
        if (plan.pass[0].test && AlphaTestCanFail(s.alphaTest, s.alphaRef, 0) &&
            !AlphaTestCanFail(s.alphaTest, s.alphaRef, 255)) {
            unsigned colour = 0;
            if (!gm) {
                colour = 255;
                const Vertex* v = list.vertices().data() + d.first;
                for (uint32_t i = 0; i < d.count && colour; ++i) colour = std::min<unsigned>(colour, v[i].a);
            }
            lowAlpha = LowestPixelAlpha((flags & F_TEXTURED) != 0, s.combine != TextureCombine::Standard, s.texFunc,
                                        s.texAlpha, colour, tex->minAlpha);
        }
        const float bc[4] = {key.blend.constant, key.blend.constant, key.blend.constant, key.blend.constant};
        if (!boundPipeline || lastBlend != bc[0]) {
            vkCmdSetBlendConstants(cmd, bc);
            lastBlend = bc[0];
        }
        // the scissor (inclusive frame pixels) -> output pixels
        float x0, y0, x1, y1;
        FrameToOutput(lay, float(s.scissor.x0) + ax, float(s.scissor.y0), &x0, &y0);
        FrameToOutput(lay, float(s.scissor.x1 + 1) + ax, float(s.scissor.y1 + 1), &x1, &y1);
        VkRect2D sc;
        sc.offset.x = std::clamp(int32_t(x0 + 0.5f), 0, view.width);
        sc.offset.y = std::clamp(int32_t(y0 + 0.5f), 0, view.height);
        sc.extent.width = uint32_t(std::max(0, std::clamp(int32_t(x1 + 0.5f), 0, view.width) - sc.offset.x));
        sc.extent.height = uint32_t(std::max(0, std::clamp(int32_t(y1 + 0.5f), 0, view.height) - sc.offset.y));
        // 3D (projection widened by hExtend): the frame's horizontal scissor edges are the output's edges
        if (s.wide && s.scissor.x0 == 0 && s.scissor.x1 >= 639) {
            sc.offset.x = SideBarWidth(lay);
            sc.extent.width = uint32_t(view.width - 2 * sc.offset.x);
        }
        sc.offset.x += view.x;
        sc.offset.y += view.y;
        if (!boundPipeline || sc.offset.x != lastScissor.offset.x || sc.offset.y != lastScissor.offset.y ||
            sc.extent.width != lastScissor.extent.width || sc.extent.height != lastScissor.extent.height) {
            vkCmdSetScissor(cmd, 0, 1, &sc);
            lastScissor = sc;
        }
        for (int p = 0; p < plan.passes; ++p) {
            const AlphaTestPass& ap = plan.pass[p];
            PipelineKey k = key;
            k.writeMask = (ap.writeRGB && wr ? 1u : 0u) | (ap.writeRGB && wg ? 2u : 0u) | (ap.writeRGB && wb ? 4u : 0u) |
                          (ap.writeA && wa ? 8u : 0u);
            k.depthWrite = ap.writeZ;
            pc.flags = flags | (ap.test ? F_ATEST : 0) | (ap.invert ? F_INVERT : 0);
            // MSAA: a single-pass alpha test on a mesh texture's alpha (foliage, fences, wire) spreads its edge over
            // the pixel's samples (gs.frag alpha to coverage); the alpha-fail passes and the 2D / sprite draws (the
            // loading noise, HUD, particles) keep the plain test
            const bool ordered = s.alphaTest == CompareOp::Less || s.alphaTest == CompareOp::LessOrEqual ||
                                 s.alphaTest == CompareOp::GreaterOrEqual || s.alphaTest == CompareOp::Greater;
            if (g.fbSamples > 1 && gm && plan.passes == 1 && ap.test && !ap.invert && ordered && (flags & F_TEXTURED))
                pc.flags |= F_COVERAGE | g.fbSamples << F_SAMPLES_SHIFT;
            k.test = (pc.flags & F_COVERAGE) || (ap.test && (ap.invert ? AlphaTestCanPass(s.alphaTest, s.alphaRef)
                                                                   : AlphaTestCanFail(s.alphaTest, s.alphaRef, lowAlpha)));
            st.discardDraws += k.test;
            const VkPipeline pipe = pipelineFor(k, cachedOnly);
            if (!pipe && cachedOnly) return false;
            if (!pipe) continue;
            if (boundPipeline != pipe) {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
                boundPipeline = pipe;
            }
            vkCmdPushConstants(cmd, g.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
            if (gm) vkCmdDrawIndexed(cmd, d.mesh.indexCount, 1, d.mesh.firstIndex, 0, 0);
            else if (d.indexCount) vkCmdDrawIndexed(cmd, d.indexCount, 1, d.firstIndex, int32_t(d.first), 0);
            else vkCmdDraw(cmd, d.count, 1, d.first, 0);
        }
        ++st.draws;
        st.vertices += gm ? d.mesh.indexCount : d.indexCount ? d.indexCount : d.count;
    }
    return true;
}

bool recordLane(Lane& lane, const vi::Context& c, const VkRenderPassBeginInfo& pass,
                const DisplayList& list, size_t first, size_t end) {
    if (!lane.pool) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.queueFamilyIndex = c.queueFamily;
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        if (vkCreateCommandPool(c.device, &pool, nullptr, &lane.pool) != VK_SUCCESS) return false;
    }
    if (!lane.buffer) {
        VkCommandBufferAllocateInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        info.commandPool = lane.pool;
        info.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
        info.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(c.device, &info, &lane.buffer) != VK_SUCCESS) return false;
    }
    if (vkResetCommandPool(c.device, lane.pool, 0) != VK_SUCCESS) return false;
    VkCommandBufferInheritanceInfo inherit{VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO};
    inherit.renderPass = pass.renderPass;
    inherit.framebuffer = pass.framebuffer;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT | VK_COMMAND_BUFFER_USAGE_RENDER_PASS_CONTINUE_BIT;
    begin.pInheritanceInfo = &inherit;
    if (vkBeginCommandBuffer(lane.buffer, &begin) != VK_SUCCESS) return false;
    lane.stats = {};
    const bool ok = recordRange(lane.buffer, &c, list, first, end, true, lane.stats);
    return vkEndCommandBuffer(lane.buffer) == VK_SUCCESS && ok;
}

// Copy the resolved attachment once per view, before its first refractive draw. Keep depth, stencil and
// multisample colour live across this break just as for the postprocessing passes.
void copyScene(VkCommandBuffer cmd, VkImage source, const vi::Context& c, Viewport view) {
    auto& t = g.sceneColour;
    if (!t.image && !makeTexture(t, c.targetW, c.targetH, 1)) {
        freeTexture(t);
        return;
    }
    imageBarrier(cmd, source, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    imageBarrier(cmd, t.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy copy{};
    copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.srcOffset = copy.dstOffset = {view.x, view.y, 0};
    copy.extent = {uint32_t(view.width), uint32_t(view.height), 1};
    vkCmdCopyImage(cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   1, &copy);
    imageBarrier(cmd, t.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    imageBarrier(cmd, source, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

void draw(VkCommandBuffer cmd) {
    const vi::Context* c = vi::context();
    if (c) fr = &g.frames[c->slot];
    const DisplayList& list = GetDisplay().shown();
    Stats st;
    st.pipelines = uint32_t(g.pipelines.size());
    const bool remap = list.output() == FrameOutput::Remap16;
    const auto* output = c;
    vi::Context scaled{};
    const bool fixed = c && remap && !g.remapBypass && video.internalHeight && !video.fsr && !video.dynamic;
    if (fixed) {
        // Fit a single picture into the output at presentation. Split views
        // instead share the full canvas, including their common overlay.
        const auto layout = ComputeFrameLayout(c->targetW, c->targetH);
        const double ratio = list.split ? double(c->targetW) / c->targetH
                                        : double(layout.rectW) * layout.hExtend / layout.rectH;
        scaled = *c;
        scaled.targetH = std::max(1, video.internalHeight * std::clamp(video.renderScale, 25, 100) / 100);
        scaled.targetW = std::max(1, int(std::lround(ratio * scaled.targetH)));
        c = &scaled;
    } else if (c && remap && !g.remapBypass && renderPercent < 100) {
        scaled = *c;
        scaled.targetW = std::max(1, scaled.targetW * renderPercent / 100);
        scaled.targetH = std::max(1, scaled.targetH * renderPercent / 100);
        c = &scaled;
    }
    if (c && remap && !g.remapBypass) {
        // The size the scene is drawn at before RGBREMAP scales it to the output (when it changes; under dynamic
        // resolution only the first, its later steps are the dynamic scale's)
        static int loggedW = 0, loggedH = 0, loggedOutW = 0, loggedOutH = 0;
        if ((c->targetW != loggedW || c->targetH != loggedH || output->targetW != loggedOutW ||
             output->targetH != loggedOutH) && (!video.dynamic || !loggedW)) {
            loggedW = c->targetW, loggedH = c->targetH, loggedOutW = output->targetW, loggedOutH = output->targetH;
            log::print("vk_gs: scene drawn at %dx%d, shown at %dx%d (%s, render scale %d%%)", c->targetW, c->targetH,
                       output->targetW, output->targetH,
                       fixed ? "internal height" : video.fsr ? "FSR 1" : video.dynamic ? "dynamic resolution" : "output size",
                       fixed ? std::clamp(video.renderScale, 25, 100) : renderPercent);
        }
    }
    // MSAA: the samples asked for, at most what the device supports
    int samples = 1;
    while (samples * 2 <= std::min(video.msaa, sampleLimit)) samples *= 2;
    if (c && samples > 1 && !ensureMsPasses(samples)) {
        log::print("vk_gs: no %dx MSAA passes", samples);
        samples = 1;
    }
    if (!c || list.draws().empty() || !fr->pool || !ensureFramebuffer(*c, samples)) {
        g.stats = st;
        return;
    }
    const bool ms = samples > 1;
    const auto sourceLayout = ComputeFrameLayout(c->targetW, c->targetH);
    FrameLayout lay = sourceLayout;
    // (MSAA: the picture goes through `frame` into the multisampled colour, copyIn)
    if ((remap || ms) && c->picture) {
        // the target's current picture into the PSMCT32 frame (what the GS draws land on)
        VkImageMemoryBarrier b[2]{{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}, {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}};
        for (auto& x : b) {
            x.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            x.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
            x.srcQueueFamilyIndex = x.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            x.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        }
        b[0].image = c->targetImage;
        b[0].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        b[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        b[1].image = g.frame;
        b[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        b[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                             nullptr, 2, b);
        if (c == output) {
            VkImageCopy cp{};
            cp.srcSubresource = cp.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            cp.extent = {uint32_t(c->targetW), uint32_t(c->targetH), 1};
            vkCmdCopyImage(cmd, c->targetImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g.frame,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp);
        } else {
            VkImageBlit blit{};
            blit.srcSubresource = blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            const auto src = fixed && !list.split ? WorldViewport(ComputeFrameLayout(output->targetW, output->targetH))
                                                 : Viewport{0, 0, output->targetW, output->targetH};
            blit.srcOffsets[0] = {src.x, src.y, 0};
            blit.srcOffsets[1] = {src.x + src.width, src.y + src.height, 1};
            blit.dstOffsets[1] = {c->targetW, c->targetH, 1};
            vkCmdBlitImage(cmd, c->targetImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g.frame,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        }
        imageBarrier(cmd, c->targetImage, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        imageBarrier(cmd, g.frame, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    // the effects' quads (one buffer for the frame) and descriptor sets, and the MSAA picture copy's
    VkDeviceSize fxBytes = 0, fxUsed = 0;
    uint32_t fxSets = 0;
    if (remap) {
        for (const FxSetup& fx : list.effects()) {
            fxSets += uint32_t(fx.passes.size());
            for (const FxPass& p : fx.passes) fxBytes += VkDeviceSize(p.quads.size()) * 6 * sizeof(FxVertex);
        }
        if (g.remapBypass == 2 && g.depthSampled) fxSets += 1, fxBytes += 6 * sizeof(FxVertex);
    }
    bool copy = ms && c->picture;
    if (fxSets || copy) {
        const uint32_t sets = fxSets + (copy ? 1 : 0);
        const VkDeviceSize bytes = fxBytes + (copy ? 6 * sizeof(FxVertex) : 0);
        if (!ensureBuffer(fr->fxVertices, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) || !ensureFxPool(sets)) fxSets = 0, copy = false;
        else vkResetDescriptorPool(g.device, fr->fxPool, 0);
    }
    const bool picture = c->picture && (!ms || (copy && copyIn(cmd, *c, fr->fxVertices, fxUsed)));
    const VkRenderPass beginPass = ms ? g.msPass : g.pass, loadPass = ms ? g.msPassLoad : g.passLoad;
    const VkRenderPass clearPass = ms ? g.msClearPass : g.clearPass, clearOnlyPass = ms ? g.msClearOnlyPass : g.clearOnlyPass;
    VkClearValue clears[3]{};
    clears[0].color.float32[3] = 1;
    clears[2].depthStencil = {0.0f, 0};
    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    const auto& draws = list.draws();
    size_t sceneCopy = std::min(list.sceneCopyAt(), list.sceneCopyAt(true));
    rb.renderPass = picture ? beginPass : (fxSets || sceneCopy < draws.size() ? clearPass : clearOnlyPass);
    rb.framebuffer = remap ? g.frameFramebuffer : g.framebuffer;
    rb.renderArea.extent = {uint32_t(c->targetW), uint32_t(c->targetH)};
    rb.clearValueCount = 3;
    rb.pClearValues = clears;
    // Split only the initial geometry pass. Later passes use the primary
    // buffer, so effects and overlays never recycle a pending secondary.
    size_t first = 0;
    for (;;) {
        size_t end = first;
        while (end < sceneCopy) {
            const auto& d = draws[end];
            if (remap && fxSets && d.kind == DrawKind::Effect && d.effect < list.effects().size()) break;
            ++end;
        }
        const unsigned count = first == 0 && !c->tiler
            ? std::min(threadCount(), unsigned(end / 384)) : 1;
        bool recorded = false;
        if (count > 1) {
            parallel(count, [&](unsigned i) {
                auto& lane = fr->lanes[i];
                lane.ok = recordLane(lane, *c, rb, list, end * i / count, end * (i + 1) / count);
            });
            VkCommandBuffer buffers[maxThreads];
            recorded = true;
            for (unsigned i = 0; i < count; ++i) {
                buffers[i] = fr->lanes[i].buffer;
                recorded &= fr->lanes[i].ok;
            }
            if (recorded) {
                vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS);
                vkCmdExecuteCommands(cmd, count, buffers);
                st.lanes = count;
                for (unsigned i = 0; i < count; ++i) {
                    const auto& part = fr->lanes[i].stats;
                    st.draws += part.draws;
                    st.vertices += part.vertices;
                    st.inexactBlends += part.inexactBlends;
                    st.alphaTestPasses2 += part.alphaTestPasses2;
                    st.discardDraws += part.discardDraws;
                }
            }
        }
        if (!recorded) {
            vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
            recordRange(cmd, c, list, first, end, false, st);
        }
        if (end == draws.size()) break;
        vkCmdEndRenderPass(cmd);
        vi::endPass(cmd, vi::Pass::Scene);
        const auto& d = draws[end];
        if (end == sceneCopy) {
            copyScene(cmd, remap ? g.frame : c->targetImage, *c, viewFor(list, *c, end));
            sceneCopy = end < list.secondStart ? list.sceneCopyAt(true) : draws.size();
        } else if (remap && fxSets && d.effect < list.effects().size()) {
            size_t base = 0;
            for (size_t e = 0; e < d.effect; ++e) base += list.effects()[e].targets.size();
            const auto view = viewFor(list, *c, end);
            auto effectLayout = ComputeFrameLayout(view.width, view.height);
            effectLayout.centreX += view.x;
            effectLayout.centreY += view.y;
            drawEffect(cmd, *c, effectLayout, list.effects()[d.effect], fr->fxVertices, fxUsed, base);
            ++st.effects;
        }
        rb.renderPass = loadPass;
        rb.clearValueCount = 0;
        rb.pClearValues = nullptr;
        first = d.kind == DrawKind::Effect ? end + 1 : end;
    }
    if (remap && g.remapBypass == 2 && g.depthSampled) {
        // the Z buffer into the frame (tools)
        FxSetup z;
        FxPass p;
        p.mode = FxMode::DepthColour;
        p.quads.push_back({-4096.0f, -4096.0f, 4096.0f, 4096.0f, 0, 0, 0, 0});
        z.passes.push_back(p);
        if (fxSets) {
            vkCmdEndRenderPass(cmd);
            vi::endPass(cmd, vi::Pass::Scene);
            drawEffect(cmd, *c, lay, z, fr->fxVertices, fxUsed);
            VkRenderPassBeginInfo rl = rb;
            rl.renderPass = loadPass;
            rl.clearValueCount = 0;
            rl.pClearValues = nullptr;
            vkCmdBeginRenderPass(cmd, &rl, VK_SUBPASS_CONTENTS_INLINE);
        }
    }
    vkCmdEndRenderPass(cmd);
    vi::endPass(cmd, vi::Pass::Scene);
    if (remap) {
        // Filter in source pixels, which can differ from the output under dynamic resolution.
        // Split views share a final overlay and have no single world rectangle.
        const auto bounds = [&](const FrameLayout& frame) {
            if (list.split || (video.ps2Picture && !fixed)) return Viewport{0, 0, frame.outW, frame.outH};
            return WorldViewport(frame);
        };
        const auto dest = ComputeFrameLayout(output->targetW, output->targetH);
        drawRemap(cmd, *output, dest, bounds(sourceLayout), bounds(dest));
    }
    st.pipelines = uint32_t(g.pipelines.size());
    st.textures = g.liveTextures;
    g.stats = st;
}
}  // namespace

void setPoseFraction(float fraction) { poseFraction = fraction; }

void configure(VideoOptions options) {
    video = options;
    renderPercent = video.fsr ? 67 : std::clamp(video.renderScale, 25, 100);
    if (video.dynamic) renderPercent = std::max(renderPercent, video.minimum);
    samples = 0;
    renderSeconds = 0;
}

bool dynamicResolution() { return video.dynamic; }

void recordRenderTime(float seconds) {
    renderSeconds += seconds;
    if (++samples < 30) return;
    const float load = renderSeconds * video.target / samples;
    const int step = load > 1 ? -5 : load < 0.85f ? 5 : 0;
    renderPercent = std::clamp(renderPercent + step, video.minimum, 100);
    renderSeconds = 0;
    samples = 0;
}

bool init() {
    const vi::Context* c = vi::context();
    if (!c) return false;
    for (uint32_t i = 0; i < vi::kMaxFramesInFlight; ++i) g.frames[i].index = i;
    fr = &g.frames[0];
    g.device = c->device;
    VkPhysicalDeviceFeatures features{};
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceFeatures(c->physical, &features);
    vkGetPhysicalDeviceProperties(c->physical, &properties);
    g.alphaFormat = features.independentBlend ? VK_FORMAT_R8_UNORM : VK_FORMAT_R8G8B8A8_UNORM;
    maxAnisotropy = features.samplerAnisotropy ? properties.limits.maxSamplerAnisotropy : 1;
    expandTextures = c->tiler;
    if (const char* value = std::getenv("FSW_VK_EXPAND")) expandTextures = std::strcmp(value, "0") != 0;
    log::print("vk_gs: textures %s", expandTextures ? "expanded to RGBA" : "compact where lossless");
    loadPipelineCache(properties);
    if (!createObjects()) {
        log::print("vk_gs: cannot create the renderer objects");
        releaseAll(true);
        return false;
    }
    // MSAA: the counts every frame attachment takes, the depth also sampled (FSBLUR's depth of field)
    {
        const VkPhysicalDeviceLimits& l = properties.limits;
        VkSampleCountFlags counts = l.framebufferColorSampleCounts & l.framebufferDepthSampleCounts;
        if (g.stencil) counts &= l.framebufferStencilSampleCounts;
        auto formatCounts = [&](VkFormat f, VkImageUsageFlags usage) {
            VkImageFormatProperties ip{};
            if (vkGetPhysicalDeviceImageFormatProperties(c->physical, f, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0,
                                                         &ip) != VK_SUCCESS)
                return VkSampleCountFlags(VK_SAMPLE_COUNT_1_BIT);
            return ip.sampleCounts;
        };
        counts &= formatCounts(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        counts &= formatCounts(g.alphaFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        if (g.depthSampled) {
            counts &= l.sampledImageDepthSampleCounts;
            counts &= formatCounts(g.depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        } else {
            counts = VK_SAMPLE_COUNT_1_BIT;  // the effects' descriptors would mix sampler types
        }
        sampleLimit = 1;
        while (sampleLimit < 8 && (counts & VkSampleCountFlags(sampleLimit * 2))) sampleLimit *= 2;
        log::print("vk_gs: MSAA up to %dx", sampleLimit);
    }
    // The pipelines earlier runs drew (single-sample; MSAA ones are made when that pass exists)
    {
        const auto start = std::chrono::steady_clock::now();
        unsigned made = 0;
        for (uint64_t key : savedKeys) {
            const PipelineKey k = PipelineKey::unpack(key);
            if (k.samples == 1 && k.pack() == key && pipelineFor(k, false)) ++made;
        }
        if (made)
            log::print("vk_gs: %u pipelines created ahead in %.1f ms", made,
                       std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        pipelinesUnsaved = 0;  // all of them already in the file
    }
    vi::Hooks h;
    h.clearsColour = [] { return g.frames[vi::context()->slot].pool && !GetDisplay().shown().draws().empty(); };
    h.prepare = prepare;
    h.draw = draw;
    h.release = releaseAll;
    vi::setHooks(h);
    g.registered = true;
    indexedMeshTransforms = true;
    return true;
}

void shutdown() {
    indexedMeshTransforms = false;
    if (!g.registered) return;
    vkDeviceWaitIdle(g.device);  // the last submitted frames still own their attachments and draw resources
    vi::setHooks(vi::Hooks{});
    releaseAll(true);
}

Stats lastFrameStats() { return g.stats; }
void setPipelineCache(const std::filesystem::path& file) { cacheFile = file; }

bool flushPipelineCache() {
    if (!pipelinesUnsaved || !g.device) return false;
    savePipelineCache();
    return true;
}
void setRemapBypass(int mode) { g.remapBypass = mode; }

}  // namespace fsw::vkgs

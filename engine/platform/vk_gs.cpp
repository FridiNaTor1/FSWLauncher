#include "platform/vk_gs.h"
#include "render/pose_blend.h"
#include "render/stereo.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <chrono>
#include <cstring>
#include <map>
#include <set>
#include <span>
#include <tuple>
#include <deque>
#include <vector>

#include "platform/dynamic_scale.h"
#include "platform/fs_util.h"
#include "platform/headset_costs.h"
#include "platform/log.h"
#include "platform/stand_still.h"
#include "platform/vk_internal.h"
#include "platform/vk_meshes.h"
#include "platform/vk_pipeline_list.h"
#include "platform/vk_pipelines.h"
#include "render/compact_texture.h"
#include "render/workers.h"
#include "render/lightmap_merge.h"
#include "render/mesh_batch.h"
#include "render/mesh_cull.h"
#include "render/behind_walls.h"
#include "render/quad_cutout.h"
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
DynamicScale dynamicScale;
int& renderPercent = dynamicScale.percent;
float maxAnisotropy = 1;
// Tile GPUs: the lossless compact textures (render/compact_texture.h: palette indices, 16-bit colour) go to the
// device as the RGBA they decode to, sampled by the texture unit (gs.frag's mode 0) instead of gs.frag's per-texel
// palette lookups and manual filtering. The CPU copies stay compact. FSW_VK_EXPAND=0 / 1 overrides.
bool expandTextures = false;
// A headset's tile GPU: the short pixel programs for the world's meshes (shaders/tile.frag), the lightmap shading's three
// passes in one opaque draw. (Phones could gain too: nobody has measured or looked at it there.) FSW_VK_TILE=0 / 1 overrides.
bool tilePrograms = false;
bool quadPrograms = false;  // particles with quad.frag
bool uniformRows = false;   // tile GPUs: mesh.vert with FSW_ROWS
int sampleLimit = 1;  // the most MSAA samples the frame's attachments (and FSBLUR's depth sampling) support
int samplesFor(int asked) {
    int samples = 1;
    while (samples * 2 <= std::min(asked, sampleLimit)) samples *= 2;
    return samples;
}

struct PushConstants {
    float map[4];
    float fogcol[4];
    float region[4];
    float lod[4];  // MipLod: K, 2^L, max level (a vec4: before texSize to keep the std430 offsets equal)
    float texSize[2];
    int32_t flags, tfx, atst, aref;
    int32_t mesh, sampling;  // mesh draws: index of the draw's MeshUniforms
    // Both eyes in one pass: gl_Position of the right eye from the left one's (render/eye_step.h, in clip units)
    float eyeScale[4];  // xy scale, zw times w
    float eyeShift[4];  // xy shift, zw the same in view space
};
static_assert(sizeof(PushConstants) == 128, "push constant layout");
constexpr uint32_t kFlatConstants = offsetof(PushConstants, eyeScale);  // what a single picture's shaders read
// tile.frag's view of the same block (the vertex program's parts at their places)
struct TileConstants {
    float map[4];
    float fog[4], factor[4], lod[4], light[2], samples, add, test[2];
    int32_t mesh;
    float cover;
    float eyeScale[4], eyeShift[4];
};
static_assert(sizeof(TileConstants) == sizeof(PushConstants) && offsetof(TileConstants, mesh) == offsetof(PushConstants, mesh) &&
              offsetof(TileConstants, eyeScale) == kFlatConstants);
// compose.frag
struct ComposeConstants {
    float glow[2], centre[2];
    float brightness, vignette;
};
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
    std::shared_ptr<const Cutout> cutout;  // what can be seen of it as a particle (null: all, or not looked at)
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

// The commands of draws with several objects (vkCmdDrawIndexedIndirect). When they run out, single draws take over and
// the slot's next frame has more.
struct Commands {
    using Command = VkDrawIndexedIndirectCommand;
    Buffer buffer;
    uint32_t used = 0;
    // `count` of them at `first`; null: no room
    Command* take(uint32_t count, uint32_t& first) {
        first = used;
        used += count;
        return VkDeviceSize(used) * sizeof(Command) <= buffer.size ? static_cast<Command*>(buffer.mapped) + first : nullptr;
    }
};

// What the CPU writes while recording one frame, once per frame slot (vi::kMaxFramesInFlight): reused only after the
// fence of the frame that last used the slot, so the frame still on the GPU keeps its own.
struct Frame {
    uint32_t index = 0;
    Lane lanes[maxThreads];
    VkDescriptorPool pool = VK_NULL_HANDLE;
    uint32_t poolSets = 0, allocated = 0;
    uint64_t generation = 0;  // State::generation when `pool` was last reset or made (GpuTexture::generation)
    VkDescriptorSet palette = VK_NULL_HANDLE, remapSet = VK_NULL_HANDLE, glowSet = VK_NULL_HANDLE, meshSet = VK_NULL_HANDLE;
    Buffer vertices, listIndices, volumeVertices, volumeIndices, clothVertices, staging, meshUniforms, bones, fxVertices;
    Commands commands[maxThreads];  // a lane's; the frame's own command buffer, recorded after them, goes on with the first
    VkDescriptorPool fxPool = VK_NULL_HANDLE;
    uint32_t fxPoolSets = 0;
    // textures destroyed or replaced while this slot was recorded: the other slot's frame may still draw with them; freed
    // when this slot comes round again (its fence has passed by then, and the other's before it)
    std::vector<GpuTexture> deadTextures;
    // Draws of particles whose vertices were cut (uploadCut), by their place in the list
    struct Cut { uint32_t draw, first, count; };
    std::vector<Cut> cuts;
};

// The shaders that exist twice: for one picture and for both eyes in one pass (FSW_MULTIVIEW)
struct Modules {
    VkShaderModule vert = VK_NULL_HANDLE, frag = VK_NULL_HANDLE, fragMs = VK_NULL_HANDLE,
                   fxFrag = VK_NULL_HANDLE, fxPcFrag = VK_NULL_HANDLE, fxBlurFrag = VK_NULL_HANDLE,
                   remapFrag = VK_NULL_HANDLE, quadVert = VK_NULL_HANDLE;
    // mesh.vert by PipelineKey::tile, and the same with FSW_ROWS
    VkShaderModule mesh[3]{}, rows[3]{};
    VkShaderModule propVert = VK_NULL_HANDLE;  // prop.vert
};
// How many of the frame's bones a draw with mesh.vert's FSW_ROWS sees beside its row (MeshUniforms). Together less than what an
// Adreno keeps in registers for a program (7 KB).
constexpr uint32_t kBoneWindow = 96;

// The render passes, which exist for one picture and for both eyes too
struct Passes {
    // The frame's: colour (the target or `frame`), the whole alpha (`alpha`), depth. `pass` starts a frame (depth and
    // alpha cleared), `passLoad` continues it after a full-screen effect, `passFx` runs effect passes on the frame
    // (depth read-only: tested by the sprites and sampled by FSBLUR). All three are compatible: the pipelines and
    // framebuffers are shared.
    VkRenderPass pass = VK_NULL_HANDLE, passLoad = VK_NULL_HANDLE, passFx = VK_NULL_HANDLE;
    VkRenderPass clearPass = VK_NULL_HANDLE, clearOnlyPass = VK_NULL_HANDLE;
    // MSAA (VideoOptions::msaa): the same five passes at `samples` samples. Colour and alpha are drawn into
    // `msColour` / `msAlpha` and resolved into the target or `frame` and `alpha` as each pass ends (attachments 3 and
    // 4), so everything that samples the frame between passes reads the resolved picture; depth (and the stencil
    // count) is the multisampled `depth` itself (FSBLUR samples its sample 0: fx.frag FSW_MS_DEPTH). `msCopyPass`
    // brings a picture already on the target into `msColour` at the frame's start.
    VkRenderPass msPass = VK_NULL_HANDLE, msPassLoad = VK_NULL_HANDLE, msPassFx = VK_NULL_HANDLE;
    VkRenderPass msClearPass = VK_NULL_HANDLE, msClearOnlyPass = VK_NULL_HANDLE, msCopyPass = VK_NULL_HANDLE;
    int samples = 0;
    // Tile GPUs in stereo: the world's samples stay in tile memory. Its pass resolves colour, alpha and depth, the
    // effects and what follows them (HUD) use the single-sampled depth. (State::single*: swapped in after the world)
    VkRenderPass worldPass = VK_NULL_HANDLE;
    // A headset's frame in one go (drawTileFrame): only the resolved colour leaves tile memory. `glowPass`: a target of
    // the glow's, every pixel written
    VkRenderPass tilePass = VK_NULL_HANDLE, glowPass = VK_NULL_HANDLE;
    VkRenderPass remapPass = VK_NULL_HANDLE, fxTargetPass = VK_NULL_HANDLE;
};

struct State {
    Frame frames[vi::kMaxFramesInFlight];
    bool registered = false;
    // The pictures a pass draws at once: 2 for a headset's eyes (multiview; menus and cutscenes there are one picture).
    // The attachments below have this many layers.
    int views = 1;
    Passes passes[2];  // [views - 1]
    VkDevice device = VK_NULL_HANDLE;
    PFN_vkCreateRenderPass2KHR createRenderPass2 = nullptr;
    VkFramebuffer worldFramebuffer = VK_NULL_HANDLE, singleFramebuffer = VK_NULL_HANDLE;
    VkImage singleDepth = VK_NULL_HANDLE;
    VkDeviceMemory singleDepthMemory = VK_NULL_HANDLE;
    VkImageView singleDepthView = VK_NULL_HANDLE, singleDepthSampleView = VK_NULL_HANDLE;
    bool inWorldPass = false;
    // drawTileFrame: the frame drawn in one go, its cover (tile.frag kCover; negative: not in such a frame), the sky
    // being drawn behind everything
    VkFramebuffer tileFramebuffer = VK_NULL_HANDLE;
    VkImageView coverView = VK_NULL_HANDLE;  // `frame`'s alpha as red
    FxTarget glow[2];
    float cover = -1;
    bool behind = false;
    VkPipelineLayout composeLayout = VK_NULL_HANDLE;
    VkShaderModule composeFrag = VK_NULL_HANDLE;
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
    VkFramebuffer frameFramebuffer = VK_NULL_HANDLE;
    // per target (a headset's runtime hands out several) and the width drawn of it
    std::map<std::pair<VkImageView, int>, VkFramebuffer> remapFramebuffers;
    // For eyes drawn smaller (vi::shrink), by their width: the tile framebuffer and the glow's on the same images
    struct SmallEyes { VkFramebuffer tile = VK_NULL_HANDLE, glow[2]{}; };
    std::map<int, SmallEyes> smallEyes;
    VkPipelineLayout remapLayout = VK_NULL_HANDLE;
    VkPipeline remapPipelines[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};  // [views - 1]
    VkShaderModule remapVert = VK_NULL_HANDLE;
    VkSampler remapSampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE, meshSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    bool stencilCleared = false;  // the pass started with the shadows' count at 15
    // The shown list's mesh parameters for the current eye (empty outside stereo)
    std::vector<MeshUniforms> pose;
    uint64_t poseOf = 0;  // DisplayList::contents() of the list it was made from
    std::vector<float> poseBones;
    std::vector<Vertex> vertices, cutVertices;  // uploadCut
    std::vector<uint8_t> unseen;  // per uniform row: all that would read it is hidden
    std::vector<uint8_t> unseenDraws;  // per draw of vertices: it is hidden
    // Cloth between two ticks: where in clothVertices each mesh's vertices for this picture are
    struct Cloth { MeshBufferId geometry; uint32_t bytes; };
    std::vector<Cloth> cloth;
    std::vector<MeshVertex> clothVertices;
    Modules modules[2];  // [views - 1]
    int aheadFor = -1;  // the options that pipelines were made ahead for (collectPipelines), -1: not yet
    std::map<uint32_t, VkSampler> samplers;
    // Native store IDs are compact and reused. Growing the tables at the
    // back must preserve pointers in the current upload batch.
    std::deque<GpuTexture> textures;
    DeviceMeshes meshes;
    uint32_t liveTextures = 0;
    uint64_t generation = 1;  // counts descriptor pool resets of every slot
    GpuTexture white, sceneColour;
    VkImageView whiteLayers = VK_NULL_HANDLE;  // `white` for the two-view shaders
    // full-screen effects
    VkDescriptorSetLayout fxSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout fxLayout = VK_NULL_HANDLE, fxBlurLayout = VK_NULL_HANDLE;
    VkShaderModule fxVert = VK_NULL_HANDLE, fxMsFrag = VK_NULL_HANDLE;
    VkShaderModule tileFrag = VK_NULL_HANDLE, tileFragMs = VK_NULL_HANDLE, lightmapFrag = VK_NULL_HANDLE,
                   quadFrag = VK_NULL_HANDLE, propFrag = VK_NULL_HANDLE;
    VkSampler fxLinear = VK_NULL_HANDLE, fxNearest = VK_NULL_HANDLE;
    std::vector<FxTarget> fxTargets;
    bool depthSampled = false;  // the depth format sampleable (FSBLUR's depth pass)
    int remapBypass = 0;
    Stats stats;
};
State g;
Frame* fr = &g.frames[0];  // the slot being recorded (prepare / draw)
render::BehindWalls walls;  // what the headset's picture being recorded leaves out
Passes& passes() { return g.passes[g.views - 1]; }

// A render pass whose draws reach every view at once (views 2: the attachments' layers, gl_ViewIndex in the shaders)
bool createPass(VkRenderPassCreateInfo& rp, int views, VkRenderPass* out) {
    const uint32_t both = 3;
    VkRenderPassMultiviewCreateInfo multiview{VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO};
    multiview.subpassCount = multiview.correlationMaskCount = 1;
    multiview.pViewMasks = multiview.pCorrelationMasks = &both;
    if (views > 1) rp.pNext = &multiview;
    return vkCreateRenderPass(g.device, &rp, nullptr, out) == VK_SUCCESS;
}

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
// Until the GPU has nothing left to do: a picture takes this long only when something it draws with has to be made anew.
void waitIdle(const char* why) {
    const standstill::Place place(why);
    vkDeviceWaitIdle(g.device);
}

bool ensureBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage) {
    if (b.size >= size) return true;
    const standstill::Place place("a larger buffer");
    freeBuffer(b);
    VkDeviceSize n = 1 << 16;
    while (n < size) n <<= 1;
    return makeBuffer(b, n, usage);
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
    b.subresourceRange = {aspect, 0, uint32_t(levels), 0, VK_REMAINING_ARRAY_LAYERS};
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
    bool world = false;  // drawn in worldPass (its samples stay in tile memory)
    bool eyes = false;   // both eyes in one pass
    // The short pixel programs: 1 tile.frag, 2 the merged lightmap passes (tilePrograms), 3 quad.frag (quadPrograms);
    // `sampling`: its kSampling
    int tile = 0, sampling = 0;
    // Drawn in tilePass: one colour attachment, its alpha the cover (tile.frag kCover); 2: blended, after the glow
    int cover = 0;
    bool volume = false;  // a shadow volume's two stencil passes in one draw: front faces by `stencil`, back faces the other way
    // mesh.vert FSW_ROWS (uniformRows): 1 a draw sees its object's row, 2 that and the object's bones
    int rows = 0;
    bool prop = false;  // TextureCombine::Prop: prop.vert and prop.frag
    uint64_t pack() const {
        return uint64_t(blend.enable) | uint64_t(blend.src) << 1 | uint64_t(blend.dst) << 4 | uint64_t(blend.op) << 7 |
               uint64_t(writeMask) << 9 | uint64_t(depth) << 13 | uint64_t(depthWrite) << 16 | uint64_t(topology) << 17 |
               uint64_t(mesh) << 18 | uint64_t(cull) << 19 | uint64_t(stencil) << 21 |
               uint64_t(samples > 1 ? std::countr_zero(unsigned(samples)) : 0) << 24 | uint64_t(rigid) << 27 |
               uint64_t(test) << 28 | uint64_t(general) << 29 | uint64_t(world) << 30 | uint64_t(eyes) << 31 |
               uint64_t(tile) << 32 | uint64_t(sampling) << 34 | uint64_t(cover) << 36 |
               uint64_t(volume) << 38 | uint64_t(rows) << 39 | uint64_t(prop) << 41;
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
        k.world = v >> 30 & 1;
        k.eyes = v >> 31 & 1;
        k.tile = int(v >> 32 & 3);
        k.sampling = int(v >> 34 & 3);
        k.cover = int(v >> 36 & 3);
        k.volume = v >> 38 & 1;
        k.rows = int(v >> 39 & 3);
        k.prop = v >> 41 & 1;
        return k;
    }
};

VkPipelineColorBlendAttachmentState alphaBlendState(const VkPipelineColorBlendAttachmentState& colour) {
    if (g.alphaFormat != VK_FORMAT_R8_UNORM) return colour;  // same state, sample A (ensureFramebuffer)
    VkPipelineColorBlendAttachmentState alpha{};
    if (colour.colorWriteMask & VK_COLOR_COMPONENT_A_BIT) alpha.colorWriteMask = VK_COLOR_COMPONENT_R_BIT;
    return alpha;
}

// Every pipeline that a picture needs has a key of 64 bits that says how to make it, its kind on top: what the list draws
// (PipelineKey), a full-screen effect (FxPipelineKey), a headset's picture put together (tone << 1 | glow).
enum class PipelineKind { Draw, Effect, Compose };
constexpr int kKindAt = 60;
VkPipeline makePipeline(uint64_t key);  // (from any thread)
void collectPipelines();

vi::Pipelines<uint64_t> pipelines("vk_gs", "FSWPIPE2");  // (another layout of a key needs another name)
bool wantedAhead = false;                                 // pipelinesReady has been asked

VkPipeline pipelineOf(uint64_t key, bool cachedOnly = false) {
    if (const VkPipeline* made = pipelines.Find(key)) return *made;
    if (cachedOnly) return VK_NULL_HANDLE;
    return pipelines.Of(key, key, [&] { return makePipeline(key); }, [&] {
        char text[24];
        std::snprintf(text, sizeof text, "0x%llx", (unsigned long long)key);
        return std::string(text);
    });
}

VkPipeline makeDrawPipeline(const PipelineKey& k) {
    VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    const Modules& code = g.modules[k.eyes];
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = k.tile == 3 ? code.quadVert : !k.mesh ? code.vert : (k.rows ? code.rows : code.mesh)[k.tile];
    stages[0].pName = "main";
    const uint32_t bones = k.rows == 2 ? kBoneWindow : 1;
    const VkSpecializationMapEntry bonesEntry{3, 0, 4};
    const VkSpecializationInfo bonesSpec{1, &bonesEntry, sizeof bones, &bones};
    if (k.rows) stages[0].pSpecializationInfo = &bonesSpec;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    // (only meshes' tests become coverage: writing a sample mask costs tile GPUs early depth)
    stages[1].module = k.samples > 1 && k.test && k.mesh ? code.fragMs : code.frag;
    stages[1].pName = "main";
    if (k.tile) stages[1].module = k.tile == 3 ? g.quadFrag : k.tile == 2 ? g.lightmapFrag
                                   : k.samples > 1 && k.test ? g.tileFragMs : g.tileFrag;
    if (k.prop) stages[0].module = code.propVert, stages[1].module = g.propFrag;
    // (blended draws need their own alpha: the blend state below keeps the cover)
    const uint32_t constants[3] = {k.test, k.tile ? uint32_t(k.sampling) : uint32_t(k.general), k.cover && !k.blend.enable};
    const VkSpecializationMapEntry entries[3] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
    const VkSpecializationInfo spec{3, entries, sizeof constants, constants};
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
        if (k.volume)
            ds.back.passOp = k.stencil == StencilMode::Increment ? VK_STENCIL_OP_DECREMENT_AND_WRAP : VK_STENCIL_OP_INCREMENT_AND_WRAP;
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
    if (k.cover) {
        // In front of the sky it no longer glows: a little less than 1, also where only one of four samples is covered
        // (three steps of 255). The world loses as little with each layer: compose.frag has room for twenty.
        att.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        att.dstAlphaBlendFactor = k.cover == 2 ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_CONSTANT_ALPHA;
    }
    // the whole alpha byte: written with A, never blended
    VkPipelineColorBlendAttachmentState atts[2] = {att, alphaBlendState(att)};
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = k.cover ? 1 : 2;
    cb.pAttachments = atts;
    const VkDynamicState dyn[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 3;
    dy.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.stageCount = k.writeMask || k.test ? 2 : 1;  // (depth and stencil alone need no pixel program)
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
    const Passes& passes = g.passes[k.eyes];
    gp.renderPass = k.cover ? passes.tilePass : k.world && passes.worldPass ? passes.worldPass
                    : k.samples > 1 ? passes.msPass : passes.pass;
    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(g.device, pipelines.cache(), 1, &gp, nullptr, &p) != VK_SUCCESS) {
        log::print("vk_gs: pipeline 0x%llx failed", (unsigned long long)k.pack());
        p = VK_NULL_HANDLE;
    }
    return p;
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

// The visible part of a small texture without mip levels (a particle's), as gs.frag reads its alpha
std::shared_ptr<const Cutout> cutoutOf(const TextureImage& img, const CompactTexture& data) {
    const size_t texels = size_t(img.width) * size_t(img.height);
    if (img.dynamic || img.levels.size() != 1 || texels > 1 << 16) return nullptr;
    std::vector<uint8_t> alpha(texels);
    if (data.stride == 4 && img.levels[0].size() >= texels) {
        for (size_t i = 0; i < texels; ++i) alpha[i] = uint8_t(img.levels[0][i] >> 24);
    } else if (data.stride == 1 && data.bytes.size() >= texels) {
        for (size_t i = 0; i < texels; ++i) alpha[i] = data.bytes[i] < data.palette.size() ? uint8_t(data.palette[data.bytes[i]] >> 24) : 0;
    } else if (data.stride == 2 && data.bytes.size() >= texels * 2) {
        for (size_t i = 0; i < texels; ++i) alpha[i] = data.bytes[2 * i + 1] & 0x80;
    } else return nullptr;
    return Cutout::make(img.width, img.height, alpha.data());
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

VkImageViewType viewType() { return g.views > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D; }
// an image with its memory and a view (single level), a layer for each view
bool makeImage(VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, int w, int h, VkImage* image,
               VkDeviceMemory* memory, VkImageView* view, int samples = 1) {
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = format;
    ii.extent = {uint32_t(w), uint32_t(h), 1};
    ii.mipLevels = 1;
    ii.arrayLayers = uint32_t(g.views);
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
    vci.viewType = viewType();
    vci.format = format;
    vci.subresourceRange = {aspect, 0, 1, 0, uint32_t(g.views)};
    return vkCreateImageView(g.device, &vci, nullptr, view) == VK_SUCCESS;
}

bool makeFxTarget(FxTarget& t, int w, int h, VkRenderPass pass) {
    if (!makeImage(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, w, h, &t.image, &t.memory, &t.view))
        return false;
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = pass;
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
    for (FxTarget& t : g.glow) freeFxTarget(t);
    if (g.coverView) vkDestroyImageView(g.device, g.coverView, nullptr);
    g.coverView = VK_NULL_HANDLE;
    for (const auto& [width, small] : g.smallEyes)
        for (VkFramebuffer f : {small.tile, small.glow[0], small.glow[1]})
            if (f) vkDestroyFramebuffer(g.device, f, nullptr);
    g.smallEyes.clear();
    for (VkFramebuffer* f : {&g.worldFramebuffer, &g.singleFramebuffer, &g.tileFramebuffer}) {
        if (*f) vkDestroyFramebuffer(g.device, *f, nullptr);
        *f = VK_NULL_HANDLE;
    }
    if (g.singleDepthSampleView) vkDestroyImageView(g.device, g.singleDepthSampleView, nullptr);
    if (g.singleDepthView) vkDestroyImageView(g.device, g.singleDepthView, nullptr);
    if (g.singleDepth) vkDestroyImage(g.device, g.singleDepth, nullptr);
    if (g.singleDepthMemory) vkFreeMemory(g.device, g.singleDepthMemory, nullptr);
    g.singleDepthSampleView = g.singleDepthView = VK_NULL_HANDLE;
    g.singleDepth = VK_NULL_HANDLE;
    g.singleDepthMemory = VK_NULL_HANDLE;
    if (g.msCopyFramebuffer) vkDestroyFramebuffer(g.device, g.msCopyFramebuffer, nullptr);
    g.msCopyFramebuffer = VK_NULL_HANDLE;
    if (g.framebuffer) vkDestroyFramebuffer(g.device, g.framebuffer, nullptr);
    if (g.frameFramebuffer) vkDestroyFramebuffer(g.device, g.frameFramebuffer, nullptr);
    for (const auto& [target, framebuffer] : g.remapFramebuffers) vkDestroyFramebuffer(g.device, framebuffer, nullptr);
    g.remapFramebuffers.clear();
    if (g.frameView) vkDestroyImageView(g.device, g.frameView, nullptr);
    if (g.frame) vkDestroyImage(g.device, g.frame, nullptr);
    if (g.frameMemory) vkFreeMemory(g.device, g.frameMemory, nullptr);
    g.frameFramebuffer = VK_NULL_HANDLE;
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

bool ensureFramebuffer(vi::Context c, int samples) {
    if (g.views > 1) c.targetW = c.imageW, c.targetH = c.imageH;  // (the images hold every size that the eyes are drawn at)
    // (both eyes: every frame goes through `frame`, the target is only the remap's)
    const VkImageView target = g.views > 1 ? VK_NULL_HANDLE : c.targetView;
    if (g.frameFramebuffer && g.framebufferView == target && g.fbW == c.targetW && g.fbH == c.targetH &&
        g.fbSamples == samples)
        return true;
    if (g.frameFramebuffer) waitIdle("attachments of another size");  // the frame still in flight draws with the old attachments
    destroyFramebuffer();
    g.fbSamples = samples;
    const bool ms = samples > 1;
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = g.depthFormat;
    ii.extent = {uint32_t(c.targetW), uint32_t(c.targetH), 1};
    ii.mipLevels = 1;
    ii.arrayLayers = uint32_t(g.views);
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
    vci.viewType = viewType();
    vci.format = g.depthFormat;
    vci.subresourceRange = {depthAspects(), 0, 1, 0, uint32_t(g.views)};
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
    fi.renderPass = ms ? passes().msPass : passes().pass;
    fi.attachmentCount = ms ? 5 : 3;
    fi.pAttachments = views;
    // Direct frames always use the output. A supersampled scene can exceed it.
    fi.width = uint32_t(std::min(c.targetW, vi::context()->targetW));
    fi.height = uint32_t(std::min(c.targetH, vi::context()->targetH));
    fi.layers = 1;
    if (target && vkCreateFramebuffer(g.device, &fi, nullptr, &g.framebuffer) != VK_SUCCESS) return false;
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
        fi.renderPass = passes().msCopyPass;
        fi.attachmentCount = 1;
        fi.pAttachments = &g.msColourView;
        if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.msCopyFramebuffer) != VK_SUCCESS) return false;
        if (stereo::enabled && (c.tiler || g.views > 1) && passes().worldPass) {
            if (!makeImage(g.depthFormat, ii.usage, depthAspects(), c.targetW, c.targetH, &g.singleDepth,
                           &g.singleDepthMemory, &g.singleDepthView))
                return false;
            vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = g.singleDepth;
            vci.viewType = viewType();
            vci.format = g.depthFormat;
            vci.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, uint32_t(g.views)};
            if (vkCreateImageView(g.device, &vci, nullptr, &g.singleDepthSampleView) != VK_SUCCESS) return false;
            const VkImageView world[6] = {g.msColourView, g.msAlphaView, g.depthView, g.frameView, g.alphaView, g.singleDepthView};
            fi.renderPass = passes().worldPass;
            fi.attachmentCount = 6;
            fi.pAttachments = world;
            if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.worldFramebuffer) != VK_SUCCESS) return false;
            fi.renderPass = passes().pass;
            fi.attachmentCount = 3;
            fi.pAttachments = world + 3;
            if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.singleFramebuffer) != VK_SUCCESS) return false;
        }
        if (passes().tilePass) {
            const VkImageView tile[3] = {g.msColourView, g.depthView, g.frameView};
            fi.renderPass = passes().tilePass;
            fi.attachmentCount = 3;
            fi.pAttachments = tile;
            if (vkCreateFramebuffer(g.device, &fi, nullptr, &g.tileFramebuffer) != VK_SUCCESS) return false;
            vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vci.image = g.frame;
            vci.viewType = viewType();
            vci.format = VK_FORMAT_R8G8B8A8_UNORM;
            vci.components.r = VK_COMPONENT_SWIZZLE_A;
            vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, uint32_t(g.views)};
            if (vkCreateImageView(g.device, &vci, nullptr, &g.coverView) != VK_SUCCESS) return false;
            for (FxTarget& t : g.glow)
                if (!makeFxTarget(t, (c.targetW + 1) / 2, (c.targetH + 1) / 2, passes().glowPass)) return false;
        }
    }
    g.framebufferView = target;
    g.fbW = c.targetW;
    g.fbH = c.targetH;
    return true;
}

bool makeRemapPass(int views) {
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
    return createPass(rp, views, &g.passes[views - 1].remapPass);
}

bool createRemap() {
    const VkPushConstantRange pcr{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(RemapConstants)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &g.setLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(g.device, &pl, nullptr, &g.remapLayout) != VK_SUCCESS) return false;
    const VkDescriptorSetLayout two[2] = {g.setLayout, g.setLayout};
    const VkPushConstantRange compose{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ComposeConstants)};
    pl.setLayoutCount = 2;
    pl.pSetLayouts = two;
    pl.pPushConstantRanges = &compose;
    if (vkCreatePipelineLayout(g.device, &pl, nullptr, &g.composeLayout) != VK_SUCCESS) return false;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    return vkCreateSampler(g.device, &si, nullptr, &g.remapSampler) == VK_SUCCESS;
}

// A pipeline of remapPass, one triangle over the target
VkPipeline makeOutputPipeline(int views, VkShaderModule frag, VkPipelineLayout layout, const VkSpecializationInfo* constants) {
    VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = g.remapVert;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = frag;
    stages[1].pName = "main";
    stages[1].pSpecializationInfo = constants;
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
    gp.layout = layout;
    gp.renderPass = g.passes[views - 1].remapPass;
    VkPipeline p = VK_NULL_HANDLE;
    return vkCreateGraphicsPipelines(g.device, pipelines.cache(), 1, &gp, nullptr, &p) == VK_SUCCESS ? p : VK_NULL_HANDLE;
}
bool makeRemapPipeline(int views) {
    g.remapPipelines[views - 1] = makeOutputPipeline(views, g.modules[views - 1].remapFrag, g.remapLayout, nullptr);
    return g.remapPipelines[views - 1] != VK_NULL_HANDLE;
}
VkPipeline makeComposePipeline(int tone, bool glow) {
    const int32_t constants[2] = {tone, glow};
    const VkSpecializationMapEntry entries[2] = {{0, 0, 4}, {1, 4, 4}};
    const VkSpecializationInfo info{2, entries, sizeof constants, constants};
    return makeOutputPipeline(2, g.composeFrag, g.composeLayout, &info);
}

// The frame's render passes (Passes::pass / passLoad / passFx)
enum class Pass { Begin, Resume, Effect, Clear, ClearDiscard };
bool makeFramePass(Pass kind, int views, VkRenderPass* out, int samples = 1) {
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
    return createPass(rp, views, out);
}

// Clear, draw, resolve everything a later pass can read (the depth and shadow count: sample 0), drop the samples
bool makeWorldPass(int views, int samples) {
    VkAttachmentDescription2 at[6];
    for (int i = 0; i < 6; ++i) {
        const bool resolved = i >= 3, depth = i == 2 || i == 5;
        at[i] = {VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2};
        at[i].format = depth ? g.depthFormat : i % 3 ? g.alphaFormat : VK_FORMAT_R8G8B8A8_UNORM;
        at[i].samples = VkSampleCountFlagBits(resolved ? 1 : samples);
        at[i].loadOp = at[i].stencilLoadOp = resolved ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR;
        at[i].storeOp = at[i].stencilStoreOp = resolved ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        at[i].finalLayout = depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    VkAttachmentReference2 ref[6];
    for (uint32_t i = 0; i < 6; ++i) {
        ref[i] = {VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2};
        ref[i].attachment = i;
        ref[i].layout = at[i].finalLayout;
    }
    VkSubpassDescriptionDepthStencilResolve resolve{VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE};
    resolve.depthResolveMode = resolve.stencilResolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
    resolve.pDepthStencilResolveAttachment = &ref[5];
    VkSubpassDescription2 sub{VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2, &resolve};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 2;
    sub.pColorAttachments = ref;
    sub.pResolveAttachments = ref + 3;
    sub.pDepthStencilAttachment = &ref[2];
    const uint32_t both = 3;
    if (views > 1) sub.viewMask = both;
    // (all resolves, the depth's too, are colour attachment writes)
    VkSubpassDependency2 dep[2]{{VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2}, {VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2}};
    constexpr VkPipelineStageFlags attachments = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dep[0].srcSubpass = dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[0].srcStageMask = dep[0].dstStageMask = dep[1].srcStageMask = attachments;
    dep[0].srcAccessMask = dep[1].srcAccessMask =
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep[0].dstAccessMask = dep[0].srcAccessMask | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    dep[1].dstStageMask = attachments | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    dep[1].dstAccessMask = dep[0].dstAccessMask | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
    VkRenderPassCreateInfo2 rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2};
    rp.attachmentCount = 6;
    rp.pAttachments = at;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    rp.dependencyCount = 2;
    rp.pDependencies = dep;
    if (views > 1) rp.correlatedViewMaskCount = 1, rp.pCorrelatedViewMasks = &both;
    return g.createRenderPass2(g.device, &rp, nullptr, &g.passes[views - 1].worldPass) == VK_SUCCESS;
}

// The whole frame of a headset in one pass: the samples and the depth never leave tile memory
bool makeTilePass(int views, int samples) {
    VkAttachmentDescription at[3]{};
    for (auto& a : at) {
        a.format = VK_FORMAT_R8G8B8A8_UNORM;
        a.samples = VkSampleCountFlagBits(samples);
        a.loadOp = a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        a.storeOp = a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        a.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    at[1].format = g.depthFormat;
    at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    at[2].samples = VK_SAMPLE_COUNT_1_BIT;
    at[2].loadOp = at[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at[2].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at[2].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    const VkAttachmentReference colour{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
        depth{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL}, resolved{2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments = &colour;
    sub.pResolveAttachments = &resolved;
    sub.pDepthStencilAttachment = &depth;
    VkSubpassDependency dep[2]{};
    dep[0].srcSubpass = dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[0].srcStageMask = dep[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dep[0].srcStageMask |= VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;  // (the frame before reads the resolved picture)
    dep[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep[0].dstAccessMask = dep[0].srcAccessMask | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dep[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = 3;
    rp.pAttachments = at;
    rp.subpassCount = 1;
    rp.pSubpasses = &sub;
    rp.dependencyCount = 2;
    rp.pDependencies = dep;
    return createPass(rp, views, &g.passes[views - 1].tilePass);
}

// The MSAA passes at `samples` (recreated when the count changes, after the frames in flight have finished)
void destroyMsPasses(Passes& p) {
    for (VkRenderPass* pass : {&p.worldPass, &p.tilePass, &p.msPass, &p.msPassLoad, &p.msPassFx, &p.msClearPass, &p.msClearOnlyPass,
                               &p.msCopyPass}) {
        if (*pass) vkDestroyRenderPass(g.device, *pass, nullptr);
        *pass = VK_NULL_HANDLE;
    }
    p.samples = 0;
}
bool ensureMsPasses(int views, int samples) {
    Passes& p = g.passes[views - 1];
    if (p.samples == samples) return true;
    pipelines.Stop();  // a thread may be making one for them
    g.aheadFor = -1;
    if (p.samples) waitIdle("passes with other samples");  // the frame still in flight may use them
    destroyMsPasses(p);
    if (!makeFramePass(Pass::Clear, views, &p.msClearPass, samples) ||
        !makeFramePass(Pass::ClearDiscard, views, &p.msClearOnlyPass, samples) ||
        !makeFramePass(Pass::Begin, views, &p.msPass, samples) || !makeFramePass(Pass::Resume, views, &p.msPassLoad, samples) ||
        !makeFramePass(Pass::Effect, views, &p.msPassFx, samples))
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
    if (!createPass(rp, views, &p.msCopyPass)) return false;
    if (g.createRenderPass2 && g.stencil && !makeWorldPass(views, samples)) p.worldPass = VK_NULL_HANDLE;
    if (views > 1 && tilePrograms && g.stencil && !(p.glowPass && makeTilePass(views, samples))) p.tilePass = VK_NULL_HANDLE;
    p.samples = samples;
    return true;
}

// the effects' render targets: one RGBA attachment (alpha = the whole byte / 255), kept between passes
bool makeFxTargetPass(int views) {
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
    if (!createPass(rp, views, &g.passes[views - 1].fxTargetPass)) return false;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkSubpassDependency dep[2]{};
    dep[0].srcSubpass = dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[0].srcStageMask = dep[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dep[0].srcAccessMask = dep[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    dep[0].dstStageMask = dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep[0].dstAccessMask = dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    rp.dependencyCount = 2;
    rp.pDependencies = dep;
    return views < 2 || createPass(rp, views, &g.passes[views - 1].glowPass);
}

bool createFx() {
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
    g.createRenderPass2 = vi::context()->depthResolve
        ? PFN_vkCreateRenderPass2KHR(vkGetDeviceProcAddr(g.device, "vkCreateRenderPass2KHR")) : nullptr;
    if (!g.depthSampled) log::print("vk_gs: the depth buffer cannot be sampled: FSBLUR's depth of field is left out");
    return true;
}

bool makeModule(std::span<const uint32_t> code, VkShaderModule* out) {
    if (*out) return true;
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = code.size_bytes();
    mi.pCode = code.data();
    return vkCreateShaderModule(g.device, &mi, nullptr, out) == VK_SUCCESS;
}
bool makeModules(int views) {
#define CODE(name) static const uint32_t name[] =
    CODE(vert) {
#include "gs.vert.inc"
    };
    CODE(frag) {
#include "gs.frag.inc"
    };
    CODE(meshVert) {
#include "mesh.vert.inc"
    };
    CODE(fragMs) {
#include "gs_ms.frag.inc"
    };
    CODE(remapVert) {
#include "remap.vert.inc"
    };
    CODE(remapFrag) {
#include "remap.frag.inc"
    };
    CODE(fxVert) {
#include "fx.vert.inc"
    };
    CODE(fxFrag) {
#include "fx.frag.inc"
    };
    CODE(fxPcFrag) {
#include "fx_pc.frag.inc"
    };
    CODE(fxMsFrag) {
#include "fx_ms.frag.inc"
    };
    CODE(fxBlurFrag) {
#include "fx_blur.frag.inc"
    };
    CODE(vertBoth) {
#include "gs_mv.vert.inc"
    };
    CODE(fragBoth) {
#include "gs_mv.frag.inc"
    };
    CODE(meshVertBoth) {
#include "mesh_mv.vert.inc"
    };
    CODE(fragMsBoth) {
#include "gs_ms_mv.frag.inc"
    };
    CODE(remapFragBoth) {
#include "remap_mv.frag.inc"
    };
    CODE(fxFragBoth) {
#include "fx_mv.frag.inc"
    };
    CODE(fxPcFragBoth) {
#include "fx_pc_mv.frag.inc"
    };
    CODE(fxBlurFragBoth) {
#include "fx_blur_mv.frag.inc"
    };
    CODE(tileVert) {
#include "mesh_tile.vert.inc"
    };
    CODE(tileVertBoth) {
#include "mesh_tile_mv.vert.inc"
    };
    CODE(lightmapVert) {
#include "mesh_lightmap.vert.inc"
    };
    CODE(lightmapVertBoth) {
#include "mesh_lightmap_mv.vert.inc"
    };
    CODE(meshRows) {
#include "mesh_rows.vert.inc"
    };
    CODE(meshRowsBoth) {
#include "mesh_rows_mv.vert.inc"
    };
    CODE(tileRows) {
#include "mesh_tile_rows.vert.inc"
    };
    CODE(tileRowsBoth) {
#include "mesh_tile_rows_mv.vert.inc"
    };
    CODE(lightmapRows) {
#include "mesh_lightmap_rows.vert.inc"
    };
    CODE(lightmapRowsBoth) {
#include "mesh_lightmap_rows_mv.vert.inc"
    };
    CODE(tileFrag) {
#include "tile.frag.inc"
    };
    CODE(tileFragMs) {
#include "tile_ms.frag.inc"
    };
    CODE(lightmapFrag) {
#include "tile_lightmap.frag.inc"
    };
    CODE(composeFrag) {
#include "compose_mv.frag.inc"
    };
    CODE(propVert) {
#include "prop.vert.inc"
    };
    CODE(propVertBoth) {
#include "prop_mv.vert.inc"
    };
    CODE(propFrag) {
#include "prop.frag.inc"
    };
    CODE(quadVert) {
#include "quad.vert.inc"
    };
    CODE(quadVertBoth) {
#include "quad_mv.vert.inc"
    };
    CODE(quadFrag) {
#include "quad.frag.inc"
    };
#undef CODE
    Modules& m = g.modules[views - 1];
    const auto make = [&](std::span<const uint32_t> one, std::span<const uint32_t> both, VkShaderModule* out) {
        return makeModule(views > 1 ? both : one, out);
    };
    return makeModule(remapVert, &g.remapVert) && makeModule(fxVert, &g.fxVert) && makeModule(fxMsFrag, &g.fxMsFrag) &&
           make(vert, vertBoth, &m.vert) && make(frag, fragBoth, &m.frag) && make(meshVert, meshVertBoth, &m.mesh[0]) &&
           make(fragMs, fragMsBoth, &m.fragMs) && make(remapFrag, remapFragBoth, &m.remapFrag) &&
           make(fxFrag, fxFragBoth, &m.fxFrag) && make(fxPcFrag, fxPcFragBoth, &m.fxPcFrag) &&
           make(fxBlurFrag, fxBlurFragBoth, &m.fxBlurFrag) &&
           (!stereo::enabled || (make(propVert, propVertBoth, &m.propVert) && (g.propFrag || makeModule(propFrag, &g.propFrag)))) &&
           (!quadPrograms || (make(quadVert, quadVertBoth, &m.quadVert) && makeModule(quadFrag, &g.quadFrag))) &&
           (!uniformRows || (make(meshRows, meshRowsBoth, &m.rows[0]) && make(tileRows, tileRowsBoth, &m.rows[1]) &&
                             make(lightmapRows, lightmapRowsBoth, &m.rows[2]))) &&
           (!tilePrograms || (make(tileVert, tileVertBoth, &m.mesh[1]) && make(lightmapVert, lightmapVertBoth, &m.mesh[2]) &&
                              makeModule(tileFrag, &g.tileFrag) && makeModule(tileFragMs, &g.tileFragMs) &&
                              makeModule(lightmapFrag, &g.lightmapFrag) &&
                              (views < 2 || makeModule(composeFrag, &g.composeFrag))));
}
bool makePasses(int views) {
    Passes& p = g.passes[views - 1];
    return makeFramePass(Pass::Clear, views, &p.clearPass) && makeFramePass(Pass::ClearDiscard, views, &p.clearOnlyPass) &&
           makeFramePass(Pass::Begin, views, &p.pass) && makeFramePass(Pass::Resume, views, &p.passLoad) &&
           makeFramePass(Pass::Effect, views, &p.passFx) && makeRemapPass(views) && makeRemapPipeline(views) &&
           makeFxTargetPass(views);
}

// All that both eyes in one pass need besides the attachments
bool makeBoth() {
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = g.white.image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    vci.format = VK_FORMAT_R8G8B8A8_UNORM;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return makeModules(2) && makePasses(2) && vkCreateImageView(g.device, &vci, nullptr, &g.whiteLayers) == VK_SUCCESS;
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
    const VkDescriptorSetLayoutBinding b[] = {
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 2;
    dl.pBindings = b;
    if (vkCreateDescriptorSetLayout(g.device, &dl, nullptr, &g.setLayout) != VK_SUCCESS) return false;
    // set 1: the frame's mesh draw parameters and bone matrices (mesh.vert)
    const VkDescriptorSetLayoutBinding mb[4] = {
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr}};
    dl.bindingCount = 4;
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
    return createRemap() && createFx() && makeModules(1) && makePasses(1) && makeTexture(g.white, 1, 1, 1);
}

void releaseAll(bool deviceGoing) {
    if (!g.device) return;
    destroyFramebuffer();
    if (!deviceGoing) return;
    pipelines.Close(g.device);
    for (Frame& frame : g.frames) {
        for (auto& lane : frame.lanes)
            if (lane.pool) vkDestroyCommandPool(g.device, lane.pool, nullptr);
        for (auto& t : frame.deadTextures) freeTexture(t);
        for (Buffer* b : {&frame.vertices, &frame.listIndices, &frame.volumeVertices, &frame.volumeIndices, &frame.clothVertices,
                          &frame.staging, &frame.meshUniforms, &frame.bones, &frame.fxVertices})
            freeBuffer(*b);
        for (Commands& commands : frame.commands) freeBuffer(commands.buffer);
        if (frame.pool) vkDestroyDescriptorPool(g.device, frame.pool, nullptr);
        if (frame.fxPool) vkDestroyDescriptorPool(g.device, frame.fxPool, nullptr);
    }
    for (auto& [k, smp] : g.samplers)
        if (smp) vkDestroySampler(g.device, smp, nullptr);
    g.samplers.clear();
    for (auto& t : g.textures) freeTexture(t);
    g.textures.clear();
    g.meshes.release();
    freeTexture(g.white);
    if (g.whiteLayers) vkDestroyImageView(g.device, g.whiteLayers, nullptr);
    for (VkPipeline p : g.remapPipelines)
        if (p) vkDestroyPipeline(g.device, p, nullptr);
    for (VkPipelineLayout l : {g.remapLayout, g.composeLayout, g.layout, g.fxLayout, g.fxBlurLayout})
        if (l) vkDestroyPipelineLayout(g.device, l, nullptr);
    for (VkDescriptorSetLayout l : {g.meshSetLayout, g.setLayout, g.fxSetLayout})
        if (l) vkDestroyDescriptorSetLayout(g.device, l, nullptr);
    for (VkSampler smp : {g.remapSampler, g.fxLinear, g.fxNearest})
        if (smp) vkDestroySampler(g.device, smp, nullptr);
    for (VkShaderModule m : {g.remapVert, g.fxVert, g.fxMsFrag, g.tileFrag, g.tileFragMs, g.lightmapFrag, g.composeFrag, g.quadFrag, g.propFrag})
        if (m) vkDestroyShaderModule(g.device, m, nullptr);
    for (const Modules& m : g.modules)
        for (VkShaderModule x : {m.vert, m.frag, m.mesh[0], m.fragMs, m.fxFrag, m.fxPcFrag, m.fxBlurFrag, m.remapFrag,
                                 m.mesh[1], m.mesh[2], m.quadVert, m.rows[0], m.rows[1], m.rows[2], m.propVert})
            if (x) vkDestroyShaderModule(g.device, x, nullptr);
    for (Passes& p : g.passes) {
        destroyMsPasses(p);
        for (VkRenderPass x : {p.pass, p.passLoad, p.passFx, p.clearPass, p.clearOnlyPass, p.remapPass, p.fxTargetPass,
                               p.glowPass})
            if (x) vkDestroyRenderPass(g.device, x, nullptr);
    }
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
    fr->palette = fr->remapSet = fr->glowSet = VK_NULL_HANDLE;
    if (fr->pool && fr->poolSets >= sets) {
        vkResetDescriptorPool(g.device, fr->pool, 0);
        return true;
    }
    if (fr->pool) vkDestroyDescriptorPool(g.device, fr->pool, nullptr);
    uint32_t n = 256;
    while (n < sets * 2) n <<= 1;
    const VkDescriptorPoolSize size[3] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, n},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, n + 3},
                                          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 2}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = n + 1;
    pi.poolSizeCount = 3;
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

// --- the hooks ---------------------------------------------------------------------------------------------------
// The pictures drawn at once from here on: attachments with that many layers
void setViews(int views) {
    if (g.views == views) return;
    waitIdle("one pass for both eyes, or one for each");  // the frame still in flight draws with the old ones
    destroyFramebuffer();
    g.views = views;
}

// Whether the shown frame can be drawn for both eyes in one pass: a finished picture of the world, whose samples are
// resolved in tile memory (the effects then read single-sampled images)
bool together() {
    const DisplayList& list = GetDisplay().shown();
    return g.whiteLayers && g.createRenderPass2 && g.stencil && list.output() == FrameOutput::Remap16 && !g.remapBypass &&
           !list.split && !list.draws().empty();
}

// The visible part of what a draw of particles shows (CutQuads); null: drawn as it is
const Cutout* cutoutFor(const Draw& d) {
    const DrawState& s = d.state;
    if (!d.quads || d.kind != DrawKind::Vertices || !s.texture || s.texture >= g.textures.size() || (vk::devSwitches & 0x400000))
        return nullptr;
    const bool tested = s.alphaTest == CompareOp::Greater || (s.alphaTest == CompareOp::GreaterOrEqual && s.alphaRef);
    if (!tested || s.texFunc != TexFunc::Modulate || !s.texAlpha || s.combine != TextureCombine::Standard ||
        PlanAlphaTest(s.alphaTest, s.alphaFail, s.depthWrite, (s.colourMask & 8) != 0).passes != 1)
        return nullptr;
    const GpuTexture& t = g.textures[s.texture];
    return t.ready ? t.cutout.get() : nullptr;
}

Viewport viewFor(const DisplayList& list, const vi::Context& c, size_t index);
bool inOneGo(const DisplayList& list, const FrameLayout& lay);

// Cloth as it hangs in this picture, for the draws of its mesh (DisplayList::poseCloth); on a tick the mesh's own vertices do
void uploadCloth(const DisplayList& list) {
    constexpr uint32_t kStride = offsetof(MeshVertex, bones);  // (DeviceMeshes' for what has no bones)
    g.cloth.clear();
    if (list.cloth().empty() || !(poseFraction < 1)) return;
    uint32_t vertices = 0, used = 0;
    for (const auto& c : list.cloth()) vertices += c.count;
    if (!ensureBuffer(fr->clothVertices, VkDeviceSize(vertices) * kStride, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return;
    for (const auto& c : list.cloth()) {
        if (!list.poseCloth(c, GetDisplay().previous(), poseFraction, g.clothVertices)) continue;
        g.cloth.push_back({c.geometry, used});
        for (const MeshVertex& v : g.clothVertices) std::memcpy(static_cast<uint8_t*>(fr->clothVertices.mapped) + used, &v, kStride), used += kStride;
    }
}

// The list's vertices as they are drawn (State::vertices), and after them the particles that were cut
void uploadCut(const DisplayList& list) {
    FrameLayout lay{};
    g.cutVertices.clear();
    const auto& draws = list.draws();
    for (size_t i = 0; i < draws.size(); ++i) {
        const Draw& d = draws[i];
        if (i == 0 || i == list.secondStart || i == list.overlayStart) {
            const Viewport view = viewFor(list, *vi::context(), i);
            lay = ComputeFrameLayout(view.width, view.height);
        }
        const Cutout* cutout = cutoutFor(d);
        if (!cutout || size_t(d.first) + d.count > g.vertices.size()) continue;
        const size_t first = g.cutVertices.size();
        if (CutQuads(g.vertices.data() + d.first, d.count, *cutout, d.state.alphaRef + (d.state.alphaTest == CompareOp::Greater),
                     lay.scaleX, lay.scaleY, g.cutVertices))
            fr->cuts.push_back({uint32_t(i), uint32_t(g.vertices.size() + first), uint32_t(g.cutVertices.size() - first)});
    }
    const size_t size = g.vertices.size() * sizeof(Vertex), more = g.cutVertices.size() * sizeof(Vertex);
    if (!ensureBuffer(fr->vertices, size + more, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return;
    std::memcpy(fr->vertices.mapped, g.vertices.data(), size);
    if (more) std::memcpy(static_cast<uint8_t*>(fr->vertices.mapped) + size, g.cutVertices.data(), more);
}

// The uniform rows that only hidden objects would read (State::unseen)
void markUnseen(const DisplayList& list) {
    g.unseen.assign(list.meshUniforms().size(), 0);
    g.unseenDraws.assign(list.draws().size(), 0);
    if (!walls.count()) return;
    for (size_t i = 0; i < list.draws().size(); ++i) g.unseenDraws[i] = walls.hides(list.draws()[i].boxed);
    const auto each = [&](bool hidden) {
        for (const Draw& d : list.draws()) {
            if (d.kind != DrawKind::Mesh) continue;
            for (uint32_t i = 0; i < std::max(1u, d.mesh.objects); ++i) {
                const uint32_t boxed = d.mesh.parts ? list.meshParts()[d.mesh.parts - 1 + i].boxed : d.mesh.boxed;
                if (d.mesh.uniform + i < g.unseen.size() && walls.hides(boxed) == hidden) g.unseen[d.mesh.uniform + i] = hidden;
            }
        }
    };
    each(true), each(false);
}

void prepare(VkCommandBuffer cmd) {
    fr = &g.frames[vi::context()->slot];
    collectPipelines();
    setViews(vi::context()->views);
    // This slot's previous frame has finished (and with it every earlier one): what it retired can go.
    for (GpuTexture& t : fr->deadTextures) freeTexture(t);
    fr->deadTextures.clear();
    TextureStore& store = Textures();
    store.prepareUploads(video.anisotropy <= 1);
    // Release idle bulk transfer buffers while retaining scratch for recurring small updates.
    for (TextureId id : store.takeDestroyed()) {
        if (id < g.textures.size() && g.textures[id].image) {
            retire(g.textures[id]);
            --g.liveTextures;
        }
    }
    const DisplayList& list = GetDisplay().shown();
    if (const int percent = vi::context()->views > 1 ? vi::eyePercent() : 100;
        percent < 100 && inOneGo(list, ComputeFrameLayout(vi::context()->targetW, vi::context()->targetH)))
        vi::shrink(percent);
    walls.finerRows = vk::devSwitches & 0x40000000 ? 1 : vk::devSwitches & 0x80000000 ? -1 : 0;
    if (stereo::current && !(vk::devSwitches & 0x10000000)) walls.start(list, *stereo::current, stereo::second);
    g.meshes.upload(cmd, list, fr->index, stereo::enabled);
    for (Commands& commands : fr->commands)
        if (const uint32_t last = std::exchange(commands.used, 0); last && vi::context()->indirect)
            ensureBuffer(commands.buffer, VkDeviceSize(last) * sizeof(Commands::Command), VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT);
    // uploads: new textures and new versions of dynamic ones
    struct Pending {
        GpuTexture* tex;
        const TextureImage* img;
        bool fresh;
        TextureId id;
        CompactTexture compact;
        bool expanded;  // expandTextures: the compact levels are decoded into the staging buffer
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
        size_t expanded = 0;
        if (data.stride != 4 && (expandTextures || (levels > 1 && video.anisotropy > 1)))
            expanded = CompactTexels(data, img->width, img->height, levels);
        bool fresh = false;
        if (!t.image || t.width != img->width || t.height != img->height || t.levels != levels ||
            t.stride != (expanded ? 4u : data.stride)) {
            if (t.image) --g.liveTextures;
            retire(t);
            if (!makeTexture(t, img->width, img->height, levels, expanded ? CompactTexture{} : data)) {
                freeTexture(t);
                continue;
            }
            ++g.liveTextures;
            fresh = true;
        }
        if (expanded) bytes += VkDeviceSize(expanded) * 4;
        else bytes += data.bytes.size();
        if (data.stride == 4)
            for (const auto& l : img->levels) bytes += VkDeviceSize(l.size()) * 4;
        pending.push_back({&t, img, fresh, id, std::move(compact), expanded != 0});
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
            if (p.expanded)
                ExpandCompact(data, p.img->width, p.img->height, p.tex->levels, reinterpret_cast<uint32_t*>(dst + off));
            size_t src = 0;
            for (size_t l = 0; l < p.img->levels.size(); ++l) {
                const auto& px = p.img->levels[l];
                const size_t texels = size_t(std::max(1, p.img->width >> l)) * size_t(std::max(1, p.img->height >> l));
                size_t length = p.expanded ? texels * 4 : data.stride == 4 ? px.size() * 4 : data.lengths[l];
                if (data.stride == 4) std::memcpy(dst + off, px.data(), length);
                else if (!p.expanded) std::memcpy(dst + off, data.bytes.data() + src, length);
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
            p.tex->cutout = p.tex->minAlpha ? nullptr : cutoutOf(*p.img, data);
            p.tex->ready = true;
            store.uploaded(p.id);
        }
    }
    const VkDeviceSize vbytes = VkDeviceSize(list.vertices().size()) * sizeof(Vertex);
    Vertex* vertices = nullptr;
    // (particles are cut once they stand where they are drawn: a copy of our own, mapped memory is slow to read)
    fr->cuts.clear();
    const bool cut = std::ranges::any_of(list.draws(), cutoutFor);
    if (cut) {
        g.vertices.assign(list.vertices().begin(), list.vertices().end());
        vertices = g.vertices.data();
    } else if (vbytes && ensureBuffer(fr->vertices, vbytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        std::memcpy(fr->vertices.mapped, list.vertices().data(), size_t(vbytes));
        vertices = static_cast<Vertex*>(fr->vertices.mapped);
    }
    const VkDeviceSize ibytes = VkDeviceSize(list.indices().size()) * sizeof(uint16_t);
    if (ibytes && ensureBuffer(fr->listIndices, ibytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
        std::memcpy(fr->listIndices.mapped, list.indices().data(), size_t(ibytes));
    ensurePool(2 * uint32_t(list.draws().size()) + 3);
    // the frame's mesh draw parameters and bone matrices (set 1)
    fr->meshSet = VK_NULL_HANDLE;
    walls.finish();
    if (list.meshUniforms().empty()) {
        if (render::blend::late.place) render::blend::late.place(poseFraction);
        list.writePose(nullptr, nullptr, GetDisplay().previous(), poseFraction, vertices);
    } else if (fr->pool) {
        const VkDeviceSize ub = VkDeviceSize(list.meshUniforms().size()) * sizeof(MeshUniforms);
        const VkDeviceSize bb = std::max<VkDeviceSize>(64, VkDeviceSize(list.boneMatrices().size()) * 4);
        constexpr VkDeviceSize rowBytes = sizeof(MeshUniforms), boneBytes = kBoneWindow * 64;  // (a draw's bones never reach past the end)
        constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        if (ensureBuffer(fr->meshUniforms, ub, usage) && ensureBuffer(fr->bones, bb + boneBytes, usage)) {
            if (render::blend::late.place) render::blend::late.place(poseFraction);
            if (stereo::current) {
                // Eye culling reads the transforms back; mapped memory is slow to read on mobile devices.
                g.pose.resize(list.meshUniforms().size());
                g.poseBones.resize(size_t(bb) / sizeof(float));
                markUnseen(list);
                list.writePose(g.pose.data(), g.poseBones.data(), GetDisplay().previous(), poseFraction, vertices, g.poseOf,
                               g.unseen.data(), g.unseenDraws.data());
                g.poseOf = list.contents();
                auto* const rows = static_cast<MeshUniforms*>(fr->meshUniforms.mapped);
                for (size_t from = 0, to; from < g.pose.size(); from = to) {
                    for (to = from + 1; to < g.pose.size() && g.unseen[to] == g.unseen[from];) ++to;
                    if (!g.unseen[from]) std::memcpy(rows + from, g.pose.data() + from, (to - from) * sizeof *rows);
                }
                std::memcpy(fr->bones.mapped, g.poseBones.data(), size_t(bb));
            } else {
                g.pose.clear();
                g.poseOf = 0;
                list.writePose(static_cast<MeshUniforms*>(fr->meshUniforms.mapped), static_cast<float*>(fr->bones.mapped),
                               GetDisplay().previous(), poseFraction, vertices);
            }
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = fr->pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &g.meshSetLayout;
            if (fr->palette || vkAllocateDescriptorSets(g.device, &ai, &fr->palette) == VK_SUCCESS) {
                fr->meshSet = fr->palette;
                const VkDescriptorBufferInfo bi[4] = {{fr->meshUniforms.buffer, 0, VK_WHOLE_SIZE}, {fr->bones.buffer, 0, VK_WHOLE_SIZE},
                                                      {fr->meshUniforms.buffer, 0, rowBytes}, {fr->bones.buffer, 0, boneBytes}};
                VkWriteDescriptorSet w[4]{};
                for (uint32_t i = 0; i < 4; ++i) {
                    w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                    w[i].dstSet = fr->meshSet;
                    w[i].dstBinding = i;
                    w[i].descriptorCount = 1;
                    w[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
                    w[i].pBufferInfo = &bi[i];
                }
                vkUpdateDescriptorSets(g.device, 4, w, 0, nullptr);
            } else {
                fr->meshSet = VK_NULL_HANDLE;
            }
        }
    }
    if (cut) uploadCut(list);
    uploadCloth(list);
    if (const auto& room = list.volumeRoom(); room.indices && (list.meshUniforms().empty() || fr->meshSet) &&
        ensureBuffer(fr->volumeVertices, VkDeviceSize(room.vertices) * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) &&
        ensureBuffer(fr->volumeIndices, VkDeviceSize(room.indices) * sizeof(uint16_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
        list.poseVolumes(GetDisplay().previous(), static_cast<Vertex*>(fr->volumeVertices.mapped),
                         static_cast<uint16_t*>(fr->volumeIndices.mapped), stereo::current ? g.unseenDraws.data() : nullptr);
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
    bool eyes = false;   // both eyes in one pass
    bool glow = false;   // drawn in glowPass, one triangle over the target
    uint32_t pack() const {
        return uint32_t(blend.enable) | uint32_t(blend.src) << 1 | uint32_t(blend.dst) << 4 | uint32_t(blend.op) << 7 |
               writeMask << 9 | uint32_t(depth) << 13 | uint32_t(frame) << 16 | uint32_t(unseen) << 17 |
               uint32_t(pcFilter) << 18 | uint32_t(copyIn) << 19 |
               uint32_t(samples > 1 ? std::countr_zero(unsigned(samples)) : 0) << 20 | uint32_t(blur) << 24 |
               uint32_t(eyes) << 25 | uint32_t(glow) << 26;
    }
    static FxPipelineKey unpack(uint32_t v) {
        FxPipelineKey k;
        k.blend.enable = v & 1;
        k.blend.src = BlendFactor(v >> 1 & 7);
        k.blend.dst = BlendFactor(v >> 4 & 7);
        k.blend.op = BlendOp(v >> 7 & 3);
        k.writeMask = v >> 9 & 15;
        k.depth = CompareOp(v >> 13 & 7);
        k.frame = v >> 16 & 1;
        k.unseen = v >> 17 & 1;
        k.pcFilter = v >> 18 & 1;
        k.copyIn = v >> 19 & 1;
        k.samples = 1 << (v >> 20 & 15);
        k.blur = v >> 24 & 1;
        k.eyes = v >> 25 & 1;
        k.glow = v >> 26 & 1;
        return k;
    }
    VkRenderPass pass() const {
        const Passes& p = g.passes[eyes];
        return glow ? p.glowPass : copyIn ? p.msCopyPass : !frame ? p.fxTargetPass : samples > 1 ? p.msPassFx : p.passFx;
    }
};
VkPipeline fxPipelineFor(const FxPipelineKey& k) { return pipelineOf(uint64_t(PipelineKind::Effect) << kKindAt | k.pack()); }

VkPipeline makeFxPipeline(const FxPipelineKey& k) {
    VkPipelineShaderStageCreateInfo stages[2]{{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO},
                                              {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO}};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = k.glow ? g.remapVert : g.fxVert;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    // (both eyes: the effects always follow a resolved world, no multisampled depth)
    const Modules& code = g.modules[k.eyes];
    stages[1].module = k.blur       ? code.fxBlurFrag
                       : k.pcFilter ? code.fxPcFrag
                       : k.samples > 1 && !k.copyIn ? g.fxMsFrag : code.fxFrag;
    stages[1].pName = "main";
    const VkVertexInputBindingDescription binding{0, sizeof(FxVertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attrs[2] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(FxVertex, x))},
                                                        {1, 0, VK_FORMAT_R32G32_SFLOAT, uint32_t(offsetof(FxVertex, u))}};
    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vin.vertexBindingDescriptionCount = 1;
    vin.pVertexBindingDescriptions = &binding;
    vin.vertexAttributeDescriptionCount = 2;
    vin.pVertexAttributeDescriptions = attrs;
    if (k.glow) vin.vertexBindingDescriptionCount = vin.vertexAttributeDescriptionCount = 0;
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
    gp.renderPass = k.pass();
    VkPipeline p = VK_NULL_HANDLE;
    if (vkCreateGraphicsPipelines(g.device, pipelines.cache(), 1, &gp, nullptr, &p) != VK_SUCCESS) {
        log::print("vk_gs: fx pipeline 0x%x failed", k.pack());
        p = VK_NULL_HANDLE;
    }
    return p;
}

VkPipeline makePipeline(uint64_t key) {
    switch (PipelineKind(key >> kKindAt)) {
    case PipelineKind::Draw: return makeDrawPipeline(PipelineKey::unpack(key));
    case PipelineKind::Effect: return makeFxPipeline(FxPipelineKey::unpack(uint32_t(key)));
    case PipelineKind::Compose: return makeComposePipeline(int(key >> 1 & 3), key & 1);
    }
    return VK_NULL_HANDLE;
}

// A key with the samples and the colours that are drawn now: a `flat` picture has the options' samples for everything, an eye's
// those of its passes for what has several. 0 when its passes or programs don't exist here.
uint64_t keyHere(uint64_t key, bool flat) {
    const auto samplesNow = [flat](int k, const Passes& p) { return flat ? samplesFor(video.msaa) : k > 1 ? p.samples : k; };
    switch (PipelineKind(key >> kKindAt)) {
    case PipelineKind::Draw: {
        PipelineKey k = PipelineKey::unpack(key);
        const Passes& p = g.passes[k.eyes];
        const bool known = k.pack() == key;
        k.samples = samplesNow(k.samples, p);
        const bool many = k.samples > 1;
        return known && p.pass && (!many || k.samples == p.samples) && (!many || !k.world || p.worldPass) && (!k.cover || (many && p.tilePass)) &&
                       (!k.tile || (k.tile == 3 ? quadPrograms : tilePrograms)) && (!k.rows || uniformRows) &&
                       (!k.prop || g.propFrag)
                   ? k.pack() : 0;
    }
    case PipelineKind::Effect: {
        FxPipelineKey k = FxPipelineKey::unpack(uint32_t(key));
        const Passes& p = g.passes[k.eyes];
        k.samples = samplesNow(k.samples, p);
        const bool many = k.samples > 1, own = many && !k.copyIn && !k.blur && !k.pcFilter;
        return k.pass() && (many ? k.samples == p.samples : !k.copyIn) && (!own || g.fxMsFrag)
                   ? uint64_t(PipelineKind::Effect) << kKindAt | k.pack() : 0;
    }
    case PipelineKind::Compose:
        return g.passes[1].remapPass && g.composeFrag ? uint64_t(PipelineKind::Compose) << kKindAt | uint32_t(video.tone) << 1 | (key & 1) : 0;
    }
    return 0;
}

// The pipelines that whole runs of the game drew on such a device (vk_pipeline_list.h), then those that this one had to wait
// for; for the passes and options there are now.
void makeAhead() {
    pipelines.Stop();
    const bool tiler = vi::context()->tiler;
    const uint64_t here = stereo::enabled ? tiler ? kHeadset : kDesktopVr : tiler ? kPhone : kDesktop;
    std::vector<uint64_t> keys;
    std::set<uint64_t> seen;
    const auto put = [&](uint64_t key) {
        if (key && !pipelines.Find(key) && seen.insert(key).second) keys.push_back(key);
    };
    // A headset has flat pictures as well, its screen of the menus and films. Without anti-aliasing, as the list was recorded, they
    // have one sample like some of an eye's draws
    const auto maybeFlat = [](uint64_t key) {
        const auto one = [](const auto& k) { return !k.eyes && k.samples == 1; };
        return PipelineKind(key >> kKindAt) == PipelineKind::Draw ? one(PipelineKey::unpack(key)) : one(FxPipelineKey::unpack(uint32_t(key)));
    };
    // With it the world has a pass of its own on a headset's tile GPU, and such a list can't tell what is drawn there
    const bool worldApart = here == kHeadset && samplesFor(video.msaa) > 1 && g.passes[0].worldPass;
    const auto add = [&](uint64_t key) {
        if (stereo::enabled) put(keyHere(key, false));
        if (stereo::enabled && !maybeFlat(key)) return;
        put(keyHere(key, true));
        if (worldApart && PipelineKind(key >> kKindAt) == PipelineKind::Draw) {
            PipelineKey k = PipelineKey::unpack(key);
            k.world = true;
            put(keyHere(k.pack(), true));
        }
    };
    for (const uint64_t entry : kPipelineList)
        if (entry & here && (video.ps2Picture || !(entry & kPs2Picture))) add(entry & kKeyBits);
    for (const uint64_t key : pipelines.records()) add(key);
    // (a flat page before the game can wait, a headset's pictures and a running game cannot)
    pipelines.Ahead(std::move(keys), makePipeline, stereo::enabled || pipelines.ready());
}

// Once a picture: what the threads have made, and new work for them when an option asks for other pipelines
void collectPipelines() {
    const int flat = samplesFor(video.msaa), passes = g.passes[0].samples;
    const int options = flat | passes << 4 | (video.ps2Picture ? 256 : 0) | video.tone << 9;
    if (wantedAhead && options != g.aheadFor && (stereo::enabled || flat <= 1 || flat == passes)) {
        g.aheadFor = options;
        makeAhead();
    }
    pipelines.Collect();
}

bool ensureFxTarget(size_t slot, int w, int h) {
    if (g.fxTargets.size() <= slot) g.fxTargets.resize(slot + 1);
    FxTarget& t = g.fxTargets[slot];
    if (t.image && t.width == w && t.height == h) return true;
    if (t.image) waitIdle("an effect's target of another size");  // the frame still in flight may use it
    freeFxTarget(t);
    return makeFxTarget(t, w, h, passes().fxTargetPass);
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
        key.eyes = g.views > 1;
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
        const VkImageView white = g.views > 1 ? g.whiteLayers : g.white.view;
        VkDescriptorImageInfo ii[3] = {
            {smp, white, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {smp, white, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {g.fxNearest, g.depthSampled ? g.depthSampleView : white,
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
        rb.renderPass = !toFrame ? passes().fxTargetPass : g.fbSamples > 1 ? passes().msPassFx : passes().passFx;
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
    rb.renderPass = passes().msCopyPass;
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

// The remap pass on the target, one framebuffer for each image that a headset's runtime hands out
VkFramebuffer remapFramebuffer(const vi::Context& c) {
    VkFramebuffer& out = g.remapFramebuffers[{c.targetView, c.targetW}];
    if (out) return out;
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fi.renderPass = passes().remapPass;
    fi.attachmentCount = 1;
    fi.pAttachments = &c.targetView;
    fi.width = uint32_t(c.targetW);
    fi.height = uint32_t(c.targetH);
    fi.layers = 1;
    if (vkCreateFramebuffer(g.device, &fi, nullptr, &out) != VK_SUCCESS) out = VK_NULL_HANDLE;
    return out;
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
    rb.renderPass = passes().remapPass;
    rb.framebuffer = remapFramebuffer(c);
    if (!rb.framebuffer) return;
    rb.renderArea.extent = {uint32_t(c.targetW), uint32_t(c.targetH)};
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport viewport{0, 0, float(c.targetW), float(c.targetH), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &rb.renderArea);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.remapPipelines[g.views - 1]);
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
    if (stereo::current) {
        rc.controls[1] &= ~(4 | 16); // Native sampling, no flat-screen scaler
        rc.controls[1] |= int(stereo::current->vignette * 255) << 8;
    }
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

// Whether draws i and i + 1 are one shadow volume's two stencil passes: the same triangles, first those that face the
// eye, then the others
bool VolumePair(const DisplayList& list, size_t i) {
    const auto& draws = list.draws();
    if (i + 1 >= draws.size() || i + 1 == list.secondStart || i + 1 == list.overlayStart) return false;
    const Draw &a = draws[i], &b = draws[i + 1];
    if (a.state.stencil != StencilMode::Increment || b.state.stencil != StencilMode::Decrement || a.kind != b.kind ||
        a.state.cull != CullMode::Back || b.state.cull != CullMode::Front || a.topology != b.topology) return false;
    if (a.kind == DrawKind::Mesh)
        return a.mesh.geometry == b.mesh.geometry && a.mesh.firstIndex == b.mesh.firstIndex &&
               a.mesh.indexCount == b.mesh.indexCount && a.mesh.objects == b.mesh.objects && a.mesh.parts == b.mesh.parts;
    return (a.kind == DrawKind::Vertices || a.kind == DrawKind::Volume) && a.first == b.first && a.count == b.count &&
           a.firstIndex == b.firstIndex && a.indexCount == b.indexCount;
}
// Development (FSW_DEV_AB): a renderer variant that leaves out the draws of one kind, for what they cost on a device
bool leftOut(const DisplayList& list, const Draw& d) {
    const DrawState& s = d.state;
    const bool mesh = d.kind == DrawKind::Mesh && d.mesh.uniform < list.meshUniforms().size();
    const uint32_t kind = s.stencil == StencilMode::TestShadow                                ? 0x8040  // shadows: the darkening
                          : s.stencil != StencilMode::Off && mesh                             ? 0x84040   // their volumes: rigid ones,
                          : s.stencil != StencilMode::Off                                     ? 0x104040  // skinned ones
                          : mesh && list.meshUniforms()[d.mesh.uniform].mode[0] == kMeshLightmap ? 0x80  // lightmapped
                          : mesh && !g.meshes.rigid(d.mesh.geometry)                          ? 0x100   // skinned
                          : s.blend.enable && !LightmapReplaceBlend(s.blend)                  ? 0x200   // blended
                          : AlphaTestCanFail(s.alphaTest, s.alphaRef, 0)                      ? 0x400   // with holes
                                                                                              : 0x800;  // the rest
    return vk::devSwitches & kind;
}

// Secondary commands can only read the caches. A newly visible material
// sends the pass through the inline path, populating the cache for next time.
bool recordRange(VkCommandBuffer cmd, const vi::Context* c, const DisplayList& list, size_t first, size_t end,
                 bool cachedOnly, Stats& st, Commands& commands) {
    Viewport view{0, 0, c->targetW, c->targetH};
    VkViewport viewport{};
    FrameLayout lay{};
    const VkDeviceSize zero = 0;
    VkDescriptorSet bound[3]{};
    // Set 1: the frame's rows and bones; what FSW_ROWS sees of them begins at these places (bytes)
    uint32_t rowsAt[2] = {UINT32_MAX, UINT32_MAX};
    const auto bindRows = [&](uint32_t row, uint32_t bone) {
        const uint32_t at[2] = {row * uint32_t(sizeof(MeshUniforms)), bone * 64};
        if (at[0] == rowsAt[0] && at[1] == rowsAt[1]) return;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.layout, 1, 1, &fr->meshSet, 2, at);
        rowsAt[0] = at[0], rowsAt[1] = at[1];
    };
    VkPipeline boundPipeline = VK_NULL_HANDLE;
    VkRect2D lastScissor{};
    float lastBlend = 0;
    constexpr uint32_t kNone = UINT32_MAX, kOfList = kNone - 1, kOfVolumes = kNone - 2;  // (else one of DeviceMeshes')
    uint32_t lastVertices = kNone, lastIndices = kNone;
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
    // What a mesh draw consists of: its objects, and what of them can be seen
    struct Object { DeviceMeshes::Spot at; uint32_t first, count, row, boxed; const State::Cloth* cloth; };
    struct Visible { const Object* object; uint32_t first, count; };
    thread_local MeshSpans spans;
    thread_local std::vector<Object> objects;
    thread_local std::vector<Visible> visible;
    const bool eyes = g.views > 1, indirect = c->indirect && c->joined != bool(vk::devSwitches & 0x200000);
    const stereo::EyeStep oneEye;
    const auto clothOf = [](MeshBufferId geometry, const DeviceMeshes::Spot& at) -> const State::Cloth* {
        const auto c = std::ranges::find(g.cloth, geometry, &State::Cloth::geometry);
        return c == g.cloth.end() || !at.rigid ? nullptr : &*c;
    };
    for (size_t index = first; index < end; ++index) {
        const Draw& d = list.draws()[index];
        if (index == first || index == list.secondStart || index == list.overlayStart) {
            view = viewFor(list, *c, index);
            lay = ComputeFrameLayout(view.width, view.height);
            const int inset = video.ps2Picture ? 0 : SideBarWidth(lay);
            viewport = {float(view.x + inset), float(view.y), float(view.width - 2 * inset), float(view.height), 0,
                        g.behind ? 0.f : 1.f};
            vkCmdSetViewport(cmd, 0, 1, &viewport);
        }
        if (d.kind == DrawKind::Effect || (vk::devSwitches && leftOut(list, d))) continue;
        const DrawState& s = d.state;
        // The lightmap shading's three passes where one gives the same picture
        const Draw* layers = nullptr;
        if (tilePrograms && d.kind == DrawKind::Mesh && !(vk::devSwitches & 12)) {
            size_t left = end - index;
            for (size_t edge : {list.secondStart, list.overlayStart})
                if (edge > index) left = std::min(left, edge - index);
            const auto& rows = list.meshUniforms();
            const auto usable = [](const DrawState& x) {
                return x.texture < g.textures.size() && g.textures[x.texture].ready && g.textures[x.texture].stride == 4;
            };
            if (d.mesh.uniform < rows.size() && rows[d.mesh.uniform].mode[0] == kMeshLightmap &&
                LightmapPassesWhy(&d, left, rows.data(), rows.size()) == 0 && usable(s) && usable((&d)[1].state) &&
                g.textures[(&d)[1].state.texture].levels == 1)  // (a single level: always the sampler's mag filter)
                layers = &d;
        }
        const bool mesh = d.kind == DrawKind::Mesh, volume = d.kind == DrawKind::Volume;
        if (mesh) {
            if (!fr->meshSet) continue;
            objects.clear();
            const MeshPart only{d.mesh.geometry, d.mesh.colours, d.mesh.firstIndex, d.mesh.indexCount, d.mesh.boxed};
            const std::span parts = d.mesh.parts ? std::span(list.meshParts()).subspan(d.mesh.parts - 1, d.mesh.objects)
                                                 : std::span(&only, 1);
            for (uint32_t i = 0; i < parts.size(); ++i) {
                if (walls.hides(parts[i].boxed)) continue;
                if (const auto at = g.meshes.find(parts[i].geometry, parts[i].colours))
                    objects.push_back({at, parts[i].firstIndex, parts[i].indexCount, i, parts[i].boxed, clothOf(parts[i].geometry, at)});
            }
            if (objects.empty()) continue;
        } else if (volume) {
            if (walls.hides(d.boxed) || !list.posed(d).indexCount) continue;
        } else if (!fr->vertices.buffer || d.count == 0 || walls.hides(d.boxed) ||
                   (d.indexCount && (!fr->listIndices.buffer || d.firstIndex + d.indexCount > list.indices().size()))) {
            continue;
        }
        const Frame::Cut* cut = nullptr;
        if (d.quads && !fr->cuts.empty()) {
            const auto at = std::ranges::lower_bound(fr->cuts, uint32_t(index), {}, &Frame::Cut::draw);
            if (at != fr->cuts.end() && at->draw == index) cut = &*at;
            if (cut && !cut->count) continue;
        }
        PipelineKey key;
        key.blend = LightmapReplaceBlend(s.blend) ? BlendDesc{} : s.blend;  // (tile GPUs cull behind opaque draws only)
        key.blend.exact = s.blend.exact;
        key.depth = g.behind ? CompareOp::GreaterOrEqual : s.depthTest;  // (the sky: only where nothing was drawn)
        key.topology = d.topology;
        key.rigid = mesh && objects.front().at.rigid;
        key.mesh = mesh;
        key.cull = s.cull;
        key.stencil = s.stencil;
        key.samples = g.fbSamples;
        key.world = g.inWorldPass;
        key.cover = g.cover < 0 ? 0 : key.blend.enable && g.cover == 0 ? 2 : 1;
        key.eyes = g.views > 1;
        if (s.stencil != StencilMode::Off && !g.stencil) continue;
        const bool pair = !(vk::devSwitches & 0x2000) && index + 1 < end && VolumePair(list, index);
        if (pair) {
            key.cull = CullMode::None;
            key.volume = true;
        }
        if (g.stencilCleared && s.stencil == StencilMode::Set) {
            g.stencilCleared = false;
            continue;
        }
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
        if (layers) {
            if (!bindTexture(2, g.textures[layers[1].state.texture], layers[1].state.sampler)) return false;
        } else if (s.secondTexture) {
            if (s.secondTexture >= g.textures.size() || !g.textures[s.secondTexture].ready) continue;
            if (!bindTexture(2, g.textures[s.secondTexture], sd)) return false;
        } else if (!bound[2] && !bindTexture(2, *tex, sd)) return false;
        if (const uint32_t from = volume ? kOfVolumes : kOfList; !mesh) {
            if (std::exchange(lastVertices, from) != from)
                vkCmdBindVertexBuffers(cmd, 0, 1, volume ? &fr->volumeVertices.buffer : &fr->vertices.buffer, &zero);
            if ((volume || d.indexCount) && std::exchange(lastIndices, from) != from)
                vkCmdBindIndexBuffer(cmd, volume ? fr->volumeIndices.buffer : fr->listIndices.buffer, 0, VK_INDEX_TYPE_UINT16);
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
        pc.fogcol[3] = g.cover;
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
        const stereo::EyeStep& step = eyes ? list.eyeStep(d) : oneEye;
        if (eyes)
            for (int i = 0; i < 2; ++i) {
                pc.eyeScale[i] = step.scale[i];
                pc.eyeScale[2 + i] = step.lean[i] * pc.map[i] + pc.map[2 + i] * (1 - step.scale[i]);
                pc.eyeShift[i] = step.shift[i] * pc.map[i];
                pc.eyeShift[2 + i] = step.move[i];
            }
        key.prop = s.combine == TextureCombine::Prop;
        // gs.frag's variant: the whole pixel pipeline only for what needs it
        key.general = (flags & (F_REGION_U | F_REGION_V)) || pc.sampling || pc.tfx > 3;
        // The lowest alpha the draw's pixels can reach (gs.frag's texture function on the lowest vertex and texel
        // alpha), so that a test which passes it needs no discard: tile GPUs then drop hidden pixels before shading.
        unsigned lowAlpha = 0;
        if (plan.pass[0].test && AlphaTestCanFail(s.alphaTest, s.alphaRef, 0) &&
            !AlphaTestCanFail(s.alphaTest, s.alphaRef, 255)) {
            unsigned colour = 255;
            if (mesh) {
                for (const Object& o : objects) colour = std::min<unsigned>(colour, o.at.minAlpha);
                colour = vk::devSwitches & 2 ? 0 : LowestMeshAlpha({list.meshUniforms().data() + d.mesh.uniform, d.mesh.objects},
                                                                   int32_t(d.mesh.layer), colour);
            } else if (!volume) {
                const Vertex* v = list.vertices().data() + d.first;
                for (uint32_t i = 0; i < d.count && colour; ++i) colour = std::min<unsigned>(colour, v[i].a);
            }
            // (the lightmap combine keeps the first layer's alpha, MODULATE's)
            const bool plain = s.combine == TextureCombine::Standard || s.combine == TextureCombine::Lightmap;
            lowAlpha = LowestPixelAlpha((flags & F_TEXTURED) != 0, !plain, s.texFunc, s.texAlpha, colour, tex->minAlpha);
        }
        const bool canFail = AlphaTestCanFail(s.alphaTest, s.alphaRef, lowAlpha);
        const bool ordered = s.alphaTest == CompareOp::Less || s.alphaTest == CompareOp::LessOrEqual ||
                             s.alphaTest == CompareOp::GreaterOrEqual || s.alphaTest == CompareOp::Greater;
        // The short pixel programs (tile.frag) where the picture is a texture or none, the vertex colour, fog and a test
        TileConstants tile;
        if (tilePrograms && mesh && !(vk::devSwitches & 4) && !key.general && (pc.tfx == 0 || !(flags & F_TEXTURED)) &&
            (!canFail || (ordered && plan.passes == 1))) {
            const bool textured = (flags & F_TEXTURED) != 0;
            const DrawState& last = layers ? layers[2].state : s;  // (the lightmap shading's fog and written alpha)
            key.tile = layers ? 2 : 1;
            key.general = true;
            key.sampling = flags & F_GRADIENTS ? 2 : (flags & F_MIP_NEAREST) && (flags & F_MIPMAP) ? 1 : 0;
            std::copy_n(pc.map, 4, tile.map);
            for (int i = 0; i < 3; ++i) tile.fog[i] = float(last.fogColour[i]) / 256;
            tile.fog[3] = last.fog ? 255.f / 256 : 1;
            tile.factor[0] = textured ? 255.f / 128 : 1;
            tile.factor[1] = textured && last.texAlpha ? 255.f / 128 : 0;
            tile.factor[2] = textured && last.texAlpha ? 0.f : 1.f;
            tile.factor[3] = textured || last.fog ? -.499f / 255 : 0;
            tile.lod[0] = lod.k;
            tile.lod[1] = lod.fixed ? 0 : lod.lScale;
            tile.lod[2] = flags & F_MIPMAP ? std::max(pc.lod[2], 1.f / 4096) : 1.f / 4096;
            tile.lod[3] = last.fog ? 0.f : 1.f;
            tile.light[0] = layers && layers[1].state.texAlpha ? 255.f * 255 / (128 * 128) : 0;
            tile.light[1] = layers && layers[1].state.texAlpha ? 0.f : 255.f / 128;
            tile.add = layers ? LightmapAddScale(last.blend) : 1;
            tile.samples = float(g.fbSamples);
            // The whole number the test compares is the alpha's floor; a tenth for the short program's precision
            const bool above = s.alphaTest == CompareOp::GreaterOrEqual || s.alphaTest == CompareOp::Greater;
            const float edge = float(s.alphaRef) +
                               (s.alphaTest == CompareOp::Greater || s.alphaTest == CompareOp::LessOrEqual ? .9f : -.1f);
            tile.test[0] = above ? 1.f : -1.f;
            tile.test[1] = above ? -edge : edge;
            tile.mesh = pc.mesh;
            tile.cover = g.cover;
            std::copy_n(pc.eyeScale, 8, tile.eyeScale);
            if (layers) key.blend = {};
        } else layers = nullptr;
        if (quadPrograms && d.quads && !(vk::devSwitches & 0x800000) && !key.general && pc.tfx == 0 && (flags & F_TEXTURED) && s.texAlpha &&
            plan.passes == 1 && (!canFail || s.alphaTest == CompareOp::Greater || s.alphaTest == CompareOp::GreaterOrEqual)) {
            key.tile = 3;
            key.general = true;
            key.sampling = flags & F_GRADIENTS ? 2 : 0;
        }
        const float bc[4] = {key.blend.constant, key.blend.constant, key.blend.constant,
                             key.cover ? 252.f / 255 : key.blend.constant};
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
        if (vk::devSwitches & 0x1000) sc.extent = {};  // (the vertices' part of the cost)
        if (!boundPipeline || sc.offset.x != lastScissor.offset.x || sc.offset.y != lastScissor.offset.y ||
            sc.extent.width != lastScissor.extent.width || sc.extent.height != lastScissor.extent.height) {
            vkCmdSetScissor(cmd, 0, 1, &sc);
            lastScissor = sc;
        }
        visible.clear();
        if (mesh) for (const Object& o : objects) {
            const size_t row = d.mesh.uniform + o.row;
            if (row >= g.pose.size() || o.cloth || !VisibleSpans(*o.at.pieces, o.first, o.count, g.pose[row], pc.map, spans, step.stereo ? &step : nullptr))
                visible.push_back({&o, o.first, o.count});
            else for (const auto& [from, count] : spans) visible.push_back({&o, from, count});
        }
        if (mesh && visible.empty()) {
            if (layers) index += 2;
            index += pair;
            continue;
        }
        // Tile GPUs: each object's calls see its own row and bones only
        if (mesh && uniformRows && !key.prop && !(vk::devSwitches & 0x4000000)) {
            if (!(list.meshUniforms()[d.mesh.uniform].mode[2] & kMeshSkinned)) key.rows = 1;
            else if (std::ranges::all_of(visible, [&](const Visible& v) {
                         return list.paletteSize(d.mesh.uniform + v.object->row) - 1 < kBoneWindow;
                     })) key.rows = 2;
        }
        if (mesh && !key.rows) bindRows(0, 0);
        // Shadow volumes count the faces behind what is seen, which is right wherever the eye is. Where it is outside, those
        // in front of it give the same number (the other way round), and what walls and ground hide costs next to nothing.
        auto part = visible.cbegin(), partEnd = visible.cend();
        bool inFront = false;
        if ((s.stencil == StencilMode::Increment || s.stencil == StencilMode::Decrement) && !(vk::devSwitches & 0x8000000)) {
            if (mesh) partEnd = std::partition(visible.begin(), visible.end(), [&](const Visible& v) { return !list.outside(v.object->boxed); });
            inFront = mesh ? part == partEnd : list.outside(d.boxed);
            if (s.stencil == StencilMode::Increment) {
                st.volumes += mesh ? uint32_t(visible.size()) : 1;
                st.volumesBehind += mesh ? uint32_t(partEnd - part) : !inFront;
            }
            if (inFront) partEnd = visible.cend();
        }
        for (int p = 0; p < plan.passes; ++p) {
            const AlphaTestPass& ap = plan.pass[p];
            if (ap.invert && !canFail) continue;  // no pixel fails the test
            PipelineKey k = key;
            if (inFront) {
                k.stencil = s.stencil == StencilMode::Increment ? StencilMode::Decrement : StencilMode::Increment;
                k.depth = CompareOp::Greater;
            }
            k.writeMask = (ap.writeRGB && wr ? 1u : 0u) | (ap.writeRGB && wg ? 2u : 0u) | (ap.writeRGB && wb ? 4u : 0u) |
                          (ap.writeA && wa ? 8u : 0u);
            k.depthWrite = ap.writeZ;
            pc.flags = flags | (ap.test ? F_ATEST : 0) | (ap.invert ? F_INVERT : 0);
            // MSAA: a single-pass alpha test on a mesh texture's alpha (foliage, fences, wire) spreads its edge over
            // the pixel's samples (gs.frag alpha to coverage); the alpha-fail passes and the 2D / sprite draws (the
            // loading noise, HUD, particles) keep the plain test
            if (g.fbSamples > 1 && mesh && plan.passes == 1 && ap.test && canFail && ordered && (flags & F_TEXTURED))
                pc.flags |= F_COVERAGE | g.fbSamples << F_SAMPLES_SHIFT;
            k.test = (pc.flags & F_COVERAGE) || (ap.test && (ap.invert ? AlphaTestCanPass(s.alphaTest, s.alphaRef) : canFail));
            st.discardDraws += k.test;
            const VkPipeline pipe = pipelineOf(k.pack(), cachedOnly);
            if (!pipe && cachedOnly) return false;
            if (!pipe) continue;
            if (boundPipeline != pipe) {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
                boundPipeline = pipe;
            }
            vkCmdPushConstants(cmd, g.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                               eyes ? uint32_t(sizeof pc) : kFlatConstants,
                               key.tile && key.tile != 3 ? static_cast<const void*>(&tile) : &pc);
            for (auto from = part; from != partEnd;) {
                const auto& at = from->object->at;
                if (lastIndices != at.indices.chunk) g.meshes.bindIndices(cmd, lastIndices = at.indices.chunk);
                const auto* cloth = from->object->cloth;
                if (cloth) g.meshes.bindVertices(cmd, at, fr->clothVertices.buffer, cloth->bytes), lastVertices = kNone;
                else if (lastVertices != at.chunk) g.meshes.bindVertices(cmd, lastVertices = at.chunk);
                const uint32_t own = key.rows ? from->object->row : 0;
                const auto to = std::find_if(from, partEnd, [&](const Visible& v) {
                    return v.object->at.chunk != at.chunk || v.object->at.indices.chunk != at.indices.chunk ||
                           v.object->cloth != cloth || (key.rows && v.object->row != own);
                });
                if (key.rows) bindRows(d.mesh.uniform + own, key.rows == 2 ? uint32_t(list.meshUniforms()[d.mesh.uniform + own].mode[3]) : 0);
                const auto count = uint32_t(to - from);
                uint32_t place = 0;
                if (auto* out = count > 1 && indirect && !cloth ? commands.take(count, place) : nullptr) {
                    for (; from != to; ++from)
                        *out++ = {from->count, 1, from->object->at.indices.first + from->first, from->object->at.firstVertex, from->object->row - own};
                    vkCmdDrawIndexedIndirect(cmd, commands.buffer.buffer, VkDeviceSize(place) * sizeof *out, count, sizeof *out);
                } else for (; from != to; ++from) {
                    vkCmdDrawIndexed(cmd, from->count, 1, from->object->at.indices.first + from->first, cloth ? 0 : from->object->at.firstVertex, from->object->row - own);
                }
            }
            if (mesh) {
                // (a volume's draw has a single pass: the others of its volumes, those counted in front)
                if (partEnd != visible.cend()) part = partEnd, partEnd = visible.cend(), inFront = true, --p;
                continue;
            }
            if (volume) {
                const auto& now = list.posed(d);
                vkCmdDrawIndexed(cmd, now.indexCount, 1, now.firstIndex, int32_t(now.firstVertex), 0);
            } else if (d.indexCount) vkCmdDrawIndexed(cmd, d.indexCount, 1, d.firstIndex, int32_t(d.first), 0);
            else if (cut) vkCmdDraw(cmd, cut->count, 1, cut->first, 0);
            else vkCmdDraw(cmd, d.count, 1, d.first, 0);
        }
        if (layers) index += 2;
        index += pair;
        ++st.draws;
        st.objects += uint32_t(visible.size());
        for (const Visible& v : visible) st.vertices += v.count;
        if (!mesh) st.vertices += volume ? list.posed(d).indexCount : d.indexCount ? d.indexCount : d.count;
    }
    return true;
}

bool recordLane(Lane& lane, const vi::Context& c, const VkRenderPassBeginInfo& pass,
                const DisplayList& list, size_t first, size_t end, Commands& commands) {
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
    const bool ok = recordRange(lane.buffer, &c, list, first, end, true, lane.stats, commands);
    return vkEndCommandBuffer(lane.buffer) == VK_SUCCESS && ok;
}

// Copy the resolved attachment once per view, before its first refractive draw. Keep depth, stencil and
// multisample colour live across this break just as for the postprocessing passes. (Both eyes: side by side.)
void copyScene(VkCommandBuffer cmd, VkImage source, const vi::Context& c, Viewport view) {
    auto& t = g.sceneColour;
    if (!t.image && !makeTexture(t, c.targetW * g.views, c.targetH, 1)) {
        freeTexture(t);
        return;
    }
    imageBarrier(cmd, source, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    imageBarrier(cmd, t.image, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy copies[2]{};
    for (int i = 0; i < g.views; ++i) {
        VkImageCopy& copy = copies[i];
        copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, uint32_t(i), 1};
        copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.srcOffset = {view.x, view.y, 0};
        copy.dstOffset = {view.x + i * c.targetW, view.y, 0};
        copy.extent = {uint32_t(view.width), uint32_t(view.height), 1};
    }
    vkCmdCopyImage(cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   uint32_t(g.views), copies);
    imageBarrier(cmd, t.image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    imageBarrier(cmd, source, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
}

// Whether a headset's frame can be drawn in one go: nothing reads it while it is drawn but the glow of the sky, which
// compose.frag can add at the end.
bool inOneGo(const DisplayList& list, const FrameLayout& lay) {
    if (g.views < 2 || !g.tileFramebuffer || video.ps2Picture || !video.separable || !video.halfBloom ||
        (vk::devSwitches & 16))
        return false;
    const Viewport world = WorldViewport(lay);
    if (world.x || world.y || world.width != lay.outW || world.height != lay.outH) return false;
    if (std::min(list.sceneCopyAt(), list.sceneCopyAt(true)) < list.draws().size()) return false;
    const auto readsAlpha = [](BlendFactor f) { return f == BlendFactor::DstAlpha || f == BlendFactor::OneMinusDstAlpha; };
    int effects = 0;
    for (const Draw& d : list.draws()) {
        if (d.kind == DrawKind::Effect) {
            if (d.effect >= list.effects().size()) continue;
            const FxSetup& fx = list.effects()[d.effect];
            if (fx.effect != FsEffect::Bloom || !pcFilterChain(fx) || ++effects > 1) return false;
        } else if (d.state.blend.enable && (readsAlpha(d.state.blend.src) || readsAlpha(d.state.blend.dst))) {
            return false;
        }
    }
    return true;
}

// The list starts with the sky, drawn without depth, and goes on with the solid world. A tile GPU shades less when the
// sky comes after that, where nothing was drawn: `sky` its draws, `solid` the end of those that only cover it.
void skyLast(const DisplayList& list, size_t end, size_t* sky, size_t* solid) {
    const auto& draws = list.draws();
    const auto nearer = [](CompareOp c) { return c == CompareOp::GreaterOrEqual || c == CompareOp::Greater; };
    size_t i = 0;
    for (; i < end; ++i) {
        const DrawState& s = draws[i].state;
        if (draws[i].kind == DrawKind::Effect || s.depthWrite || s.stencil != StencilMode::Off ||
            !(nearer(s.depthTest) || s.depthTest == CompareOp::Always))
            break;
    }
    *sky = i;
    bool whole = false;  // the last solid draw had no holes
    for (; i < end; ++i) {
        const Draw& d = draws[i];
        const DrawState& s = d.state;
        if (d.kind != DrawKind::Mesh || !s.depthWrite || !nearer(s.depthTest) || s.stencil != StencilMode::Off ||
            s.colourMask != 0xf || s.alphaFail != AlphaFail::Keep)
            break;
        if (LightmapReplaceBlend(s.blend)) {
            whole = !AlphaTestCanFail(s.alphaTest, s.alphaRef, 0);
            continue;
        }
        // another layer on the same triangles
        const auto &a = draws[i - 1].mesh, &b = d.mesh;
        if (i == *sky || !whole || a.geometry != b.geometry || a.firstIndex != b.firstIndex ||
            a.indexCount != b.indexCount || a.objects != b.objects)
            break;
    }
    *solid = i;
    if (*solid == *sky) *sky = *solid = 0;
}

void setImages(VkDescriptorSet set, std::initializer_list<VkDescriptorImageInfo> images) {
    VkWriteDescriptorSet w[3];
    uint32_t n = 0;
    for (const VkDescriptorImageInfo& image : images) {
        w[n] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w[n].dstSet = set;
        w[n].dstBinding = n;
        w[n].descriptorCount = 1;
        w[n].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w[n].pImageInfo = &image;
        ++n;
    }
    vkUpdateDescriptorSets(g.device, n, w, 0, nullptr);
}
VkDescriptorSet newSet(VkDescriptorPool pool, VkDescriptorSetLayout layout) {
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &layout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    return vkAllocateDescriptorSets(g.device, &ai, &set) == VK_SUCCESS ? set : VK_NULL_HANDLE;
}
void beginWhole(VkCommandBuffer cmd, VkRenderPass pass, VkFramebuffer framebuffer, int w, int h) {
    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rb.renderPass = pass;
    rb.framebuffer = framebuffer;
    rb.renderArea.extent = {uint32_t(w), uint32_t(h)};
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport viewport{0, 0, float(w), float(h), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &rb.renderArea);
}

// The framebuffers for eyes that are drawn smaller
const State::SmallEyes* smallEyes(const vi::Context& c) {
    auto [at, fresh] = g.smallEyes.try_emplace(c.targetW);
    State::SmallEyes& small = at->second;
    if (fresh) {
        const VkImageView tile[3] = {g.msColourView, g.depthView, g.frameView};
        VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fi.renderPass = passes().tilePass;
        fi.attachmentCount = 3;
        fi.pAttachments = tile;
        fi.width = uint32_t(c.targetW);
        fi.height = uint32_t(c.targetH);
        fi.layers = 1;
        if (vkCreateFramebuffer(g.device, &fi, nullptr, &small.tile) != VK_SUCCESS) small.tile = VK_NULL_HANDLE;
        fi.renderPass = passes().glowPass;
        fi.attachmentCount = 1;
        fi.width = uint32_t(c.targetW + 1) / 2;
        fi.height = uint32_t(c.targetH + 1) / 2;
        for (int i = 0; i < 2; ++i) {
            fi.pAttachments = &g.glow[i].view;
            if (vkCreateFramebuffer(g.device, &fi, nullptr, &small.glow[i]) != VK_SUCCESS) small.glow[i] = VK_NULL_HANDLE;
        }
    }
    return small.tile && small.glow[0] && small.glow[1] ? &small : nullptr;
}

// The glow of the sky (pcFilterChain's bloom) at half size, blurred in both directions, into glow[0]
bool drawGlow(VkCommandBuffer cmd, const vi::Context& c, const State::SmallEyes* small, const FxSetup& fx) {
    const int width = (c.targetW + 1) / 2, height = (c.targetH + 1) / 2;
    if (!ensureFxPool(3)) return false;
    vkResetDescriptorPool(g.device, fr->fxPool, 0);
    const auto kernel = render::BlurKernel::make(int(fx.passes.size()) - 2, 1.04f).halfSize();
    for (int i = 0; i < 3; ++i) {
        FxTarget& to = g.glow[i & 1];
        FxPipelineKey key;
        key.glow = key.eyes = true;
        key.pcFilter = i == 0;
        key.blur = i > 0;
        const VkPipeline pipe = fxPipelineFor(key);
        const VkDescriptorSet set = newSet(fr->fxPool, g.fxSetLayout);
        if (!pipe || !set) return false;
        constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        if (i == 0) setImages(set, {{g.fxNearest, g.frameView, read}, {g.fxNearest, g.coverView, read}});
        else setImages(set, {{g.fxLinear, g.glow[1 - (i & 1)].view, read}});
        beginWhole(cmd, passes().glowPass, small ? small->glow[i & 1] : to.framebuffer, width, height);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
        const VkPipelineLayout layout = i ? g.fxBlurLayout : g.fxLayout;
        constexpr auto stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        if (i == 0) {
            FxConstants pc{};
            pc.mode[0] = int32_t(FxMode::BloomMask);
            pc.mode[1] = FX_HALF;
            vkCmdPushConstants(cmd, layout, stages, 0, sizeof pc, &pc);
        } else {
            BlurConstants pc{};
            pc.rect[0] = pc.rect[1] = .5f;
            pc.rect[2] = float(width) - .5f;
            pc.rect[3] = float(height) - .5f;
            pc.axis[i - 1] = .5f * float(c.targetW) / float(c.imageW);  // (kernel offsets are in pixels of the whole frame)
            pc.axis[2] = 1;
            pc.axis[3] = i == 2 ? 10.f : 0.f;
            pc.weights[0] = kernel.weight[0];
            pc.weights[1] = i == 2 ? kernel.gain : 1.f;
            for (unsigned t = 0; t < 4 && 1 + 2 * t < kernel.taps; ++t) {
                pc.pairWeights[t] = kernel.weight[1 + 2 * t];
                pc.pairOffsets[t] = kernel.offset[1 + 2 * t];
            }
            vkCmdPushConstants(cmd, layout, stages, 0, sizeof pc, &pc);
        }
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);
        vi::endPass(cmd, vi::Pass::Effect);
    }
    return true;
}

constexpr float kWorldCover = 127.f / 255;
// A headset's frame in one go: everything in one pass at full samples, resolved out of tile memory once. What the
// original draws after the glow (the hands, the texts) then keeps its smooth edges too, and the glow, brightness,
// vignette and tone go onto the picture together on its way into the headset's image (compose.frag).
void drawTileFrame(VkCommandBuffer cmd, const vi::Context& c, const DisplayList& list, Stats& st) {
    const auto& draws = list.draws();
    size_t fxAt = 0;
    while (fxAt < draws.size() && (draws[fxAt].kind != DrawKind::Effect || draws[fxAt].effect >= list.effects().size())) ++fxAt;
    size_t sky = 0, solid = 0;
    if (!(vk::devSwitches & 32)) skyLast(list, fxAt, &sky, &solid);
    VkClearValue clears[2]{};
    clears[0].color.float32[3] = kWorldCover;
    g.stencilCleared = !(vk::devSwitches & 0x2000);
    if (g.stencilCleared) clears[1].depthStencil.stencil = 15;
    const State::SmallEyes* small = c.targetW < c.imageW ? smallEyes(c) : nullptr;
    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rb.renderPass = passes().tilePass;
    rb.framebuffer = small ? small->tile : g.tileFramebuffer;
    rb.renderArea.extent = {uint32_t(c.targetW), uint32_t(c.targetH)};
    rb.clearValueCount = 2;
    rb.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    g.cover = kWorldCover;
    recordRange(cmd, &c, list, sky, solid, false, st, fr->commands[0]);
    g.behind = solid != 0;
    recordRange(cmd, &c, list, 0, sky, false, st, fr->commands[0]);
    g.behind = false;
    recordRange(cmd, &c, list, solid, fxAt, false, st, fr->commands[0]);
    g.cover = 0;
    recordRange(cmd, &c, list, std::min(fxAt + 1, draws.size()), draws.size(), false, st, fr->commands[0]);
    g.cover = -1;
    vkCmdEndRenderPass(cmd);
    vi::endPass(cmd, vi::Pass::Scene);
    const bool glow = fxAt < draws.size() && drawGlow(cmd, c, small, list.effects()[draws[fxAt].effect]);
    st.effects += glow;

    const VkPipeline pipe = pipelineOf(uint64_t(PipelineKind::Compose) << kKindAt | uint32_t(video.tone) << 1 | uint32_t(glow));
    const VkFramebuffer framebuffer = remapFramebuffer(c);
    if (!fr->remapSet) fr->remapSet = newSet(fr->pool, g.setLayout);
    if (!fr->glowSet) fr->glowSet = newSet(fr->pool, g.setLayout);
    if (!pipe || !framebuffer || !fr->remapSet || !fr->glowSet) return;
    constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    setImages(fr->remapSet, {{g.remapSampler, g.frameView, read}});
    setImages(fr->glowSet, {{g.fxLinear, glow ? g.glow[0].view : g.whiteLayers, read}});
    beginWhole(cmd, passes().remapPass, framebuffer, c.targetW, c.targetH);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    const VkDescriptorSet sets[2] = {fr->remapSet, fr->glowSet};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g.composeLayout, 0, 2, sets, 0, nullptr);
    ComposeConstants pc{};
    pc.glow[0] = .5f / float(g.glow[0].width);
    pc.glow[1] = .5f / float(g.glow[0].height);
    pc.centre[0] = 2.f / float(c.targetW);
    pc.centre[1] = 2.f / float(c.targetH);
    pc.brightness = float(video.brightness) * .01f;
    pc.vignette = stereo::current ? float(int(stereo::current->vignette * 255)) / 255 : 0;
    vkCmdPushConstants(cmd, g.composeLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRenderPass(cmd);
    vi::endPass(cmd, vi::Pass::Remap);
}

void draw(VkCommandBuffer cmd) {
    const vi::Context* c = vi::context();
    if (c) fr = &g.frames[c->slot];
    const DisplayList& list = GetDisplay().shown();
    Stats st;
    st.pipelines = uint32_t(pipelines.count());
    st.hidden = walls.count(), st.finer = walls.finer();
    st.hiddenMs = walls.took();
    const bool remap = list.output() == FrameOutput::Remap16;
    const auto* output = c;
    vi::Context scaled{};
    const bool fixed = !stereo::enabled && c && remap && !g.remapBypass && video.internalHeight && !video.fsr && !video.dynamic;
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
    } else if (!stereo::enabled && c && remap && !g.remapBypass && renderPercent < 100) {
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
    int samples = samplesFor(stereo::current ? std::max(4, video.msaa) : video.msaa);
    if (c && samples > 1 && !ensureMsPasses(g.views, samples)) {
        log::print("vk_gs: no %dx MSAA passes", samples);
        samples = 1;
    }
    if (!c || list.draws().empty() || !fr->pool || !ensureFramebuffer(*c, samples)) {
        g.stats = st;
        return;
    }
    if (stereo::current) {
        static int loggedSamples=0;
        if (samples!=loggedSamples) {
            log::print("OpenXR: eye target %dx%d, %dx MSAA, tone %d",c->targetW,c->targetH,samples,video.tone);
            loggedSamples=samples;
        }
    }
    const bool ms = samples > 1;
    const auto sourceLayout = ComputeFrameLayout(c->targetW, c->targetH);
    FrameLayout lay = sourceLayout;
    if (remap && !g.remapBypass && !c->picture && inOneGo(list, lay)) {
        drawTileFrame(cmd, *c, list, st);
        st.pipelines = uint32_t(pipelines.count());
        st.textures = g.liveTextures;
        g.stats = st;
        return;
    }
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
    // The world in tile memory: up to the first effect or copy of the scene. Nothing after that may count shadows (it
    // would find sample 0's count; both eyes in one pass have no other way).
    bool worldInTile = ms && remap && !picture && g.worldFramebuffer;
    if (worldInTile) {
        const auto& all = list.draws();
        const size_t copy = std::min(list.sceneCopyAt(), list.sceneCopyAt(true));
        const auto next = std::find_if(all.begin(), all.begin() + std::min(copy, all.size()), [&](const Draw& d) {
            return fxSets && d.kind == DrawKind::Effect && d.effect < list.effects().size();
        });
        worldInTile = next != all.end() && (g.views > 1 || std::none_of(next, all.end(), [](const Draw& d) {
                          return d.state.stencil != StencilMode::Off;
                      }));
    }
    const auto useSingle = [&] {
        std::swap(g.depth, g.singleDepth);
        std::swap(g.depthView, g.singleDepthView);
        std::swap(g.depthSampleView, g.singleDepthSampleView);
        std::swap(g.frameFramebuffer, g.singleFramebuffer);
    };
    const Passes& now = passes();
    const VkRenderPass beginPass = ms ? now.msPass : now.pass, loadPass = ms && !worldInTile ? now.msPassLoad : now.passLoad;
    const VkRenderPass clearPass = ms ? now.msClearPass : now.clearPass, clearOnlyPass = ms ? now.msClearOnlyPass : now.clearOnlyPass;
    VkClearValue clears[3]{};
    clears[0].color.float32[3] = 1;
    clears[2].depthStencil = {0.0f, 0};
    VkRenderPassBeginInfo rb{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    const auto& draws = list.draws();
    size_t sceneCopy = std::min(list.sceneCopyAt(), list.sceneCopyAt(true));
    rb.renderPass = picture ? beginPass : (fxSets || sceneCopy < draws.size() ? clearPass : clearOnlyPass);
    g.inWorldPass = worldInTile;
    if (worldInTile) rb.renderPass = now.worldPass;
    rb.framebuffer = worldInTile ? g.worldFramebuffer : remap ? g.frameFramebuffer : g.framebuffer;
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
                lane.ok = recordLane(lane, *c, rb, list, end * i / count, end * (i + 1) / count, fr->commands[i]);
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
                    st.objects += part.objects;
                    st.volumes += part.volumes, st.volumesBehind += part.volumesBehind;
                }
            }
        }
        if (!recorded) {
            vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
            recordRange(cmd, c, list, first, end, false, st, fr->commands[0]);
        }
        if (end == draws.size()) break;
        vkCmdEndRenderPass(cmd);
        vi::endPass(cmd, vi::Pass::Scene);
        if (worldInTile && first == 0) {
            useSingle();
            g.inWorldPass = false;
            g.fbSamples = 1;
            rb.framebuffer = g.frameFramebuffer;
        }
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
    if (worldInTile) {
        useSingle();
        g.fbSamples = samples;
    }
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
    st.pipelines = uint32_t(pipelines.count());
    st.textures = g.liveTextures;
    g.stats = st;
}
}  // namespace

void setPoseFraction(float fraction) { poseFraction = stereo::between = fraction; }

void configure(VideoOptions options) {
    video = options;
    renderPercent = video.fsr ? 67 : std::clamp(video.renderScale, 25, 100);
    if (video.dynamic) renderPercent = std::max(renderPercent, video.minimum);
    dynamicScale.Begin(renderPercent);
}

bool dynamicResolution() { return video.dynamic; }

void recordRenderTime(float seconds) { dynamicScale.Record(seconds, video.target, video.minimum); }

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
    tilePrograms = c->tiler && stereo::enabled;
    shortVolumes = true;
    volumesApart = c->tiler || stereo::enabled;
    posedVolumes = !(vk::devStart & 0x20000);
    if (const char* value = std::getenv("FSW_VK_TILE")) tilePrograms = std::strcmp(value, "0") != 0;
    quadPrograms = c->tiler;
    uniformRows = c->tiler && sizeof(MeshUniforms) % properties.limits.minUniformBufferOffsetAlignment == 0 &&
                  64 % properties.limits.minUniformBufferOffsetAlignment == 0;
    log::print("vk_gs: textures %s%s", expandTextures ? "expanded to RGBA" : "compact where lossless",
               tilePrograms ? ", short pixel programs" : "");
    pipelines.Open(*c);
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
    // A headset's frames have their samples from the start (draw()).
    if (stereo::enabled && sampleLimit > 1) {
        const int samples = std::min(4, sampleLimit);
        if (!ensureMsPasses(1, samples) || (c->multiview && !(makeBoth() && ensureMsPasses(2, samples))))
            log::print("vk_gs: no passes for a headset's eyes");
    }
    vi::Hooks h;
    h.clearsColour = [] { return g.frames[vi::context()->slot].pool && !GetDisplay().shown().draws().empty(); };
    h.prepare = prepare;
    h.draw = draw;
    h.release = releaseAll;
    h.together = together;
    vi::setHooks(h);
    g.registered = true;
    indexedMeshTransforms = true;
    weldMeshes = !(vk::devSwitches & 0x20000000);
    return true;
}

void shutdown() {
    indexedMeshTransforms = weldMeshes = false;
    if (!g.registered) return;
    vkDeviceWaitIdle(g.device);  // the last submitted frames still own their attachments and draw resources
    vi::setHooks(vi::Hooks{});
    releaseAll(true);
}

Stats lastFrameStats() { return g.stats; }
void setPipelineCache(const std::filesystem::path& file) { pipelines.SetFile(file); }

bool pipelinesReady(std::chrono::milliseconds most) {
    if (!g.registered) return true;
    if (!std::exchange(wantedAhead, true) && !stereo::enabled)
        if (const int samples = samplesFor(video.msaa); samples > 1) ensureMsPasses(1, samples);  // (else with the first picture)
    collectPipelines();
    if (!pipelines.Ready(most)) return false;
    collectPipelines();
    return true;
}
float pipelinesDone() { return pipelines.Done(); }
int latePipelines() { return pipelines.late(); }
bool flushPipelineCache() { return g.device && pipelines.Save(); }
void setRemapBypass(int mode) { g.remapBypass = mode; }

}  // namespace fsw::vkgs

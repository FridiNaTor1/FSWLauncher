#include "platform/gxm_gpu.h"

#include <psp2/gxm.h>
#include <psp2/kernel/processmgr.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <numeric>
#include <set>
#include <unordered_map>
#include <utility>

#include "platform/gxm_pool.h"
#include "platform/vita_formats.h"
#include "render/scene_order.h"
#include "render/workers.h"

// In the system's library, but not in the headers of the toolchain: whether a program reads the picture it draws into
extern "C" SceBool sceGxmProgramIsFragColorUsed(const SceGxmProgram* program);

namespace fsw::gxmgpu {
namespace {
using namespace gpu;
using gxm::Memory;
using gxm::Pool;
using gxm::Range;

constexpr unsigned kFrames = 3;           // recorded ones the graphics chip may still read
constexpr unsigned kSequence = 64000;     // the numbers 0.. for draws without indices
constexpr unsigned kQuads = kSequence / 4;
constexpr unsigned kStrip = 4096;         // corners of a strip of lines
constexpr unsigned kConstants = 2;        // of a pipeline's vertex streams: what the vertices don't have
constexpr unsigned kConstantStride = 8;

bool Check(int rc, const char* what) {
    if (rc < 0) std::fprintf(stderr, "GXM: %s failed (0x%08x)\n", what, unsigned(rc));
    return rc >= 0;
}
// Something this backend has no answer to: named once
void Missing(const char* what, uint32_t which = 0) {
    static std::set<std::pair<std::string, uint32_t>> said;
    if (said.size() < 200 && said.emplace(what, which).second) std::fprintf(stderr, "GXM: no %s (0x%x)\n", what, unsigned(which));
}

// ---- the file of the programs ----
struct Programs {
    struct Entry {
        uint64_t key;
        uint32_t offset, bytes;  // from the file's start
    };
    static_assert(sizeof(Entry) == 16);
    std::vector<uint32_t> file;
    const Entry* entries = nullptr;
    uint32_t count = 0;

    bool open(const std::filesystem::path& path) {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        const auto size = in ? size_t(in.tellg()) : 0;
        if (size < 16) return false;
        file.resize((size + 3) / 4);
        in.seekg(0).read(reinterpret_cast<char*>(file.data()), std::streamsize(size));
        return in && check(size);
    }
    bool open(std::span<const uint8_t> pack) {
        if (pack.size() < 16) return false;
        file.resize((pack.size() + 3) / 4);
        std::memcpy(file.data(), pack.data(), pack.size());
        return check(pack.size());
    }
    bool check(size_t size) {
        if (std::memcmp(file.data(), "FSWGXP1", 8)) return false;
        count = file[2];
        entries = reinterpret_cast<const Entry*>(&file[4]);
        if (16 + uint64_t(count) * sizeof(Entry) > size) return false;
        for (uint32_t i = 0; i < count; ++i) {
            const Entry& e = entries[i];
            if (uint64_t(e.offset) + e.bytes > size || e.offset % 4) return false;
        }
        return true;
    }
    const SceGxmProgram* find(uint64_t key, const char* name) const {
        const Entry* e = std::lower_bound(entries, entries + count, key, [](const Entry& a, uint64_t b) { return a.key < b; });
        if (e != entries + count && e->key == key) return reinterpret_cast<const SceGxmProgram*>(&file[e->offset / 4]);
        std::fprintf(stderr, "GXM: no program %016llx for %s\n", static_cast<unsigned long long>(key), name);
        return nullptr;
    }
};

// ---- what the device's handles are here ----
struct Image {
    TextureInfo info;
    Range range;                            // a texture's texels
    std::unique_ptr<Memory> surface;        // a target's
    SceGxmTexture texture{};
    SceGxmColorSurface colour{};
    SceGxmDepthStencilSurface depth{};
    std::vector<std::pair<uint32_t, SceGxmTexture>> ways;  // by the sampler's key
    bool valid = false;
};
struct Buffer { Range range; };

// The two compiled programs behind a program of the device
struct Module {
    const SceGxmProgram *vertex = nullptr, *fragment = nullptr;
    SceGxmShaderPatcherId vertexId{}, fragmentId{};
    const SceGxmProgramParameter* reference = nullptr;
    uint8_t samplers = 0;
    bool discards = false;
    bool blends = false;  // the pixel program reads the picture and leaves there what it wants itself
};
struct Vertex {
    SceGxmVertexProgram* program = nullptr;
    uint8_t streams = 0;
    std::array<uint8_t, 3> source{};  // the draw's 0 and 1, kConstants
};
struct Pipeline {
    const Module* module = nullptr;
    const Vertex* vertex = nullptr;
    SceGxmFragmentProgram* fragment = nullptr;
    bool pixels = true;  // else nothing but depth and stencil comes of it: no pixel program has to run
};

struct Slot {
    std::unique_ptr<Memory> streams;
    size_t size = 0;
    unsigned frame = 0;                 // the last that used it
    volatile unsigned* done = nullptr;  // the same number, once the graphics chip has drawn that
    bool busy() const { return *done != frame; }
};
struct QuadVertex { float place[4], value[4]; };

struct State {
    gxm::Display* display = nullptr;
    SceGxmContext* ctx = nullptr;
    bool twoSided = false;  // the context's mode, which outlasts a scene: the back faces have states of their own
    Options options;
    Programs programs;
    Memory patcherBuffer, vertexCode, fragmentCode, fixed, lasting;
    SceGxmShaderPatcher* patcher = nullptr;
    std::map<const SceGxmProgram*, SceGxmShaderPatcherId> registered;
    std::vector<std::unique_ptr<Module>> modules;                    // by program
    std::vector<ProgramKey> keys;
    std::map<Handle, std::array<std::vector<uint32_t>, 2>> given;    // programs that came compiled, not from the file
    std::vector<std::string> names;
    std::vector<VertexLayout> layouts;
    Tables tables;                                                   // of the kept draws; the constants are in `lasting`
    SceneOrder order;
    size_t lastingBytes = 0;
    std::map<std::pair<const SceGxmProgram*, uint32_t>, Vertex> vertices;  // by layout
    std::unordered_map<uint64_t, Pipeline> pipelines;
    Pipeline fill, copy;
    std::vector<std::unique_ptr<Module>> own;                        // theirs
    Vertex ownVertex;

    Pool pool;
    std::vector<Image> images;
    std::vector<Buffer> buffers;
    std::vector<std::pair<Range, unsigned>> retired;                 // with the last frame that could read it
    std::vector<std::pair<std::unique_ptr<Memory>, unsigned>> retiredSurfaces;
    std::map<std::pair<int, int>, SceGxmRenderTarget*> targets;      // by size
    std::vector<Handle> kept;                                        // depth buffers a frame begins with as they were

    // fixed
    uint16_t *sequence = nullptr, *quads = nullptr, *strip = nullptr;
    const uint8_t* constants = nullptr;  // for every vertex 0 0 0 0, 255 255 255 255
    SceGxmTexture white{};

    std::array<Slot, kFrames> slots;
    unsigned frame = 0;
    Frame* shown = nullptr;
    Handle lost = 0;                   // the picture whose last content is only in the display's buffer
    render::Worker worker;
    Stats stats;
    uint64_t videoBytes = 0;
};
State* g;
bool emulated;  // setEmulated

Image* ImageOf(Handle h) { return h && h < g->images.size() && g->images[h].valid ? &g->images[h] : nullptr; }

// ---- textures and buffers (the game's thread, while nothing is replayed) ----
void Retire(Range& range) {
    if (range.page) g->retired.emplace_back(range, g->frame), g->videoBytes -= range.size;
    range = {};
}
void Forget(Image& image) {
    Retire(image.range);
    if (image.surface) g->retiredSurfaces.emplace_back(std::move(image.surface), g->frame);
    image = {};
}
void Collect() {
    unsigned done = 0;  // frames end in their order
    for (const Slot& slot : g->slots) done = std::max(done, unsigned(*slot.done));
    std::erase_if(g->retired, [&](auto& r) {
        if (int(done - r.second) < 0) return false;
        g->pool.release(r.first);
        return true;
    });
    std::erase_if(g->retiredSurfaces, [&](auto& r) { return int(done - r.second) >= 0; });
}
bool Allocate(size_t bytes, Range& range) {
    if (!g->pool.allocate(unsigned(bytes), range)) {
        std::fprintf(stderr, "GXM: no video memory for %u bytes (%u KiB in use)\n", unsigned(bytes), unsigned(g->videoBytes >> 10));
        return false;
    }
    g->videoBytes += range.size;
    return true;
}

bool MakeTarget(Image& image) {
    const auto [w, h] = std::pair(unsigned(image.info.width), unsigned(image.info.height));
    if (!w || !h || w > 2048 || h > 2048) return false;
    const bool depth = image.info.format == Format::Depth;
    // Depth in whole tiles; colour in rows as a linear texture has them
    const unsigned stride = depth ? (w + 31) & ~31u : (w + 7) & ~7u, rows = depth ? (h + 31) & ~31u : h;
    image.surface = std::make_unique<Memory>();
    if (!image.surface->init(stride * rows * 4, Memory::Video)) return false;
    void* data = image.surface->ptr;
    std::memset(data, 0, stride * rows * 4);
    if (depth)
        return Check(sceGxmDepthStencilSurfaceInit(&image.depth, SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED,
                                                   stride, data, nullptr), "depth surface") &&
               Check(sceGxmTextureInitTiled(&image.texture, data, SCE_GXM_TEXTURE_FORMAT_X8U24_SD, w, h, 1), "depth texture");
    return Check(sceGxmColorSurfaceInit(&image.colour, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
                                        SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, w, h, stride, data), "colour surface") &&
           Check(sceGxmTextureInitLinear(&image.texture, data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, w, h, 1), "target's texture");
}

// The launcher's own form (prepared::Texture::Vita)
bool MakeNative(Image& image, const vita::Texture& head, const std::vector<uint8_t>& texels) {
    if (!head.bytes() || head.bytes() != texels.size() || !Allocate(texels.size(), image.range)) return false;
    std::memcpy(image.range.data(), texels.data(), texels.size());
    using T = vita::Texture;
    const auto format = head.format == T::Ubc1 ? SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR : head.format == T::Ubc3 ? SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR
                        : head.bits == 4 ? SCE_GXM_TEXTURE_FORMAT_P4_ABGR : head.bits == 8 ? SCE_GXM_TEXTURE_FORMAT_P8_ABGR
                        : head.bits == 16 ? SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR : SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    const uint8_t* data = image.range.data() + head.paletteBytes();
    const bool swizzled = head.format != T::Linear || head.swizzled;
    return Check(swizzled ? sceGxmTextureInitSwizzled(&image.texture, data, format, head.width, head.height, head.levels)
                          : sceGxmTextureInitLinear(&image.texture, data, format, head.width, head.height, head.levels), "prepared texture") &&
           (!head.paletteBytes() || Check(sceGxmTextureSetPalette(&image.texture, image.range.data()), "palette"));
}

bool MakeTexture(Image& image, const std::vector<uint8_t>& given) {
    TextureInfo info = image.info;
    if (info.shape != Shape::Flat) return Missing("texture of this shape", uint32_t(info.shape)), false;
    if (given.size() != TextureSize(info)) return false;
    const unsigned w = unsigned(info.width), h = unsigned(info.height);
    if (info.format == Format::Film) {
        // No mip chain at all, not one of a single level: only then the colours are looked for right behind the light
        if (!Allocate(given.size(), image.range)) return false;
        std::memcpy(image.range.data(), given.data(), given.size());
        return Check(sceGxmTextureInitLinear(&image.texture, image.range.data(), SCE_GXM_TEXTURE_FORMAT_YUV420P3_CSC0, w, h, 0), "film's texture");
    }
    const bool even = std::has_single_bit(w) && std::has_single_bit(h);
    std::vector<uint8_t> ready;
    const std::vector<uint8_t>* pixels = &given;
    const bool blocks = info.format == Format::BC1 || info.format == Format::BC2 || info.format == Format::BC3;
    if (blocks && !even) {
        ready = ExpandBlocks(info, given.data());
        pixels = &ready, info.format = Format::RGBA8;
    }
    if (blocks && even) {
        const unsigned bytes = info.format == Format::BC1 ? 8 : 16;
        ready.resize(given.size());
        size_t at = 0;
        for (int level = 0; level < info.levels; ++level) {
            vita::SwizzleBlocks(&given[at], &ready[at], std::max(w >> level, 1u), std::max(h >> level, 1u), bytes, true);
            at += LevelSize(info, level);
        }
        if (!Allocate(ready.size(), image.range)) return false;
        std::memcpy(image.range.data(), ready.data(), ready.size());
        const auto format = info.format == Format::BC1 ? SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR : info.format == Format::BC2 ? SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR
                                                       : SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
        return Check(sceGxmTextureInitSwizzled(&image.texture, image.range.data(), format, w, h, unsigned(info.levels)), "block texture");
    }
    const auto format = info.format == Format::BGRA8 ? SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ARGB : SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
    if (even) {
        std::vector<uint32_t> texels(pixels->size() / 4);
        const uint8_t* from = pixels->data();
        uint32_t* to = texels.data();
        for (int level = 0; level < info.levels; ++level) {
            const unsigned lw = std::max(w >> level, 1u), lh = std::max(h >> level, 1u);
            vita::walkSwizzled(lw, lh, [&](unsigned x, unsigned y, size_t place) { std::memcpy(to + place, from + (size_t(y) * lw + x) * 4, 4); });
            from += size_t(lw) * lh * 4, to += size_t(lw) * lh;
        }
        if (!Allocate(pixels->size(), image.range)) return false;
        std::memcpy(image.range.data(), texels.data(), pixels->size());
        return Check(sceGxmTextureInitSwizzled(&image.texture, image.range.data(), format, w, h, unsigned(info.levels)), "texture");
    }
    // Other sizes have rows of whole eight texels, and here only their first level
    const unsigned stride = (w + 7) & ~7u;
    if (!Allocate(size_t(stride) * h * 4, image.range)) return false;
    for (unsigned y = 0; y < h; ++y) std::memcpy(image.range.data() + size_t(y) * stride * 4, pixels->data() + size_t(y) * w * 4, w * 4);
    return Check(sceGxmTextureInitLinear(&image.texture, image.range.data(), format, w, h, 1), "linear texture");
}

void Upload(Device& device) {
    auto& textures = device.Textures();
    auto& data = device.Buffers();
    // (dead ones first: their numbers can be alive again and dirty)
    for (Handle h : device.TakeDeadTextures()) if (h < g->images.size()) Forget(g->images[h]);
    for (Handle h : device.TakeDeadBuffers()) if (h < g->buffers.size()) Retire(g->buffers[h].range);
    if (g->images.size() < textures.size()) g->images.resize(textures.size());
    if (g->buffers.size() < data.size()) g->buffers.resize(data.size());
    for (Handle h : device.TakeDirtyTextures()) {
        auto& slot = textures[h];
        if (!slot.alive || !slot.dirty) continue;
        slot.dirty = false;
        Image& image = g->images[h];
        Forget(image);
        image.info = slot.info;
        image.valid = slot.info.target ? MakeTarget(image) : slot.native ? MakeNative(image, *slot.native, slot.pixels)
                      : !slot.pixels.empty() && MakeTexture(image, slot.pixels);
        if (!image.valid) Missing("texture", h);
        slot.pixels.Taken();
        slot.native = nullptr;
    }
    for (Handle h : device.TakeDirtyBuffers()) {
        auto& slot = data[h];
        if (!slot.alive || !slot.dirty) continue;
        slot.dirty = false;
        Buffer& buffer = g->buffers[h];
        Retire(buffer.range);
        if (!slot.data.empty() && Allocate(slot.data.size(), buffer.range)) std::memcpy(buffer.range.data(), slot.data.data(), slot.data.size());
        slot.data.Taken();
    }
    // The other lists only grow; the replay reads its own copy
    for (size_t i = g->keys.size(); i < device.Programs().size(); ++i) {
        const ProgramInfo& info = device.Programs()[i];
        g->keys.push_back(i && !info.vertex ? g->options.key(info) : ProgramKey{});
        g->names.push_back(info.name);
        if (!info.vertex) continue;
        auto& [vertex, fragment] = g->given[Handle(i)];
        vertex.resize((info.vertexBytes + 3) / 4), fragment.resize((info.fragmentBytes + 3) / 4);
        std::memcpy(vertex.data(), info.vertex, info.vertexBytes), std::memcpy(fragment.data(), info.fragment, info.fragmentBytes);
    }
    for (size_t i = g->layouts.size(); i < device.Layouts().size(); ++i) g->layouts.push_back(device.Layouts()[i]);
    const Tables& kept = device.Kept();
    if (g->tables.generation != kept.generation) g->tables = {}, g->tables.generation = kept.generation, g->lastingBytes = 0;
    g->tables.setups.insert(g->tables.setups.end(), kept.setups.begin() + std::ptrdiff_t(g->tables.setups.size()), kept.setups.end());
    g->tables.sources.insert(g->tables.sources.end(), kept.sources.begin() + std::ptrdiff_t(g->tables.sources.size()), kept.sources.end());
    const size_t had = std::exchange(g->lastingBytes, kept.constants.size());
    if (had < kept.constants.size()) std::memcpy(static_cast<uint8_t*>(g->lasting.ptr) + had, kept.constants.data() + had, kept.constants.size() - had);
}

// ---- pipelines ----
SceGxmShaderPatcherId Register(const SceGxmProgram* program) {
    auto& id = g->registered[program];
    if (!id && (!Check(sceGxmProgramCheck(program), "program") || !Check(sceGxmShaderPatcherRegisterProgram(g->patcher, program, &id), "program's registration")))
        id = nullptr;
    return id;
}

std::unique_ptr<Module> ModuleOf(const SceGxmProgram* vertex, const SceGxmProgram* fragment) {
    auto module = std::make_unique<Module>();
    module->vertex = vertex, module->fragment = fragment;
    if (!module->vertex || !module->fragment) return nullptr;
    module->vertexId = Register(module->vertex), module->fragmentId = Register(module->fragment);
    if (!module->vertexId || !module->fragmentId) return nullptr;
    module->reference = sceGxmProgramFindParameterByName(module->fragment, "alphaReference");
    module->discards = sceGxmProgramIsDiscardUsed(module->fragment);
    module->blends = sceGxmProgramIsFragColorUsed(module->fragment);
    for (unsigned i = 0; i < sceGxmProgramGetParameterCount(module->fragment); ++i) {
        const auto* p = sceGxmProgramGetParameter(module->fragment, i);
        if (sceGxmProgramParameterGetCategory(p) == SCE_GXM_PARAMETER_CATEGORY_SAMPLER)
            module->samplers |= uint8_t(1u << sceGxmProgramParameterGetResourceIndex(p));
    }
    return module;
}

std::unique_ptr<Module> ModuleOf(const ProgramKey& key, const char* name) {
    return ModuleOf(g->programs.find(key[0], name), g->programs.find(key[1], name));
}
std::unique_ptr<Module> ModuleOf(Handle program) {
    const auto it = g->given.find(program);
    if (it == g->given.end()) return ModuleOf(g->keys[program], g->names[program].c_str());
    return ModuleOf(reinterpret_cast<const SceGxmProgram*>(it->second[0].data()), reinterpret_cast<const SceGxmProgram*>(it->second[1].data()));
}

const Vertex* VertexOf(const Module& module, const VertexLayout& layout, uint32_t layoutNumber) {
    const auto [it, isNew] = g->vertices.try_emplace({module.vertex, layoutNumber});
    Vertex& v = it->second;
    if (!isNew) return v.program ? &v : nullptr;
    SceGxmVertexAttribute attributes[16];
    SceGxmVertexStream streams[3];
    unsigned count = 0;
    int slot[3] = {-1, -1, -1};
    const auto streamOf = [&](unsigned source) {
        if (slot[source] < 0) {
            slot[source] = v.streams;
            streams[v.streams] = {uint16_t(source == kConstants ? kConstantStride : layout.stride[source]), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
            v.source[v.streams++] = uint8_t(source);
        }
        return uint16_t(slot[source]);
    };
    for (unsigned location = 0; location < 16; ++location) {
        const auto* p = sceGxmProgramFindParameterByName(module.vertex, g->options.inputs[location]);
        if (!p || sceGxmProgramParameterGetCategory(p) != SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE) continue;
        SceGxmVertexAttribute& a = attributes[count++];
        a.regIndex = uint16_t(sceGxmProgramParameterGetResourceIndex(p));
        const auto* input = std::find_if(layout.input.begin(), layout.input.begin() + layout.count, [&](const auto& i) { return i.location == location; });
        if (input == layout.input.begin() + layout.count) {
            // What the vertices don't have: white for the vertex colour, else nothing
            a.streamIndex = streamOf(kConstants), a.offset = location == 2 ? 4 : 0;
            a.format = SCE_GXM_ATTRIBUTE_FORMAT_U8N, a.componentCount = 4;
            continue;
        }
        struct Form { uint8_t format, components; };
        constexpr Form forms[] = {{SCE_GXM_ATTRIBUTE_FORMAT_F32, 1}, {SCE_GXM_ATTRIBUTE_FORMAT_F32, 2}, {SCE_GXM_ATTRIBUTE_FORMAT_F32, 3},
                                  {SCE_GXM_ATTRIBUTE_FORMAT_F32, 4}, {SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}, {SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4},
                                  {SCE_GXM_ATTRIBUTE_FORMAT_S8N, 4}, {SCE_GXM_ATTRIBUTE_FORMAT_U8, 4}, {SCE_GXM_ATTRIBUTE_FORMAT_S16N, 2},
                                  {SCE_GXM_ATTRIBUTE_FORMAT_S16N, 4}};
        a.streamIndex = streamOf(input->stream), a.offset = input->offset;
        a.format = forms[size_t(input->format)].format, a.componentCount = forms[size_t(input->format)].components;
    }
    if (!Check(sceGxmShaderPatcherCreateVertexProgram(g->patcher, module.vertexId, attributes, count, streams, v.streams, &v.program), "vertex program"))
        v.program = nullptr;
    return v.program ? &v : nullptr;
}

uint8_t BlendFactor(Factor f) {
    switch (f) {
    case Factor::Zero: return SCE_GXM_BLEND_FACTOR_ZERO;
    case Factor::One: return SCE_GXM_BLEND_FACTOR_ONE;
    case Factor::SrcColour: return SCE_GXM_BLEND_FACTOR_SRC_COLOR;
    case Factor::InvSrcColour: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case Factor::DstColour: return SCE_GXM_BLEND_FACTOR_DST_COLOR;
    case Factor::InvDstColour: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case Factor::SrcAlpha: return SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
    case Factor::InvSrcAlpha: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case Factor::DstAlpha: return SCE_GXM_BLEND_FACTOR_DST_ALPHA;
    case Factor::InvDstAlpha: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case Factor::SrcAlphaSaturate: return SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    default: Missing("blending with a constant", uint32_t(f)); return SCE_GXM_BLEND_FACTOR_ONE;
    }
}

SceGxmFragmentProgram* FragmentOf(const Module& module, const gpu::State& s) {
    SceGxmBlendInfo blend{};
    blend.colorMask = uint8_t((s.writeMask & 7) << 1 | s.writeMask >> 3);
    if (s.blend) {
        constexpr uint8_t ops[] = {SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_SUBTRACT, SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT,
                                   SCE_GXM_BLEND_FUNC_MIN, SCE_GXM_BLEND_FUNC_MAX};
        blend.colorFunc = blend.alphaFunc = ops[size_t(s.blendOp)] & 15;
        blend.colorSrc = blend.alphaSrc = BlendFactor(s.source) & 15;
        blend.colorDst = blend.alphaDst = BlendFactor(s.destination) & 15;
        // A colour's factor for the alpha is that of the alpha
        const auto alpha = [](unsigned f) -> unsigned {
            switch (f) {
            case SCE_GXM_BLEND_FACTOR_SRC_COLOR: return SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
            case SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            case SCE_GXM_BLEND_FACTOR_DST_COLOR: return SCE_GXM_BLEND_FACTOR_DST_ALPHA;
            case SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
            case SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE: return SCE_GXM_BLEND_FACTOR_ONE;
            default: return f;
            }
        };
        blend.alphaSrc = alpha(blend.alphaSrc) & 15, blend.alphaDst = alpha(blend.alphaDst) & 15;
    }
    SceGxmFragmentProgram* out = nullptr;
    if (!Check(sceGxmShaderPatcherCreateFragmentProgram(g->patcher, module.fragmentId, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE,
                                                        !module.blends && (s.blend || s.writeMask != 15) ? &blend : nullptr, module.vertex, &out), "pixel program")) return nullptr;
    return out;
}

const Pipeline* PipelineOf(const Draw& d) {
    const gpu::State& s = d.state;
    // A blend that is off, or takes the source alone, is none
    const uint64_t look = s.blend ? 1u | uint32_t(s.source) << 1 | uint32_t(s.destination) << 5 | uint32_t(s.blendOp) << 9 : 0;
    const uint64_t key = uint64_t(d.program) << 32 | uint64_t(d.layout) << 16 | look << 4 | s.writeMask;
    const auto [it, isNew] = g->pipelines.try_emplace(key);
    Pipeline& p = it->second;
    if (!isNew) return p.fragment ? &p : nullptr;
    if (d.program >= g->keys.size() || d.layout >= g->layouts.size()) return nullptr;
    if (g->modules.size() < g->keys.size()) g->modules.resize(g->keys.size());
    auto& module = g->modules[d.program];
    if (!module) module = ModuleOf(d.program);
    if (!module) return nullptr;
    p.module = module.get();
    p.vertex = VertexOf(*module, g->layouts[d.layout], d.layout);
    p.fragment = p.vertex ? FragmentOf(*module, s) : nullptr;
    p.pixels = s.writeMask || module->discards;
    return p.fragment ? &p : nullptr;
}

bool MakeOwn(uint64_t pixels, Pipeline& p) {
    Vertex& vertex = g->ownVertex;
    const Module* module = g->own.emplace_back(ModuleOf({kQuad, pixels}, "a copy")).get();
    if (!module) return false;
    if (!vertex.program) {
        SceGxmVertexAttribute a[2] = {{0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, 0}, {0, 16, SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, 0}};
        const auto* place = sceGxmProgramFindParameterByName(module->vertex, "inPlace");
        const auto* value = sceGxmProgramFindParameterByName(module->vertex, "inValue");
        if (!place || !value) return false;
        a[0].regIndex = uint16_t(sceGxmProgramParameterGetResourceIndex(place)), a[1].regIndex = uint16_t(sceGxmProgramParameterGetResourceIndex(value));
        const SceGxmVertexStream stream{sizeof(QuadVertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
        if (!Check(sceGxmShaderPatcherCreateVertexProgram(g->patcher, module->vertexId, a, 2, &stream, 1, &vertex.program), "own vertex program")) return false;
        vertex.streams = 1;
    }
    p.module = module, p.vertex = &vertex;
    p.fragment = FragmentOf(*module, gpu::State{});
    return p.fragment;
}

// ---- samplers ----
const SceGxmTexture* Sampled(Image& image, uint32_t key) {
    for (const auto& [k, texture] : image.ways) if (k == key) return &texture;
    SceGxmTexture t = image.texture;
    const Sampler s = Sampler::FromKey(key);
    const auto address = [&image](Address a) {
        if (a == Address::Border) Missing("border around a texture", uint32_t(image.info.width) << 16 | uint32_t(image.info.height));
        return a == Address::Wrap ? SCE_GXM_TEXTURE_ADDR_REPEAT : a == Address::Mirror ? SCE_GXM_TEXTURE_ADDR_MIRROR : SCE_GXM_TEXTURE_ADDR_CLAMP;
    };
    if (sceGxmTextureSetUAddrMode(&t, address(s.u)) < 0) sceGxmTextureSetUAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP), Missing("repeated texture", uint32_t(s.u));
    if (sceGxmTextureSetVAddrMode(&t, address(s.v)) < 0) sceGxmTextureSetVAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
    sceGxmTextureSetMinFilter(&t, s.minify > Filter::Point ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
    sceGxmTextureSetMagFilter(&t, s.magnify > Filter::Point ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
    if (s.mip == Filter::None) {
        if (sceGxmTextureGetMipmapCount(&t) > 1) sceGxmTextureSetMipmapCount(&t, 1);
    } else {
        sceGxmTextureSetMipFilter(&t, s.mip > Filter::Point ? SCE_GXM_TEXTURE_MIP_FILTER_ENABLED : SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
        if (s.lodBias) sceGxmTextureSetLodBias(&t, unsigned(std::clamp(31 + s.lodBias / 2, 0, 63)));
    }
    if (s.firstLevel) Missing("texture from a smaller level on", s.firstLevel);
    image.ways.emplace_back(key, t);
    return &image.ways.back().second;
}

SceGxmRenderTarget* TargetFor(int w, int h) {
    auto& target = g->targets[{w, h}];
    if (!target) {
        SceGxmRenderTargetParams rt{};
        rt.width = uint16_t(w), rt.height = uint16_t(h);
        rt.scenesPerFrame = 8;  // the most the console takes; more scenes work all the same
        rt.driverMemBlock = -1;
        if (!Check(sceGxmCreateRenderTarget(&rt, &target), "render target")) target = nullptr;
    }
    return target;
}

// ---- replay ----
// One scene, found out before anything is drawn
struct Pass {
    Handle colour = 0, depth = 0;
    uint32_t begin = 0;          // the command that opens it
    uint32_t settled = 0;        // commands before this one are clears that belong to its start
    uint8_t clear = 0;           // by a clear of the whole at its start: 1 colour, 2 depth, 4 stencil
    uint32_t clearColour = 0;
    float clearDepth = 1;
    uint8_t clearStencil = 0;
    bool copy = false, usesDepth = false, loadDepth = false, storeDepth = false;
    // A target without the depth buffer, or one that gets it only now, is the same scene
    bool Goes(Handle toColour, Handle toDepth) const { return colour == toColour && (!toDepth || !depth || depth == toDepth); }
};

class Replay {
public:
    Replay(const Frame& frame, Slot& slot) : frame(frame), slot(slot), ctx(g->ctx) {}

    void Run() {
        Plan();
        Streams();
        Return();
        Unfold whole(g->tables, uint32_t(uintptr_t(g->lasting.ptr) - uintptr_t(base)));
        Each([&](uint32_t i, const Command& c) {
            switch (c.kind) {
            case Command::SetTarget:
                if (active && !pass->Goes(c.colour, Depth(c.depth) ? c.depth : 0)) Close();
                colourOf = c.colour, depthOf = Depth(c.depth) ? c.depth : 0;
                viewport = part = {}, viewportDirty = true;
                break;
            case Command::Viewport: viewport = c.rect, part = c.source, viewportDirty = true; break;
            case Command::Clear:
                if (Begin(i) && i >= pass->settled) Fill(c.mask, c.clearColour, c.clearDepth, c.stencil, c.rect);
                break;
            case Command::Copy:
                Close();
                if (at < passes.size() && passes[at].begin == i) Copy(c);
                break;
            case Command::DrawIndexed:
                if (Begin(i)) Submit(frame.draws[c.index]);
                break;
            case Command::DrawKept:
                for (uint32_t k = 0; k < c.count && Begin(i); ++k) Submit(whole(frame.kept[c.index + k]));
                break;
            default: Missing("query"); break;
            }
        });
        Close();
        Show();
    }

private:
    static Image* Colour(Handle h) { Image* i = ImageOf(h); return i && i->info.target && i->info.format != Format::Depth ? i : nullptr; }
    static Image* Depth(Handle h) { Image* i = ImageOf(h); return i && i->info.target && i->info.format == Format::Depth ? i : nullptr; }

    // The commands as they are replayed: a picture that another one interrupts waits for that, so that it is one scene
    template <class F> void Each(const F& take) const {
        for (const Span& s : *order)
            for (uint32_t i = s.from; i < s.to; ++i) take(i, frame.commands[i]);
    }

    // The scenes, in the order Run() will open them
    void Plan() {
        order = &g->order.Find(frame, g->tables);
        auto& p = passes;
        p.clear();
        reads.clear();
        Handle colour = 0, depth = 0;
        bool open = false, begun = false;  // the scene has more than clears
        const auto start = [&](uint32_t i) -> Pass* {
            if (!open) {
                if (!Colour(colour)) return nullptr;
                Pass n;
                n.colour = colour, n.depth = depth, n.begin = n.settled = i;
                p.push_back(n);
                open = true, begun = false;
            }
            return &p.back();
        };
        Each([&](uint32_t i, const Command& c) {
            if (c.kind == Command::SetTarget) {
                const Handle to = Depth(c.depth) ? c.depth : 0;
                if (open && !p.back().Goes(c.colour, to)) open = false;
                if (open && to) p.back().depth = to;
                colour = c.colour, depth = to;
            } else if (c.kind == Command::Copy) {
                open = false;
                if (!ImageOf(c.colour) || !Colour(c.depth) || c.colour == c.depth) return;
                if (Depth(c.colour)) reads.emplace_back(p.size(), c.colour);
                Pass n;
                n.copy = true, n.colour = c.depth, n.begin = i;
                p.push_back(n);
            } else if (c.kind == Command::Clear) {
                Pass* q = start(i);
                if (!q) return;
                const uint8_t mask = depth ? c.mask : c.mask & 1;
                if (!begun && c.rect == Rect{}) {
                    if (mask & 1) q->clearColour = c.clearColour;
                    if (mask & 2) q->clearDepth = c.clearDepth;
                    if (mask & 4) q->clearStencil = c.stencil;
                    q->clear |= mask;
                    q->settled = i + 1;
                } else {
                    begun = true;
                    q->usesDepth |= (mask & 6) != 0;
                }
            } else if (c.kind == Command::DrawIndexed) {
                Pass* q = start(i);
                if (!q) return;
                begun = true;
                const Draw& d = frame.draws[c.index];
                q->usesDepth |= depth && (d.state.depthTest || d.state.stencil);
                for (Handle h : d.texture) if (h && Depth(h)) reads.emplace_back(p.size() - 1, h);
            } else if (c.kind == Command::DrawKept) {
                Pass* q = start(i);
                if (!q) return;
                begun = true;
                for (uint32_t k = c.index; k < c.index + c.count; ++k) {
                    const KeptDraw& d = frame.kept[k];
                    if (depth && !q->usesDepth) {
                        const gpu::State& state = g->tables.setups[d.setup].state;
                        q->usesDepth = state.depthTest || state.stencil;
                    }
                    if (d.texture && Depth(d.texture)) reads.emplace_back(p.size() - 1, d.texture);
                }
            }
        });
        // From the end: whose depth does somebody still need?
        std::vector<Handle> needed = g->kept;
        const auto need = [&](Handle h) { if (std::find(needed.begin(), needed.end(), h) == needed.end()) needed.push_back(h); };
        size_t read = reads.size();
        for (size_t i = p.size(); i-- > 0;) {
            Pass& q = p[i];
            if (!q.copy && q.depth && (q.usesDepth || q.clear & 6)) {
                const auto it = std::find(needed.begin(), needed.end(), q.depth);
                q.storeDepth = it != needed.end();
                q.loadDepth = (q.clear & 6) != 6;
                if (!q.loadDepth && q.storeDepth) needed.erase(it);
                if (q.loadDepth) need(q.depth);
            }
            while (read && reads[read - 1].first == i) need(reads[--read].second);
        }
        // A buffer that is read before anything clears it: from now on every frame leaves it behind
        for (Handle h : needed)
            if (std::find(g->kept.begin(), g->kept.end(), h) == g->kept.end()) g->kept.push_back(h), Missing("clear of a depth buffer in the frame", h);
        // The picture for the display can be drawn there, if nobody wants to know how it was before
        const Image* shown = Colour(frame.present);
        direct = shown && shown->info.width == int(gxm::Width) && shown->info.height == int(gxm::Height) && Anew(frame.present);
        scanout = g->display->scanout();
    }
    // Whether the frame sets all of a target before anything reads it
    bool Anew(Handle h) const {
        size_t next = 0;
        for (const Span& s : *order)
            for (uint32_t i = s.from; i < s.to; ++i) {
                const Command& c = frame.commands[i];
                if (next < passes.size() && passes[next].begin == i)
                    if (const Pass& p = passes[next++]; p.colour == h) return p.copy ? c.rect == Rect{} : p.clear & 1;
                if (c.kind == Command::Copy && c.colour == h) return false;
                if (c.kind == Command::DrawIndexed)
                    for (Handle t : frame.draws[c.index].texture) if (t == h) return false;
                if (c.kind == Command::DrawKept)
                    for (uint32_t k = 0; k < c.count; ++k) if (frame.kept[c.index + k].texture == h) return false;
            }
        return false;
    }
    // The last picture was drawn into the display's buffer alone: somebody wants it now
    void Return() {
        const Handle h = std::exchange(g->lost, direct ? frame.present : 0);
        const Image* image = h ? Colour(h) : nullptr;
        if (!image || !base || Anew(h)) return;
        SceGxmTexture last;
        if (sceGxmTextureInitLinear(&last, g->display->shown(), SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, gxm::Width, gxm::Height, 1) < 0 ||
            !Open(image->info.width, image->info.height, &image->colour, nullptr, nullptr, false)) return;
        Textured(last, float(width), float(height), {0, 0, width, height}, {0, 0, width, height});
        Close();
    }

    // The frame's constants and vertices, and room for our own quads
    void Streams() {
        const size_t uniforms = (frame.uniforms.size() + 63) & ~size_t(63), vertices = (frame.vertices.size() + 63) & ~size_t(63);
        const size_t own = kOwnQuads * 4 * sizeof(QuadVertex);
        const size_t need = uniforms + vertices + own + 4096;  // (a constant block may be read a little farther than it is written)
        if (slot.size < need) {
            slot.streams = std::make_unique<Memory>();
            slot.size = std::max<size_t>(need * 5 / 4, 1 << 20);
            if (!slot.streams->init(unsigned(slot.size))) {
                std::fprintf(stderr, "GXM: no memory for the frame's streams (%u KiB)\n", unsigned(slot.size >> 10));
                slot.streams = nullptr, slot.size = 0;
                return;
            }
        }
        base = static_cast<uint8_t*>(slot.streams->ptr);
        std::memcpy(base, frame.uniforms.data(), frame.uniforms.size());
        streamed = base + uniforms;
        std::memcpy(streamed, frame.vertices.data(), frame.vertices.size());
        quads = reinterpret_cast<QuadVertex*>(streamed + vertices);
        g->stats.uniformBytes += frame.uniforms.size(), g->stats.vertexBytes += frame.vertices.size();
    }

    const SceGxmTexture* TextureOf(Handle h, uint32_t key) {
        Image* image = ImageOf(h);
        if (!image) return &g->white;
        if (direct && h == frame.present) {
            // (the display's three buffers take turns)
            shownTexture = *scanout.texture;
            const Sampler s = Sampler::FromKey(key);
            sceGxmTextureSetMinFilter(&shownTexture, s.minify > Filter::Point ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
            sceGxmTextureSetMagFilter(&shownTexture, s.magnify > Filter::Point ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
            return &shownTexture;
        }
        return Sampled(*image, key);
    }

    bool Scene(const Pass& p, bool last) {
        Image* c = Colour(p.colour);
        const bool onDisplay = direct && p.colour == frame.present;
        const SceGxmColorSurface* surface = onDisplay ? scanout.colour : &c->colour;
        SceGxmDepthStencilSurface depth;
        const bool withDepth = p.depth && (p.usesDepth || p.clear & 6);
        if (withDepth) {
            depth = Depth(p.depth)->depth;
            sceGxmDepthStencilSurfaceSetForceLoadMode(&depth, p.loadDepth ? SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
            sceGxmDepthStencilSurfaceSetForceStoreMode(&depth, p.storeDepth ? SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED : SCE_GXM_DEPTH_STENCIL_FORCE_STORE_DISABLED);
            sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth, p.clearDepth);
            sceGxmDepthStencilSurfaceSetBackgroundStencil(&depth, p.clearStencil);
        }
        return Open(c->info.width, c->info.height, surface, withDepth ? &depth : nullptr, onDisplay ? scanout.sync : nullptr, last);
    }
    bool Open(int w, int h, const SceGxmColorSurface* surface, const SceGxmDepthStencilSurface* depth, SceGxmSyncObject* sync, bool last) {
        SceGxmRenderTarget* target = TargetFor(w, h);
        if (!target || !Check(sceGxmBeginScene(ctx, 0, target, nullptr, nullptr, sync, surface, depth), "scene")) return false;
        width = w, height = h;
        hasDepth = depth;
        lastScene = last;
        active = true;
        bound = {};
        viewportDirty = true;
        ++g->stats.scenes;
        return true;
    }
    void Close() {
        if (!active) return;
        const SceGxmNotification done{slot.done, g->frame};
        Check(sceGxmEndScene(ctx, nullptr, lastScene ? &done : nullptr), "scene's end");
        signalled |= lastScene;
        active = false;
    }

    bool Begin(uint32_t i) {
        if (active) return true;
        if (at >= passes.size() || passes[at].begin != i || !base) return false;
        pass = &passes[at++];
        if (!Scene(*pass, direct && at == passes.size())) return false;
        const uint8_t left = pass->clear & (pass->loadDepth ? 7 : 1);  // the rest is the scene's background
        if (left) Fill(left, pass->clearColour, pass->clearDepth, pass->clearStencil, {});
        return true;
    }
    // The scene may have a depth buffer that the target now does not
    bool HasDepth() const { return hasDepth && depthOf; }

    // ---- our own quads ----
    void Quad(const Pipeline& p, const Rect& r, float z, const float (&value)[4][4]) {
        if (used >= kOwnQuads) return Missing("room for a quad");
        QuadVertex* v = quads + 4 * used++;
        const float x[2] = {2.0f * float(r.x) / float(width) - 1, 2.0f * float(r.x + r.w) / float(width) - 1};
        const float y[2] = {1 - 2.0f * float(r.y) / float(height), 1 - 2.0f * float(r.y + r.h) / float(height)};
        for (int k = 0; k < 4; ++k) {
            const QuadVertex q{{x[k == 1 || k == 2], y[k > 1], z, 1}, {value[k][0], value[k][1], value[k][2], value[k][3]}};
            std::memcpy(v + k, &q, sizeof q);
        }
        const Rect all{0, 0, width, height};
        Window(all, {});
        sceGxmSetVertexProgram(ctx, p.vertex->program);
        sceGxmSetFragmentProgram(ctx, p.fragment);
        sceGxmSetVertexStream(ctx, 0, v);
        sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, g->quads, 6);
        bound = {};
        viewportDirty = true;
    }
    Rect Clip(Rect r) const {
        if (r == Rect{}) return {0, 0, width, height};
        const int x0 = std::clamp(r.x, 0, width), y0 = std::clamp(r.y, 0, height);
        return {x0, y0, std::clamp(r.x + r.w, x0, width) - x0, std::clamp(r.y + r.h, y0, height) - y0};
    }
    void Fill(uint8_t mask, uint32_t colour, float depth, uint8_t stencil, const Rect& rect) {
        if (!HasDepth()) mask &= 1;
        const Rect r = Clip(rect);
        if (!mask || !r.w || !r.h) return;
        PixelsOn(mask & 1);
        SetDepth(Compare::Always, mask & 2);
        SetStencil(true, Compare::Always, StencilOp::Keep, StencilOp::Keep, mask & 4 ? StencilOp::Replace : StencilOp::Keep, stencil);
        sceGxmSetFrontDepthBias(ctx, 0, 0);
        sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
        float value[4][4];
        for (auto& v : value) for (int i = 0; i < 4; ++i) v[i] = float(colour >> (8 * i) & 255) / 255.0f;
        Quad(g->fill, r, depth, value);
    }
    void Textured(const SceGxmTexture& from, float w, float h, const Rect& source, const Rect& to) {
        PixelsOn(true);
        SetDepth(Compare::Always, false);
        SetStencil(false, Compare::Always, StencilOp::Keep, StencilOp::Keep, StencilOp::Keep, 0);
        sceGxmSetFrontDepthBias(ctx, 0, 0);
        sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
        SceGxmTexture t = from;
        const auto filter = source.w == to.w && source.h == to.h ? SCE_GXM_TEXTURE_FILTER_POINT : SCE_GXM_TEXTURE_FILTER_LINEAR;
        sceGxmTextureSetMinFilter(&t, filter), sceGxmTextureSetMagFilter(&t, filter);
        sceGxmTextureSetUAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP), sceGxmTextureSetVAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmSetFragmentTexture(ctx, 0, &t);
        const float u[2] = {float(source.x) / w, float(source.x + source.w) / w}, v[2] = {float(source.y) / h, float(source.y + source.h) / h};
        const float value[4][4] = {{u[0], v[0], 0, 1}, {u[1], v[0], 0, 1}, {u[1], v[1], 0, 1}, {u[0], v[1], 0, 1}};
        Quad(g->copy, to, 0, value);
    }
    void Copy(const Command& c) {
        const Pass& p = passes[at++];
        if (!base || !Scene(p, direct && at == passes.size())) return;
        const Image& from = *ImageOf(c.colour);
        const Rect a = c.source == Rect{} ? Rect{0, 0, from.info.width, from.info.height} : c.source;
        const SceGxmTexture& texture = direct && c.colour == frame.present ? *scanout.texture : from.texture;
        Textured(texture, float(from.info.width), float(from.info.height), a, c.rect == Rect{} ? Rect{0, 0, width, height} : c.rect);
        Close();
    }
    // The picture in a target of its own, or no picture at all: into the display's buffer with it
    void Show() {
        if (direct || !base) {
            if (!signalled) Skip();
            return;
        }
        const Image* image = Colour(frame.present);
        if (Open(int(gxm::Width), int(gxm::Height), scanout.colour, nullptr, scanout.sync, true)) {
            if (image) Textured(image->texture, float(image->info.width), float(image->info.height), {0, 0, image->info.width, image->info.height}, {0, 0, width, height});
            else Fill(1, 0xff000000, 0, 0, {});
            Close();
        }
        if (!signalled) Skip();
    }
    // No scene has said that the frame is over
    void Skip() {
        sceGxmFinish(ctx);
        *slot.done = g->frame;
    }

    // ---- the states ----
    void PixelsOn(bool on) {
        on |= emulated;
        if (bound.pixels == int(on)) return;
        sceGxmSetFrontFragmentProgramEnable(ctx, on ? SCE_GXM_FRAGMENT_PROGRAM_ENABLED : SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
        bound.pixels = on;
    }
    // `both`: the back faces, those that run counter-clockwise, have states of their own (Cull::Count)
    void SetDepth(Compare func, bool write, bool both = false) {
        constexpr SceGxmDepthFunc funcs[] = {SCE_GXM_DEPTH_FUNC_NEVER, SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_FUNC_EQUAL, SCE_GXM_DEPTH_FUNC_LESS_EQUAL,
                                             SCE_GXM_DEPTH_FUNC_GREATER, SCE_GXM_DEPTH_FUNC_NOT_EQUAL, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL, SCE_GXM_DEPTH_FUNC_ALWAYS};
        sceGxmSetFrontDepthFunc(ctx, funcs[size_t(func)]);
        sceGxmSetFrontDepthWriteEnable(ctx, write ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
        if (!emulated && !both) return;
        sceGxmSetBackDepthFunc(ctx, funcs[size_t(func)]);
        sceGxmSetBackDepthWriteEnable(ctx, write ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
    }
    void SetStencil(bool on, Compare func, StencilOp fail, StencilOp depthFail, StencilOp good, uint8_t reference, uint8_t mask = 255, bool both = false) {
        constexpr SceGxmStencilFunc funcs[] = {SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_FUNC_LESS, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_FUNC_LESS_EQUAL,
                                               SCE_GXM_STENCIL_FUNC_GREATER, SCE_GXM_STENCIL_FUNC_NOT_EQUAL, SCE_GXM_STENCIL_FUNC_GREATER_EQUAL, SCE_GXM_STENCIL_FUNC_ALWAYS};
        constexpr SceGxmStencilOp ops[] = {SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_REPLACE, SCE_GXM_STENCIL_OP_INCR,
                                           SCE_GXM_STENCIL_OP_DECR, SCE_GXM_STENCIL_OP_INVERT, SCE_GXM_STENCIL_OP_INCR_WRAP, SCE_GXM_STENCIL_OP_DECR_WRAP};
        if (!on) func = Compare::Always, fail = depthFail = good = StencilOp::Keep;
        sceGxmSetFrontStencilRef(ctx, reference);
        const auto front = [&](StencilOp op) { return ops[size_t(both ? Opposite(op) : op)]; };
        sceGxmSetFrontStencilFunc(ctx, funcs[size_t(func)], front(fail), front(depthFail), front(good), mask, mask);
        if (both != g->twoSided) sceGxmSetTwoSidedEnable(ctx, both ? SCE_GXM_TWO_SIDED_ENABLED : SCE_GXM_TWO_SIDED_DISABLED), g->twoSided = both;
        if (!emulated && !both) return;
        sceGxmSetBackStencilRef(ctx, reference);
        sceGxmSetBackStencilFunc(ctx, funcs[size_t(func)], ops[size_t(fail)], ops[size_t(depthFail)], ops[size_t(good)], mask, mask);
    }
    void Window(const Rect& r, const Rect& some) {
        sceGxmSetViewport(ctx, float(r.x) + float(r.w) * .5f, float(r.w) * .5f, float(r.y) + float(r.h) * .5f, float(r.h) * -.5f, 0, 1);
        Rect c = Clip(r);
        if (const Rect p = Clip(some); some != Rect{}) {
            const int x = std::max(c.x, p.x), y = std::max(c.y, p.y);
            c = {x, y, std::max(std::min(c.x + c.w, p.x + p.w) - x, 0), std::max(std::min(c.y + c.h, p.y + p.h) - y, 0)};
        }
        // (whole tiles: what stands over the edge of a smaller window can still be seen in the rest of its tiles)
        if ((c.x | c.y) % 32 || (c.w % 32 && c.x + c.w != width) || (c.h % 32 && c.y + c.h != height)) Missing("window that ends inside a tile");
        if (c.w && c.h) sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_OUTSIDE, unsigned(c.x), unsigned(c.y), unsigned(c.x + c.w - 1), unsigned(c.y + c.h - 1));
        else sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_ALL, 0, 0, 31, 31);
    }

    const uint8_t* DataOf(Handle h) const {
        if (h == kStream) return streamed;
        return h && h < g->buffers.size() && g->buffers[h].range.page ? g->buffers[h].range.data() : nullptr;
    }

    void Submit(const Draw& d) {
        for (Handle h : d.texture) if (h && (h == colourOf || h == depthOf)) return;  // reads what it draws to: the game copies first
        const Pipeline* p = bound.pipeline;
        if (!p || d.program != bound.program || d.layout != bound.layout || std::memcmp(&d.state, &bound.state, 5)) {
            p = PipelineOf(d);
            if (!p) return;
        }
        const VertexLayout& layout = g->layouts[d.layout];
        const uint32_t first = d.indices ? 0 : d.first;
        for (unsigned i = 0; i < p->vertex->streams; ++i) {
            const unsigned source = p->vertex->source[i];
            const uint8_t* data = g->constants;
            if (source != kConstants) {
                data = DataOf(d.vertices[source]);
                if (!data) return;
                data += d.vertexOffset[source] + size_t(first) * layout.stride[source];
            }
            if (bound.stream[i] != data) sceGxmSetVertexStream(ctx, i, data), bound.stream[i] = data;
        }
        const uint16_t* indices = g->sequence;
        uint32_t corners = d.count;
        if (!d.indices && corners > kSequence) Missing("draw of so many vertices", corners), corners = kSequence;
        // With half a line at the end the chip waits for the rest for ever, and the console stops
        uint32_t count = Whole(d.state.topology, corners);
        if (count != corners) Missing(("whole primitives with " + g->names[d.program]).c_str(), corners);
        SceGxmPrimitiveType type = SCE_GXM_PRIMITIVE_TRIANGLES;
        if (d.indices) {
            const uint8_t* data = DataOf(d.indices);
            if (!data) return;
            indices = reinterpret_cast<const uint16_t*>(data) + d.first;
        }
        switch (d.state.topology) {
        case Topology::Points: type = SCE_GXM_PRIMITIVE_POINTS; break;
        case Topology::Lines: type = SCE_GXM_PRIMITIVE_LINES; break;
        case Topology::Triangles: break;
        case Topology::Strip: type = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP; break;
        case Topology::Fan: type = SCE_GXM_PRIMITIVE_TRIANGLE_FAN; break;
        case Topology::Quads:
            if (d.indices) return Missing("quads with indices");
            indices = g->quads, count = count / 4 * 6;
            break;
        case Topology::LineStrip:
            if (d.indices) return Missing("strip of lines with indices");
            type = SCE_GXM_PRIMITIVE_LINES, indices = g->strip, count = count ? 2 * std::min(count, kStrip) - 2 : 0;
            break;
        }
        if (!count) return;

        bound.program = d.program, bound.layout = d.layout;
        if (p != bound.pipeline) {
            if (!bound.pipeline || p->vertex != bound.pipeline->vertex) sceGxmSetVertexProgram(ctx, p->vertex->program);
            if (!bound.pipeline || p->fragment != bound.pipeline->fragment) sceGxmSetFragmentProgram(ctx, p->fragment), bound.reference = -1;
            bound.pipeline = p;
            ++g->stats.programs;
        }
        PixelsOn(p->pixels);
        for (int i = 0; i < kUniformBlocks; ++i) {
            if (d.uniform[size_t(i)] == bound.uniform[size_t(i)]) continue;
            const auto* data = reinterpret_cast<const uint8_t*>(uintptr_t(base) + d.uniform[size_t(i)]);
            sceGxmSetVertexUniformBuffer(ctx, unsigned(i), data);
            if (i < kUniformBlocks - 1) sceGxmSetFragmentUniformBuffer(ctx, unsigned(i), data);  // (the last are the objects' places)
            bound.uniform[size_t(i)] = d.uniform[size_t(i)];
        }
        for (unsigned i = 0; i < 4; ++i) {
            if (!(p->module->samplers >> i & 1) || (bound.texture[i] == d.texture[i] && bound.sampler[i] == d.sampler[i])) continue;
            sceGxmSetFragmentTexture(ctx, i, TextureOf(d.texture[i], d.sampler[i]));
            bound.texture[i] = d.texture[i], bound.sampler[i] = d.sampler[i];
            ++g->stats.textures;
        }
        if (p->module->reference && bound.reference != d.alphaReference) {
            void* own;
            const float value = d.alphaReference;
            if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &own) >= 0) sceGxmSetUniformDataF(own, p->module->reference, 0, 1, &value);
            bound.reference = d.alphaReference;
        }
        const bool depth = HasDepth();
        if (bound.depth != int(depth) || std::memcmp(reinterpret_cast<const uint8_t*>(&d.state) + 5, reinterpret_cast<const uint8_t*>(&bound.state) + 5, 10) ||
            bound.stencil != d.stencilReference) {
            const gpu::State& s = d.state;
            const bool both = s.cull == Cull::Count;
            SetDepth(s.depthTest && depth ? s.depthFunc : Compare::Always, s.depthTest && s.depthWrite && depth, both);
            SetStencil(s.stencil && depth, s.stencilFunc, s.stencilFail, s.stencilDepthFail, s.stencilPass, d.stencilReference, uint8_t(~s.stencilKeep), both);
            sceGxmSetCullMode(ctx, s.cull == Cull::Clockwise ? SCE_GXM_CULL_CW : s.cull == Cull::CounterClockwise ? SCE_GXM_CULL_CCW : SCE_GXM_CULL_NONE);
            bound.stencil = d.stencilReference;
            bound.depth = depth;
        }
        bound.state = d.state;
        if (bound.bias[0] != d.depthBias || bound.bias[1] != d.slopeBias) {
            sceGxmSetFrontDepthBias(ctx, Bias(d.slopeBias), Bias(d.depthBias));
            bound.bias = {d.depthBias, d.slopeBias};
        }
        if (viewportDirty) {
            Window(viewport == Rect{} ? Rect{0, 0, width, height} : viewport, part);
            viewportDirty = false;
        }
        // The chip draws lines and points only in modes of their own (an emulator doesn't care)
        const SceGxmPolygonMode mode = type == SCE_GXM_PRIMITIVE_LINES ? SCE_GXM_POLYGON_MODE_LINE
                : type == SCE_GXM_PRIMITIVE_POINTS ? SCE_GXM_POLYGON_MODE_POINT : SCE_GXM_POLYGON_MODE_TRIANGLE_FILL;
        if (mode != SCE_GXM_POLYGON_MODE_TRIANGLE_FILL) sceGxmSetFrontPolygonMode(ctx, mode);
        sceGxmDraw(ctx, type, SCE_GXM_INDEX_FORMAT_U16, indices, count);
        if (mode != SCE_GXM_POLYGON_MODE_TRIANGLE_FILL) sceGxmSetFrontPolygonMode(ctx, SCE_GXM_POLYGON_MODE_TRIANGLE_FILL);
        ++g->stats.draws;
    }
    // Whole numbers here, and few of them
    static int Bias(float v) { return std::clamp(int(v < 0 ? std::floor(v) : std::ceil(v)), -16, 15); }

    static constexpr size_t kOwnQuads = 256;
    const Frame& frame;
    Slot& slot;
    SceGxmContext* ctx;
    const std::vector<Span>* order = nullptr;
    static inline std::vector<Pass> passes;
    static inline std::vector<std::pair<size_t, Handle>> reads;  // by a pass: depth buffers as textures
    const Pass* pass = nullptr;
    size_t at = 0;
    gxm::Display::Scanout scanout{};
    SceGxmTexture shownTexture{};
    uint8_t *base = nullptr, *streamed = nullptr;
    QuadVertex* quads = nullptr;
    size_t used = 0;
    Handle colourOf = 0, depthOf = 0;
    int width = 0, height = 0;
    bool active = false, hasDepth = false, lastScene = false, signalled = false, viewportDirty = true;
    Rect viewport, part;
    struct Bound {
        const Pipeline* pipeline = nullptr;
        Handle program = 0;
        uint16_t layout = 0;
        gpu::State state;
        int pixels = -1, stencil = -1, reference = -1, depth = -1;
        const uint8_t* stream[3]{};
        std::array<uint32_t, kUniformBlocks> uniform{~0u, ~0u, ~0u, ~0u};
        std::array<Handle, 4> texture{~0u, ~0u, ~0u, ~0u};
        std::array<uint32_t, 4> sampler{};
        std::array<float, 2> bias{1e9f, 1e9f};
    } bound;
    bool direct = false;
};

uint64_t Now() { return sceKernelGetProcessTimeWide(); }

// On the thread that records
void Record(void*) {
    const uint64_t start = Now();
    Slot& slot = g->slots[g->frame % kFrames];
    g->shown->Join();
    // The graphics chip has drawn the frame of three before: its streams are free
    if (slot.busy()) {
        const SceGxmNotification done{slot.done, slot.frame};
        sceGxmNotificationWait(&done);
    }
    const uint64_t ready = Now();
    slot.frame = g->frame;
    Replay replay(*g->shown, slot);
    replay.Run();
    Check(g->display->flip(), "flip");
    ++g->stats.frames;
    g->stats.waitUs += ready - start, g->stats.recordUs += Now() - ready;
}

bool MakePatcher() {
    SceGxmShaderPatcherParams p{};
    p.hostAllocCallback = [](void*, unsigned n) { return std::malloc(n); };
    p.hostFreeCallback = [](void*, void* data) { std::free(data); };
    p.bufferMemSize = 1024 * 1024;
    p.vertexUsseMemSize = 512 * 1024;
    p.fragmentUsseMemSize = 1024 * 1024;
    if (!g->patcherBuffer.init(p.bufferMemSize) || !g->vertexCode.init(p.vertexUsseMemSize, Memory::VertexCode, &p.vertexUsseOffset) ||
        !g->fragmentCode.init(p.fragmentUsseMemSize, Memory::FragmentCode, &p.fragmentUsseOffset)) return false;
    p.bufferMem = g->patcherBuffer.ptr, p.vertexUsseMem = g->vertexCode.ptr, p.fragmentUsseMem = g->fragmentCode.ptr;
    return Check(sceGxmShaderPatcherCreate(&p, &g->patcher), "shader patcher");
}

bool MakeFixed() {
    constexpr size_t constants = 65536 * kConstantStride;
    if (!g->fixed.init(constants + 64 + kSequence * 2 + kQuads * 12 + kStrip * 4)) return false;
    auto* at = static_cast<uint8_t*>(g->fixed.ptr);
    for (size_t i = 0; i < constants; ++i) at[i] = i % kConstantStride < 4 ? 0 : 255;
    g->constants = at, at += constants;
    std::memset(at, 255, 64);
    g->sequence = reinterpret_cast<uint16_t*>(at + 64);
    std::iota(g->sequence, g->sequence + kSequence, uint16_t(0));
    g->quads = g->sequence + kSequence;
    for (unsigned q = 0; q < kQuads; ++q)
        for (unsigned k = 0; k < 6; ++k) g->quads[6 * q + k] = uint16_t(4 * q + (k == 3 ? 0 : k < 3 ? k : k - 2));
    g->strip = g->quads + kQuads * 6;
    for (unsigned i = 0; i < 2 * kStrip; ++i) g->strip[i] = uint16_t((i + 1) / 2);
    return Check(sceGxmTextureInitLinear(&g->white, at, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 1, 1, 1), "white texture");
}
}  // namespace

bool init(gxm::Display& display, const Options& options) {
    if (!display.context()) return false;
    g = new State;
    g->display = &display, g->ctx = display.context(), g->options = options;
    for (unsigned i = 0; i < kFrames; ++i) *(g->slots[i].done = sceGxmGetNotificationRegion() + i) = 0;
    if (options.pack.empty() ? !g->programs.open(options.programs) : !g->programs.open(options.pack)) {
        std::fprintf(stderr, "GXM: no programs in %s\n", options.programs.string().c_str());
        return false;
    }
    std::fprintf(stderr, "GXM: %u programs, %u KiB\n", unsigned(g->programs.count), unsigned(g->programs.file.size() / 256));
    Get().SetUniformAlignment(16);
    return MakePatcher() && g->lasting.init(kLastingBytes + 4096) && MakeFixed() && MakeOwn(kFill, g->fill) && MakeOwn(kCopy, g->copy);
}

void setEmulated(bool on) { emulated = on; }
void settle() {
    if (g) g->worker.wait();
}
void finish() {
    settle();
    if (g) sceGxmFinish(g->ctx);
}

void shutdown() {
    // The process ends here: the system takes the memory back
    finish();
}

void release() {
    if (!g) return;
    finish();
    // (its programs go with the patcher, targets and memory with what holds them)
    for (const auto& [size, target] : g->targets) if (target) sceGxmDestroyRenderTarget(target);
    if (g->twoSided) sceGxmSetTwoSidedEnable(g->ctx, SCE_GXM_TWO_SIDED_DISABLED);
    if (g->patcher) sceGxmShaderPatcherDestroy(g->patcher);
    delete std::exchange(g, nullptr);
}

void submit() {
    settle();
    Collect();
    Device& device = Get();
    Upload(device);
    ++g->frame;
    g->shown = &device.ShownToJoin();
    g->worker.start(Record, nullptr, 1, render::WorkerRole::Commands);
}

bool screenshot(std::vector<uint8_t>& rgba, int& width, int& height) {
    if (!g || !g->frame) return false;
    finish();
    width = int(gxm::Width), height = int(gxm::Height);
    rgba.resize(size_t(width) * size_t(height) * 4);
    std::memcpy(rgba.data(), g->display->shown(), rgba.size());
    for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
    return true;
}

Stats takeStats() {
    settle();
    return std::exchange(g->stats, {});
}
uint64_t videoBytes() { return g ? g->videoBytes : 0; }

}  // namespace fsw::gxmgpu

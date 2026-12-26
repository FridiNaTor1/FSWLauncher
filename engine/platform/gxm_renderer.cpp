#include <psp2/kernel/processmgr.h>
#include "platform/gxm_renderer.h"
#include "platform/gxm_pool.h"
#include "platform/gxm_alpha.h"
#include "platform/gxm_slim.h"
#include "platform/gxm_view.h"
#include "platform/gxm_dual.h"
#include "platform/vita_video.h"
#include "platform/gxm_resources.h"
#include "platform/gxm_rigid.h"
#include "render/mesh_batch.h"
#include "render/display_remap.h"
#include "render/workers.h"
#include "render/lightmap_merge.h"
#include "render/blur_kernel.h"
#include <psp2/kernel/sysmem.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <array>
#include <numeric>
#include <tuple>
#include <vector>

namespace fsw::gxm {
namespace {
using namespace render;
struct Stage {
    std::vector<uint32_t> data;
    SceGxmShaderPatcherId id{};
    const SceGxmProgram* program() const { return reinterpret_cast<const SceGxmProgram*>(data.data()); }
    const SceGxmProgramParameter* param(const char* name) const {
        return sceGxmProgramFindParameterByName(program(), name);
    }
    bool load(SceGxmShaderPatcher* patcher, const char* file) {
        auto* f = std::fopen(file, "rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        long n = std::ftell(f);
        std::rewind(f);
        if (n >= 128 && n <= 1024 * 1024) data.resize((n + 3) / 4);
        bool ok = !data.empty() && std::fread(data.data(), n, 1, f) == 1;
        std::fclose(f);
        return ok && sceGxmProgramCheck(program()) >= 0 &&
               sceGxmShaderPatcherRegisterProgram(patcher, program(), &id) >= 0;
    }
};

// Mesh vertex programs: the general mesh.vp (index 0) and the specialised
// mv_<K><S><L><F>.vp (tools/vita/mesh-variants.py, same set and order).
namespace meshvariant {
constexpr bool valid(int k, int s, int l, int f) {
    return k == 3 ? s == 0 && l == 1 && f == 0 : k >= 0 && k < 3 && s >= 0 && s < 2 && f >= 0 && f < 2 &&
           l >= (k == 2 ? 1 : 0) && l < 3;
}
constexpr int index(int k, int s, int l, int f) {
    int n = 1;
    for (int a = 0; a < 4; ++a)
        for (int b = 0; b < 2; ++b)
            for (int c = 0; c < 3; ++c)
                for (int d = 0; d < 2; ++d) {
                    if (!valid(a, b, c, d)) continue;
                    if (a == k && b == s && c == l && d == f) return n;
                    ++n;
                }
    return 0;
}
constexpr int dual = index(3, 0, 1, 0) + 1;
constexpr int fogDual = dual + 1;
constexpr int position = fogDual + 1;
constexpr int prelit = position + 1;
constexpr int prelitW = prelit + 1;
constexpr int single = prelitW + 1;
constexpr int count = single + 1;
inline std::string name(int i) {
    if (!i) return "mesh";
    if (i == prelit) return "prelit";
    if (i == prelitW) return "prelit_w";
    if (i == position) return "position";
    if (i == dual) return "dual";
    if (i == single) return "palette";
    if (i == fogDual) return "fogdual";
    for (int k = 0; k < 4; ++k)
        for (int s = 0; s < 2; ++s)
            for (int l = 0; l < 3; ++l)
                for (int f = 0; f < 2; ++f)
                    if (valid(k, s, l, f) && index(k, s, l, f) == i) {
                        char buf[16];
                        std::snprintf(buf, sizeof buf, "mv_%d%d%d%d", k, s, l, f);
                        return buf;
                    }
    return "mesh";
}
}  // namespace meshvariant

// The colour stream is independently instanced. Rigid records omit
// bones and weights. Alias their unused skin inputs to offset 0
// so no fetch crosses the last record in the allocation. A specialised
// program may not read every input: only those it declares are bound.
struct MeshProgramSet {
    struct Entry {
        Stage vs;
        const SceGxmProgramParameter* mapping = nullptr;
        SceGxmVertexProgram* variants[4][2]{};  // [record layout][32-bit indices]
    };
    std::vector<Entry> programs;
    Stage& vs() { return programs[0].vs; }
    // The mesh programs (index = meshvariant), or `merged`: the ml_<S><L><F>
    // lightmap programs (index mergedIndex).
    bool init(SceGxmShaderPatcher* patcher, bool merged = false) {
        programs = std::vector<Entry>(merged ? 8 : meshvariant::count);
        for (int i = 0; i < int(programs.size()); ++i) {
            char mergedName[16];
            std::snprintf(mergedName, sizeof mergedName, "ml_%d%d%d", i >> 2 & 1, (i >> 1 & 1) + 1, i & 1);
            auto file = "app0:shaders/" + (merged ? std::string(mergedName) : meshvariant::name(i)) + ".vp.gxp";
            auto& e = programs[i];
            if (!e.vs.load(patcher, file.c_str())) {
                std::fprintf(stderr, "GXM mesh program %s failed\n", file.c_str());
                return false;
            }
            e.mapping = e.vs.param("mapping");
            if (!e.mapping) return false;
        }
        if (merged) return true;
        // The general program for every layout up front (the fallback).
        for (unsigned stride : {RigidStream::stride, unsigned(sizeof(MeshVertex)), RigidStream::compactStride, PaletteStream::stride})
            for (unsigned wide : {0u, 1u})
                if (!get(patcher, 0, stride, wide)) return false;
        return true;
    }
    SceGxmVertexProgram* get(SceGxmShaderPatcher* patcher, int program, unsigned stride, unsigned wide) {
        auto& e = programs[program];
        const bool skin = stride == sizeof(MeshVertex);
        const bool compact = stride == RigidStream::compactStride;
        const bool single = stride == PaletteStream::stride;
        auto& result = e.variants[single ? 3 : compact ? 2 : int(skin)][wide];
        if (result) return result;
        SceGxmVertexAttribute all[] = {
            {0, offsetof(MeshVertex, pos), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, 0},
            {0, offsetof(MeshVertex, normal), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, 0},
            {0, offsetof(MeshVertex, uv), SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, 0},
            {0, offsetof(MeshVertex, uvLightmap), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 0},
            {0, offsetof(MeshVertex, flags), SCE_GXM_ATTRIBUTE_FORMAT_U8, 2, 0},
            {0, uint16_t(skin * offsetof(MeshVertex, bones)), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4, 0},
            {0, uint16_t(skin * offsetof(MeshVertex, weights)), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 0},
            {1, 0, SCE_GXM_ATTRIBUTE_FORMAT_U8, 4, 0}};
        if (single) {
            // One influence needs no weights. Keep the fallback's reads
            // in bounds even on the last vertex of the last allocation.
            all[3] = {0, PaletteStream::flags + 2, SCE_GXM_ATTRIBUTE_FORMAT_U8, 2, 0};
            all[4].offset = PaletteStream::flags;
            all[5].offset = PaletteStream::bones;
        } else if (compact) {
            all[3] = {0, RigidStream::compactStride - 2, SCE_GXM_ATTRIBUTE_FORMAT_U8, 2, 0};
            all[4].offset = RigidStream::compactStride - 4;
        }
        const char* names[] = {"aPos", "aNormal", "aUV", "aUVLightmap", "flags", "aBones", "aWeights", "vc"};
        SceGxmVertexAttribute attrs[std::size(all)];
        unsigned count = 0;
        for (unsigned i = 0; i < std::size(all); ++i) {
            const auto* param = e.vs.param(names[i]);
            if (!param) {
                if (!program && programs.size() == size_t(meshvariant::count)) return nullptr;  // the general program reads every input
                continue;
            }
            attrs[count] = all[i];
            attrs[count++].regIndex = sceGxmProgramParameterGetResourceIndex(param);
        }
        const uint16_t source = wide ? SCE_GXM_INDEX_SOURCE_INDEX_32BIT : SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
        SceGxmVertexStream streams[] = {{uint16_t(stride), source}, {4, source}};
        if (sceGxmShaderPatcherCreateVertexProgram(patcher, e.vs.id, attrs, count, streams, 2, &result) < 0)
            result = nullptr;
        return result;
    }
    void release(SceGxmShaderPatcher* patcher) {
        for (auto& e : programs) {
            for (auto& row : e.variants)
                for (auto*& v : row) {
                    if (v) sceGxmShaderPatcherReleaseVertexProgram(patcher, v);
                    v = nullptr;
                }
            if (e.vs.id) sceGxmShaderPatcherUnregisterProgram(patcher, e.vs.id);
            e.vs.id = {};
        }
    }
};

// `keepAlpha`: the frame's alpha times 1 - source alpha, so that a pixel with
// source alpha 0 keeps it (SlimAlpha::Zero) and any other loses the 255 that
// marks it for the bloom mask. Otherwise the source alpha is written.
SceGxmBlendInfo blendInfo(const BlendDesc& b, unsigned mask, bool keepAlpha = false) {
    constexpr uint8_t factors[] = {0, 1, SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        SCE_GXM_BLEND_FACTOR_DST_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
        SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
    SceGxmBlendInfo info{};
    info.colorMask = ((mask & 7) << 1) | (mask >> 3);
    if (b.enable) {
        info.colorFunc = SCE_GXM_BLEND_FUNC_ADD + int(b.op);
        info.colorSrc = factors[int(b.src)];
        info.colorDst = factors[int(b.dst)];
        info.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
        info.alphaSrc = keepAlpha ? SCE_GXM_BLEND_FACTOR_ZERO : SCE_GXM_BLEND_FACTOR_ONE;
        if (keepAlpha) info.alphaDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    }
    return info;
}

// One fragment program with its patched blend / mask combinations.
struct Fragment {
    Stage fs;
    std::string name;
    const SceGxmProgramParameter* params = nullptr;
    std::map<uint32_t, SceGxmFragmentProgram*> programs;
    uint32_t lastKey = 0;
    SceGxmFragmentProgram* last = nullptr;
    bool load(SceGxmShaderPatcher* patcher, const std::string& name, const char* parameter = nullptr) {
        const auto file = "app0:shaders/" + name + ".fp.gxp";
        this->name = name;
        if (fs.load(patcher, file.c_str())) {
            if (parameter) params = fs.param(parameter);
            if (!parameter || params) return true;
        }
        std::fprintf(stderr, "GXM renderer step failed: %s\n", file.c_str());
        return false;
    }
    SceGxmFragmentProgram* get(SceGxmShaderPatcher* p, const SceGxmProgram* vertex, const BlendDesc& b, unsigned mask,
                               bool keepAlpha = false) {
        const auto info = blendInfo(b, mask, keepAlpha);
        uint32_t key;
        std::memcpy(&key, &info, sizeof key);
        if (last && key == lastKey) return last;
        auto& result = programs[key];
        if (!result && sceGxmShaderPatcherCreateFragmentProgram(p, fs.id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                SCE_GXM_MULTISAMPLE_NONE, &info, vertex, &result) < 0) return nullptr;
        lastKey = key;
        last = result;
        return result;
    }
    void release(SceGxmShaderPatcher* p) {
        last = nullptr;
        for (auto [key, fp] : programs) if (fp) sceGxmShaderPatcherReleaseFragmentProgram(p, fp);
        programs.clear();
        if (fs.id) sceGxmShaderPatcherUnregisterProgram(p, fs.id);
        fs.id = {};
    }
};

struct Program {
    Stage vs;
    Fragment main;
    Stage& fs = main.fs;
    SceGxmVertexProgram* vertex = nullptr;
    bool init(SceGxmShaderPatcher* p, const char* vp, const char* fp, bool remap) {
        if (!vs.load(p, vp) ||
            !fs.load(p, fp)) return false;
        SceGxmVertexAttribute attrs[] = {
            {0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, uint8_t(remap ? 4 : 3), 0},
            {0, offsetof(Vertex, r), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4, 0},
            {0, offsetof(Vertex, s), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3, 0},
            {0, offsetof(Vertex, fog), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 1, 0},
            {0, offsetof(Vertex, w), SCE_GXM_ATTRIBUTE_FORMAT_F32, 1, 0}};
        const char* names[] = {remap ? "vertex" : "pos", "rgba", "stqIn", "fog", "w"};
        unsigned count = remap ? 1 : std::size(attrs);
        for (unsigned i = 0; i < count; ++i) {
            auto* a = vs.param(names[i]);
            if (!a) return false;
            attrs[i].regIndex = sceGxmProgramParameterGetResourceIndex(a);
        }
        SceGxmVertexStream stream{uint16_t(remap ? 16 : sizeof(Vertex)), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
        return sceGxmShaderPatcherCreateVertexProgram(p, vs.id, attrs, count, &stream, 1, &vertex) >= 0;
    }
    SceGxmFragmentProgram* fragment(SceGxmShaderPatcher* p, const BlendDesc& b, unsigned mask) {
        return main.get(p, vs.program(), b, mask);
    }
    void release(SceGxmShaderPatcher* p) {
        main.release(p);
        if (vertex) sceGxmShaderPatcherReleaseVertexProgram(p, vertex);
        if (vs.id) sceGxmShaderPatcherUnregisterProgram(p, vs.id);
    }
};

// The specialised draw programs (engine/platform/gxm/draw.fp.in,
// tools/vita/draw-variants.py): discard 0/1, texture function none /
// modulate / decal / highlight / combine, fog 0/1, sampling 0..2
// (untextured: 0 only). Same order as the generator.
namespace variant {
enum Function { None, Modulate, Decal, Highlight, Combine };
constexpr unsigned perDiscard = 2 + 4 * 2 * 3, count = 2 * perDiscard;
constexpr unsigned index(bool discard, Function t, bool fog, unsigned sample) {
    return discard * perDiscard + (t == None ? unsigned(fog) : 2 + (t - 1) * 6 + fog * 3 + sample);
}
// The half precision set: sampling 0, no combine modes (name + "h").
constexpr bool hasHalf(unsigned i) {
    const unsigned r = i % perDiscard;
    return r < 2 || (r < 2 + 3 * 6 && (r - 2) % 3 == 0);
}
inline std::string name(unsigned i) {
    const unsigned d = i / perDiscard, r = i % perDiscard;
    char buf[32];
    if (r < 2) std::snprintf(buf, sizeof buf, "dv_%un%u0", d, r);
    else std::snprintf(buf, sizeof buf, "dv_%u%c%u%u", d, "mdhc"[(r - 2) / 6], (r - 2) % 6 / 3, (r - 2) % 3);
    return buf;
}
}
// The short draw programs (engine/platform/gxm/fast.fp.in): discard
// 0/1 (alpha test only), texture function none / modulate / decal /
// highlight, fog 0/1, sampling 0 (direct read) / 1 / 2 (mesh LOD,
// untextured: 0 only). Same order as the generator.
namespace fastvariant {
constexpr unsigned perDiscard = 2 + 3 * 2 * 4, cutout = 2 * perDiscard;
constexpr unsigned solidPlain = cutout + 1, dome = solidPlain + 1, clouds = dome + 1, count = clouds + 1;
constexpr unsigned index(bool discard, variant::Function t, bool fog, unsigned sample) {
    return discard * perDiscard + (t == variant::None ? unsigned(fog) : 2 + (t - 1) * 8 + fog * 4 + sample);
}
inline std::string name(unsigned i) {
    if (i == cutout) return "cutout";
    if (i == solidPlain) return "solidplain";
    if (i == dome) return "pcdome";
    if (i == clouds) return gsClouds ? "gsclouds" : "pcclouds";
    const unsigned d = i / perDiscard, r = i % perDiscard;
    char buf[32];
    if (r < 2) std::snprintf(buf, sizeof buf, "fv_%un%u0", d, r);
    else std::snprintf(buf, sizeof buf, "fv_%u%c%u%u", d, "mdh"[(r - 2) / 8], (r - 2) % 8 / 4, (r - 2) % 4);
    return buf;
}
// Census key of a short program (programUse), above the dv_* indices.
constexpr unsigned censusBase = 1000;
}
} // namespace

using fsw::render::BlurKernel;

enum Force { ForceNone, ForceLegacy, ForceFlat, ForceWhite, ForceConst };

struct Renderer::State {
    SceGxmContext* ctx;
    int sceneWidth = Width, sceneHeight = Height;
    Resources resources;
    Memory buffer, vp, fp, fixed;
    SceGxmShaderPatcher* patcher = nullptr;
    MeshProgramSet meshPrograms, mergedPrograms;
    Stage volumeStage;
    SceGxmVertexProgram* volumeProgram = nullptr;
    const SceGxmProgramParameter* volumeMapping = nullptr;
    // The merged lightmap draws (render/lightmap_merge.h): lm_<F><S><L>.fp.
    std::array<Fragment, 32> mergedFragments;
    Fragment pcMap;
    unsigned mergedDraws = 0;
    // Self-test: the lightmap merge on or off; the draws the short programs
    // may take (bit 0 mesh with hardware sampling, bit 1 mesh with the
    // original's LOD, bit 2 display lists); why lightmap triples stay apart.
    bool mergeLightmaps = true;
    bool dependentReads = false;  // self-test: single-level textures read as dependent too
    // self-test bisection: the short programs and merges only for draws first..last-1 of the list
    size_t currentDraw = 0, fastFirst = 0, fastLast = ~size_t(0);
    unsigned fastMask = 7;
    std::map<int, unsigned> mergeRefusals;
    Program draw, remap, effect, strip;
    struct BlurProgram : Program {
        const SceGxmProgramParameter *offsets = nullptr, *weights = nullptr, *info = nullptr;
        bool bindParameters() {
            offsets = vs.param("offsets");
            weights = fs.param("weights");
            info = fs.param("info");
            return offsets && weights && info;
        }
    } blur, blur5;
    Fragment gammaProgram;
    Fragment bloomMask, bloomBlur, copyProgram, toneProgram;  // SlimPost
    Fragment constProgram;  // self-test: const.fp
    std::array<Fragment, variant::count> variants, halfVariants;
    std::array<Fragment, fastvariant::count> fastVariants;
    // The slim programs (gxm_slim.h): sl_<FOG><KIND>.fp; layer.vp with
    // layer.fp, layertest.fp and layerflat.fp for display lists.
    std::array<std::array<Fragment, 4>, 2> slimMesh;
    Program layerProgram;
    Fragment layerTest, layerFlat, slimLight, slimClouds, noPixel;
    const SceGxmProgramParameter *layerMapping = nullptr, *layerParams = nullptr;
    // [display] fast_programs (on) / the self-test row: the short programs.
    bool fast = true, normalFast = true;
    // [display] half_programs / the self-test row.
    bool half = false, normalHalf = false;
    // Parameter lookups are string searches: resolve them once.
    const SceGxmProgramParameter *drawMapping = nullptr, *meshMapping = nullptr, *drawParams = nullptr,
        *stripDepth = nullptr, *stripSettings = nullptr, *filterInfo = nullptr, *remapRect = nullptr,
        *remapControls = nullptr;
    SceGxmTexture white{}, ramp{};
    uint16_t* indices = nullptr;
    bool separable = true, halfBloom = false, halfVertical = true, compactBloom = true;
    // Self-test switches (Renderer::Force) and per-frame counters.
    int force = 0, normalForce = 0;
    bool measuring = false;
    // Offscreen replay only. Zero the clip-space XY mapping after the
    // usual vertex work. Keep depth, uniforms, passes and merge decisions.
    enum Geometry { Normal, Collapse, FirstTriangle, RigidPosition, Position, CollapsePosition } geometry = Normal;
    bool collapse() const {
        return geometry == Collapse || geometry == FirstTriangle || geometry == CollapsePosition;
    }
    bool positionOnly(bool skin) const {
        return force == ForceConst && (geometry == Position || geometry == CollapsePosition ||
                                      (geometry == RigidPosition && !skin));
    }
    unsigned replayCount(unsigned n) const {
        return geometry == FirstTriangle ? std::min(n, 3u) : n;
    }
    unsigned discardDraws = 0;
    // Self-test: replay only one class of draws (DrawClass; 0 = all).
    int onlyClass = 0;  // negative excludes this class
    bool skipClass(int id) const {
        return onlyClass < 0 ? id == -onlyClass : onlyClass && id != onlyClass;
    }
    // Self-test statistics: why draws discard, the alpha tests seen.
    bool census = false;
    struct ClassStats {
        unsigned draws = 0, triangles = 0;
        void add(unsigned indices) {
            ++draws;
            triangles += indices / 3;
        }
    };
    std::array<ClassStats, 6> classes{};
    ClassStats blendedDualSecond{};
    unsigned scissorOnly = 0, alphaOnly = 0, both = 0, fogPasses = 0;
    std::map<std::tuple<int, int, int, int, int, int, int, int, int>, unsigned> alphaTests;
    std::map<unsigned, unsigned> programUse;
    std::map<std::string, unsigned> slimUse;
    struct MeshStats : ClassStats {
        unsigned vertices = 0, wideDraws = 0, twoSidedTriangles = 0;
    };
    std::map<int, MeshStats> meshProgramUse;
    // Untimed census only. Count distinct indices in each hardware draw,
    // including repeated passes. This is a lower bound on vertex invocations.
    void countMesh(int key, const void* elements, unsigned count, bool wide, CullMode cull) {
        auto& stats = meshProgramUse[key];
        stats.add(count);
        stats.wideDraws += wide;
        if (cull == CullMode::None) stats.twoSidedTriangles += count / 3;
        std::vector<uint32_t> indices(count);
        if (wide) std::copy_n(static_cast<const uint32_t*>(elements), count, indices.begin());
        else std::copy_n(static_cast<const uint16_t*>(elements), count, indices.begin());
        std::sort(indices.begin(), indices.end());
        stats.vertices += std::unique(indices.begin(), indices.end()) - indices.begin();
    }
    // [display] general_mesh_program / the self-test row: every mesh draw
    // with the general mesh.vp.
    bool generalMesh = false, normalGeneralMesh = false;
    bool keepTests = false;  // self-test control for redundant mesh alpha tests
    bool fullDual = false;  // self-test control using the original mv_* variant
    unsigned long long texels = 0;
    explicit State(SceGxmContext* context) : ctx(context), resources(ctx) {}
    ~State() {
        sceGxmFinish(ctx);
        if (patcher) {
            if (volumeProgram) sceGxmShaderPatcherReleaseVertexProgram(patcher, volumeProgram);
            if (volumeStage.id) sceGxmShaderPatcherUnregisterProgram(patcher, volumeStage.id);
            meshPrograms.release(patcher);
            mergedPrograms.release(patcher);
            for (auto& v : mergedFragments) v.release(patcher);
            pcMap.release(patcher);
            draw.release(patcher);
            for (auto& v : variants) v.release(patcher);
            for (auto& v : halfVariants) v.release(patcher);
            for (auto& v : fastVariants) v.release(patcher);
            for (auto& row : slimMesh)
                for (auto& v : row) v.release(patcher);
            layerProgram.release(patcher);
            for (auto* v : {&layerTest, &layerFlat, &slimLight, &slimClouds, &noPixel}) v->release(patcher);
            constProgram.release(patcher);
            for (auto* v : {&gammaProgram, &bloomMask, &bloomBlur, &copyProgram, &toneProgram}) v->release(patcher);
            remap.release(patcher);
            effect.release(patcher);
            strip.release(patcher);
            blur.release(patcher);
            blur5.release(patcher);
            sceGxmShaderPatcherDestroy(patcher);
        }
    }
    bool init() {
        SceGxmShaderPatcherParams p{};
        p.hostAllocCallback = [](void*, unsigned n) { return std::malloc(n); };
        p.hostFreeCallback = [](void*, void* ptr) { std::free(ptr); };
        p.bufferMemSize = 1024 * 1024;
        p.vertexUsseMemSize = 256 * 1024;
        p.fragmentUsseMemSize = 1024 * 1024;
        if (!buffer.init(p.bufferMemSize) ||
            !vp.init(p.vertexUsseMemSize, Memory::VertexCode, &p.vertexUsseOffset) ||
            !fp.init(p.fragmentUsseMemSize, Memory::FragmentCode, &p.fragmentUsseOffset) ||
            !fixed.init(64 * 2 + 64000 * 2 + 256 * 4)) {
            std::fprintf(stderr, "GXM renderer memory blocks failed\n");
            return false;
        }
        p.bufferMem = buffer.ptr;
        p.vertexUsseMem = vp.ptr;
        p.fragmentUsseMem = fp.ptr;
        const float triangle[] = {-1, 1, 0, 0, 3, 1, 2, 0, -1, -3, 0, 2};
        std::memcpy(fixed.ptr, triangle, sizeof triangle);
        auto* pixel = static_cast<uint8_t*>(fixed.ptr) + 64;
        std::memset(pixel, 128, 32);
        indices = reinterpret_cast<uint16_t*>(pixel + 64);
        std::iota(indices, indices + 64000, 0);
        // After the fixed index stream, still 64-byte aligned.
        auto* table = reinterpret_cast<uint32_t*>(indices + 64000);
        for (unsigned i = 0; i < 256; ++i)
            table[i] = PcGammaChannel(uint8_t(i)) * 0x01010101u;
        if (sceGxmTextureInitLinear(&ramp, table, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 256, 1, 1) < 0)
            return false;
        sceGxmTextureSetMinFilter(&ramp, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&ramp, SCE_GXM_TEXTURE_FILTER_POINT);
        auto step = [](bool ok, const char* what) {
            if (!ok) std::fprintf(stderr, "GXM renderer step failed: %s\n", what);
            return ok;
        };
        if (!(step(sceGxmTextureInitLinear(&white, pixel, SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, 1, 1, 1) >= 0, "white texture") &&
              step(sceGxmShaderPatcherCreate(&p, &patcher) >= 0, "shader patcher") &&
              step(meshPrograms.init(patcher), "mesh programs") &&
              step(mergedPrograms.init(patcher, true), "merged lightmap programs") &&
              step(draw.init(patcher, "app0:shaders/draw.vp.gxp", "app0:shaders/draw.fp.gxp", false), "draw programs") &&
              step(remap.init(patcher, "app0:shaders/remap.vp.gxp", "app0:shaders/remap.fp.gxp", true), "remap programs") &&
              step(effect.init(patcher, "app0:shaders/remap.vp.gxp", "app0:shaders/effect.fp.gxp", true), "effect programs") &&
              step(strip.init(patcher, "app0:shaders/strip.vp.gxp", "app0:shaders/strip.fp.gxp", true), "strip programs") &&
              step(blur.init(patcher, "app0:shaders/blur.vp.gxp", "app0:shaders/blur.fp.gxp", true), "blur programs") &&
              step(blur5.init(patcher, "app0:shaders/blur5.vp.gxp", "app0:shaders/blur5.fp.gxp", true), "half-size blur programs")))
            return false;
        drawMapping = draw.vs.param("mapping");
        meshMapping = meshPrograms.vs().param("mapping");
        drawParams = draw.fs.param("params");
        draw.main.params = drawParams;
        for (unsigned i = 0; i < variants.size(); ++i) {
            auto file = "app0:shaders/" + variant::name(i) + ".fp.gxp";
            if (!step(variants[i].fs.load(patcher, file.c_str()), file.c_str())) return false;
            variants[i].params = variants[i].fs.param("params");
            if (!step(variants[i].params != nullptr, "variant parameters")) return false;
            if (!variant::hasHalf(i)) continue;
            file = "app0:shaders/" + variant::name(i) + "h.fp.gxp";
            if (!step(halfVariants[i].fs.load(patcher, file.c_str()), file.c_str())) return false;
            halfVariants[i].params = halfVariants[i].fs.param("params");
            if (!step(halfVariants[i].params != nullptr, "variant parameters")) return false;
        }
        for (unsigned i = 0; i < fastVariants.size(); ++i) {
            auto file = "app0:shaders/" + fastvariant::name(i) + ".fp.gxp";
            if (!step(fastVariants[i].fs.load(patcher, file.c_str()), file.c_str())) return false;
            fastVariants[i].params = fastVariants[i].fs.param("f");
            if (!step(fastVariants[i].params != nullptr, "short program parameters")) return false;
        }
        for (unsigned fog = 0; fog < 2; ++fog)
            for (unsigned kind = 0; kind < 4; ++kind)
                if (!slimMesh[fog][kind].load(patcher, "sl_" + std::to_string(fog) + std::to_string(kind), "f")) return false;
        if (!step(layerProgram.init(patcher, "app0:shaders/layer.vp.gxp", "app0:shaders/layer.fp.gxp", false), "layer programs") ||
            !layerTest.load(patcher, "layertest", "f") || !layerFlat.load(patcher, "layerflat") ||
            !noPixel.load(patcher, "layerflat") ||
            !slimLight.load(patcher, "slimlight", "f") || !slimClouds.load(patcher, "slimclouds", "f")) return false;
        layerProgram.main.name = "layer";
        noPixel.name = "none";
        layerMapping = layerProgram.vs.param("mapping");
        layerParams = layerProgram.vs.param("f");
        if (!step(layerMapping && layerParams, "layer parameters")) return false;
        for (unsigned i = 0; i < mergedFragments.size(); ++i) {
            char file[48];
            std::snprintf(file, sizeof file, "app0:shaders/lm_%u%u%u.fp.gxp", i / 16, i / 4 % 4, i % 4);
            if (!step(mergedFragments[i].fs.load(patcher, file), file)) return false;
            mergedFragments[i].params = mergedFragments[i].fs.param("f");
            if (!step(mergedFragments[i].params != nullptr, "merged program parameters")) return false;
        }
        if (!step(pcMap.fs.load(patcher, "app0:shaders/pcmap.fp.gxp"), "pcmap.fp")) return false;
        pcMap.params = pcMap.fs.param("f");
        if (!step(pcMap.params != nullptr, "PC lightmap parameters")) return false;
        if (!step(constProgram.fs.load(patcher, "app0:shaders/const.fp.gxp"), "const.fp")) return false;
        if (!step(gammaProgram.fs.load(patcher, "app0:shaders/gamma.fp.gxp"), "gamma.fp")) return false;
        if (!bloomMask.load(patcher, "bloommask") || !bloomBlur.load(patcher, "bloomblur", "weights") ||
            !copyProgram.load(patcher, "copy") || !toneProgram.load(patcher, "tone", "k")) return false;
        constProgram.params = constProgram.fs.param("f");
        stripDepth = strip.vs.param("depth");
        stripSettings = strip.fs.param("settings");
        filterInfo = effect.fs.param("filterInfo");
        remapRect = remap.fs.param("rect");
        remapControls = remap.fs.param("controls");
        return step(drawMapping && meshMapping && drawParams && stripDepth && stripSettings && filterInfo &&
                    remapRect && remapControls && blur.bindParameters() && blur5.bindParameters(), "program parameters");
    }
    // Valid only inside one geometry scene. Effects and the final resolve
    // install their own programs, stencil state and texture descriptors.
    struct GeometryState {
        struct Binding {
            TextureId id = 0;
            SamplerDesc sampler;
            bool valid = false, top = false;
        } unit[2];
        SceGxmVertexProgram* vertex = nullptr;
        SceGxmFragmentProgram* fragment = nullptr;
        bool rasterValid = false, write = false;
        CompareOp depth = CompareOp::Always;
        CullMode cull = CullMode::None;
        StencilMode stencil = StencilMode::Off;
        bool twoSided = false;
        // The display-list draws' region clip and viewport (submit). Any
        // other setter is followed by `bound = {}` before the next draw.
        bool viewValid = false;
        int clip[4]{};
        Viewport view{};
        DrawView drawView;
    } bound;

    // Keep the viewport and region clip in absolute coordinates even
    // when their local mapping is shared by two players.
    size_t clippedWorldEnd = 0;
    void bindView(Viewport view) {
        const auto& v = bound.drawView;
        // Keep projection, shader selection and partial scissors unchanged.
        const int crop = WorldTileInset(currentDraw, clippedWorldEnd, !v.top && v.bottom == view.height);
        const int clip[4] = {view.x + v.left, view.y + v.top + crop, view.x + v.right - 1, view.y + v.bottom - 1 - crop};
        const bool sameView = bound.viewValid && bound.view.x == view.x && bound.view.y == view.y &&
                              bound.view.width == view.width && bound.view.height == view.height;
        if (!sameView || !std::equal(clip, clip + 4, bound.clip)) {
            sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_OUTSIDE, clip[0], clip[1], clip[2], clip[3]);
            std::copy(clip, clip + 4, bound.clip);
        }
        if (!sameView) {
            sceGxmSetViewport(ctx, view.x + view.width * .5f, view.width * .5f,
                              view.y + view.height * .5f, view.height * -.5f, 0, 1);
            bound.viewValid = true;
            bound.view = view;
        }
    }

    bool setMapping(const SceGxmProgramParameter* param, const float* layer = nullptr) {
        static constexpr float zero[4]{};
        const auto* values = collapse() ? zero : bound.drawView.mapping.data();
        void* buf;
        return sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0 &&
               sceGxmSetUniformDataF(buf, param, 0, 4, values) >= 0 &&
               (!layer || sceGxmSetUniformDataF(buf, layerParams, 0, 12, layer) >= 0);
    }

    // A shadow volume's two stencil passes (Increment on the faces its
    // first pass keeps, Decrement on the others) as one two-sided draw:
    // the count is the same modulo 32 in any order (wrapping operations).
    bool volumePair = false, contextTwoSided = false;
    // A draw that writes no colour and drops no pixel: no pixel program runs.
    bool stencilOnly = false, contextStencilOnly = false;
    void state(const DrawState& s, bool writeZ, bool equal = false) {
        if (stencilOnly != contextStencilOnly) {
            const auto mode = stencilOnly ? SCE_GXM_FRAGMENT_PROGRAM_DISABLED : SCE_GXM_FRAGMENT_PROGRAM_ENABLED;
            sceGxmSetFrontFragmentProgramEnable(ctx, mode);
            sceGxmSetBackFragmentProgramEnable(ctx, mode);
            contextStencilOnly = stencilOnly;
        }
        const auto testDepth = equal ? CompareOp::Equal : s.depthTest;
        if (bound.rasterValid && bound.depth == testDepth && bound.write == writeZ &&
            bound.cull == s.cull && bound.stencil == s.stencil && bound.twoSided == volumePair) return;
        bound.rasterValid = true;
        bound.depth = testDepth;
        bound.write = writeZ;
        bound.cull = s.cull;
        bound.stencil = s.stencil;
        // `bound = {}` forgets the raster state, not the context's mode.
        if (volumePair != contextTwoSided)
            sceGxmSetTwoSidedEnable(ctx, volumePair ? SCE_GXM_TWO_SIDED_ENABLED : SCE_GXM_TWO_SIDED_DISABLED);
        contextTwoSided = bound.twoSided = volumePair;
        constexpr SceGxmDepthFunc depth[] = {SCE_GXM_DEPTH_FUNC_NEVER, SCE_GXM_DEPTH_FUNC_ALWAYS,
            SCE_GXM_DEPTH_FUNC_LESS, SCE_GXM_DEPTH_FUNC_LESS_EQUAL, SCE_GXM_DEPTH_FUNC_EQUAL,
            SCE_GXM_DEPTH_FUNC_GREATER_EQUAL, SCE_GXM_DEPTH_FUNC_GREATER, SCE_GXM_DEPTH_FUNC_NOT_EQUAL};
        sceGxmSetFrontDepthFunc(ctx, depth[int(testDepth)]);
        sceGxmSetFrontDepthWriteEnable(ctx, writeZ ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
        sceGxmSetCullMode(ctx, s.cull == CullMode::None ? SCE_GXM_CULL_NONE :
                             s.cull == CullMode::Back ? SCE_GXM_CULL_CW : SCE_GXM_CULL_CCW);
        constexpr SceGxmStencilOp ops[] = {SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_REPLACE,
            SCE_GXM_STENCIL_OP_INCR_WRAP, SCE_GXM_STENCIL_OP_DECR_WRAP, SCE_GXM_STENCIL_OP_KEEP};
        bool test = s.stencil == StencilMode::TestShadow;
        sceGxmSetFrontStencilRef(ctx, test ? 16 : 15);
        sceGxmSetFrontStencilFunc(ctx, test ? SCE_GXM_STENCIL_FUNC_EQUAL : SCE_GXM_STENCIL_FUNC_ALWAYS,
            SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, ops[int(s.stencil)], 16, 31);
        if (volumePair) {
            // The Increment pass culls clockwise triangles (SCE_GXM_CULL_CW), so the counter-clockwise ones
            // take the increment. GXM's front faces are the clockwise ones (console: pictures equal to the
            // two-draw form only this way round), so the back state increments.
            sceGxmSetCullMode(ctx, SCE_GXM_CULL_NONE);
            sceGxmSetBackDepthFunc(ctx, depth[int(testDepth)]);
            sceGxmSetBackDepthWriteEnable(ctx, writeZ ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
            sceGxmSetBackStencilRef(ctx, 15);
            sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                twoSidedFrontCCW ? SCE_GXM_STENCIL_OP_INCR_WRAP : SCE_GXM_STENCIL_OP_DECR_WRAP, 16, 31);
            sceGxmSetBackStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                twoSidedFrontCCW ? SCE_GXM_STENCIL_OP_DECR_WRAP : SCE_GXM_STENCIL_OP_INCR_WRAP, 16, 31);
        }
    }
    bool twoSidedFrontCCW = false, twoSidedVolumes = true;
    Texture sceneColour;
    const Texture* textureFor(TextureId id) const {
        return id == kSceneColour ? &sceneColour : resources.texture(id);
    }
    // `top`: every pixel reads the first level magnified (TopLevelOnly).
    void bind(unsigned unit, TextureId id, const SamplerDesc& sampler, bool top = false) {
        auto& last = bound.unit[unit];
        if (last.valid && last.id == id && (!id || (last.sampler == sampler && last.top == top))) return;
        last = {id, sampler, true, top};
        auto* t = force == ForceWhite ? nullptr : textureFor(id);
        SceGxmTexture texture = t ? t->handle : white;
        auto wrap = [](Wrap w) { return w == Wrap::Repeat ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP; };
        sceGxmTextureSetUAddrMode(&texture, wrap(sampler.wrapU));
        sceGxmTextureSetVAddrMode(&texture, wrap(sampler.wrapV));
        if (top && sceGxmTextureGetMipmapCount(&texture) > 1) sceGxmTextureSetMipmapCount(&texture, 1);
        const auto minimum = top ? sampler.mag : sampler.min;
        sceGxmTextureSetMinFilter(&texture, minimum == Filter::Linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&texture, sampler.mag == Filter::Linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMipFilter(&texture, sampler.mipLinear ? SCE_GXM_TEXTURE_MIP_FILTER_ENABLED : SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
        sceGxmSetFragmentTexture(ctx, unit, &texture);
    }
    // Whether every vertex of a display-list draw lies inside the scissor
    // rectangle (pixels of the view), so no pixel outside can be covered.
    static bool inside(const Vertex* data, unsigned count, bool lines, Viewport view, const FrameLayout& l, float ax,
                       int left, int top, int right, int bottom) {
        if (!data || count > 4096) return false;
        const float margin = lines ? 1.f : 0.f;
        const float x0 = left + margin, x1 = right - margin, y0 = top + margin, y1 = bottom - margin;
        for (unsigned i = 0; i < count; ++i) {
            const auto& v = data[i];
            if (!(v.w > 0)) return false;
            const float x = l.scaleX * (v.x / v.w + ax - 319.5f) + view.width * .5f;
            const float y = l.scaleY * (v.y / v.w - 223.5f) + view.height * .5f;
            if (!(x >= x0 && x <= x1 && y >= y0 && y <= y1)) return false;
        }
        return true;
    }
    // The specialised mesh vertex program for every object a mesh draw
    // indexes: one kind, skinning / fog / point lights if any object
    // needs them, no lighting code when every object is unlit. 0 is the
    // general mesh.vp (kinds differ, or the self-test's A/B row).
    struct MeshKey {
        int program;
        const void* colours;
        // Colours whose alpha stays at or below 128 leave the program so.
        bool dim;
        MeshKey(int index = 0, const void* stream = nullptr, bool dim = false)
            : program(index), colours(stream), dim(dim) {}
    };
    MeshKey meshKey(const MeshDrawRef& ref, const Mesh& mesh, const DrawState& state) const {
        if (generalMesh || !hostUniforms || ref.uniform + uint64_t(ref.objects) > hostUniformCount) return 0;
        int kind = -1;
        bool simple = !fullDual, depth = clipFogDepth;
        const bool single = mesh.stride == PaletteStream::stride;
        bool covered = !single && state.fog && state.combine == TextureCombine::Standard && mesh.stride != sizeof(MeshVertex);
        bool skin = false, fog = false, points = false, lit = false, dim = true;
        for (uint32_t j = 0; j < std::max(1u, ref.objects); ++j) {
            const auto& u = hostUniforms[ref.uniform + j];
            dim = dim && DimMaterial(u.source->material[3]);
            if (kind < 0) kind = u.mode[0];
            else if (kind != u.mode[0]) return 0;
            simple = simple && SimpleDual(u, single);
            if (simple) depth = depth && PerspectiveDepth(*u.source);
            covered = covered && simple && FullyFogged(*u.source, mesh.extent);
            skin |= (u.mode[2] & kMeshSkinned) != 0;
            fog |= (u.mode[2] & kMeshFog) != 0;
            points |= u.lights[1] > 0;
            lit |= (u.mode[2] & kMeshUnlit) == 0;
        }
        if (simple) {
            if (single) return {meshvariant::single, nullptr, dim};
            if (covered) return {meshvariant::fogDual, nullptr, dim};
            if (mesh.hasLighting) {
                if (auto* stream = resources.lighting(ref, hostUniforms + ref.uniform))
                    return {depth ? meshvariant::prelitW : meshvariant::prelit, stream, dim};
            }
            return {meshvariant::dual, nullptr, dim};
        }
        const int light = points ? 2 : lit || kind == kMeshLightmap ? 1 : 0;
        if (kind == kMeshShadow) return skin || fog || points ? 0 : meshvariant::index(3, 0, 1, 0);
        return {meshvariant::valid(kind, skin, light, fog) ? meshvariant::index(kind, skin, light, fog) : 0, nullptr, dim};
    }
    // No vertex colour of a mesh draw leaves the program above 128.
    bool dimColours(const MeshDrawRef& ref, const Mesh& colours) const {
        if (colours.maxColour > 128) return false;
        for (uint32_t j = 0; j < ref.objects; ++j) {
            const auto& u = hostUniforms[ref.uniform + j];
            // additive counts in the lit programs only
            if ((u.mode[2] & kMeshLightOnly) || (u.mode[2] & (kMeshUnlit | kMeshAdditive)) == kMeshAdditive) return false;
            for (int i = 0; i < 3; ++i)
                if (!DimMaterial(u.source->material[i])) return false;
        }
        return true;
    }
    std::vector<MeshKey> meshKeys;
    std::vector<MeshDrawRef> lightingMisses;
    size_t firstKey = 0;
    // A display-list triangle draw that reaches outside its scissor,
    // clipped on the CPU to the scissor rectangle (pixels of the view) so
    // it needs no discard: GXM's region clip works on whole tiles. Only
    // where the result is the same picture: one w for every vertex (the
    // 2D paths; attributes then interpolate affinely in both spaces) and
    // one colour and fog byte per triangle (no new byte values). The
    // output goes to this frame's clip area; false keeps the discard.
    bool clipToScissor(const Vertex* host, unsigned count, Viewport view, const FrameLayout& l, float ax,
                       int left, int top, int right, int bottom, const Vertex*& out, unsigned& outCount) {
        if (!clipOn || !host || !clipArea || count % 3 || count > 4096) return false;
        const float w = host[0].w;
        if (!(w > 0)) return false;
        auto px = [&](const Vertex& v) { return l.scaleX * (v.x / w + ax - 319.5f) + view.width * .5f; };
        auto py = [&](const Vertex& v) { return l.scaleY * (v.y / w - 223.5f) + view.height * .5f; };
        auto same = [](const Vertex& a, const Vertex& b) {
            return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a && a.fog == b.fog;
        };
        for (unsigned i = 0; i < count; ++i)
            if (host[i].w != w || (i % 3 && !same(host[i], host[i - i % 3]))) return false;
        // Sutherland-Hodgman against the four edges, in screen pixels.
        struct P { Vertex v; float x, y; };
        thread_local std::vector<Vertex> result;
        result.clear();
        for (unsigned t = 0; t < count; t += 3) {
            P poly[9], next[9];
            unsigned n = 3;
            for (unsigned k = 0; k < 3; ++k) poly[k] = {host[t + k], px(host[t + k]), py(host[t + k])};
            for (int edge = 0; edge < 4 && n; ++edge) {
                auto dist = [&](const P& p) {
                    return edge == 0 ? p.x - left : edge == 1 ? right - p.x : edge == 2 ? p.y - top : bottom - p.y;
                };
                unsigned m = 0;
                for (unsigned k = 0; k < n; ++k) {
                    const P& a = poly[k];
                    const P& b = poly[(k + 1) % n];
                    const float da = dist(a), db = dist(b);
                    if (da >= 0) next[m++] = a;
                    if ((da >= 0) != (db >= 0)) {
                        const float f = da / (da - db);
                        P c = a;
                        auto mix = [f](float u, float v) { return u + (v - u) * f; };
                        c.v.x = mix(a.v.x, b.v.x);
                        c.v.y = mix(a.v.y, b.v.y);
                        c.v.z = mix(a.v.z, b.v.z);
                        c.v.s = mix(a.v.s, b.v.s);
                        c.v.t = mix(a.v.t, b.v.t);
                        c.v.q = mix(a.v.q, b.v.q);
                        c.x = px(c.v);
                        c.y = py(c.v);
                        next[m++] = c;
                    }
                }
                n = m;
                std::copy(next, next + m, poly);
            }
            for (unsigned k = 1; k + 1 < n; ++k) {
                result.push_back(poly[0].v);
                result.push_back(poly[k].v);
                result.push_back(poly[k + 1].v);
            }
        }
        if (clipUsed + result.size() > clipLimit) return false;
        out = clipArea + clipUsed;
        std::copy(result.begin(), result.end(), clipArea + clipUsed);
        clipUsed += result.size();
        outCount = unsigned(result.size());
        ++clippedDraws;
        return true;
    }
    // Self-test classes of draws (onlyClass): 1 opaque mesh draws, 2 mesh
    // draws with discard, 3 blended mesh draws, 4 display-list draws, 5
    // stencil (shadow volume) draws.
    static int drawClass(bool mesh, const DrawState& s, bool discard, bool blend) {
        if (s.stencil != StencilMode::Off) return 5;
        if (!mesh) return 4;
        return discard ? 2 : blend ? 3 : 1;
    }
    // The short programs' parameters (fast.fp.in). `rgbScale` / `alphaScale`:
    // the texel's GS range (248 / 128 for 16-bit textures); `constantAlpha`
    // >= 0 replaces the output alpha (the constant-factor RGB pass).
    static void fastParams(float* f, const DrawState& s, variant::Function function, bool discard, CompareOp test,
                           bool invert, float constantAlpha, float rgbScale, float alphaScale) {
        std::fill(f, f + 24, 0.f);
        constexpr float bias = -0.499f / 255;
        const bool product = function == variant::Modulate || function == variant::Highlight;
        if (product) {
            f[0] = f[1] = f[2] = rgbScale / 128;
            f[3] = s.fog ? 0 : bias;
        } else if (function == variant::Decal) {
            f[0] = rgbScale / 255;
        }
        const bool texAlpha = function != variant::None && s.texAlpha;
        const bool sum = s.texFunc == TexFunc::Highlight;  // T.a + C.a (Highlight2: T.a)
        if (discard) {
            // Exact bytes: a = floor(Ca * x + Ta * (y + Ca * w)), Ta = round(t.a * z)
            f[4] = !texAlpha || (function == variant::Highlight && sum) ? 1 : 0;
            f[5] = texAlpha && function != variant::Modulate ? 1 : 0;
            f[6] = alphaScale;
            f[7] = texAlpha && function == variant::Modulate ? 1.f / 128 : 0;
            // Keep where v = a * x + |a - ref| * y + z >= 0 (half-integer margins).
            const float ref = s.alphaRef;
            float sx = 0, e = 0, o = 1;
            switch (test) {
            case CompareOp::Never: o = -1; break;
            case CompareOp::Always: o = 1; break;
            case CompareOp::Less: sx = -1; o = ref - .5f; break;
            case CompareOp::LessOrEqual: sx = -1; o = ref + .5f; break;
            case CompareOp::Equal: e = -1; o = .5f; break;
            case CompareOp::GreaterOrEqual: sx = 1; o = .5f - ref; break;
            case CompareOp::Greater: sx = 1; o = -.5f - ref; break;
            case CompareOp::NotEqual: e = 1; o = -.5f; break;
            }
            const float sign = invert ? -1.f : 1.f;
            f[8] = sx * sign;
            f[9] = e * sign;
            f[10] = o * sign;
            f[11] = ref;
            f[17] = constantAlpha >= 0 ? 0 : 1.f / 128;
            f[18] = constantAlpha >= 0 ? constantAlpha : 0;
        } else if (constantAlpha >= 0) {
            f[6] = constantAlpha;
        } else if (!texAlpha) {
            f[4] = 255.f / 128;
        } else if (function == variant::Modulate) {
            f[6] = -0.499f / 128;
            f[7] = 255 * alphaScale / (128.f * 128);
        } else {
            f[4] = function == variant::Highlight && sum ? 255.f / 128 : 0;
            f[5] = alphaScale / 128;
        }
        for (int i = 0; i < 3; ++i) f[12 + i] = s.fogColour[i] / 256.f;
        f[15] = 255.f / 256;
        f[16] = bias;
        f[20] = s.lod.k;
        f[21] = s.lod.fixed ? 0 : s.lod.lScale;
        f[22] = s.lod.mipmap ? s.lod.maxLevel : 0;
    }
    // The sampling of the short and merged programs for a texture: 0 the
    // hardware's (derivative LOD, or one level whose two filters agree), 1
    // the original's LOD from w, 2 its nearest level.
    // Sampling of a short / merged program: 0 non-dependent read (one
    // level whose filters agree: no LOD to pick), 3 hardware LOD by a
    // dependent read, 1 / 2 the original's LOD (blended / nearest level).
    unsigned shortSampling(const DrawState& s, const Texture* t) const {
        const bool single = t && sceGxmTextureGetMipmapCount(&t->handle) <= 1 && s.sampler.min == s.sampler.mag;
        if (single) return dependentReads ? 3 : 0;
        if (s.lod.gradients) return 3;
        return s.lod.nearestLevel ? 2 : 1;
    }
    // The lightmap shading's three passes d[0..2] as one opaque draw
    // (render/lightmap_merge.h, lmerge.fp.in). `drawn` false: the caller
    // draws the three passes.
    bool submitLightmap(const Draw* d, Viewport view, float aspect, bool& drawn, bool rgb = false) {
        drawn = false;
        if (!fast || (force != ForceNone && force != ForceWhite && force != ForceConst) || generalMesh || !hostUniforms) return true;
        const DrawState &s0 = d[0].state, &s1 = d[1].state, &s2 = d[2].state;
        const MeshDrawRef& ref = d[0].mesh;
        const auto* mesh = resources.mesh(ref.geometry);
        const auto* colours = resources.mesh(ref.colours);
        const auto* tex = resources.texture(s0.texture);
        const auto* lm = resources.texture(s1.texture);
        if (!mesh || !colours || !mesh->indices || !tex || !lm) return true;
        if (ref.uniform + uint64_t(std::max(1u, ref.objects)) > hostUniformCount) return true;
        auto& v = bound.drawView;
        v.update(view, s0, aspect);
        if (v.left || v.top || v.right != view.width || v.bottom != view.height) return true;
        drawn = true;
        if (skipClass(1)) return true;
        bindView(view);
        // The vertex program: skinning, point lights, fog if any object needs them.
        bool skin = false, points = false, fogged = false;
        for (uint32_t j = 0; j < std::max(1u, ref.objects); ++j) {
            const auto& u = hostUniforms[ref.uniform + j];
            skin |= (u.mode[2] & kMeshSkinned) != 0;
            fogged |= (u.mode[2] & kMeshFog) != 0;
            points |= u.lights[1] > 0;
        }
        const int key = int(skin) * 4 + int(points) * 2 + int(fogged);
        const bool wide = mesh->format == SCE_GXM_INDEX_FORMAT_U32;
        const bool pos = positionOnly(mesh->stride == sizeof(MeshVertex) || mesh->stride == PaletteStream::stride);
        auto& programs = pos ? meshPrograms : mergedPrograms;
        const int program = pos ? meshvariant::position : key;
        auto* vertex = programs.get(patcher, program, mesh->stride, wide);
        if (!vertex) {
            drawn = false;
            return true;
        }
        if (bound.vertex != vertex) {
            sceGxmSetVertexProgram(ctx, vertex);
            bound.vertex = vertex;
        }
        if (!setMapping(programs.programs[program].mapping)) return false;
        void* buf;
        const auto& host = hostUniforms[ref.uniform];
        const auto* u = uniforms + ref.uniform;
        const auto* bones = palette + ((host.mode[2] & kMeshSkinned) ? host.mode[3] * 16 : 0);
        if (sceGxmSetVertexUniformBuffer(ctx, 0, u - host.lights[2]) < 0 ||
            sceGxmSetVertexUniformBuffer(ctx, 1, bones) < 0 ||
            sceGxmSetVertexStream(ctx, 0, mesh->vertices) < 0 ||
            sceGxmSetVertexStream(ctx, 1, colours->vertices) < 0) return false;
        // The slim program reads both textures directly. The last pass's
        // alpha is the frame's, and it has no material.
        const bool top0 = TopLevelOnly(s0), top1 = TopLevelOnly(s1);
        const bool slim = (slimPrograms & SlimLightmaps) && force == ForceNone && !rgb && !dependentReads &&
            s1.texAlpha && s2.texAlpha && (top0 || !shortSampling(s0, tex)) && (top1 || !shortSampling(s1, lm)) &&
            colours->maxAlpha * tex->maxAlpha < 254 * 128;
        bind(0, s0.texture, s0.sampler, slim && top0);
        bind(1, s1.texture, s1.sampler, slim && top1);
        const unsigned index = (s2.fog ? 16 : 0) + shortSampling(s0, tex) * 4 + shortSampling(s1, lm);
        auto& fragment = slim ? slimLight : force == ForceConst ? constProgram : rgb ? pcMap : mergedFragments[index];
        auto* frag = fragment.get(patcher, programs.programs[program].vs.program(), BlendDesc{}, 15);
        if (!frag) return false;
        if (bound.fragment != frag) {
            sceGxmSetFragmentProgram(ctx, frag);
            bound.fragment = frag;
        }
        state(s0, s0.depthWrite);
        if (slim) {
            const auto f = SlimLightParams(s2, slimScale(tex), slimScale(lm), LightmapAddScale(s2.blend));
            if (census) ++slimUse[fragment.name];
            if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) < 0 ||
                sceGxmSetUniformDataF(buf, fragment.params, 0, f.size(), f.data()) < 0) return false;
        }
        auto scales = [](const Texture* t, float& rgb, float& alpha) {
            rgb = t->bits == 16 ? 248.f : 255.f;
            alpha = t->bits == 16 || t->fullAlpha ? 128.f : 255.f;
        };
        float rgb0, alpha0, rgb1, alpha1;
        scales(tex, rgb0, alpha0);
        scales(lm, rgb1, alpha1);
        float p0[24], p1[24], p2[24], f[28] = {};
        fastParams(p0, s0, variant::Modulate, false, CompareOp::Always, false, -1, rgb0, alpha0);
        fastParams(p1, s1, variant::Modulate, false, CompareOp::Always, false, -1, rgb1, alpha1);
        fastParams(p2, s2, variant::Modulate, false, CompareOp::Always, false, -1, rgb0, alpha0);
        std::copy(p0, p0 + 3, f);
        f[3] = -0.499f / 255;
        std::copy(p1 + 4, p1 + 8, f + 4);
        std::copy(p2, p2 + 3, f + 8);
        f[11] = LightmapAddScale(s2.blend);
        std::copy(p2 + 12, p2 + 16, f + 12);
        std::copy(p2 + 4, p2 + 8, f + 16);
        std::copy(p0 + 20, p0 + 23, f + 20);
        std::copy(p1 + 20, p1 + 23, f + 24);
        if (rgb) {
            f[4] = rgb1 / 255.f;
            f[5] = float(s2.fog);
        }
        if (!slim && (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) < 0 ||
                      sceGxmSetUniformDataF(buf, fragment.params, 0, force == ForceConst ? 24 : rgb ? 20 : 28, f) < 0)) return false;
        for (unsigned start = 0; start < ref.indexCount; start += 63996) {
            const void* elements = static_cast<const uint8_t*>(mesh->indices) + (ref.firstIndex + start) * (wide ? 4 : 2);
            const unsigned n = std::min(63996u, ref.indexCount - start);
            if (census) {
                classes[1].add(n);
                countMesh(meshvariant::count + key, elements, n, wide, s0.cull);
            }
            if (sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, wide ? SCE_GXM_INDEX_FORMAT_U32 : SCE_GXM_INDEX_FORMAT_U16,
                           elements, replayCount(n)) < 0) return false;
        }
        ++mergedDraws;
        return true;
    }
    // One draw with a slim program (gxm_slim.h). `pixel` null: it keeps the
    // earlier programs.
    struct SlimDraw {
        Fragment* pixel = nullptr;
        bool layer = false;  // layer.vp instead of draw.vp
        bool discard = false, keepAlpha = false;
        BlendDesc blend;
        std::array<float, 20> f{};
        unsigned floats = 0;  // of f
        std::array<float, 12> vertex{};
    };
    static SlimScale slimScale(const Texture* t) {
        const bool packed = t->bits == 16;
        return {packed ? 248.f : 255.f, packed || t->fullAlpha ? 128.f : 255.f};
    }
    // `list`: the vertices of a display-list draw, null for a mesh.
    // `alpha`: the highest vertex alpha, `canFail`: of the alpha test.
    SlimDraw slimDraw(const DrawState& s, const BlendDesc& b, const AlphaTestPlan& plan, const Texture* tex,
                      bool canFail, unsigned alpha, const ListRange* list) {
        SlimDraw d;
        const float highest = tex ? alpha * tex->maxAlpha / 128.f : alpha;
        const auto kind = SlimKind(s, plan, canFail, highest);
        if (kind == SlimAlpha::Not) return d;
        // A constant source factor over a full-strength frame is part of the colour.
        const bool constant = b.enable && (b.src >= BlendFactor::Constant || b.dst >= BlendFactor::Constant);
        if (constant && (!list || b.src != BlendFactor::Constant || b.dst != BlendFactor::One)) return d;
        const float factor = constant ? b.constant : 1.f;
        d.blend = b;
        if (constant) d.blend.src = BlendFactor::One;
        d.discard = kind == SlimAlpha::Discard;
        d.keepAlpha = kind == SlimAlpha::Zero;
        const SlimScale scale = tex ? slimScale(tex) : SlimScale(128, 128);
        const bool even = highest <= 128 || (!tex && list && list->low == list->high);
        if (list && !d.discard && (tex ? kind == SlimAlpha::Zero || even : even && !canFail) &&
            !(tex && s.fog && list->bright)) {
            const auto fold = LayerParams(s, tex != nullptr, kind, scale, factor);
            d.layer = true;
            d.vertex = fold.vertex;
            d.pixel = !tex ? &layerFlat : kind == SlimAlpha::Zero ? &layerTest : &layerProgram.main;
            if (kind == SlimAlpha::Zero) {
                std::copy(fold.test.begin(), fold.test.end(), d.f.begin());
                d.floats = 4;
            }
        } else if (tex && !constant) {
            d.pixel = &slimMesh[s.fog][int(kind)];
            d.f = SlimParams(s, kind, scale);
            d.floats = 20;
        }
        return d;
    }
    // `elements` / `elementCount`: an indexed display-list draw (16-bit
    // indices into the `count` vertices at `data`).
    bool submit(const DrawState& s, const Vertex* data, unsigned count, bool lines,
                Viewport view, float aspect, const MeshDrawRef* ref = nullptr, const Vertex* host = nullptr,
                const uint16_t* elements = nullptr, unsigned elementCount = 0, const Draw* volume = nullptr) {
        auto& v = bound.drawView;
        v.update(view, s, aspect);
        const int left = v.left, top = v.top, right = v.right, bottom = v.bottom;
        if (left >= right || top >= bottom) return true;
        bindView(view);
        const auto& l = v.layout;
        const float ax = v.offset;
        const auto* mesh = ref ? resources.mesh(ref->geometry) : nullptr;
        const auto* colours = ref ? resources.mesh(ref->colours) : nullptr;
        if (ref && (!mesh || !colours || !mesh->indices)) return false;
        const bool wide = mesh && mesh->format == SCE_GXM_INDEX_FORMAT_U32;
        int meshProgram = 0;
        bool dim = false;
        const void* litStream = nullptr;
        auto bindVertex = [&](SceGxmVertexProgram* vertex, const SceGxmProgramParameter* mapping, const float* constants = nullptr) {
            if (bound.vertex != vertex) {
                sceGxmSetVertexProgram(ctx, vertex);
                bound.vertex = vertex;
            }
            return setMapping(mapping, constants);
        };
        void* buf;
        if (mesh) {
            const unsigned skin = mesh->stride == sizeof(MeshVertex) || mesh->stride == PaletteStream::stride;
            const auto key = positionOnly(skin) ? MeshKey(meshvariant::position) :
                currentDraw >= firstKey ? meshKeys[currentDraw] : meshKey(*ref, *mesh, s);
            meshProgram = key.program;
            litStream = key.colours;
            dim = key.dim && colours->maxAlpha <= 128;
            if (meshProgram == meshvariant::dual && mesh->hasLighting && ref->objects > 1 && !ref->layer &&
                !hostUniforms[ref->uniform].mode[1] && !hostUniforms[ref->uniform].lights[2])
                lightingMisses.push_back(*ref);
            auto* vertex = meshPrograms.get(patcher, meshProgram, mesh->stride, wide);
            if (!vertex) {
                meshProgram = 0;
                vertex = meshPrograms.get(patcher, 0, mesh->stride, wide);
            }
            if (!bindVertex(vertex, meshPrograms.programs[meshProgram].mapping)) return false;
            // Read the fields from the cached host copy: the ring is uncached.
            if (ref->uniform + uint64_t(ref->objects) > hostUniformCount) return false;
            const auto& host = hostUniforms[ref->uniform];
            const auto* u = uniforms + ref->uniform;
            if (ref->layer) {
                // Keep every binding live until the ring slot retires.
                // Never patch the base block already submitted to GXM.
                u = extraLayers;
                for (unsigned j = 0; j < ref->objects; ++j) {
                    auto layer = hostUniforms[ref->uniform + j];
                    layer.mode[1] = int(ref->layer);
                    layer.write(*extraLayers++, true);
                }
            }
            const auto* bones = palette + ((host.mode[2] & kMeshSkinned) ? host.mode[3] * 16 : 0);
            const auto* rgba = (meshProgram == meshvariant::prelit || meshProgram == meshvariant::prelitW) ? litStream : colours->vertices;
            if (sceGxmSetVertexUniformBuffer(ctx, 0, u - host.lights[2]) < 0 ||
                sceGxmSetVertexUniformBuffer(ctx, 1, bones) < 0 ||
                sceGxmSetVertexStream(ctx, 0, mesh->vertices) < 0 ||
                sceGxmSetVertexStream(ctx, 1, rgba) < 0) return false;
        }
        const auto* tex = textureFor(s.texture);
        const auto* layer = resources.texture(s.secondTexture);
        // GXM normalizes 1555 to [0,1]. Restore CompactTexture's original
        // GS channel ranges before texture functions and alpha testing.
        const bool packed = tex && tex->bits == 16;
        const bool packedLayer = layer && layer->bits == 16;
        auto b = s.blend;
        // Unit FIX occurs on opaque layers too. Native factors keep colour,
        // depth and the bloom marker together in a single submission.
        if (b.constant == 1.f) {
            for (auto* factor : {&b.src, &b.dst}) {
                if (*factor == BlendFactor::Constant) *factor = BlendFactor::One;
                else if (*factor == BlendFactor::OneMinusConstant) *factor = BlendFactor::Zero;
            }
        }
        if ((slimPrograms & SlimOpaque) && Replaces(b)) b = {};
        const bool constant = b.enable && (b.src >= BlendFactor::Constant || b.dst >= BlendFactor::Constant);
        const auto plan = PlanAlphaTest(s.alphaTest, s.alphaFail, s.depthWrite, s.colourMask & 8);
        // GXM clips regions by whole tiles, so a draw that can reach
        // outside its scissor drops those pixels in the program. 2D
        // draws are clipped to the 4:3 frame but rarely leave it: test
        // their vertices here and keep discard-free programs (PowerVR
        // hidden-surface removal) for every draw that cannot lose a pixel.
        // The short programs read the texture at stq.xy: a display list
        // qualifies when Q is 1 at every vertex (the clipped copy keeps it).
        const auto range = !mesh && host && count <= 4096 ? ListRange({host, count}) : ListRange();
        const bool unitQ = range.unitQ;
        bool whole = (!left && !top && right == view.width && bottom == view.height) ||
                     (!mesh && inside(host, count, lines, view, l, ax, left, top, right, bottom));
        if (!whole && !mesh && !lines && !elements &&
            clipToScissor(host, count, view, l, ax, left, top, right, bottom, data, count)) {
            if (!count) return true;
            whole = true;
            host = nullptr;  // the clipped copy is GPU memory: no more CPU reads
        }
        // Keep the original order and attributes. Read only the host
        // list, never the uncached stream or the clip destination.
        if (cullFaintParticles && !mesh && !lines && !elements && host && tex && s.wide && whole && clipArea) {
            const unsigned kept = CullFaintTriangles(s, tex->maxAlpha, {host, count}, {clipArea + clipUsed, clipLimit - clipUsed});
            if (!kept) return true;
            if (kept < count) {
                data = clipArea + clipUsed;
                clipUsed += kept;
                count = kept;
            }
        }
        // Programs: the specialised variant for this state; the general
        // draw.fp for the self-test's legacy run.
        const auto function = !tex ? variant::None : s.combine != TextureCombine::Standard ? variant::Combine :
            s.texFunc == TexFunc::Modulate ? variant::Modulate : s.texFunc == TexFunc::Decal ? variant::Decal :
            variant::Highlight;
        const bool region = s.sampler.wrapU >= Wrap::RegionClamp || s.sampler.wrapV >= Wrap::RegionClamp;
        // Hardware sampling equals the exact path for derivative LOD, and
        // for a single level whose two filters agree (the LOD then only
        // picks between equal filters).
        const bool hardware = s.lod.gradients ||
            (tex && sceGxmTextureGetMipmapCount(&tex->handle) <= 1 && s.sampler.min == s.sampler.mag);
        const unsigned sample = region ? 2 : hardware ? 0 : 1;
        // The lowest alpha a pixel of this draw can have (0..255), for
        // tests like "alpha >= 0" or "alpha > 0" on opaque texels.
        unsigned lowAlpha = 0;
        if (plan.pass[0].test && (s.alphaTest == CompareOp::GreaterOrEqual || s.alphaTest == CompareOp::Greater))
            lowAlpha = LowestPixelAlpha(tex != nullptr, s.combine != TextureCombine::Standard, s.texFunc, s.texAlpha,
                                        range.low, tex ? tex->minAlpha : 0);
        // Both layered sky meshes provide (u, v, 1) and hardware gradients.
        // Keep the general program for other combines, region wraps and scissors.
        const bool sky = function == variant::Combine && mesh && shortPcSky && directPcUv && !dependentReads &&
                         !constant && ShortSky(s, layer != nullptr);
        bool useFast = fast && (force == ForceNone || force == ForceWhite) &&
                       (function != variant::Combine || sky) && !region && whole;
        unsigned fastSample = 0;
        if (useFast && function != variant::None) {
            if (sample == 0) {
                // a display list with Q other than 1 takes the dependent read (tex2Dproj)
                // PC mesh vertex programs emit (u, v, 1). Hardware LOD
                // can use those UVs directly, without a projective read.
                fastSample = mesh && s.lod.gradients && directPcUv && !dependentReads ? 0 : shortSampling(s, tex);
                if (fastSample == 0 && !mesh && !unitQ) fastSample = 3;
            } else {
                useFast = mesh != nullptr;
                fastSample = s.lod.nearestLevel ? 2 : 1;
            }
        }
        if (useFast && !(fastMask & (!mesh ? 4u : fastSample == 1 || fastSample == 2 ? 2u : 1u))) useFast = false;
        if (currentDraw < fastFirst || currentDraw >= fastLast) useFast = false;
        // The slim programs, and none at all where only the stencil counts.
        SlimDraw slim;
        bool noPixels = false, firstLevel = false;
        if (fast && force == ForceNone && fastMask == 7 && whole && plan.passes == 1 && !plan.pass[0].invert &&
            !generalMesh && currentDraw >= fastFirst && currentDraw < fastLast) {
            bool canFail = plan.pass[0].test && AlphaTestCanFail(s.alphaTest, s.alphaRef, lowAlpha);
            if (!s.colourMask) {
                noPixels = (slimPrograms & SlimStencil) && !canFail;
            } else if (sky) {
                if ((slimPrograms & SlimSky) && s.combine == TextureCombine::Clouds && gsClouds && dim &&
                    tex->maxAlpha <= 128 && layer->maxAlpha <= 128 && dimColours(*ref, *colours)) {
                    slim.pixel = &slimClouds;
                    slim.blend = b;
                    slim.blend.src = BlendFactor::One;  // the colour leaves premultiplied
                    const auto f = SlimCloudParams(slimScale(tex), slimScale(layer));
                    std::copy(f.begin(), f.end(), slim.f.begin());
                    slim.floats = f.size();
                }
            } else if (!volume && (slimPrograms & (mesh ? SlimMeshes : SlimLists))) {
                firstLevel = tex && TopLevelOnly(s);
                const bool read = function == variant::Modulate && s.texAlpha && !region && !dependentReads &&
                    (firstLevel || (s.lod.gradients ? !mesh || directPcUv : !shortSampling(s, tex)));
                if (mesh ? read : range.known && (!tex || (read && unitQ))) {
                    if (mesh && canFail && tex->minAlpha && colours->minAlpha)
                        canFail = AlphaTestCanFail(s.alphaTest, s.alphaRef,
                                                   MinModulatedAlpha(colours->minAlpha, tex->minAlpha,
                                                                     {hostUniforms + ref->uniform, ref->objects}));
                    slim = slimDraw(s, b, plan, tex, canFail, !mesh ? range.high : dim ? 128 : 255, mesh ? nullptr : &range);
                }
            }
        }
        if (!mesh) {
            if (!bindVertex(volume ? volumeProgram : slim.layer ? layerProgram.vertex : draw.vertex,
                            volume ? volumeMapping : slim.layer ? layerMapping : drawMapping,
                            slim.layer ? slim.vertex.data() : nullptr)) return false;
            if (volume && sceGxmSetVertexUniformBuffer(ctx, 0, volumeRows + volume->firstRow) < 0) return false;
        }
        auto emit = [&](bool discard) {
            if (elements) {
                if (census) classes[drawClass(false, s, discard, b.enable)].add(elementCount);
                const void* stream = volume ? static_cast<const void*>(volumeCorners + volume->first) : data;
                return sceGxmSetVertexStream(ctx, 0, stream) >= 0 &&
                       sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, elements,
                                  replayCount(elementCount)) >= 0;
            }
            for (unsigned start = 0; start < count; start += 63996) {
                const void* elements = indices;
                if (mesh) elements = static_cast<const uint8_t*>(mesh->indices) +
                    (ref->firstIndex + start) * (wide ? 4 : 2);
                else sceGxmSetVertexStream(ctx, 0, data + start);
                const unsigned n = std::min(63996u, count - start);
                if (census) {
                    const int category = drawClass(mesh != nullptr, s, discard, b.enable);
                    classes[category].add(lines ? 0 : n);
                    if (category == 3 && hostUniforms[ref->uniform].mode[0] == kMeshDual &&
                        (ref->layer ? ref->layer : hostUniforms[ref->uniform].mode[1]) == 1)
                        blendedDualSecond.add(n);
                    if (mesh) countMesh(meshProgram, elements, n, wide, s.cull);
                }
                if (sceGxmDraw(ctx, lines ? SCE_GXM_PRIMITIVE_LINES : SCE_GXM_PRIMITIVE_TRIANGLES,
                               wide ? SCE_GXM_INDEX_FORMAT_U32 : SCE_GXM_INDEX_FORMAT_U16, elements,
                               lines ? n : replayCount(n)) < 0) return false;
            }
            return true;
        };
        if (noPixels || slim.pixel) {
            if (skipClass(drawClass(mesh != nullptr, s, slim.discard, b.enable))) return true;
            discardDraws += slim.discard;
            auto& pixel = noPixels ? noPixel : *slim.pixel;
            if (census) ++slimUse[pixel.name];
            const unsigned mask = s.colourMask & ((plan.pass[0].writeRGB ? 7 : 0) | (plan.pass[0].writeA ? 8 : 0));
            auto* frag = pixel.get(patcher, (slim.layer ? layerProgram.vs : draw.vs).program(), slim.blend, mask, slim.keepAlpha);
            if (!frag) return false;
            if (bound.fragment != frag) {
                sceGxmSetFragmentProgram(ctx, frag);
                bound.fragment = frag;
            }
            if (slim.pixel && slim.pixel != &layerFlat) bind(0, s.texture, s.sampler, firstLevel);
            if (slim.pixel == &slimClouds) bind(1, s.secondTexture, s.sampler);
            stencilOnly = noPixels;
            state(s, plan.pass[0].writeZ);
            stencilOnly = false;
            if (slim.floats && (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) < 0 ||
                                sceGxmSetUniformDataF(buf, pixel.params, 0, slim.floats, slim.f.data()) < 0)) return false;
            return emit(slim.discard);
        }
        bind(0, s.texture, s.sampler);
        bind(1, s.secondTexture, s.sampler);
        for (int i = 0; i < plan.passes; ++i) {
            const auto& pass = plan.pass[i];
            const float test = pass.test ? float(s.alphaTest) : 1;
            const bool alphaDrops = pass.invert ? AlphaTestCanPass(CompareOp(int(test)), s.alphaRef)
                                                : AlphaTestCanFail(CompareOp(int(test)), s.alphaRef, lowAlpha);
            // solidplain keeps both rounded alpha bytes for blending.
            // Removing discard from cutout changed the fogged RGB by
            // one level on hardware. Only count those in the census.
            bool skipTest = false;
            if (alphaDrops && mesh && (!s.fog || census) && useFast && !fastSample && function == variant::Modulate &&
                s.texAlpha && !pass.invert && plan.passes == 1 && !keepTests && force == ForceNone &&
                (s.alphaTest == CompareOp::Greater || s.alphaTest == CompareOp::GreaterOrEqual)) {
                skipTest = ZeroAlphaPreservesTarget(s);
                if (!skipTest && tex->minAlpha && colours->minAlpha) {
                    const unsigned low = MinModulatedAlpha(colours->minAlpha, tex->minAlpha,
                                                           {hostUniforms + ref->uniform, ref->objects});
                    skipTest = !AlphaTestCanFail(s.alphaTest, s.alphaRef, low);
                }
                if (s.fog && skipTest) {
                    ++fogPasses;
                    skipTest = false;
                }
            }
            const bool discard = !whole || (alphaDrops && !skipTest && !(useFast && sky));
            const unsigned index = variant::index(discard, function, s.fog, function == variant::None ? 0 : sample);
            const unsigned chosen = force == ForceFlat ? variant::index(false, variant::None, false, 0) : index;
            unsigned fastIndex = fastvariant::index(discard, function, s.fog, fastSample);
            // cutout.fp keeps modulation, the half-step threshold and
            // output alpha from fastParams. Inverse and other tests
            // still need the general comparison.
            if (useFast && fastIndex == fastvariant::index(true, variant::Modulate, true, 0) &&
                s.texAlpha && !pass.invert && pass.test &&
                (s.alphaTest == CompareOp::Greater || s.alphaTest == CompareOp::GreaterOrEqual))
                fastIndex = fastvariant::cutout;
            if (skipTest) fastIndex = fastvariant::solidPlain;
            if (useFast && sky) fastIndex = s.combine == TextureCombine::Dome ? fastvariant::dome : fastvariant::clouds;
            if (skipClass(drawClass(mesh != nullptr, s, discard, b.enable))) continue;
            const bool shortLayout = useFast || force == ForceConst;
            auto& program = force == ForceConst ? constProgram : useFast ? fastVariants[fastIndex] :
                force == ForceLegacy ? draw.main :
                half && variant::hasHalf(chosen) ? halfVariants[chosen] : variants[chosen];
            discardDraws += discard;
            unsigned mask = s.colourMask & ((pass.writeRGB ? 7 : 0) | (pass.writeA ? 8 : 0));
            if (census) {
                ++programUse[useFast ? fastvariant::censusBase + fastIndex : force == ForceLegacy ? ~0u : index];
                if (discard) (!whole && alphaDrops ? both : alphaDrops ? alphaOnly : scissorOnly)++;
                if (alphaDrops && !skipTest)
                    ++alphaTests[{int(s.alphaTest), s.alphaRef, int(pass.invert), int(s.texAlpha), int(function),
                                  mesh ? 1 : 0, b.enable ? int(b.src) * 10 + int(b.dst) : -1, int(mask),
                                  int(pass.writeZ && s.depthWrite)}];
            }
            // GXM lacks a constant factor. Use source alpha for RGB and
            // restore the actual alpha separately when the mask needs both.
            for (int a = 0; a <= int(constant && (mask & 8)); ++a) {
                auto* frag = program.get(patcher, draw.vs.program(), a ? BlendDesc{} : b, a ? 8 : constant ? mask & 7 : mask);
                if (!frag) return false;
                if (bound.fragment != frag) {
                    sceGxmSetFragmentProgram(ctx, frag);
                    bound.fragment = frag;
                }
                // Test and update depth as each RGB triangle lands. Deferring
                // the write to the alpha pass lets farther triangles in the
                // same batch overwrite the front surface. Only restore alpha
                // on fragments that survived at the final depth.
                state(s, pass.writeZ && !a, a && pass.writeZ);
                // The short programs have their own block. Avoid building
                // the full block (including texture queries) for those draws.
                if (sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) < 0) return false;
                if (useFast && sky) {
                    const float ranges[] = {packed ? 248.f : 255.f, packed || tex->fullAlpha ? 128.f : 255.f,
                                            packedLayer ? 248.f : 255.f,
                                            packedLayer || (layer && layer->fullAlpha) ? 128.f : 255.f};
                    if (sceGxmSetUniformDataF(buf, program.params, 0, 4, ranges) < 0) return false;
                } else if (shortLayout) {
                    float shortParams[24];
                    fastParams(shortParams, s, function, discard || skipTest, CompareOp(int(test)), pass.invert,
                               constant && !a ? b.constant : -1.f, packed ? 248.f : 255.f,
                               packed || (tex && tex->fullAlpha) ? 128.f : 255.f);
                    if (sceGxmSetUniformDataF(buf, program.params, 0, 24, shortParams) < 0) return false;
                } else {
                    float params[] = {
                        !tex ? -1.f : s.combine == TextureCombine::Standard ? float(s.texFunc) : 3 + float(s.combine),
                        float(s.texAlpha), float(s.fog), float(constant && !a),
                        test, float(s.alphaRef), float(pass.invert), b.constant,
                        float(s.fogColour[0]), float(s.fogColour[1]), float(s.fogColour[2]), 0,
                        s.region[0], s.region[1], s.region[2], s.region[3],
                        tex ? float(sceGxmTextureGetWidth(&tex->handle)) : 1,
                        tex ? float(sceGxmTextureGetHeight(&tex->handle)) : 1,
                        float(s.sampler.wrapU), float(s.sampler.wrapV),
                        s.lod.k, s.lod.fixed ? 0 : s.lod.lScale, s.lod.mipmap ? s.lod.maxLevel : 0,
                        s.lod.gradients ? 2.f : float(s.lod.nearestLevel),
                        float(view.x + left), float(view.y + top), float(view.x + right), float(view.y + bottom),
                        packed ? 248.f : 255.f, packed || (tex && tex->fullAlpha) ? 128.f : 255.f,
                        packedLayer ? 248.f : 255.f, packedLayer || (layer && layer->fullAlpha) ? 128.f : 255.f};
                    if (sceGxmSetUniformDataF(buf, program.params, 0, 32, params) < 0) return false;
                }
                if (!emit(discard)) return false;
            }
        }
        return true;
    }
    struct StripVertex { float x, y, u, v; };
    // One ring per frame in flight. A ring is rewritten only after the
    // GPU signalled the frame that last used it.
    std::unique_ptr<Memory> ring[2];
    size_t capacity[2]{}, stripUsed = 0;
    // Room for a mission's largest pictures from the start: a larger block has to be cleared, mapped and written anew,
    // 25 to 45 ms in the middle of play and once for each ring.
    static constexpr size_t ringRoom = 4u << 20;
    std::vector<DisplayList::MeshBinding> bindings;
    std::vector<uint64_t> revisions[2];
    const DisplayList::MeshBinding* hostUniforms = nullptr;
    size_t hostUniformCount = 0;
    // Clipped display-list triangles (clipToScissor) of this frame.
    static constexpr size_t clipLimit = 6144;
    Vertex* clipArea = nullptr;
    size_t clipUsed = 0;
    unsigned clippedDraws = 0;
    // [display] scissor_clip=0 / the self-test row: discard instead.
    bool clipOn = true, normalClipOn = true;
    MeshUniforms* uniforms = nullptr;
    MeshUniforms* extraLayers = nullptr;
    float* palette = nullptr;
    StripVertex* strips = nullptr;
    Vertex* vertices = nullptr;
    uint16_t* listIndices = nullptr;
    VolumeStream::Row* volumeRows = nullptr;
    VolumeStream::Corner* volumeCorners = nullptr;

    // present() waits for the frame that last used this ring. Size from
    // the shown list, including PAL expansion. Never reallocate between
    // draws that reference the same storage.
    bool prepareFrame(const DisplayList& list, unsigned slot, bool onHelper) {
        stripUsed = 0;
        size_t quads = 0;
        for (const auto& fx : list.effects())
            for (const auto& pass : fx.passes) if (pass.mode < FxMode::BloomMask) quads += pass.quads.size();

        // The final window needs padding for drivers that read the full
        // declared object array and all 256 addressable bone matrices.
        const bool meshes = list.uniformCount() != 0;
        // Reserve space for exact replay and any refused merges, but
        // only write these layers if the backend actually needs them.
        size_t extra = 0;
        for (const auto& d : list.draws())
            if (d.kind == DrawKind::Mesh && d.mesh.layer) extra += d.mesh.objects;
        const size_t rows = meshes ? list.uniformCount() + extra + 2 * meshBatchLimit : 0;
        const size_t floats = meshes ? list.boneMatrices().size() + 256 * 16 : 0;
        // As for the bone palette, allow a full uniform block at the last binding.
        const size_t volumeSize = list.shadowRows().empty() ? 0 : list.shadowRows().size() + VolumeStream::capacity;
        const size_t bytes = rows * sizeof(MeshUniforms) + floats * sizeof(float) +
                             volumeSize * sizeof(VolumeStream::Row) + list.shadowCorners().size() * sizeof(VolumeStream::Corner) +
                             quads * 6 * sizeof(StripVertex) + list.vertices().size() * sizeof(Vertex) +
                             (list.vertices().empty() ? 0 : clipLimit * sizeof(Vertex)) +
                             list.indices().size() * sizeof(uint16_t);
        clipArea = nullptr;
        clipUsed = 0;
        hostUniformCount = list.uniformCount();
        bindings.resize(hostUniformCount);
        hostUniforms = bindings.data();
        if (!bytes) return true;
        if (capacity[slot] < bytes) {
            size_t rounded = std::max(ringRoom, (bytes + bytes / 2 + 65535) & ~size_t(65535));
            auto block = std::make_unique<Memory>();
            if (!block->init(rounded)) {
                rounded = (bytes + 65535) & ~size_t(65535);
                block = std::make_unique<Memory>();
                if (!block->init(rounded)) return false;
            }
            std::fprintf(stderr, "frame ring %u: %u KiB for a picture of %u KiB\n", slot, unsigned(rounded >> 10),
                         unsigned(bytes >> 10));
            revisions[slot].clear();
            ring[slot] = std::move(block);
            capacity[slot] = rounded;
        }
        uniforms = static_cast<MeshUniforms*>(ring[slot]->ptr);
        palette = reinterpret_cast<float*>(uniforms + rows);
        volumeRows = reinterpret_cast<VolumeStream::Row*>(palette + floats);
        volumeCorners = reinterpret_cast<VolumeStream::Corner*>(volumeRows + volumeSize);
        strips = reinterpret_cast<StripVertex*>(volumeCorners + list.shadowCorners().size());
        vertices = reinterpret_cast<Vertex*>(strips + quads * 6);
        if (!list.vertices().empty()) clipArea = vertices + list.vertices().size();
        listIndices = reinterpret_cast<uint16_t*>(vertices + list.vertices().size() +
                                                  (list.vertices().empty() ? 0 : clipLimit));
        // Only the base uniform array has a stable offset. Truncate
        // before later layers or streams overwrite its former tail.
        auto& retained = revisions[slot];
        retained.resize(onHelper ? hostUniformCount : 0);
        if (meshes) {
            // A visible slice can begin at a nonzero transform slot.
            // Leave headroom to bind its original base even on draw 0.
            uniforms += meshBatchLimit;
            extraLayers = uniforms + hostUniformCount;
            if (onHelper) {
                list.writeMeshStream(uniforms, bindings.data(), retained.data(), true);
            } else {
                const auto& rows = list.meshUniforms();
                const unsigned lanes = hostUniformCount >= 256 ? threadCount() : 1;
                auto copy = [&](unsigned lane) {
                    const size_t first = hostUniformCount * lane / lanes;
                    const size_t end = hostUniformCount * (lane + 1) / lanes;
                    for (size_t i = first; i < end; ++i) {
                        bindings[i].set(rows[i]);
                        bindings[i].write(uniforms[i], true);
                    }
                };
                if (lanes == 1) copy(0);
                else parallel(lanes, copy);
            }
            std::copy(list.boneMatrices().begin(), list.boneMatrices().end(), palette);
        }
        // DisplayList can reference the same shadow range from both
        // winding passes. Copy each vertex once in its native format.
        std::copy(list.vertices().begin(), list.vertices().end(), vertices);
        std::copy(list.shadowRows().begin(), list.shadowRows().end(), volumeRows);
        std::copy(list.shadowCorners().begin(), list.shadowCorners().end(), volumeCorners);
        std::copy(list.indices().begin(), list.indices().end(), listIndices);
        return true;
    }

    bool pal(fsw::gxm::Display& display, const FxSetup& setup, size_t at, size_t index) {
        const auto& pass = setup.passes[index];
        // A and B share their top-left quarters with the downsampled
        // visibility passes. The monochrome pass uses the other surface.
        auto slot = [&](int id) {
            constexpr unsigned fow[] = {0, 1, 2, 1, 2, 1};
            return setup.effect == FsEffect::FogOfWar ? fow[id] : unsigned(id);
        };
        auto size = [&](int id) {
            return id ? setup.targets[id - 1] : FxTargetDesc{640, 448};
        };
        const auto dst = size(pass.target);
        const auto src = size(pass.sourceTarget);
        if (!beginPass(display, setup, at, index, slot(pass.target), index + 1 == setup.passes.size())) return false;
        texels += (unsigned long long)sceneWidth * sceneHeight * dst.width * dst.height / (640 * 448);
        DrawState s;
        s.depthTest = pass.depthTest;
        bound.rasterValid = false;
        state(s, false);
        if (pass.unseenOnly) {
            sceGxmSetFrontStencilRef(ctx, 0);
            sceGxmSetFrontStencilFunc(ctx, SCE_GXM_STENCIL_FUNC_EQUAL, SCE_GXM_STENCIL_OP_KEEP,
                                      SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 16, 0);
        }
        const auto layout = ComputeFrameLayout(Width, Height);
        const float width = Width * dst.width / kFrameWidth, height = Height * dst.height / kFrameHeight;
        sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, Width - 1, Height - 1);
        sceGxmSetViewport(ctx, width / 2, width / 2, height / 2, -height / 2, 0, 1);
        if (pass.quads.empty()) return true;
        auto* base = strips + stripUsed;
        auto* out = base;
        for (const auto& q : pass.quads) {
            if (q.x1 <= q.x0 || q.y1 <= q.y0) continue;
            const float du = .5f * (q.u1 - q.u0) / (q.x1 - q.x0);
            const float dv = .5f * (q.v1 - q.v0) / (q.y1 - q.y0);
            auto corner = [&](float x, float y, float u, float v) {
                float px, py, tx, ty;
                FrameToOutput(layout, x * kFrameWidth / dst.width, y * kFrameHeight / dst.height, &px, &py);
                FrameToOutput(layout, (u - du) * kFrameWidth / src.width, (v - dv) * kFrameHeight / src.height, &tx, &ty);
                return StripVertex{px * 2 / Width - 1, 1 - py * 2 / Height, tx / Width, ty / Height};
            };
            auto a = corner(q.x0, q.y0, q.u0, q.v0), b = corner(q.x1, q.y0, q.u1, q.v0);
            auto c = corner(q.x0, q.y1, q.u0, q.v1), d = corner(q.x1, q.y1, q.u1, q.v1);
            for (auto v : {a, b, c, b, d, c}) *out++ = v;
        }
        if (out == base) return true;
        stripUsed += out - base;
        BlendDesc blend = pass.blend;
        float scale = -1, coefficient = -1, bias = 0;
        if (blend.enable && blend.src == BlendFactor::Constant) {
            scale = blend.constant;
            blend.src = BlendFactor::One;
            blend.enable = blend.dst != BlendFactor::Zero;
        } else if (blend.enable && blend.src == BlendFactor::OneMinusConstant) {
            coefficient = blend.constant;
            if (coefficient < 1) bias = .49f / (1 - coefficient);
        }
        auto* frag = strip.fragment(patcher, blend, pass.colourMask);
        if (!frag) return false;
        sceGxmSetVertexProgram(ctx, strip.vertex);
        sceGxmSetFragmentProgram(ctx, frag);
        auto image = pass.source == FxSource::None || pass.mode == FxMode::DepthThreshold ?
                     white : *display.frameTexture(slot(pass.sourceTarget));
        auto sampling = pass.linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
        sceGxmTextureSetMagFilter(&image, sampling);
        sceGxmTextureSetMinFilter(&image, sampling);
        sceGxmSetFragmentTexture(ctx, 0, &image);
        const bool depth = pass.mode == FxMode::DepthThreshold || pass.mode == FxMode::DepthAlpha ||
                           pass.mode == FxMode::DepthColour;
        sceGxmSetFragmentTexture(ctx, 1, depth ? display.depthTexture() : &white);
        sceGxmSetVertexStream(ctx, 0, base);
        float z = pass.depthZ / 16777216.f;
        float params[] = {float(pass.colour[0]), float(pass.colour[1]), float(pass.colour[2]), float(pass.colour[3]),
            float(pass.mode), float(pass.source == FxSource::Frame), float(!pass.target), float(pass.texAlpha),
            scale, coefficient, float(pass.alphaTest), float(pass.alphaRef),
            src.width / kFrameWidth, src.height / kFrameHeight, float(pass.depthZ), bias};
        void* buf;
        return sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0 &&
            sceGxmSetUniformDataF(buf, stripDepth, 0, 1, &z) >= 0 &&
            sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0 &&
            sceGxmSetUniformDataF(buf, stripSettings, 0, 16, params) >= 0 &&
            sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, out - base) >= 0;
    }


    // Depth / stencil values survive a scene break only when a later
    // draw or pass reads them. depthFrom[i]: a draw at or after i does.
    std::vector<uint8_t> depthFrom;
    std::vector<uint32_t> nextEffect;  // first effect draw at or after i
    static bool readsDepth(CompareOp test) { return test != CompareOp::Always && test != CompareOp::Never; }
    static bool readsDepth(const DrawState& s) { return readsDepth(s.depthTest) || s.stencil != StencilMode::Off; }
    static bool readsDepth(const FxPass& p) {
        const bool sampled = p.mode == FxMode::DepthThreshold || p.mode == FxMode::DepthAlpha ||
                             p.mode == FxMode::DepthColour;
        return sampled || (!p.target && (p.unseenOnly || readsDepth(p.depthTest)));
    }
    size_t copyAt[2]{};
    bool skipHeat = false;
    bool copiesScene(size_t i) const { return i == copyAt[0] || i == copyAt[1]; }
    void planDepth(const DisplayList& list) {
        copyAt[0] = list.sceneCopyAt();
        copyAt[1] = list.sceneCopyAt(true);
        skipHeat = clipHeat && OutsideSceneReads(list, copyAt[0], sceneWidth, sceneHeight);
        if (skipHeat) copyAt[0] = list.draws().size();
        const auto& draws = list.draws();
        depthFrom.assign(draws.size() + 1, 0);
        nextEffect.assign(draws.size() + 1, uint32_t(draws.size()));
        for (size_t i = draws.size(); i-- > 0;) {
            const auto& d = draws[i];
            bool reads = false;
            if (d.kind == DrawKind::Effect) {
                for (const auto& p : list.effects()[d.effect].passes) reads |= readsDepth(p);
                nextEffect[i] = uint32_t(i);
            } else {
                reads = readsDepth(d.state);
                nextEffect[i] = copiesScene(i) ? uint32_t(i) : nextEffect[i + 1];
            }
            depthFrom[i] = reads || depthFrom[i + 1];
        }
    }
    // Start the scene of pass `pass` of the effect at draw `at`. The last
    // scene on target 0 continues with the draws after the effect.
    bool beginPass(fsw::gxm::Display& display, const FxSetup& setup, size_t at, size_t pass, unsigned target,
                   bool last) {
        if (display.end() < 0) return false;
        if (target) return display.begin(true, target, false, false) >= 0;
        bool later = depthFrom[at + 1];
        for (size_t i = pass + 1; i < setup.passes.size(); ++i) later |= readsDepth(setup.passes[i]);
        const bool load = later || readsDepth(setup.passes[pass]);
        const bool store = last ? bool(depthFrom[nextEffect[at + 1]]) : later;
        return display.begin(true, 0, load, store) >= 0;
    }

    uint64_t fullScreen(const SceGxmTexture& source, bool linear, bool halfSize = false) {
        bound.rasterValid = false;
        state({}, false);
        const int w = halfSize ? sceneWidth / 2 : sceneWidth, h = halfSize ? sceneHeight / 2 : sceneHeight;
        const int rows = HalfBloomRows(h, halfSize && clippedWorldEnd);
        sceGxmSetRegionClip(ctx, halfSize ? SCE_GXM_REGION_CLIP_OUTSIDE : SCE_GXM_REGION_CLIP_NONE,
                            0, 0, w - 1, rows - 1);
        sceGxmSetViewport(ctx, w / 2.f, w / 2.f, h / 2.f, -float(h) / 2, 0, 1);
        auto image = source;
        auto sampling = linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
        sceGxmTextureSetMagFilter(&image, sampling);
        sceGxmTextureSetMinFilter(&image, sampling);
        sceGxmSetFragmentTexture(ctx, 0, &image);
        sceGxmSetVertexStream(ctx, 0, fixed.ptr);
        return uint64_t(w) * rows;
    }

    // One PC pass (fx_pc.frag).
    bool effectPass(fsw::gxm::Display& display, const FxSetup& setup, size_t at, size_t index, bool halfSize = false) {
        const auto& pass = setup.passes[index];
        if (pass.target < 0 || pass.target > 2) return false;
        auto* source = display.frameTexture(pass.sourceTarget);
        if (!source || !beginPass(display, setup, at, index, pass.target, index + 1 == setup.passes.size()))
            return false;
        auto* frag = effect.fragment(patcher, pass.blend, pass.colourMask);
        if (!frag) return false;
        const auto pixels = fullScreen(*source, pass.linear, halfSize);
        sceGxmSetVertexProgram(ctx, effect.vertex);
        sceGxmSetFragmentProgram(ctx, frag);
        float step = pass.linear ? .5f : 1.f;
        float params[] = {float(pass.mode), step / sceneWidth, step / sceneHeight, 0};
        const bool blurPass = pass.mode == FxMode::BloomBlur || pass.mode == FxMode::FowBlur;
        texels += (blurPass ? 4ull : 1ull) * pixels;
        void* buf;
        return sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0 &&
               sceGxmSetUniformDataF(buf, filterInfo, 0, 4, params) >= 0 &&
               sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3) >= 0;
    }

    // Reuse a filter surface before the postprocessing chain. Decal is effect.fp's unmodified sample.
    bool copyScene(fsw::gxm::Display& display, size_t at) {
        FxSetup copy;
        auto& pass = copy.passes.emplace_back();
        pass.target = 1;
        pass.source = FxSource::Frame;
        pass.linear = false;
        if (!effectPass(display, copy, at, 0) || display.end() < 0 ||
            display.begin(true, 0, true, depthFrom[nextEffect[at + 1]]) < 0) return false;
        sceneColour.handle = *display.frameTexture(1);
        bound = {};
        return true;
    }

    // One axis of the blur chain. `mode` 10 applies the bloom's final
    // alpha (PSH_BloomFinalDX9), any other value writes the sum.
    bool blurAxis(const SceGxmTexture& source, const BlurKernel& k, bool vertical, const BlendDesc& blend,
                  unsigned mask, float mode, float gain, bool halfSize = false) {
        const bool compact = halfSize && compactBloom && k.taps <= 5;
        auto& program = compact ? blur5 : blur;
        auto* frag = program.fragment(patcher, blend, mask);
        if (!frag) return false;
        const auto pixels = fullScreen(source, true, halfSize);
        sceGxmSetVertexProgram(ctx, program.vertex);
        sceGxmSetFragmentProgram(ctx, frag);
        float offsets[9 * 4]{}, weights[12]{};
        for (unsigned i = 0; i < k.taps; ++i) {
            offsets[4 * i + (vertical ? 1 : 0)] = k.offset[i] / (vertical ? sceneHeight : sceneWidth);
            weights[i] = k.weight[i];
        }
        float info[] = {mode, gain, 0, 0};
        texels += (compact ? 5ull : 9ull) * pixels;
        void* buf;
        return sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0 &&
               sceGxmSetUniformDataF(buf, program.offsets, 0, compact ? 20 : 36, offsets) >= 0 &&
               sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0 &&
               sceGxmSetUniformDataF(buf, program.weights, 0, compact ? 8 : 12, weights) >= 0 &&
               sceGxmSetUniformDataF(buf, program.info, 0, 4, info) >= 0 &&
               sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3) >= 0;
    }

    // PcFilter's chain: the mask / transfer pass, `blurs` four-corner
    // passes, the blended final pass. Same kernel in three scenes.
    bool separableFilter(fsw::gxm::Display& display, const FxSetup& setup, size_t at) {
        const auto& passes = setup.passes;
        const auto& first = passes.front();
        const auto& last = passes.back();
        const bool bloom = setup.effect == FsEffect::Bloom;
        const int blurs = int(passes.size()) - 2;
        auto& k = bloom ? bloomKernel : fowKernel;
        if (!k.kernel.taps || k.blurs != blurs) {
            k.kernel = BlurKernel::make(blurs, bloom ? 1.04f : 1.f);
            k.small = k.kernel.halfSize();
            k.blurs = blurs;
        }
        if (bloom && (slimPrograms & SlimPost) && force != ForceLegacy && halfBloom && halfVertical && compactBloom &&
            k.small.taps == 5 && first.sourceTarget == 0 && display.halfTexture(1))
            return slimBloom(display, setup, at, k.small);
        const unsigned a = unsigned(first.target), b = 3 - a;
        // Reuse the top-left quarters of the two linear scratch surfaces.
        // Keep offsets in original scene pixels and composite at full size.
        const auto* mask = display.frameTexture(a);
        const auto* horizontal = display.frameTexture(b);
        SceGxmTexture small[2];
        auto quarter = [&](SceGxmTexture& dst, const SceGxmTexture* src) {
            if (sceGxmTextureInitLinearStrided(&dst, sceGxmTextureGetData(src), SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,
                                               sceneWidth / 2, sceneHeight / 2, sceneWidth * 4) < 0) return false;
            sceGxmTextureSetUAddrMode(&dst, SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&dst, SCE_GXM_TEXTURE_ADDR_CLAMP);
            return true;
        };
        const bool halfSize = bloom && halfBloom && quarter(small[0], mask) && quarter(small[1], horizontal);
        const auto& axis = halfSize && compactBloom ? k.small : k.kernel;
        if (!k.kernel.taps || !effectPass(display, setup, at, 0, halfSize)) return false;
        if (!beginPass(display, setup, at, 1, b, false) ||
            !blurAxis(halfSize ? small[0] : *mask, axis, false, {}, 15, 0, 1, halfSize)) return false;
        if (halfSize && halfVertical) {
            // The vertical axis at half size too (into the mask's quarter, free
            // again), then one bilinear tap per frame pixel blended into the frame.
            if (!beginPass(display, setup, at, 1, a, false) ||
                !blurAxis(small[1], axis, true, {}, 15, 10.f, k.kernel.gain, true) ||
                !beginPass(display, setup, at, passes.size() - 1, 0, true)) return false;
            auto* frag = effect.fragment(patcher, last.blend, last.colourMask);
            if (!frag) return false;
            fullScreen(small[0], true);
            if (clippedWorldEnd)
                sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 32, sceneWidth - 1, sceneHeight - 33);
            sceGxmSetVertexProgram(ctx, effect.vertex);
            sceGxmSetFragmentProgram(ctx, frag);
            float params[] = {0, 0, 0, 0};  // effect.fp mode 0: the texel as it is
            texels += 1ull * sceneWidth * sceneHeight;
            void* buf;
            return sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0 &&
                   sceGxmSetUniformDataF(buf, filterInfo, 0, 4, params) >= 0 &&
                   sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3) >= 0;
        }
        return beginPass(display, setup, at, passes.size() - 1, 0, true) &&
               blurAxis(halfSize ? small[1] : *horizontal, k.kernel, true, last.blend, last.colourMask,
                        bloom ? 10.f : 0.f, k.kernel.gain);
    }

    // The same three half-size scenes and the final one with short programs,
    // the small ones on a render target of their size.
    bool slimBloom(fsw::gxm::Display& display, const FxSetup& setup, size_t at, const BlurKernel& k) {
        auto half = [&](unsigned target) { return display.end() >= 0 && display.beginHalf(target) >= 0; };
        auto draw = [&](Fragment& program, const Program& vertex, const SceGxmTexture& source, bool linear,
                        bool halfSize, const BlendDesc& blend, unsigned mask) {
            auto* frag = program.get(patcher, vertex.vs.program(), blend, mask);
            if (!frag) return false;
            texels += (&program == &bloomBlur ? 5 : &program == &bloomMask ? 2 : 1) * fullScreen(source, linear, halfSize);
            sceGxmSetVertexProgram(ctx, vertex.vertex);
            sceGxmSetFragmentProgram(ctx, frag);
            return true;
        };
        auto triangle = [&] {
            return sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3) >= 0;
        };
        auto offsets = [&](const std::array<float, 5 * 4>& values) {
            void* buf;
            return sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) >= 0 &&
                   sceGxmSetUniformDataF(buf, blur5.offsets, 0, values.size(), values.data()) >= 0;
        };
        auto mask = [&] {
            const float x = .25f / sceneWidth, y = .25f / sceneHeight;
            return half(1) && draw(bloomMask, blur5, *display.frameTexture(0), false, true, {}, 15) &&
                   offsets({0, 0, 0, 0, x, -y, 0, 0, -x, y}) && triangle();
        };
        auto axis = [&](unsigned source, bool vertical) {
            if (!half(3 - source) || !draw(bloomBlur, blur5, *display.halfTexture(source), true, true, {}, 15)) return false;
            std::array<float, 5 * 4> taps{};
            float weights[3 * 4];
            for (unsigned i = 0; i < 5; ++i)
                taps[4 * i + vertical] = k.offset[i] / (vertical ? sceneHeight : sceneWidth);
            for (unsigned i = 0; i < 3; ++i) {
                const float w = k.weight[i ? 2 * i - 1 : 0] * (vertical ? k.gain : 1);
                for (unsigned c = 0; c < 4; ++c) weights[4 * i + c] = c == 3 && vertical ? 16 * w : w;  // PSH_BloomFinal
            }
            void* buf;
            return offsets(taps) && sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0 &&
                   sceGxmSetUniformDataF(buf, bloomBlur.params, 0, 12, weights) >= 0 && triangle();
        };
        const auto& last = setup.passes.back();
        if (!mask() || !axis(1, false) || !axis(2, true) ||
            !beginPass(display, setup, at, setup.passes.size() - 1, 0, true) ||
            !draw(copyProgram, effect, *display.halfTexture(1), true, false, last.blend, last.colourMask)) return false;
        if (clippedWorldEnd)
            sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 32, sceneWidth - 1, sceneHeight - 33);
        return triangle();
    }
    struct CachedKernel {
        BlurKernel kernel, small;
        int blurs = 0;
    } bloomKernel, fowKernel;

    static bool chain(const FxSetup& setup) {
        const auto& p = setup.passes;
        if (p.size() < 3 || p.size() > 10 || p.back().target != 0 || (p.front().target != 1 && p.front().target != 2))
            return false;
        const bool bloom = setup.effect == FsEffect::Bloom;
        const auto blurMode = bloom ? FxMode::BloomBlur : FxMode::FowBlur;
        if (p.front().mode != (bloom ? FxMode::BloomMask : FxMode::FowTransfer) ||
            p.back().mode != (bloom ? FxMode::BloomFinal : FxMode::FowFinal)) return false;
        for (size_t i = 1; i + 1 < p.size(); ++i)
            if (p[i].mode != blurMode || p[i].linear != (i == 1)) return false;
        return true;
    }

    bool filter(fsw::gxm::Display& display, const FxSetup& setup, size_t at) {
        if (setup.passes.empty()) return true;
        if (separable && (setup.effect == FsEffect::Bloom || setup.effect == FsEffect::FogOfWar) && chain(setup))
            return separableFilter(display, setup, at);
        for (size_t i = 0; i < setup.passes.size(); ++i) {
            if (!(setup.passes[i].mode < FxMode::BloomMask ? pal(display, setup, at, i) : effectPass(display, setup, at, i)))
                return false;
        }
        return true;
    }

    bool replay(fsw::gxm::Display& display, const DisplayList& list, bool onHelper) {
        bound = {};
        planDepth(list);
        clippedWorldEnd = ClippedWorldEnd(list, sceneWidth, sceneHeight, copyAt[0], nextEffect[0],
                                          separable && halfBloom && halfVertical);
        if (display.begin(true, 0, false, depthFrom[nextEffect[0]]) < 0) return false;
        const auto& draws = list.draws();
        size_t first = 0;
        firstKey = draws.size();
        if (onHelper && threadCount() >= 3 && hostUniformCount >= 256) {
            // Record the first quarter while CPU 2 selects vertex programs
            // for the rest. Release the helper after this short overlap so
            // the simulation can borrow it during the remaining GXM calls.
            firstKey = draws.size() / 4;
            meshKeys.resize(draws.size());
            bool ok = false;
            parallel(2, [&](unsigned lane) {
                if (!lane) {
                    ok = replayRange(display, list, first, firstKey);
                    return;
                }
                for (size_t i = firstKey; i < draws.size(); ++i) {
                    const auto& d = draws[i];
                    if (d.kind != DrawKind::Mesh) continue;
                    const auto* mesh = resources.mesh(d.mesh.geometry);
                    meshKeys[i] = mesh ? meshKey(d.mesh, *mesh, d.state) : 0;
                }
            }, true);
            if (!ok) return false;
        }
        return replayRange(display, list, first, draws.size());
    }

    // Whether draws i and i + 1 are one shadow volume's two stencil passes
    // (scene.cpp: Increment culling back faces, then Decrement culling
    // front faces, the same triangles and otherwise the same state).
    static bool VolumePair(const DisplayList& list, size_t i) {
        const auto& draws = list.draws();
        if (i + 1 >= draws.size() || i + 1 == list.secondStart || i + 1 == list.overlayStart) return false;
        const auto& a = draws[i];
        const auto& b = draws[i + 1];
        if (a.state.stencil != StencilMode::Increment || b.state.stencil != StencilMode::Decrement ||
            a.state.cull != CullMode::Back || b.state.cull != CullMode::Front || a.kind != b.kind ||
            a.kind == DrawKind::Effect || a.topology != Topology::Triangles || b.topology != Topology::Triangles)
            return false;
        auto same = a.state;
        same.stencil = b.state.stencil;
        same.cull = b.state.cull;
        if (!(same == b.state)) return false;
        if (a.kind == DrawKind::Mesh) {
            const auto &m = a.mesh, &n = b.mesh;
            return m.geometry == n.geometry && m.colours == n.colours && m.firstIndex == n.firstIndex &&
                   m.indexCount == n.indexCount && m.uniform == n.uniform && m.objects == n.objects &&
                   m.layer == n.layer;
        }
        return a.firstRow == b.firstRow && a.first == b.first && a.count == b.count && a.firstIndex == b.firstIndex &&
               a.indexCount == b.indexCount;
    }

    // Only the recorder advances first. Finish triples and contiguous
    // slices even across the partition, then resume at the next draw.
    bool replayRange(fsw::gxm::Display& display, const DisplayList& list, size_t& first, size_t end) {
        const auto& draws = list.draws();
        while (first < end) {
            const auto& head = draws[first];
            currentDraw = first;
            const bool paired = twoSidedVolumes && VolumePair(list, first);
            if (paired || head.kind == DrawKind::Volume) {
                const bool split = list.split && first < list.overlayStart;
                auto view = split ? SplitViewport(sceneWidth, sceneHeight, list.splitLayout, first >= list.secondStart)
                                  : Viewport{0, 0, sceneWidth, sceneHeight};
                volumePair = paired;
                bool ok;
                if (head.kind == DrawKind::Volume)
                    ok = volumeProgram && size_t(head.firstIndex) + head.indexCount <= list.indices().size() &&
                         size_t(head.first) + head.count <= list.shadowCorners().size() &&
                         head.firstRow < list.shadowRows().size() &&
                         submit(head.state, nullptr, head.count, false, view, list.hudAspect, nullptr, nullptr,
                                listIndices + head.firstIndex, head.indexCount, &head);
                else if (head.kind == DrawKind::Mesh)
                    ok = submit(head.state, nullptr, head.mesh.indexCount, false, view, list.hudAspect, &head.mesh);
                else if (head.indexCount)
                    ok = head.firstIndex + head.indexCount <= list.indices().size() &&
                         submit(head.state, vertices + head.first, head.count, false, view, list.hudAspect, nullptr,
                                list.vertices().data() + head.first, listIndices + head.firstIndex, head.indexCount);
                else
                    ok = submit(head.state, vertices + head.first, head.count, false, view, list.hudAspect, nullptr,
                                list.vertices().data() + head.first);
                volumePair = false;
                if (!ok) return false;
                first += paired ? 2 : 1;
                continue;
            }
            if (head.kind == DrawKind::Effect) {
                if (!filter(display, list.effects()[head.effect], first)) return false;
                bound = {};
                ++first;
                continue;
            }
            const bool split = list.split && first < list.overlayStart;
            auto view = split ? SplitViewport(sceneWidth, sceneHeight, list.splitLayout, first >= list.secondStart)
                              : Viewport{0, 0, sceneWidth, sceneHeight};
            if (head.kind == DrawKind::Mesh) {
                // The lightmap shading's three passes in one draw where they give the same picture.
                const bool candidate = !head.mesh.layer && head.mesh.uniform < hostUniformCount &&
                    hostUniforms[head.mesh.uniform].mode[0] == render::kMeshLightmap &&
                    hostUniforms[head.mesh.uniform].mode[1] == 0;
                if (candidate && mergePcLightmaps && mergeLightmaps && head.state.combine == TextureCombine::Lightmap &&
                    first >= fastFirst && first < fastLast && first + 1 != list.secondStart && first + 1 != list.overlayStart) {
                    Draw layers[3];
                    if (PcLightmapPair(&head, draws.size() - first, hostUniforms, hostUniformCount, layers)) {
                        bool drawn = false;
                        if (!submitLightmap(layers, view, list.hudAspect, drawn, true)) return false;
                        if (drawn) {
                            first += 2;
                            continue;
                        }
                    }
                }
                const int why = !candidate || !mergeLightmaps || first < fastFirst || first >= fastLast ? -1 :
                    first + 1 == list.secondStart || first + 2 == list.secondStart ||
                    first + 1 == list.overlayStart || first + 2 == list.overlayStart ? 100 :
                    LightmapPassesWhy(&draws[first], draws.size() - first, hostUniforms, hostUniformCount);
                if (why == 0) {
                    bool drawn = false;
                    if (!submitLightmap(&draws[first], view, list.hudAspect, drawn)) return false;
                    if (drawn) {
                        first += 3;
                        continue;
                    }
                    if (census) ++mergeRefusals[101];
                } else if (census && why > 0) {
                    if (!mergeRefusals.count(why) && first + 2 < draws.size()) {
                        const auto& a = draws[first].state, &b = draws[first + 1].state, &c = draws[first + 2].state;
                        std::fprintf(stderr, "gpu selftest lightmap triple kept apart (check %d): kinds %d %d %d "
                                     "blend %d:%d/%d/%d %d:%d/%d/%d %d:%d/%d/%d fog %d %d %d test %d/%d %d/%d %d/%d "
                                     "mask %x %x %x tex %u %u %u fn %d %d %d\n", why,
                                     int(draws[first].kind), int(draws[first + 1].kind), int(draws[first + 2].kind),
                                     a.blend.enable, int(a.blend.src), int(a.blend.dst), int(a.blend.op),
                                     b.blend.enable, int(b.blend.src), int(b.blend.dst), int(b.blend.op),
                                     c.blend.enable, int(c.blend.src), int(c.blend.dst), int(c.blend.op),
                                     a.fog, b.fog, c.fog, int(a.alphaTest), a.alphaRef, int(b.alphaTest), b.alphaRef,
                                     int(c.alphaTest), c.alphaRef, a.colourMask, b.colourMask, c.colourMask,
                                     unsigned(a.texture), unsigned(b.texture), unsigned(c.texture),
                                     int(a.texFunc), int(b.texFunc), int(c.texFunc));
                    }
                    ++mergeRefusals[why];
                }
                if (!submit(head.state, nullptr, head.mesh.indexCount, false, view, list.hudAspect, &head.mesh))
                    return false;
                ++first;
                continue;
            }
            if (head.indexCount) {
                if (head.firstIndex + head.indexCount > list.indices().size()) return false;
                auto draw = head.state;
                const auto* host = list.vertices().data() + head.first;
                if (draw.texture == kSceneColour) {
                    if (skipHeat) {
                        ++first;
                        continue;
                    }
                    if (copiesScene(first) && !copyScene(display, first)) return false;
                    const auto layout = ComputeFrameLayout(view.width, view.height);
                    const auto world = WorldViewport(layout);
                    // The scene camera is final here. Read the host list, only write the GPU stream.
                    for (unsigned i = 0; i < head.count; ++i) {
                        const auto& v = host[i];
                        if (v.w <= 0) continue;
                        float x, y;
                        FrameToOutput(layout, v.x / v.w + .5f, v.y / v.w + .5f, &x, &y);
                        auto& dst = vertices[head.first + i];
                        dst.s = (view.x + x + v.s * world.width) / sceneWidth;
                        dst.t = (view.y + y + v.t * world.height) / sceneHeight;
                    }
                    draw.sampler.wrapU = draw.sampler.wrapV = Wrap::RegionClamp;
                    draw.region[0] = float(view.x + world.x);
                    draw.region[1] = draw.region[0] + world.width - 1;
                    draw.region[2] = float(view.y + world.y);
                    draw.region[3] = draw.region[2] + world.height - 1;
                }
                if (!submit(draw, vertices + head.first, head.count, false, view, list.hudAspect, nullptr,
                            host, listIndices + head.firstIndex, head.indexCount))
                    return false;
                ++first;
                continue;
            }
            unsigned count = 0;
            // Only contiguous slices can share a stream binding.
            do {
                count += draws[first++].count;
            } while (first < draws.size() && first != list.secondStart && first != list.overlayStart &&
                     draws[first].kind == DrawKind::Vertices && !draws[first].indexCount &&
                     draws[first].first == head.first + count &&
                     head.topology == draws[first].topology &&
                     head.state.alphaFail == AlphaFail::Keep && head.state == draws[first].state);
            if (count && !submit(head.state, vertices + head.first, count, head.topology == Topology::Lines,
                                 view, list.hudAspect, nullptr, list.vertices().data() + head.first))
                return false;
        }
        return true;
    }
    // outW x outH: the scanout size (native, or the scene size when the
    // display scales the picture).
    bool resolve(const SceGxmTexture* frame, Output output, unsigned outW = Width, unsigned outH = Height) {
        std::array<float, 8> curve;
        const bool slim = (slimPrograms & SlimPost) && force != ForceLegacy && output.tone == 2 && !output.dither &&
                          ToneParams(output.brightness, curve);
        const bool gammaOnly = output.tone == 2 && output.brightness == 100 && !output.dither &&
                               unsigned(sceneHeight) == outH;
        auto* frag = slim ? toneProgram.get(patcher, remap.vs.program(), {}, 15)
                   : gammaOnly ? gammaProgram.get(patcher, remap.vs.program(), {}, 15)
                               : remap.fragment(patcher, {}, 15);
        if (!frag) return false;
        bound.rasterValid = false;
        state({}, false);
        sceGxmSetViewport(ctx, outW / 2.f, outW / 2.f, outH / 2.f, -float(outH) / 2, 0, 1);
        sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, outW - 1, outH - 1);
        sceGxmSetVertexProgram(ctx, remap.vertex);
        sceGxmSetFragmentProgram(ctx, frag);
        auto image = *frame;
        if (unsigned(sceneHeight) != outH) sceGxmTextureSetMagFilter(&image, SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmSetFragmentTexture(ctx, 0, &image);
        sceGxmSetFragmentTexture(ctx, 1, &ramp);
        sceGxmSetVertexStream(ctx, 0, fixed.ptr);
        texels += outW * outH;
        void* buf;
        if (slim)
            return sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0 &&
                   sceGxmSetUniformDataF(buf, toneProgram.params, 0, 8, curve.data()) >= 0 &&
                   sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3) >= 0;
        if (gammaOnly)
            return sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3) >= 0;
        auto l = ComputeFrameLayout(Width, Height);
        float rect[] = {std::round(l.rectX), std::round(l.rectY), std::round(l.rectW), std::round(l.rectH)};
        float controls[] = {output.brightness * .01f, float(output.tone), float(output.dither)};
        return sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) >= 0 &&
            sceGxmSetUniformDataF(buf, remapRect, 0, 4, rect) >= 0 &&
            sceGxmSetUniformDataF(buf, remapControls, 0, 3, controls) >= 0 &&
            sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 3) >= 0;
    }

    // GPU self-test, synthetic part: full-screen layers with each program
    // kind, texture format and layout, timed with sceGxmFinish.
    bool selfTest(fsw::gxm::Display& display) {
        constexpr unsigned side = 256, layers = 8;
        // P4, P8 and 32-bit images, each linear and swizzled (the swizzled
        // copies only time the layout: their texels are the linear bytes).
        const unsigned sizes[] = {side * side / 2 + 64, side * side + 1024, side * side * 4};
        unsigned total = 0;
        for (unsigned n : sizes) total += 2 * ((n + 255) & ~255u);
        total += 256;
        total = (total + 256 * 1024 - 1) & ~(256 * 1024 - 1);
        SceUID block = sceKernelAllocMemBlock("FSW self-test", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, total, nullptr);
        void* base = nullptr;
        if (block < 0 || sceKernelGetMemBlockBase(block, &base) < 0 ||
            sceGxmMapMemory(base, total, SCE_GXM_MEMORY_ATTRIB_READ) < 0) {
            std::fprintf(stderr, "gpu selftest: no memory\n");
            if (block >= 0) sceKernelFreeMemBlock(block);
            return false;
        }
        auto* bytes = static_cast<uint8_t*>(base);
        uint32_t seed = 12345;
        for (unsigned i = 0; i < total; ++i) {
            seed = seed * 1664525u + 1013904223u;
            bytes[i] = uint8_t(seed >> 24);
        }
        auto* quad = reinterpret_cast<Vertex*>(bytes);
        SceGxmTexture textures[6];
        const SceGxmTextureFormat formats[] = {SCE_GXM_TEXTURE_FORMAT_P4_ABGR, SCE_GXM_TEXTURE_FORMAT_P8_ABGR,
                                               SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR};
        unsigned at = 256;
        for (unsigned f = 0; f < 3; ++f) {
            for (unsigned swizzled = 0; swizzled < 2; ++swizzled) {
                auto* data = bytes + at;
                const unsigned palette = f == 0 ? 64 : f == 1 ? 1024 : 0;
                auto& t = textures[f * 2 + swizzled];
                int rc = swizzled ? sceGxmTextureInitSwizzled(&t, data + palette, formats[f], side, side, 1)
                                  : sceGxmTextureInitLinear(&t, data + palette, formats[f], side, side, 1);
                if (rc < 0 || (palette && sceGxmTextureSetPalette(&t, data) < 0)) {
                    std::fprintf(stderr, "gpu selftest: texture %u/%u failed %08x\n", f, swizzled, unsigned(rc));
                    t = white;
                }
                at += (sizes[f] + 255) & ~255u;
            }
        }
        struct Case {
            const char* name;
            int program;  // variant index, -1 general draw.fp
            int texture;  // -1 none
            float repeat; // texels per pixel
            bool linear, blend;
            float wrapMode;
            int shortProgram = -1;  // fastvariant index; -2 const.fp
            unsigned count = layers;
        };
        using namespace variant;
        const Case cases[] = {
            {"flat (untextured)", int(index(false, None, false, 0)), -1, 1, false, false, 0},
            {"general draw.fp P8", -1, 2, 1, true, false, 0},
            {"modulate hw P8", int(index(false, Modulate, false, 0)), 2, 1, true, false, 0},
            {"modulate hw P8 discard", int(index(true, Modulate, false, 0)), 2, 1, true, false, 0},
            {"modulate hw P8 fog", int(index(false, Modulate, true, 0)), 2, 1, true, false, 0},
            {"modulate exact-lod P8", int(index(false, Modulate, false, 1)), 2, 1, true, false, 0},
            {"modulate region P8", int(index(false, Modulate, false, 2)), 2, 1, true, false, 3},
            {"modulate hw P8 blend", int(index(false, Modulate, false, 0)), 2, 1, true, true, 0},
            {"modulate hw P4 linear", int(index(false, Modulate, false, 0)), 0, 1, true, false, 0},
            {"modulate hw P4 swizzled", int(index(false, Modulate, false, 0)), 1, 1, true, false, 0},
            {"modulate hw P8 swizzled", int(index(false, Modulate, false, 0)), 3, 1, true, false, 0},
            {"modulate hw 32 linear", int(index(false, Modulate, false, 0)), 4, 1, true, false, 0},
            {"modulate hw 32 swizzled", int(index(false, Modulate, false, 0)), 5, 1, true, false, 0},
            {"minify x4 P8 linear", int(index(false, Modulate, false, 0)), 2, 4, true, false, 0},
            {"minify x4 P8 swizzled", int(index(false, Modulate, false, 0)), 3, 4, true, false, 0},
            {"minify x4 32 linear", int(index(false, Modulate, false, 0)), 4, 4, true, false, 0},
            {"minify x4 32 swizzled", int(index(false, Modulate, false, 0)), 5, 4, true, false, 0},
            {"point P8 linear", int(index(false, Modulate, false, 0)), 2, 1, false, false, 0},
            {"general draw.fp P8 minify x4", -1, 2, 4, true, false, 0},
            {"modulate exact-lod P8 minify x4", int(index(false, Modulate, false, 1)), 2, 4, true, false, 0},
            {"empty scene (0 layers)", 0, -1, 1, false, false, 0, -1, 0},
            {"modulate hw P8, 1 layer", int(index(false, Modulate, false, 0)), 2, 1, true, false, 0, -1, 1},
            {"modulate hw P8 blend, 1 layer", int(index(false, Modulate, false, 0)), 2, 1, true, true, 0, -1, 1},
            {"const.fp, 1 layer", 0, -1, 1, false, false, 0, -2, 1},
            {"const.fp", 0, -1, 1, false, false, 0, -2},
            {"const.fp blend", 0, -1, 1, false, true, 0, -2},
            {"short modulate, 1 layer", 0, 2, 1, true, false, 0, int(fastvariant::index(false, Modulate, false, 0)), 1},
            {"short modulate", 0, 2, 1, true, false, 0, int(fastvariant::index(false, Modulate, false, 0))},
            {"short modulate blend, 1 layer", 0, 2, 1, true, true, 0, int(fastvariant::index(false, Modulate, false, 0)), 1},
            {"short modulate blend", 0, 2, 1, true, true, 0, int(fastvariant::index(false, Modulate, false, 0))},
            {"short modulate discard", 0, 2, 1, true, false, 0, int(fastvariant::index(true, Modulate, false, 0))},
            {"short modulate fog blend", 0, 2, 1, true, true, 0, int(fastvariant::index(false, Modulate, true, 0))},
            {"short modulate lod blend", 0, 2, 1, true, true, 0, int(fastvariant::index(false, Modulate, false, 1))},
            {"short untextured blend", 0, -1, 1, false, true, 0, int(fastvariant::index(false, None, false, 0))},
        };
        const fsw::vita::Size modes[] = {{960, 544}, {720, 408}};
        std::fprintf(stderr, "gpu selftest: %u full-screen layers per scene, best of 3, ms per layer\n", layers);
        bool ok = true;
        for (auto size : modes) {
            if (display.resize(size.width, size.height) < 0) { ok = false; break; }
            sceneWidth = size.width;
            sceneHeight = size.height;
            const float sx = size.width / float(side), sy = size.height / float(side);
            for (const auto& c : cases) {
                const float u = sx * c.repeat, v = sy * c.repeat;
                const Vertex corners[] = {{-1, 1, 0, 0x80, 0x80, 0x80, 0x80, 0, 0, 1, 0x80, 1},
                                          {1, 1, 0, 0x80, 0x80, 0x80, 0x80, u, 0, 1, 0x80, 1},
                                          {-1, -1, 0, 0x80, 0x80, 0x80, 0x80, 0, v, 1, 0x80, 1},
                                          {1, -1, 0, 0x80, 0x80, 0x80, 0x80, u, v, 1, 0x80, 1}};
                const int order[] = {0, 1, 2, 1, 3, 2};
                for (int i = 0; i < 6; ++i) quad[i] = corners[order[i]];
                auto& program = c.shortProgram == -2 ? constProgram : c.shortProgram >= 0 ? fastVariants[c.shortProgram] :
                                c.program < 0 ? draw.main : variants[c.program];
                BlendDesc blend;
                if (c.blend) blend = {true, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha};
                auto* frag = program.get(patcher, draw.vs.program(), blend, 15);
                if (!frag) { ok = false; continue; }
                unsigned long long best = ~0ull;
                for (int rep = 0; rep < 4; ++rep) {
                    sceGxmFinish(ctx);
                    const auto start = sceKernelGetProcessTimeWide();
                    if (display.begin(true, 1, false, false) < 0) { ok = false; break; }
                    bound = {};
                    state({}, false);
                    sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, size.width - 1, size.height - 1);
                    sceGxmSetViewport(ctx, size.width * .5f, size.width * .5f, size.height * .5f, size.height * -.5f, 0, 1);
                    sceGxmSetVertexProgram(ctx, draw.vertex);
                    sceGxmSetFragmentProgram(ctx, frag);
                    SceGxmTexture t = c.texture < 0 ? white : textures[c.texture];
                    const auto filter = c.linear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
                    sceGxmTextureSetMinFilter(&t, filter);
                    sceGxmTextureSetMagFilter(&t, filter);
                    sceGxmTextureSetUAddrMode(&t, SCE_GXM_TEXTURE_ADDR_REPEAT);
                    sceGxmTextureSetVAddrMode(&t, SCE_GXM_TEXTURE_ADDR_REPEAT);
                    sceGxmSetFragmentTexture(ctx, 0, &t);
                    sceGxmSetFragmentTexture(ctx, 1, &white);
                    sceGxmSetVertexStream(ctx, 0, quad);
                    for (unsigned k = 0; k < c.count; ++k) {
                        void* buf;
                        const float mapping[] = {1, 1, 0, 0};
                        const float params[] = {c.texture < 0 ? -1.f : 0.f, 0, float(c.program == int(index(false, Modulate, true, 0))), 0,
                            1, 0, 0, 1,
                            64, 64, 64, 0,
                            255, 0, 255, 0,
                            float(side), float(side), c.wrapMode, c.wrapMode,
                            0, 1, 0, 0,
                            0, 0, float(size.width), float(size.height),
                            255, 255, 255, 255};
                        const float shortParams[24] = {1.99f, 1.99f, 1.99f, -0.002f, 1.99f, 0, 0, 0,
                            1, 0, 0, 0, .25f, .25f, .25f, .996f, -0.002f, 0, 0, 0, 0, 1, 0, 0};
                        const bool shortLayout = c.shortProgram != -1;
                        if (sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf) < 0 ||
                            sceGxmSetUniformDataF(buf, drawMapping, 0, 4, mapping) < 0 ||
                            sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf) < 0 ||
                            sceGxmSetUniformDataF(buf, program.params, 0, shortLayout ? 24 : 32,
                                                  shortLayout ? shortParams : params) < 0 ||
                            sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 6) < 0)
                            ok = false;
                    }
                    if (display.end() < 0) ok = false;
                    sceGxmFinish(ctx);
                    const auto us = sceKernelGetProcessTimeWide() - start;
                    if (rep) best = std::min<unsigned long long>(best, us);
                }
                const double ms = best / 1000.0 / std::max(1u, c.count);
                std::fprintf(stderr, "gpu selftest %dx%d %-34s %7.3f ms  %7.1f Mpixel/s  (scene %.3f ms, %u layers)\n",
                             size.width, size.height, c.name, ms, size.width * size.height / (ms * 1000.0),
                             best / 1000.0, c.count);
            }
        }
        display.takeStats();
        sceGxmFinish(ctx);
        sceGxmUnmapMemory(base);
        sceKernelFreeMemBlock(block);
        return ok;
    }

    // Checks the swizzled layout this build would write (Morton order on
    // the square part, the longer side's extra bits above it; levels in
    // sequence) against the GPU: each level drawn 1:1 with point sampling
    // from a linear and a swizzled copy must give the same pixels.
    static uint32_t morton(uint32_t x, uint32_t y) {
        uint32_t r = 0;
        for (unsigned b = 0; b < 16; ++b) r |= ((y >> b) & 1) << (2 * b) | ((x >> b) & 1) << (2 * b + 1);
        return r;
    }
    static uint32_t swizzled(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
        const uint32_t side = std::min(w, h);
        unsigned k = 0;
        while ((1u << k) < side) ++k;
        return w > h ? ((x >> k) << (2 * k)) | morton(x & (side - 1), y)
                     : ((y >> k) << (2 * k)) | morton(x, y & (side - 1));
    }
    // The short programs against the dv_* programs on the GPU: every
    // colour C (rows) times every texel T (columns), modulate with texture
    // alpha, then fog F (rows) over C = 255. Read back and compared with
    // the GS's 8-bit formulas (Vita3K writes no surface back: skipped).
    void precisionCheck(fsw::gxm::Display& display) {
        constexpr unsigned total = 256 * 1024;
        SceUID block = sceKernelAllocMemBlock("FSW precision check", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, total, nullptr);
        void* base = nullptr;
        if (block < 0 || sceKernelGetMemBlockBase(block, &base) < 0 ||
            sceGxmMapMemory(base, total, SCE_GXM_MEMORY_ATTRIB_READ) < 0) {
            if (block >= 0) sceKernelFreeMemBlock(block);
            return;
        }
        auto* bytes = static_cast<uint8_t*>(base);
        auto* texels = reinterpret_cast<uint32_t*>(bytes);
        for (unsigned i = 0; i < 256; ++i) texels[i] = i * 0x01010101u;
        auto* quads = reinterpret_cast<Vertex*>(bytes + 4096);
        SceGxmTexture t;
        if (sceGxmTextureInitLinear(&t, texels, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 256, 1, 1) < 0) {
            sceGxmUnmapMemory(base);
            sceKernelFreeMemBlock(block);
            return;
        }
        sceGxmTextureSetMinFilter(&t, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetMagFilter(&t, SCE_GXM_TEXTURE_FILTER_POINT);
        sceGxmTextureSetUAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&t, SCE_GXM_TEXTURE_ADDR_CLAMP);
        BlendDesc none;
        for (int fog = 0; fog < 2; ++fog) {
            DrawState ds;
            ds.texAlpha = true;
            ds.fog = fog != 0;
            ds.fogColour[0] = ds.fogColour[1] = ds.fogColour[2] = 77;
            const unsigned exactIndex = variant::index(false, variant::Modulate, fog, 0);
            const unsigned shortIndex = fastvariant::index(false, variant::Modulate, fog, 0);
            Fragment* programs[2] = {&variants[exactIndex], &fastVariants[shortIndex]};
            if (display.begin(true, 1, false, false) < 0) break;
            bound = {};
            state({}, false);
            sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, sceneWidth - 1, sceneHeight - 1);
            sceGxmSetViewport(ctx, sceneWidth * .5f, sceneWidth * .5f, sceneHeight * .5f, sceneHeight * -.5f, 0, 1);
            sceGxmSetVertexProgram(ctx, draw.vertex);
            sceGxmSetFragmentTexture(ctx, 0, &t);
            sceGxmSetFragmentTexture(ctx, 1, &white);
            unsigned at = 0;
            for (unsigned k = 0; k < 2; ++k) {
                auto* frag = programs[k]->get(patcher, draw.vs.program(), none, 15);
                if (!frag) continue;
                sceGxmSetFragmentProgram(ctx, frag);
                for (unsigned row = 0; row < 256; ++row, at += 6) {
                    const float x0 = k * 300.f, x1 = x0 + 256, y0 = float(row), y1 = y0 + 1;
                    auto ndc = [&](float x, float y, float s) {
                        Vertex v;
                        v.x = x / sceneWidth * 2 - 1;
                        v.y = 1 - y / sceneHeight * 2;
                        v.r = v.g = v.b = v.a = uint8_t(fog ? 255 : row);
                        v.fog = uint8_t(fog ? row : 255);
                        v.s = s;
                        return v;
                    };
                    const Vertex c[] = {ndc(x0, y0, 0), ndc(x1, y0, 1), ndc(x0, y1, 0), ndc(x1, y1, 1)};
                    const int order[] = {0, 1, 2, 1, 3, 2};
                    for (int i = 0; i < 6; ++i) quads[at + i] = c[order[i]];
                    void* buf;
                    const float mapping[] = {1, 1, 0, 0};
                    const float params[] = {0, 1, float(fog), 0, 1, 0, 0, 1, 77, 77, 77, 0, 0, 0, 0, 0,
                        256, 1, 0, 0, 0, 0, 0, 2, 0, 0, float(sceneWidth), float(sceneHeight), 255, 255, 255, 255};
                    float shortParams[24];
                    fastParams(shortParams, ds, variant::Modulate, false, CompareOp::Always, false, -1, 255, 255);
                    sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf);
                    sceGxmSetUniformDataF(buf, drawMapping, 0, 4, mapping);
                    sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf);
                    sceGxmSetUniformDataF(buf, programs[k]->params, 0, k ? 24 : 32, k ? shortParams : params);
                    sceGxmSetVertexStream(ctx, 0, quads + at);
                    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 6);
                }
            }
            display.end();
            sceGxmFinish(ctx);
            const auto* out = static_cast<const uint32_t*>(sceGxmTextureGetData(display.frameTexture(1)));
            const unsigned pitch = sceGxmTextureGetWidth(display.frameTexture(1));
            if (!out) break;
            // Expected bytes: the GS result, alpha as the dv_* output encoding.
            unsigned varied = 0, exactOff = 0, differ[2] = {}, worst[2] = {}, alphaDiffer[2] = {};
            for (unsigned row = 0; row < 256; ++row)
                for (unsigned x = 0; x < 256; ++x) {
                    const unsigned c = fog ? 255 : row, mod = std::min(255u, c * x >> 7);
                    const unsigned rgb = fog ? (row * mod + (255 - row) * 77) >> 8 : mod;
                    const unsigned a = mod == 255 ? 255 : unsigned(std::lround(std::min(mod / 128.0, 254.0 / 255) * 255));
                    varied += out[row * pitch + x] != out[0];
                    for (unsigned k = 0; k < 2; ++k) {
                        const uint32_t p = out[row * pitch + k * 300 + x];
                        const int d = int(p & 255) - int(rgb);
                        if (d) ++differ[k];
                        worst[k] = std::max<unsigned>(worst[k], unsigned(std::abs(d)));
                        alphaDiffer[k] += int(p >> 24) != int(a);
                    }
                    exactOff += (out[row * pitch + x] & 255) != (out[row * pitch + 300 + x] & 255);
                }
            if (!varied) {
                std::fprintf(stderr, "gpu selftest precision: no picture read back (not checked)\n");
                break;
            }
            std::fprintf(stderr, "gpu selftest precision %s: dv_* %u of 65536 off the GS value (max %u, alpha %u), "
                         "short %u (max %u, alpha %u), short vs dv_* %u differ\n", fog ? "fog" : "modulate",
                         differ[0], worst[0], alphaDiffer[0], differ[1], worst[1], alphaDiffer[1], exactOff);
        }
        sceGxmFinish(ctx);
        sceGxmUnmapMemory(base);
        sceKernelFreeMemBlock(block);
    }
    void swizzleCheck(fsw::gxm::Display& display) {
        constexpr unsigned maxLevels = 8, total = 1024 * 1024;
        SceUID block = sceKernelAllocMemBlock("FSW swizzle check", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, total, nullptr);
        void* base = nullptr;
        if (block < 0 || sceKernelGetMemBlockBase(block, &base) < 0 ||
            sceGxmMapMemory(base, total, SCE_GXM_MEMORY_ATTRIB_READ) < 0) {
            if (block >= 0) sceKernelFreeMemBlock(block);
            return;
        }
        auto* bytes = static_cast<uint8_t*>(base);
        auto* quad = reinterpret_cast<Vertex*>(bytes);
        auto* palette = reinterpret_cast<uint32_t*>(bytes + 1024);
        for (unsigned i = 0; i < 256; ++i) palette[i] = 0xff000000u | (i * 0x9e3779b1u >> 8 & 0xffffff);
        auto put = [](uint8_t* buf, size_t index, unsigned bits, uint32_t v) {
            if (bits == 4) buf[index / 2] = uint8_t((buf[index / 2] & ~(15 << (index & 1) * 4)) | (v & 15) << (index & 1) * 4);
            else std::memcpy(buf + index * (bits / 8), &v, bits / 8);
        };
        uint32_t seed = 99;
        struct Config { unsigned bits, w, h, levels = 5; };
        const Config configs[] = {{8, 64, 32}, {8, 32, 64}, {32, 64, 32}, {32, 32, 64}, {16, 64, 32}, {16, 32, 64},
                                  {4, 64, 32}, {4, 32, 64}, {8, 128, 16}, {8, 16, 128}, {4, 128, 16}, {4, 16, 128},
                                  {8, 64, 64}, {32, 64, 64}, {4, 64, 64}, {8, 256, 256, 1}, {8, 256, 128, 2},
                                  {4, 256, 256, 1}, {32, 256, 256, 1}, {8, 128, 128, 2}, {8, 256, 128, 1}, {4, 256, 32, 1},
                                  {8, 128, 256, 1}, {32, 64, 32, 1}, {8, 64, 32, 2}, {8, 64, 32, 6}, {8, 64, 32, 7}};
        for (const auto& cfg : configs) {
            const unsigned bpp = cfg.bits, w = cfg.w, h = cfg.h, levels = cfg.levels;
            auto* linear = bytes + 4096;
            auto* swz = bytes + 4096 + 384 * 1024;
            std::memset(linear, 0, 768 * 1024);
            size_t lin = 0, sw = 0;
            unsigned lw = w, lh = h;
            for (unsigned l = 0; l < levels; ++l) {
                const unsigned row = (lw + 7) & ~7u;
                for (unsigned y = 0; y < lh; ++y)
                    for (unsigned x = 0; x < lw; ++x) {
                        seed = seed * 1664525u + 1013904223u;
                        const uint32_t v = bpp <= 8 ? seed >> 24 : bpp == 16 ? (seed >> 16) | 0x8000u : (seed | 0xff000000u);
                        put(linear, lin + size_t(y) * row + x, bpp, v);
                        put(swz, sw + swizzled(x, y, lw, lh), bpp, v);
                    }
                lin += size_t(row) * lh;
                sw += size_t(lw) * lh;
                lw = std::max(1u, lw / 2);
                lh = std::max(1u, lh / 2);
            }
            // The upload's own conversion must give the same bytes.
            {
                std::vector<uint8_t> converted(SwizzledBytes(w, h, levels, bpp));
                Swizzle(linear, converted.data(), w, h, levels, bpp);
                const bool same = !std::memcmp(converted.data(), swz, converted.size());
                if (!same) std::fprintf(stderr, "gpu selftest swizzle conversion differs from the check layout\n");
            }
            const auto format = bpp == 4 ? SCE_GXM_TEXTURE_FORMAT_P4_ABGR : bpp == 8 ? SCE_GXM_TEXTURE_FORMAT_P8_ABGR :
                                bpp == 16 ? SCE_GXM_TEXTURE_FORMAT_U1U5U5U5_ABGR : SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
            SceGxmTexture t[2];
            if (sceGxmTextureInitLinear(&t[0], linear, format, w, h, levels) < 0 ||
                sceGxmTextureInitSwizzled(&t[1], swz, format, w, h, levels) < 0) break;
            if (bpp <= 8) {
                sceGxmTextureSetPalette(&t[0], palette);
                sceGxmTextureSetPalette(&t[1], palette);
            }
            auto& program = variants[variant::index(false, variant::Decal, false, 1)];
            auto* frag = program.get(patcher, draw.vs.program(), {}, 15);
            if (!frag) break;
            // Copy 0 at x 0, copy 1 at x 128; level l below level l - 1.
            unsigned top[maxLevels];
            for (unsigned l = 0, y = 0; l < levels; ++l) {
                top[l] = y;
                y += std::max(1u, h >> l) + 2;
            }
            if (display.begin(true, 1, false, false) < 0) break;
            bound = {};
            state({}, false);
            sceGxmSetRegionClip(ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, sceneWidth - 1, sceneHeight - 1);
            sceGxmSetViewport(ctx, sceneWidth * .5f, sceneWidth * .5f, sceneHeight * .5f, sceneHeight * -.5f, 0, 1);
            sceGxmSetVertexProgram(ctx, draw.vertex);
            sceGxmSetFragmentProgram(ctx, frag);
            sceGxmSetFragmentTexture(ctx, 1, &white);
            unsigned at = 0;
            for (unsigned copy = 0; copy < 2; ++copy) {
                sceGxmTextureSetMinFilter(&t[copy], SCE_GXM_TEXTURE_FILTER_POINT);
                sceGxmTextureSetMagFilter(&t[copy], SCE_GXM_TEXTURE_FILTER_POINT);
                sceGxmTextureSetMipFilter(&t[copy], SCE_GXM_TEXTURE_MIP_FILTER_DISABLED);
                sceGxmSetFragmentTexture(ctx, 0, &t[copy]);
                for (unsigned l = 0; l < levels; ++l, at += 6) {
                    const float x0 = copy * float(std::max(128u, w)), y0 = float(top[l]), x1 = x0 + std::max(1u, w >> l),
                                y1 = y0 + std::max(1u, h >> l);
                    auto ndc = [&](float x, float y, float s, float tt) {
                        Vertex v;
                        v.x = x / sceneWidth * 2 - 1;
                        v.y = 1 - y / sceneHeight * 2;
                        v.r = v.g = v.b = v.a = 0x80;
                        v.s = s;
                        v.t = tt;
                        return v;
                    };
                    const Vertex c[] = {ndc(x0, y0, 0, 0), ndc(x1, y0, 1, 0), ndc(x0, y1, 0, 1), ndc(x1, y1, 1, 1)};
                    const int order[] = {0, 1, 2, 1, 3, 2};
                    for (int i = 0; i < 6; ++i) quad[at + i] = c[order[i]];
                    void* buf;
                    const float mapping[] = {1, 1, 0, 0};
                    const float params[] = {1, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
                        float(w), float(h), 0, 0, float(l), 0, float(levels - 1), 1,
                        0, 0, float(sceneWidth), float(sceneHeight), 255, 255, 255, 255};
                    sceGxmReserveVertexDefaultUniformBuffer(ctx, &buf);
                    sceGxmSetUniformDataF(buf, drawMapping, 0, 4, mapping);
                    sceGxmReserveFragmentDefaultUniformBuffer(ctx, &buf);
                    sceGxmSetUniformDataF(buf, program.params, 0, 32, params);
                    sceGxmSetVertexStream(ctx, 0, quad + at);
                    sceGxmDraw(ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 6);
                }
            }
            display.end();
            sceGxmFinish(ctx);
            const auto* out = static_cast<const uint32_t*>(sceGxmTextureGetData(display.frameTexture(1)));
            const unsigned pitch = sceGxmTextureGetWidth(display.frameTexture(1));
            unsigned bad = 0, first = levels;
            for (unsigned l = 0; l < levels && out; ++l) {
                unsigned differ = 0;
                const unsigned lw = std::max(1u, w >> l), lh = std::max(1u, h >> l);
                for (unsigned y = 0; y < lh; ++y)
                    for (unsigned x = 0; x < lw; ++x)
                        differ += out[(top[l] + y) * pitch + x] != out[(top[l] + y) * pitch + std::max(128u, w) + x];
                if (differ && first == levels) first = l;
                bad += differ;
            }
            // The linear copy's texels are random: a uniform level 0 means
            // nothing was read back (Vita3K does not write rendered
            // surfaces back to memory), and "match" would mean nothing.
            unsigned varied = 0;
            for (unsigned x = 1; out && x < std::min(w, 64u); ++x) varied += out[top[0] * pitch + x] != out[top[0] * pitch];
            std::fprintf(stderr, "gpu selftest swizzle layout %2u-bit %ux%u, %u levels: %s", bpp, w, h, levels,
                         !varied ? "no picture read back (not checked)" : bad ? "MISMATCH" : "match");
            if (bad) std::fprintf(stderr, " from level %u (%u pixels differ)", first, bad);
            std::fprintf(stderr, "\n");
        }
        sceGxmFinish(ctx);
        sceGxmUnmapMemory(base);
        sceKernelFreeMemBlock(block);
    }

    // Frame n signals notes[n & 1] = n when its last scene completes.
    volatile unsigned* notes = nullptr;
    unsigned frame = 0;
};

Renderer::~Renderer() {
    delete state;
    indexedMeshTransforms = false;
    meshBatchLimit = 0;
    streamRigidBatches = false;
    shareLightmapUniforms = false;
    deferBatchUniforms = false;
}
bool Renderer::init() {
    if (display.init() < 0) return false;
    state = new State(display.context());
    if (!state->init()) return false;
    // Two words of the shared notification region.
    state->notes = sceGxmGetNotificationRegion() + 8;
    state->notes[0] = 0;
    state->notes[1] = 0;
    indexedMeshTransforms = true;
    meshBatchLimit = 32;
    streamRigidBatches = true;
    shareLightmapUniforms = true;
    deferBatchUniforms = true;
    return true;
}
// Optional for in-place updates that still have an older shader directory.
// Only enable the new reader path once the program is ready.
bool Renderer::initVolumeProgram() {
    if (!state) return false;
    auto& s = *state;
    if (!s.volumeStage.load(s.patcher, "app0:shaders/shadow.vp.gxp")) return false;
    const auto* corner = s.volumeStage.param("corner");
    s.volumeMapping = s.volumeStage.param("mapping");
    if (!corner || !s.volumeMapping) return false;
    SceGxmVertexAttribute attr{0, 0, SCE_GXM_ATTRIBUTE_FORMAT_U16, 4, 0};
    attr.regIndex = sceGxmProgramParameterGetResourceIndex(corner);
    SceGxmVertexStream stream{sizeof(VolumeStream::Corner), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    return sceGxmShaderPatcherCreateVertexProgram(s.patcher, s.volumeStage.id, &attr, 1, &stream, 1,
                                                 &s.volumeProgram) >= 0;
}

void Renderer::setSeparableEffects(bool on, bool halfBloom, bool halfVertical, bool compactBloom) {
    if (state) state->compactBloom = compactBloom;
    if (state) state->halfBloom = halfBloom;
    if (state) state->halfVertical = halfVertical;
    if (state) state->separable = on;
}
bool Renderer::uploadTexture(render::TextureId id) {
    return state && state->resources.upload(render::Textures(), id);
}

void Renderer::releaseDestroyed() {
    if (!state) return;
    sceGxmFinish(display.context());
    state->resources.releaseDestroyed(render::Textures(), render::Meshes());
}

bool Renderer::idle() const {
    if (!state) return true;
    const unsigned frame = state->frame + 1;
    return frame <= 2 || state->notes[frame & 1] >= frame - 2;
}

bool Renderer::present(const render::DisplayList& list, Output output) {
    return prepare(list) && record(list, output, false);
}

bool Renderer::prepare(const render::DisplayList& list) {
    auto& s = *state;
    const unsigned frame = ++s.frame;
    const unsigned slot = frame & 1;
    // Frame n - 1 may still be on the GPU while this one is recorded.
    // Wait only for frame n - 2, the last user of this ring.
    const auto waitStart = sceKernelGetProcessTimeWide();
    if (frame > 2) {
        const SceGxmNotification previous{s.notes + slot, frame - 2};
        sceGxmNotificationWait(&previous);
    }
    finishWaitUs = sceKernelGetProcessTimeWide() - waitStart;
    return s.resources.prepare(list, render::Textures(), render::Meshes(), frame > 2 ? frame - 2 : 0, frame);
}

bool Renderer::record(const render::DisplayList& list, Output output, bool onHelper) {
    auto& s = *state;
    const unsigned frame = s.frame;
    const unsigned slot = frame & 1;
    // The optional PAL strip shader addresses native pixels directly.
    const auto size = vita::resolution(output.dither ? int(Height) : output.height);
    s.sceneWidth = size.width;
    s.sceneHeight = size.height;
    if (display.resize(s.sceneWidth, s.sceneHeight) < 0) return false;
    // Display scaling (opt-in): a smaller scene goes to the
    // screen at its own size and the display scales it, instead of a GPU
    // pass drawing all 960x544 pixels. Off again if the display refuses.
    const bool native = s.sceneWidth == int(Width) && s.sceneHeight == int(Height);
    if (displayScaling && fsw::gxm::Display::scalingRefused()) {
        std::fprintf(stderr, "display scaling refused by the display (0x%08x): GPU scaling\n",
                     unsigned(fsw::gxm::Display::scalingRefused()));
        displayScaling = false;
    }
    const bool scaled = displayScaling && vita::canScaleDisplay(size) && !s.measuring;
    if (display.setScanout(scaled ? s.sceneWidth : Width, scaled ? s.sceneHeight : Height, output.halfRate) < 0) return false;
    // At the scanout size with neutral brightness and colours the remap
    // pass copies the frame unchanged: draw into the scanout buffer instead.
    // A self-test replay renders off screen and never flips.
    const bool direct = output.brightness == 100 && !output.tone && !output.dither && !s.measuring &&
                        (native || scaled);
    if (display.setDirect(direct) < 0) return false;
    if (!s.prepareFrame(list, slot, onHelper)) return false;
    s.lightingMisses.clear();
    bool ok = s.replay(display, list, onHelper);
    streamBytes = list.vertices().size() * sizeof(Vertex) + list.indices().size() * sizeof(uint16_t) +
                  list.shadowRows().size() * sizeof(VolumeStream::Row) +
                  list.shadowCorners().size() * sizeof(VolumeStream::Corner) + s.stripUsed * sizeof(State::StripVertex);
    ringBytes = s.capacity[slot];
    const SceGxmNotification done{s.notes + slot, frame};
    discardDraws = s.discardDraws;
    s.discardDraws = 0;
    if (s.measuring) {
        ok = display.end(&done) >= 0 && ok;
    } else if (direct) {
        ok = display.end(&done) >= 0 && ok && display.flip() >= 0;
    } else {
        if (display.end() < 0 || !ok || display.begin(false) < 0) return false;
        output.dither &= list.output() == FrameOutput::Remap16;
        ok = scaled ? s.resolve(display.frameTexture(), output, s.sceneWidth, s.sceneHeight)
                    : s.resolve(display.frameTexture(), output);
        ok = display.end(&done) >= 0 && ok;
    }
    if (ok && !s.measuring)
        s.resources.warmLighting(s.lightingMisses, s.hostUniforms);
    scenes = display.takeStats();
    texels = s.texels;
    s.texels = 0;
    return ok;
}

void Renderer::setGeneralProgram(bool on) {
    if (state) state->force = state->normalForce = on ? ForceLegacy : ForceNone;
}

void Renderer::setGeneralMeshProgram(bool on) {
    if (state) state->generalMesh = state->normalGeneralMesh = on;
}

void Renderer::setHalfPrograms(bool on) {
    if (state) state->half = state->normalHalf = on;
}

void Renderer::setFastPrograms(bool on) {
    if (state) state->fast = state->normalFast = on;
}

void Renderer::setTwoSidedVolumes(int mode) {
    if (!state) return;
    state->twoSidedVolumes = mode != 0;
    state->twoSidedFrontCCW = mode == 2;
}

void Renderer::setScissorClip(bool on) {
    if (state) state->clipOn = state->normalClipOn = on;
}

void Renderer::setDisplayScaling(bool on) { displayScaling = on; }

void Renderer::setGpuTiming(bool on) {
    gpuTiming = on;
    display.setTiming(on);
}

bool Renderer::selfTest() {
    if (!state) return false;
    const auto start = sceKernelGetProcessTimeWide();
    const bool ok = state->selfTest(display);
    if (ok) state->swizzleCheck(display);
    if (ok) state->precisionCheck(display);
    std::fprintf(stderr, "gpu selftest: synthetic part %s in %.1f s\n", ok ? "done" : "FAILED",
                 (sceKernelGetProcessTimeWide() - start) * 1e-6);
    return ok;
}

// Replays one shown list off screen with each forced program set, GPU
// timed scene by scene (Display::setTiming), and logs the table.
void Renderer::measureFrame(const render::DisplayList& list, Output output, const char* tag) {
    if (!state) return;
    auto& s = *state;
    struct Mode {
        const char* name;
        int force, height;
        bool generalMesh = false;
        bool noClip = false;
        bool half = false;
        bool exact = false;
        int only = 0;
        unsigned fastMask = 7;
        bool merge = true;
        bool compare = false;  // picture compared with the exact row's
        bool dependent = false;
        State::Geometry geometry = State::Normal;
        bool fullDual = false;
        bool keepTests = false;
        bool slim = true;
    };
    const Mode modes[] = {{"exact dv_* programs (no short ones)", ForceNone, output.height, false, false, false, true, 0,
                           7, false},
                          {"current programs", ForceNone, output.height, false, false, false, false, 0, 7, true, true},
                          {"current, without the slim programs", ForceNone, output.height, false, false, false, false,
                           0, 7, true, true, false, State::Normal, false, false, false},
                          {"current, keep mesh alpha tests", ForceNone, output.height, false, false, false, false,
                           0, 7, true, false, false, State::Normal, false, true},
                          {"current, full dual vertex math", ForceNone, output.height, false, false, false, false,
                           0, 7, true, false, false, State::Normal, true},
                          {"current, lightmap passes apart", ForceNone, output.height, false, false, false, false, 0,
                           7, false, true},
                          {"exact, lightmap passes merged", ForceNone, output.height, false, false, false, true, 0, 7,
                           true, true},
                          {"short programs on meshes (hardware LOD)", ForceNone, output.height, false, false, false,
                           false, 0, 1, false, true},
                          {"short programs on meshes (original LOD)", ForceNone, output.height, false, false, false,
                           false, 0, 2, false, true},
                          {"short programs on display lists", ForceNone, output.height, false, false, false, false, 0,
                           4, false, true},
                          {"current, every hardware read dependent", ForceNone, output.height, false, false, false,
                           false, 0, 7, true, true, true},
                          {"general draw.fp (old build)", ForceLegacy, output.height},
                          {"general mesh.vp", ForceNone, output.height, true},
                          {"general draw.fp and mesh.vp", ForceLegacy, output.height, true},
                          {"scissor by discard (no CPU clip)", ForceNone, output.height, false, true},
                          {"half precision programs", ForceNone, output.height, false, false, true},
                          {"flat colour, no texture fetch", ForceFlat, output.height},
                          {"constant colour program (const.fp)", ForceConst, output.height, false, false, false,
                           false, 0, 7, false},
                          {"const.fp, merged", ForceConst, output.height},
                          {"const.fp, no stencil", ForceConst, output.height, false, false, false, false, -5},
                          {"const.fp, rigid position only", ForceConst, output.height, false, false, false,
                           false, -5, 7, true, false, false, State::RigidPosition},
                          {"const.fp, position only", ForceConst, output.height, false, false, false, false,
                           -5, 7, true, false, false, State::Position},
                          {"const.fp, position collapsed", ForceConst, output.height, false, false, false,
                           false, -5, 7, true, false, false, State::CollapsePosition},
                          {"without opaque mesh draws", ForceNone, output.height, false, false, false, false, -1},
                          {"without mesh draws with discard", ForceNone, output.height, false, false, false, false, -2},
                          {"without blended mesh draws", ForceNone, output.height, false, false, false, false, -3},
                          {"without display-list draws", ForceNone, output.height, false, false, false, false, -4},
                          {"without stencil draws", ForceNone, output.height, false, false, false, false, -5},
                          {"only opaque mesh draws", ForceNone, output.height, false, false, false, false, 1},
                          {"only mesh draws with discard", ForceNone, output.height, false, false, false, false, 2},
                          {"only blended mesh draws", ForceNone, output.height, false, false, false, false, 3},
                          {"only display-list draws", ForceNone, output.height, false, false, false, false, 4},
                          {"only stencil draws", ForceNone, output.height, false, false, false, false, 5},
                          {"current programs, 1x1 textures", ForceWhite, output.height},
                          {"current programs at 800x450", ForceNone, 450},
                          {"current programs at 720x408", ForceNone, 408},
                          {"exact dv_* programs at 720x408", ForceNone, 408, false, false, false, true},
                          {"general draw.fp at 720x408", ForceLegacy, 408},
                          {"collapsed XY", ForceNone, output.height, false, false, false, false, 0, 7, true,
                           false, false, State::Collapse},
                          {"collapsed XY, first triangle", ForceNone, output.height, false, false, false, false, 0,
                           7, true, false, false, State::FirstTriangle}};
    constexpr int frames = 6;
    const unsigned chosenSlim = slimPrograms;
    // The replayed pictures read back: the exact row's, and each compared
    // row's against it (written as ux0:data/FSW/replay_<tag>_<row>.ppm).
    std::vector<uint32_t> exactPicture, picture;
    unsigned pictureWidth = 0, pictureHeight = 0;
    auto writePicture = [&](const std::vector<uint32_t>& p, size_t row) {
        char name[96];
        std::snprintf(name, sizeof name, "ux0:data/FSW/replay_%s_%u.ppm", tag, unsigned(row));
        if (auto* f = std::fopen(name, "wb")) {
            std::fprintf(f, "P6 %u %u 255\n", pictureWidth, pictureHeight);
            std::vector<uint8_t> rgb(p.size() * 3);
            for (size_t i = 0; i < p.size(); ++i) {
                rgb[i * 3] = uint8_t(p[i]);
                rgb[i * 3 + 1] = uint8_t(p[i] >> 8);
                rgb[i * 3 + 2] = uint8_t(p[i] >> 16);
            }
            std::fwrite(rgb.data(), 1, rgb.size(), f);
            std::fclose(f);
        }
    };
    std::fprintf(stderr, "gpu selftest frame %s: %u draws, %u mesh uniforms, %u vertices, %d frames per row\n", tag,
                 unsigned(list.draws().size()), unsigned(list.meshUniforms().size()), unsigned(list.vertices().size()),
                 frames);
    // One census of the shown list: the reasons for discard.
    s.census = true;
    s.classes = {};
    s.blendedDualSecond = {};
    s.scissorOnly = s.alphaOnly = s.both = s.fogPasses = 0;
    s.alphaTests.clear();
    s.programUse.clear();
    s.slimUse.clear();
    s.meshProgramUse.clear();
    s.mergeRefusals.clear();
    s.clippedDraws = 0;
    present(list, output);
    s.census = false;
    for (unsigned i = 1; i < s.classes.size(); ++i)
        std::fprintf(stderr, "gpu selftest frame %s class %u: %u draws, %u triangles\n", tag, i,
                     s.classes[i].draws, s.classes[i].triangles);
    std::fprintf(stderr, "gpu selftest frame %s blended dual second pass: %u draws, %u triangles\n", tag,
                 s.blendedDualSecond.draws, s.blendedDualSecond.triangles);
    for (const auto& [why, n] : s.mergeRefusals)
        std::fprintf(stderr, "gpu selftest frame %s lightmap triples kept apart by check %d: %u\n", tag, why, n);
    std::fprintf(stderr, "gpu selftest frame %s scissor: %u draws clipped on the CPU instead of discard\n", tag,
                 s.clippedDraws);
    std::fprintf(stderr, "gpu selftest frame %s discard: scissor only %u, alpha test only %u, both %u\n", tag,
                 s.scissorOnly, s.alphaOnly, s.both);
    std::fprintf(stderr, "gpu selftest frame %s redundant fogged alpha tests retained: %u\n", tag, s.fogPasses);
    for (const auto& [key, n] : s.alphaTests) {
        const auto [op, ref, invert, texAlpha, function, mesh, blend, mask, depth] = key;
        std::fprintf(stderr, "gpu selftest frame %s alpha test op %d ref %d invert %d texture alpha %d function %d %s "
                     "blend %d mask %d depth write %d: %u\n",
                     tag, op, ref, invert, texAlpha, function, mesh ? "mesh" : "list", blend, mask, depth, n);
    }
    for (const auto& [index, n] : s.programUse)
        std::fprintf(stderr, "gpu selftest frame %s program %s: %u draws\n", tag,
                     index == ~0u ? "draw" : index >= fastvariant::censusBase ?
                     fastvariant::name(index - fastvariant::censusBase).c_str() : variant::name(index).c_str(), n);
    for (const auto& [name, n] : s.slimUse)
        std::fprintf(stderr, "gpu selftest frame %s program %s: %u draws\n", tag, name.c_str(), n);
    for (const auto& [index, stats] : s.meshProgramUse) {
        const int key = index - meshvariant::count;
        char merged[16];
        if (key >= 0) std::snprintf(merged, sizeof merged, "ml_%d%d%d", key >> 2 & 1, (key >> 1 & 1) + 1, key & 1);
        std::fprintf(stderr, "gpu selftest frame %s mesh program %s: %u draws, %u vertices, %u triangles, "
                     "indexed u16 %u u32 %u, two-sided triangles %u\n", tag,
                     key >= 0 ? merged : meshvariant::name(index).c_str(), stats.draws, stats.vertices,
                     stats.triangles, stats.draws - stats.wideDraws, stats.wideDraws, stats.twoSidedTriangles);
    }
    const bool timing = gpuTiming;
    display.setTiming(true);
    s.measuring = true;
    size_t capture = 0;
    for (const auto& m : modes) {
        if (m.fullDual && !s.meshProgramUse.count(meshvariant::prelitW) && !s.meshProgramUse.count(meshvariant::prelit) &&
            !s.meshProgramUse.count(meshvariant::dual) &&
            !s.meshProgramUse.count(meshvariant::single) && !s.meshProgramUse.count(meshvariant::fogDual)) continue;
        s.keepTests = m.keepTests;
        s.fullDual = m.fullDual || m.exact;
        s.geometry = m.geometry;
        s.force = m.force;
        s.generalMesh = m.generalMesh || s.normalGeneralMesh;
        s.clipOn = !m.noClip && s.normalClipOn;
        s.half = m.half || s.normalHalf;
        s.fast = !m.exact && s.normalFast;
        slimPrograms = m.exact || !m.slim ? 0 : chosenSlim;
        s.onlyClass = m.only;
        s.fastMask = m.fastMask;
        s.mergeLightmaps = m.merge;
        s.dependentReads = m.dependent;
        auto out = output;
        out.height = m.height;
        out.dither = false;
        s.mergedDraws = 0;
        present(list, out);  // warm-up: programs patched, ring sized
        sceGxmFinish(display.context());
        display.takeStats();
        const unsigned merged = s.mergedDraws;
        // Only picture rows consume a capture number. Compare both
        // controls against the preceding current row, before
        // changing the render size or touching the frame with other tests.
        const bool reference = &m == modes;
        if (reference || m.compare || m.fullDual || m.keepTests) {
            const auto* frame = display.frameTexture(0);
            const auto* data = frame ? static_cast<const uint32_t*>(sceGxmTextureGetData(frame)) : nullptr;
            auto& p = reference ? exactPicture : picture;
            if (m.fullDual || m.keepTests) {
                if (data && !picture.empty()) {
                    const unsigned pitch = sceGxmTextureGetWidth(frame);
                    unsigned changed = 0;
                    for (unsigned y = 0; y < pictureHeight; ++y)
                        for (unsigned x = 0; x < pictureWidth; ++x)
                            changed += data[y * pitch + x] != picture[y * pictureWidth + x];
                    std::fprintf(stderr, "gpu selftest frame %s %s RGBA: %u of %u pixels changed\n",
                                 tag, m.keepTests ? "mesh alpha" : "dual vertex", changed, unsigned(picture.size()));
                }
            } else {
                p.clear();
                if (data) {
                    const unsigned pitch = sceGxmTextureGetWidth(frame);
                    pictureWidth = unsigned(s.sceneWidth);
                    pictureHeight = unsigned(s.sceneHeight);
                    p.resize(size_t(pictureWidth) * pictureHeight);
                    for (unsigned y = 0; y < pictureHeight; ++y)
                        std::memcpy(&p[size_t(y) * pictureWidth], data + size_t(y) * pitch, pictureWidth * 4);
                }
                if (reference) writePicture(exactPicture, capture++);
            }
        }
        unsigned long long gpu = 0, frame = 0, effects = 0, wall = 0;
        unsigned discards = 0;
        double scenes = 0;
        for (int i = 0; i < frames; ++i) {
            const auto start = sceKernelGetProcessTimeWide();
            present(list, out);
            wall += sceKernelGetProcessTimeWide() - start;
            gpu += (this->scenes.frameUs + this->scenes.effectUs + this->scenes.displayUs);
            frame += this->scenes.frameUs;
            effects += this->scenes.effectUs;
            scenes += this->scenes.scenes;
            discards += discardDraws;
        }
        std::fprintf(stderr, "gpu selftest frame %s %-32s gpu %7.2f ms (frame %.2f, effects %.2f)  wall %7.2f ms  "
                     "scenes %.1f  discard draws %u  merged lightmap draws %u\n", tag, m.name, gpu / 1000.0 / frames,
                     frame / 1000.0 / frames, effects / 1000.0 / frames, wall / 1000.0 / frames, scenes / frames,
                     discards / frames, merged);
        if (m.compare && picture.size() == exactPicture.size() && !picture.empty()) {
            unsigned long long sum = 0;
            unsigned differ = 0, over2 = 0, over8 = 0, worst = 0;
            for (size_t i = 0; i < picture.size(); ++i) {
                unsigned pixelWorst = 0;
                for (int c = 0; c < 24; c += 8) {
                    const unsigned d = unsigned(std::abs(int(picture[i] >> c & 255) - int(exactPicture[i] >> c & 255)));
                    sum += d;
                    pixelWorst = std::max(pixelWorst, d);
                }
                differ += pixelWorst > 0;
                over2 += pixelWorst > 2;
                over8 += pixelWorst > 8;
                worst = std::max(worst, pixelWorst);
            }
            std::fprintf(stderr, "gpu selftest frame %s picture %s vs exact: mean %.3f levels, %.2f%% pixels differ, "
                         "%.3f%% by more than 2, %.3f%% by more than 8, max %u\n", tag, m.name,
                         double(sum) / (3.0 * picture.size()), 100.0 * differ / picture.size(),
                         100.0 * over2 / picture.size(), 100.0 * over8 / picture.size(), worst);
            writePicture(picture, capture++);
        }
    }
    s.keepTests = false;
    s.fullDual = false;
    s.geometry = State::Normal;
    slimPrograms = chosenSlim;
    // Bisection: the draws whose short programs or merge move pixels by
    // more than 8 levels (the exact row's picture as reference).
    if (!exactPicture.empty()) {
        s.force = ForceNone;
        s.generalMesh = s.normalGeneralMesh;
        s.clipOn = s.normalClipOn;
        s.half = s.normalHalf;
        s.fast = s.normalFast;
        s.onlyClass = 0;
        s.fastMask = 7;
        s.mergeLightmaps = true;
        s.dependentReads = false;
        auto out = output;
        out.dither = false;
        auto far = [&](size_t lo, size_t hi) {
            s.fastFirst = lo;
            s.fastLast = hi;
            present(list, out);
            sceGxmFinish(display.context());
            display.takeStats();
            const auto* frame = display.frameTexture(0);
            const auto* data = frame ? static_cast<const uint32_t*>(sceGxmTextureGetData(frame)) : nullptr;
            if (!data) return 0u;
            const unsigned pitch = sceGxmTextureGetWidth(frame);
            unsigned n = 0;
            for (unsigned y = 0; y < pictureHeight; ++y)
                for (unsigned x = 0; x < pictureWidth; ++x) {
                    const uint32_t a = data[size_t(y) * pitch + x], b = exactPicture[size_t(y) * pictureWidth + x];
                    for (int c = 0; c < 24; c += 8)
                        if (std::abs(int(a >> c & 255) - int(b >> c & 255)) > 8) {
                            ++n;
                            break;
                        }
                }
            return n;
        };
        const size_t total = list.draws().size();
        size_t lo = 0, hi = total;
        unsigned found = far(lo, hi);
        std::fprintf(stderr, "gpu selftest frame %s bisect: %u pixels off by more than 8 with every draw short\n", tag,
                     found);
        for (int round = 0; found > 50 && round < 4; ++round) {
            while (hi - lo > 1) {
                const size_t mid = (lo + hi) / 2;
                const unsigned left = far(lo, mid);
                if (left > 50) { hi = mid; found = left; continue; }
                const unsigned right = far(mid, hi);
                if (right > 50) { lo = mid; found = right; continue; }
                break;  // only together
            }
            std::fprintf(stderr, "gpu selftest frame %s bisect: draws %u..%u alone: %u pixels\n", tag, unsigned(lo),
                         unsigned(hi - 1), found);
            for (size_t i = lo; i < hi && i < lo + 4; ++i) {
                const auto& d = list.draws()[i];
                const auto& st = d.state;
                const auto* t = s.resources.texture(st.texture);
                const int mode0 = d.kind == DrawKind::Mesh && d.mesh.uniform < list.meshUniforms().size() ?
                    list.meshUniforms()[d.mesh.uniform].mode[0] : -1;
                const int mode2 = d.kind == DrawKind::Mesh && d.mesh.uniform < list.meshUniforms().size() ?
                    list.meshUniforms()[d.mesh.uniform].mode[2] : -1;
                std::fprintf(stderr, "gpu selftest frame %s draw %u: kind %d count %u mesh mode %d flags %x tex %u "
                             "(%ux%u levels %u bits %u) second %u fn %d combine %d texAlpha %d fog %d blend %d:%d/%d/%d "
                             "k %.3f test %d ref %d fail %d mask %x depth %d/%d stencil %d sampler %d/%d mip %d/%d "
                             "wrap %d/%d lod k %.2f l %.2f max %.1f grad %d nearest %d\n", tag, unsigned(i),
                             int(d.kind), d.count, mode0, mode2, unsigned(st.texture),
                             t ? sceGxmTextureGetWidth(&t->handle) : 0, t ? sceGxmTextureGetHeight(&t->handle) : 0,
                             t ? sceGxmTextureGetMipmapCount(&t->handle) : 0, t ? unsigned(t->bits) : 0,
                             unsigned(st.secondTexture), int(st.texFunc), int(st.combine), int(st.texAlpha), st.fog,
                             st.blend.enable, int(st.blend.src), int(st.blend.dst), int(st.blend.op), st.blend.constant,
                             int(st.alphaTest), st.alphaRef, int(st.alphaFail), st.colourMask, int(st.depthTest),
                             st.depthWrite, int(st.stencil), int(st.sampler.mag), int(st.sampler.min),
                             st.sampler.mipmap, st.sampler.mipLinear, int(st.sampler.wrapU), int(st.sampler.wrapV),
                             st.lod.k, st.lod.lScale, st.lod.maxLevel, st.lod.gradients, st.lod.nearestLevel);
            }
            // the next culprit: from the draw after this one to the end
            lo = hi;
            hi = total;
            if (lo >= hi) break;
            found = far(lo, hi);
        }
        s.fastFirst = 0;
        s.fastLast = ~size_t(0);
    }
    s.force = s.normalForce;
    s.generalMesh = s.normalGeneralMesh;
    s.clipOn = s.normalClipOn;
    s.half = s.normalHalf;
    s.fast = s.normalFast;
    s.onlyClass = 0;
    s.fastMask = 7;
    s.mergeLightmaps = true;
    s.dependentReads = false;
    s.measuring = false;
    display.setTiming(timing);
    sceGxmFinish(display.context());
}
} // namespace fsw::gxm


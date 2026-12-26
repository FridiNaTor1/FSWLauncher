#pragma once
// The slim pixel programs (gxm/slim.fp.in, slimlight.fp, slimclouds.fp and
// layer.*): which draws they can take, and their constants folded on the
// CPU. They draw what fast.fp.in draws, in half precision; the SGX runs a
// pixel program once per covered layer, so its length is the frame's
// largest cost (notes/VITA.md).
#include "render/display_list.h"
#include <algorithm>
#include <array>
#include <span>

namespace fsw::gxm {

// [vita] slim_programs, a sum of the draws that take them (default all).
enum SlimUse : unsigned {
    SlimLists = 1, SlimMeshes = 2, SlimLightmaps = 4, SlimSky = 8,
    SlimStencil = 16,  // draws that only count in the stencil buffer run no pixel program
    SlimOpaque = 32,   // One / Zero blending is a plain write (the GPU then skips hidden pixels)
    SlimPost = 64,     // bloom and display pass: short programs, the bloom on a half-size render target
    SlimAll = 127,
};
inline unsigned slimPrograms = SlimAll;

// What the vertices of a display-list draw allow.
struct ListRange {
    bool known = false;
    bool unitQ = false;   // every Q is 1: the texture is read at (s, t)
    bool bright = false;  // some colour channel is above 128
    uint8_t low = 0, high = 255;  // alpha
    ListRange() = default;
    explicit ListRange(std::span<const render::Vertex> vertices) : known(true), unitQ(true), low(255), high(0) {
        unsigned above = 0;
        for (const auto& v : vertices) {
            const unsigned rgb = v.r | v.g << 8 | v.b << 16;
            above |= ((rgb & 0x7f7f7f) + 0x7f7f7f) & rgb;
            low = std::min(low, v.a);
            high = std::max(high, v.a);
            unitQ = unitQ && v.q == 1.f;
        }
        bright = above & 0x808080;
    }
};

// The mesh programs truncate colour x material: up to 128 it stays there.
inline bool DimMaterial(float scale) { return scale >= 0 && scale * 128 < 129; }

// How the program treats the alpha (KIND in slim.fp.in). Not: the draw
// keeps the earlier programs.
enum class SlimAlpha : int { Not = -1, Plain, Marker, Zero, Discard };

// `canFail`: some pixel can fail the alpha test. `highest`: the highest
// alpha a pixel can have (0..255); 255 marks the pixel for the bloom mask.
inline SlimAlpha SlimKind(const render::DrawState& s, const render::AlphaTestPlan& plan, bool canFail, float highest) {
    using namespace render;
    if (plan.passes != 1 || plan.pass[0].invert) return SlimAlpha::Not;
    const bool marker = highest >= 254.5f;
    if (!canFail) return marker ? SlimAlpha::Marker : SlimAlpha::Plain;
    if (marker || (s.alphaTest != CompareOp::Greater && s.alphaTest != CompareOp::GreaterOrEqual)) return SlimAlpha::Not;
    // Colour and alpha 0 leave the frame as it was, so nothing has to be
    // discarded. Depth and the stencil count would still change.
    const auto& b = s.blend;
    const bool keeps = b.enable && b.src == BlendFactor::SrcAlpha && b.op != BlendOp::Subtract &&
                       (b.dst == BlendFactor::OneMinusSrcAlpha || b.dst == BlendFactor::One);
    const bool only = !s.depthWrite && (s.stencil == StencilMode::Off || s.stencil == StencilMode::TestShadow);
    return keeps && only ? SlimAlpha::Zero : SlimAlpha::Discard;
}

// The original's level never leaves the first one (MipLod): every pixel
// magnifies, so the read needs no level and no minifying filter.
inline bool TopLevelOnly(const render::DrawState& s) {
    using render::Wrap;
    return !s.lod.gradients && !(s.lod.mipmap && s.lod.maxLevel > 0) &&
           s.sampler.wrapU < Wrap::RegionClamp && s.sampler.wrapV < Wrap::RegionClamp;
}

// Full-strength source replacement needs no blending.
inline bool Replaces(const render::BlendDesc& b) {
    using namespace render;
    return b.enable && b.op == BlendOp::Add && b.src == BlendFactor::One && b.dst == BlendFactor::Zero;
}

inline constexpr float kSlimBias = -0.499f / 255;   // floor() before the output's rounding (fast.fp.in)
inline constexpr float kSlimAlphaBias = -0.499f / 128;
inline constexpr float kSlimCap = 254.f / 255;      // the highest alpha below the marker

// Texel x colour -> output: the ranges of the texel in GS units (248 / 128
// for 16-bit textures, 128 for a block texture's alpha).
struct SlimScale {
    float rgb, alpha;
    SlimScale(float rgbRange, float alphaRange) : rgb(rgbRange / 128), alpha(255 * alphaRange / (128.f * 128)) {}
};

// The lowest alpha / 128 that passes, half a step below the byte (cutout.fp).
inline float SlimThreshold(const render::DrawState& s) {
    return (s.alphaRef + (s.alphaTest == render::CompareOp::Greater ? .5f : -.5f)) / 128;
}
// The same for the lists' particles, whose vertex alpha takes any value:
// the original's own edge, floor(Ca x Ta / 128) against the reference.
// Ca x Ta is often exactly on it, so allow for the half precision's error.
inline float LayerThreshold(const render::DrawState& s) {
    const float edge = s.alphaRef + (s.alphaTest == render::CompareOp::Greater ? 1.f : 0.f);
    return (edge - std::max(.5f / 128, .0015f * edge)) / 128;
}

// f[5] of sl_<fog><kind>.fp
inline std::array<float, 20> SlimParams(const render::DrawState& s, SlimAlpha kind, SlimScale k) {
    std::array<float, 20> f{};
    const float bias = kind == SlimAlpha::Zero || kind == SlimAlpha::Discard ? 0 : kSlimAlphaBias;
    f[0] = f[1] = f[2] = 1 / k.rgb;
    f[3] = (s.fog ? kSlimCap : kSlimCap - bias) / k.alpha;
    for (int i = 0; i < 3; ++i) {
        const float fog = s.fogColour[i] / 256.f;
        f[4 + i] = s.fog ? -fog : k.rgb;
        f[8 + i] = kSlimBias + (s.fog ? fog : 0);
        f[12 + i] = kind == SlimAlpha::Marker ? 2 : 0;
    }
    f[7] = s.fog ? k.rgb * (255.f / 256) : k.alpha;
    f[11] = s.fog ? 0 : bias;
    f[15] = (kind == SlimAlpha::Marker ? 254.3f / 128 : SlimThreshold(s)) / k.alpha;
    f[16] = k.alpha;
    return f;
}

// f[3] of layer.vp. `factor`: a constant blend factor, folded in.
struct LayerFold {
    std::array<float, 12> vertex{};
    std::array<float, 4> test{};  // layertest.fp
};
inline LayerFold LayerParams(const render::DrawState& s, bool textured, SlimAlpha kind, SlimScale k, float factor) {
    LayerFold r;
    auto& f = r.vertex;
    const bool test = kind == SlimAlpha::Zero;
    f[0] = f[1] = f[2] = (textured ? k.rgb : 1) * factor;
    // Without a test alpha 128 is the highest: keep it below the marker.
    f[3] = !textured ? 255.f / 128 : test ? k.alpha : k.alpha * kSlimCap;
    if (s.fog)
        for (int i = 0; i < 3; ++i) f[4 + i] = s.fogColour[i] / 256.f * factor;
    f[7] = s.fog ? 255.f / 256 : 0;
    f[8] = textured || s.fog ? kSlimBias * factor : 0;
    f[9] = test ? kSlimAlphaBias : 0;
    f[10] = textured ? 0 : 1;
    f[11] = s.fog ? 0 : 1;
    r.test[3] = LayerThreshold(s) + kSlimAlphaBias;
    return r;
}

// f[5] of slimlight.fp: the states of the three passes, the lightmap's own
// texel range and the last pass's blend factor (LightmapAddScale).
inline std::array<float, 20> SlimLightParams(const render::DrawState& last, SlimScale base, SlimScale light, float factor) {
    std::array<float, 20> f{};
    f[0] = f[1] = f[2] = f[4] = f[5] = f[6] = 1 / base.rgb;
    f[3] = 1;
    f[7] = kSlimCap / base.alpha;
    f[8] = light.alpha * base.rgb;
    f[9] = kSlimAlphaBias * base.rgb;
    f[10] = base.rgb;
    f[11] = base.alpha;
    for (int i = 0; i < 3; ++i) {
        const float fog = last.fog ? last.fogColour[i] / 256.f * factor : 0;
        f[12 + i] = -fog;
        f[16 + i] = fog + kSlimBias;
    }
    f[15] = last.fog ? base.rgb * (255.f / 256) * factor : 0;
    f[19] = last.fog ? 0 : base.rgb * factor;
    return f;
}

// f[3] of slimclouds.fp
inline std::array<float, 12> SlimCloudParams(SlimScale first, SlimScale second) {
    return {first.rgb, first.rgb, first.rgb, first.alpha, second.rgb, second.rgb, second.rgb, second.alpha,
            kSlimBias, kSlimAlphaBias, 0, 0};
}

// k[2] of tone.fp: render::PcGammaChannel(input x brightness) between its
// ends (12 and 230) as x / 2 + a polynomial of x^2, x = -1..1. The output's
// limits 0 and 1 do the rest, up to the brightness where the polynomial
// turns down again: false above that.
inline bool ToneParams(int brightness, std::array<float, 8>& k) {
    constexpr float scale = 510.f / 218, offset = -242.f / 218;
    const float b = brightness * .01f;
    k = {scale * b, offset, scale * .5f * b, offset * .5f + .5333178f, -.0603505f, .2796039f, -.2525774f, 0};
    return brightness <= 130;
}

}  // namespace fsw::gxm

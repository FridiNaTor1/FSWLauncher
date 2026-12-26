#pragma once

#include "render/display_list.h"
#include <algorithm>
#include <array>
#include <span>

namespace fsw::gxm {

// A filtered lookup cannot exceed the largest palette entry. Count
// unused entries too so the bound holds for every mip without another
// walk over the pixels. Other formats use their full channel range.
inline unsigned MaxTextureAlpha(const render::PreparedTexture& data) {
    if (data.format || data.bits == 16) return 128;
    if (data.bits != 4 && data.bits != 8) return 255;
    const unsigned size = 4u << data.bits;
    if (data.offset < size || data.bytes.size() < size) return 255;
    unsigned high = 0;
    for (unsigned i = 3; i < size; i += 4) high = std::max(high, unsigned(data.bytes[i]));
    return high;
}

// RenderQuadList (0x3e3c40) sends two triangles per particle. Even
// with filtering and interpolation, all fragments of a triangle fail
// cutout.fp's strict test if its largest possible alpha falls below
// ref + 0.5. Leave one byte on each input for rounding. Other shaders
// use floor(Ca * Ta / 128), which can only reject more fragments.
inline unsigned CullFaintTriangles(const render::DrawState& s, unsigned textureAlpha,
                                   std::span<const render::Vertex> input, std::span<render::Vertex> scratch) {
    using namespace render;
    const unsigned count = unsigned(input.size());
    if (s.alphaTest != CompareOp::Greater || !s.alphaRef || s.alphaFail != AlphaFail::Keep ||
        !s.texAlpha || s.texFunc != TexFunc::Modulate || s.combine != TextureCombine::Standard ||
        s.stencil != StencilMode::Off || count % 3 || count > scratch.size()) return count;
    const unsigned threshold = (2 * s.alphaRef + 1) * 64;
    unsigned kept = 0, first = 0;
    for (unsigned i = 0; i < count; i += 3) {
        const unsigned high = std::max({input[i].a, input[i + 1].a, input[i + 2].a});
        if ((high + 1) * (textureAlpha + 1) >= threshold) continue;
        std::copy(input.begin() + first, input.begin() + i, scratch.begin() + kept);
        kept += i - first;
        first = i + 3;
    }
    if (!first) return count;
    std::copy(input.begin() + first, input.end(), scratch.begin() + kept);
    return kept + count - first;
}

// Scan the immutable colour buffer before the store releases its bytes.
// Includes every slot, so the range also holds for any indexed slice.
struct ColourRange {
    std::array<uint8_t, 4> low{}, high{255, 255, 255, 255};
};
inline ColourRange VertexColourRange(std::span<const uint8_t> rgba) {
    ColourRange r;
    if (rgba.empty() || rgba.size() % 4) return r;
    std::copy_n(rgba.begin(), 4, r.low.begin());
    r.high = r.low;
    for (size_t i = 4; i < rgba.size(); i += 4)
        for (int c = 0; c < 4; ++c) {
            r.low[c] = std::min(r.low[c], rgba[i + c]);
            r.high[c] = std::max(r.high[c], rgba[i + c]);
        }
    return r;
}

// All lit and dual programs feed either vertex alpha, min(alpha,128)
// or 128 into the material multiply. The second dual layer wraps, as
// do unlit and light-only draws. Require even 255 to stay below 256.
// Reserve a byte on each input for interpolation and filter rounding.
inline unsigned MinModulatedAlpha(unsigned vertex, unsigned texel,
                                  std::span<const render::DisplayList::MeshBinding> rows) {
    if (!vertex || !texel || rows.empty()) return 0;
    float scale = 2;
    for (const auto& row : rows) {
        if (row.mode[0] != render::kMeshLit && row.mode[0] != render::kMeshDual) return 0;
        const float a = row.source->material[3];
        if (!(a > 0 && a * 255 < 256)) return 0;
        scale = std::min(scale, a);
    }
    const unsigned colour = unsigned(std::min(vertex, 128u) * scale);
    return colour ? (colour - 1) * (texel - 1) / 128 : 0;
}

// A failed > 0 test can only reject zero. With exact source alpha,
// RGB source-over then preserves the destination. No other target
// or stencil operation may observe the extra fragment.
inline bool ZeroAlphaPreservesTarget(const render::DrawState& s) {
    using namespace render;
    return s.alphaTest == CompareOp::Greater && !s.alphaRef && s.alphaFail == AlphaFail::Keep &&
           !s.depthWrite && !(s.colourMask & 8) && s.stencil == StencilMode::Off &&
           s.blend.enable && s.blend.op == BlendOp::Add && s.blend.src == BlendFactor::SrcAlpha &&
           s.blend.dst == BlendFactor::OneMinusSrcAlpha;
}

// SkyDomePSH writes the bloom marker unconditionally. SkyFlatPSH
// blends the moving layers into RGB only. Its only rejected fragments
// have zero source alpha, so the blend gives the same RGB without a kill.
inline bool ShortSky(const render::DrawState& s, bool hasLayer) {
    using namespace render;
    if (s.fog || !s.lod.gradients || s.alphaRef || s.alphaFail != AlphaFail::Keep) return false;
    if (s.combine == TextureCombine::Dome)
        return s.alphaTest == CompareOp::GreaterOrEqual || s.alphaTest == CompareOp::Always;
    return s.combine == TextureCombine::Clouds && hasLayer && ZeroAlphaPreservesTarget(s);
}

}  // namespace fsw::gxm

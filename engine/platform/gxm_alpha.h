#pragma once

#include "render/display_list.h"
#include <algorithm>
#include <span>

namespace fsw::gxm {

// Scan the immutable colour buffer before the store releases its bytes.
// Includes every slot, so the minimum also holds for any indexed slice.
inline uint8_t MinVertexAlpha(std::span<const uint8_t> rgba) {
    if (rgba.empty() || rgba.size() % 4) return 0;
    uint8_t low = 255;
    for (size_t i = 3; i < rgba.size() && low; i += 4) low = std::min(low, rgba[i]);
    return low;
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

}  // namespace fsw::gxm

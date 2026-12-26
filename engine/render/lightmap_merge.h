#pragma once
// The lightmap shading's three passes (PS2Shader::DecalTL, kMeshLightmap: the base texture written, the frame
// multiplied by the lightmap's alpha, the lit base texture added; scene.cpp RenderItem emits them per index run)
// recognised in a display list so a backend can draw them as one pass (LightmapAddScale: pass 2's colour factor). A tile GPU then shades each pixel once, opaque,
// with hidden-surface removal, instead of three times with two blended layers. Only where the three passes give the
// same picture as one: the same mesh range and depth state, no alpha test that can drop a pixel, no stencil, all
// channels written, the base texture sampled the same way twice, fog only on the last pass.
#include <cstddef>

#include "render/display_list.h"
#include "render/mesh_uniforms.h"

namespace fsw::render {

inline bool LightmapReplaceBlend(const BlendDesc& b) {
    if (!b.enable) return true;
    const bool one = b.src == BlendFactor::One || (b.src == BlendFactor::Constant && b.constant == 1.f);
    return one && b.dst == BlendFactor::Zero && b.op == BlendOp::Add;
}

// d points at the first of `available` draws; `uniforms` / `uniformCount`: the list's mesh uniforms. 0: the three
// passes merge; otherwise the first check that failed (self-test census).
template<class Uniform>
inline int LightmapPassesWhy(const Draw* d, size_t available, const Uniform* uniforms, size_t uniformCount) {
    if (available < 3) return 1;
    for (int i = 0; i < 3; ++i) {
        const Draw& x = d[i];
        if (x.kind != DrawKind::Mesh) return 2;
        const auto& r = x.mesh, &r0 = d[0].mesh;
        if (r.geometry != r0.geometry || r.colours != r0.colours || r.firstIndex != r0.firstIndex ||
            r.indexCount != r0.indexCount || r.objects != r0.objects || r.parts != r0.parts || !r.objects)
            return 3;
        if (r.uniform + uint64_t(r.objects) > uniformCount) return 4;
        for (uint32_t j = 0; j < r.objects; ++j) {
            const auto& u = uniforms[r.uniform + j];
            if (u.mode[0] != kMeshLightmap) return 5;
            if (r.layer) {
                if (r.layer != uint32_t(i) || r.uniform != r0.uniform || u.mode[1]) return 5;
            } else if (u.mode[1] != i) return 5;
        }
        const DrawState& s = x.state;
        const DrawState& s0 = d[0].state;
        const bool testPasses = s.alphaTest == CompareOp::Always ||
                                (s.alphaTest == CompareOp::GreaterOrEqual && s.alphaRef == 0);
        if (!testPasses) return 6;
        if (s.alphaFail != AlphaFail::Keep) return 11;
        if (s.stencil != StencilMode::Off) return 12;
        if (s.colourMask != 0xf) return 13;
        if (!s.texture || s.combine != TextureCombine::Standard || s.texFunc != TexFunc::Modulate) return 14;
        if (s.sampler.wrapU >= Wrap::RegionClamp || s.sampler.wrapV >= Wrap::RegionClamp) return 15;
        if (s.depthTest != s0.depthTest || s.cull != s0.cull || !(s.scissor == s0.scissor) || s.anchor != s0.anchor ||
            s.wide != s0.wide)
            return 16;
    }
    const DrawState &a = d[0].state, &b = d[1].state, &c = d[2].state;
    if (!LightmapReplaceBlend(a.blend) || a.fog || b.fog) return 7;
    if (!(b.blend.enable && b.blend.src == BlendFactor::Zero && b.blend.dst == BlendFactor::SrcAlpha &&
          b.blend.op == BlendOp::Add))
        return 8;
    // pass 2 may scale its colour by a constant (FIX): the merged program multiplies by it
    const bool scaled = c.blend.src == BlendFactor::One || c.blend.src == BlendFactor::Constant;
    if (!(c.blend.enable && scaled && c.blend.dst == BlendFactor::One && c.blend.op == BlendOp::Add)) return 9;
    return a.texture == c.texture && a.sampler == c.sampler && a.lod == c.lod ? 0 : 10;
}

// PC and Xbox have a baked RGB lightmap in the first draw's second
// sampler, then the same additive layer as the three-pass disc path.
// Describe those inputs as a triple to reuse its state and range checks.
// Only the helper draw is virtual. Both real draws must pass unchanged.
template<class Uniform>
inline bool PcLightmapPair(const Draw* d, size_t available, const Uniform* uniforms,
                           size_t uniformCount, Draw (&layers)[3]) {
    if (available < 2 || d[0].state.combine != TextureCombine::Lightmap ||
        !d[0].state.secondTexture || !d[0].state.lod.gradients ||
        d[0].state.depthWrite != d[1].state.depthWrite || !d[0].state.depthWrite ||
        d[0].mesh.layer || d[1].state.secondTexture) return false;
    layers[0] = d[0];
    auto& base = layers[0].state;
    base.combine = TextureCombine::Standard;
    base.secondTexture = 0;
    layers[1] = layers[0];
    layers[1].mesh.layer = 1;
    auto& light = layers[1].state;
    light.texture = d[0].state.secondTexture;
    light.blend.enable = true;
    light.blend.src = BlendFactor::Zero;
    light.blend.dst = BlendFactor::SrcAlpha;
    layers[2] = d[1];
    return LightmapPassesWhy(layers, 3, uniforms, uniformCount) == 0;
}

inline float LightmapAddScale(const BlendDesc& b) { return b.src == BlendFactor::Constant ? b.constant : 1.f; }

inline bool LightmapPasses(const Draw* d, size_t available, const MeshUniforms* uniforms, size_t uniformCount) {
    return LightmapPassesWhy(d, available, uniforms, uniformCount) == 0;
}

}  // namespace fsw::render

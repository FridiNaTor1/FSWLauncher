#pragma once
// The mesh shading math: what the original's VU1 mesh programs compute per vertex, as plain functions over the
// native vertex (render/mesh_uniforms.h MeshVertex) and the draw's parameters (MeshUniforms). The renderer runs the
// same math in engine/platform/shaders/mesh.vert; this is its CPU reference (tests, tools).
//
// Original programs (micro code uploaded by PS2STATE::UploadVU1 0x4e0780; MMI::MESH::Draw 0x4e12a0 picks the entry):
//   vu1u (0x4e7120)        kMeshLit: one layer.
//   vu1dualfsw             kMeshDual: one or two layers (Blend / Decal / BlendBlend / DecalBlend / DecalDecal).
//   vu1lightmapfsw         kMeshLightmap: DecalTL's three passes (base, lightmap, base lit).
//
// Per vertex (all three):
//   model -> view          v = mt + m0 * x + m1 * y + m2 * z (MeshUniforms::modelView: world x view, composed per
//                          draw as the programs' setup does)
//   projection             clip = proj[3] + proj[0] * v.x + proj[1] * v.y + proj[2] * v.z; the GPU clips and divides
//                          (screen = clip / clip.w - the 2048-centred frame offset)
//   fog                    F = clamp(v.z * fogScale + fogOffset, 0, 255), truncated (only with kMeshFog)
//   colour bytes           the low 8 bits of the truncated value (the programs' FTOI0 -> RGBAQ)
// Lighting (model space; ambient a, directional lights d_i (count kMeshLights.x > 0 = on), point lights p_j (count
// kMeshLights.y), n the vertex normal):
//   kMeshLit         L = min(a + sum_i c_i max(d_i . n, 0) [+ sum_j c_j max((p_j - x) . n / |p_j - x|, 0) / max(c0 +
//                    c1 |p_j - x| + c2 |p_j - x|^2, 1)], 1): directional only when there are no point lights; one
//                    point light: exact 1 / sqrt; more: all four lanes with the programs' fast inverse square root
//                    (0x5f3759df - bits / 2, one Newton step)
//   kMeshDual        one point light: min(a + c_p max((p - x) . n, 0) / max(c1 d^2, 1) + c_d0 max(d_0 . n, 0), 1);
//                    more: the four lanes' sum the same way plus directional light 0; directional only: min(a + sum,
//                    1); none: a (not clamped)
//   kMeshLightmap    point lights only: min(a + sum c_p max((p - x) . n, 0) / max(c1 d^2, 1), 1); none: a
// Colour combine (vc the vertex colour, mat the material colour; unlit: L ignored):
//   kMeshLit         unlit: light-only ? (255, 255, 255, 128) : vc; light-only: (255 L, 128); additive: min(vc +
//                    (255 L, 128), 128) (uniform-colour vertices: min(vc + 128 L, 128), alpha min(vc.a, 128));
//                    else vc * (L, 1); then x mat
//   kMeshDual        unlit: light-only ? 128 : vc (x mat, no clamp); light-only: (128 L, 128) x mat (no clamp);
//                    additive: min((vc + (128 L, 0)) x mat, 255); else min(vc x (L, 1) x mat, 255). Pass 2 (second
//                    layer): the same colour before the clamp, x mat, not clamped; UV from the second layer.
//   kMeshLightmap    pass 1 vc x mat; pass 2 (lightmap UV) the same colour; pass 3 min(vc x (L, 1), 255) (alpha
//                    min(vc.a, 255)).
// Texture coordinates: kMeshLit the first layer's U V; kMeshDual / kMeshLightmap pass 1 and 3 through texMatrix,
// kMeshDual pass 2 the second layer through texMatrix2, kMeshLightmap pass 2 the lightmap U V unchanged.
// Skinned vertices (kMeshSkinned: positions in world space, MeshUniforms::modelView = the view): position and normal
// through one to three bone matrices (mesh_data.h), the normal then re-normalised to length 120, offset by 120 and
// cut to 5 bits per axis, read back as (c * 8) / 124 - 1: the precision the original's skinning output has.
#include <cstdint>

#include "render/mesh_uniforms.h"

namespace fsw::scene {

struct ShadedVertex {
    float clip[4] = {0, 0, 0, 1};  // before the frame offset (clip x / y in 2048-centred frame pixels times w)
    uint8_t rgba[4] = {0, 0, 0, 0};
    float u = 0, v = 0;
    uint8_t fog = 0;
};

// `colour` = MeshColours entry; `bones` the draw's bone matrices (row vectors, 16 floats each) for skinned vertices
ShadedVertex ShadeVertex(const render::MeshUniforms& u, const render::MeshVertex& v, uint32_t colour,
                         const float (*bones)[16]);

// The skinned position and normal (before the normal's re-quantisation), as used by ShadeVertex
void SkinVertex(const render::MeshVertex& v, const float (*bones)[16], float pos[3], float normal[3]);
// The normal after the skinning output's quantisation (see above)
void QuantiseSkinnedNormal(const float in[3], float out[3]);

}  // namespace fsw::scene

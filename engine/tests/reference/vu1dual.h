#pragma once
// The VU1 mesh microprogram "vu1dualfsw" (vu1dualfsw_DmaTag, uploaded by PS2STATE::UploadVU1 0x4e0780) as CPU code.
// It is the program of the PS2 shaders Blend / Decal (one layer) and BlendBlend / DecalBlend / DecalDecal (two
// layers): every textured mesh that is not lightmapped (SHADER+0x1c, XBVideo::InternalUpdate 0x4051a0).
//
// MMI::MESH::Draw 0x4e12a0 picks the entry by the layer count: one layer from DAT_005017c0 = {0x360, 0x3d8, 0x460,
// 0x4e8}, two layers from DAT_005017b0 = {0x000, 0x098, 0x1a0, 0x248}; index bit 0 = clipping, bit 1 = fog (as
// for vu1u). Per batch the entries run:
//   0x0700 setup     model -> view = world (rows 32..35) x view (10..13) (as vu1u 0xb20)
//   0x0790 decode    in place: positions (flags bit 1: floats, else V3-16 * scale + offset), normals
//                    (ITOF0 / 124 - 1), UVs (flags bit 2: ITOF12 of all four lanes, else floats); the backface sign
//                    from header w (negated by mem[31].w bit 1); output buffer 0x5e1 - mem[0].w, tag from mem[30]
//   0x13f8 lighting  into the output's colour slots:
//                      unlit (mem[15].w):       nothing (the combine ignores the light)
//                      point lights (21.w = 1): light 0 at rows 44..46.x, colour 20, plus directional light 0
//                                               (rows 41..43.x, colour 16):
//                                               min(ambient + c20 * max((L - p).n, 0) / max(row25.x * d^2, 1)
//                                                   + c16 * max(n.dir0, 0), 1)
//                      point lights (21.w > 1): the same over all four lanes of rows 44..46 / 25 / 20..23
//                                               (lane z through ERCPR), plus directional light 0
//                      directional (20.w):      min(ambient + sum c(16+i) * max(n.dir_i, 0), 1) over four lanes
//                      otherwise:               ambient (not clamped)
//                    The point-light falloff is the unnormalised (L - p).n over c1 * d^2: not vu1u's.
//   0x1ba0 combine   material colour = row 36. Writes the vertex colour the second pass reads back into the input
//                    colour slot (float) and the GS colour FTOI0(...) into the output:
//                      unlit:      light-only (1.y) 128 * mat; else vertex colour (or vertex 0's with header z)
//                                  * mat (no clamp)
//                      light-only (1.y): 128 * (light, 1) * mat (no clamp)
//                      additive (1.z):   min((vc + (128 * light, 0)) * mat, 255)
//                      normal:           min(vc * (light, 1) * mat, 255) (vc = vertex 0's with header z)
//   0x0b40 view      view position written back into the position slot
//   0x0ca8 project   rows 2..5 as vu1u; UV' = row38.xy * U + row39.xy * V + row40.xy (the texture matrix) written
//                    back; ST = UV' * Q; ADC from the normal's w and the backface test (off with mem[31].w bit 0)
//   0x0bb8 fog       F = clamp(view z * row14.x + row14.y, 0, 255) into the XYZF w (keeping ADC)
//   0x1090 / 0x2398  clipping on VU1: here the vertices keep their homogeneous clip coordinates (as Vu1u's PC /
//                    PFC) and the GPU clips
//   0x0580 pass 2    (two layers) a second packet into the other buffer: tag (count | EOP, mem[31].x, mem[30].z,
//                    mem[30].w); per vertex ST = (row50.xy * U2 + row51.xy * V2 + row53.xy) * Q (U2 V2: the UV
//                    qword's z w), colour FTOI0(stored colour * row 36), XYZF of the first pass. XGKICKed after the
//                    layer-2 context 0x80 (the first pass after 0x72).
#include <string>

#include "reference/vif.h"
#include "reference/vu1mesh.h"

namespace MMI {

constexpr int kVu1DualEntry1[4] = {0x360, 0x3d8, 0x460, 0x4e8};  // DAT_005017c0
constexpr int kVu1DualEntry2[4] = {0x000, 0x098, 0x1a0, 0x248};  // DAT_005017b0

// "vu1lightmapfsw" (vu1lightmapfsw_DmaTag): the program of the PS2 shader DecalTL (three layers: base texture,
// lightmap, base again; ZeroTexGroup::Create 0x430518 for lighting mode 3). Entries DAT_005017d0 = {0x000, 0x0d8,
// 0x210, 0x2f8} (bit 0 clip, bit 1 fog). Setup 0x6e0, decode 0x770, view 0xb28, project 0xca8 and the clipping as
// vu1dualfsw's (the texture matrix applies to the UV qword's x y only; fixed-point UVs decode as ITOF12 for x y but
// ITOF15 for the lightmap's z w); different:
//   0x1408 lighting  point lights only (no directional, no unlit test): one light min(ambient + c20 * max((L - p).n,
//                    0) / max(row25.x * d^2, 1), 1), more: the four lanes' sum, none: ambient
//   0x1920 combine   pass-1 colour FTOI0(vc * row36) (row 36 carries the layer colour: the sun2x colour), and into
//                    the input colour slot FTOI0(min(vc * (light, 1), 255)) for pass 3
//   0x0440 pass 2    the lightmap: tag of mem[30], ST = (U2, V2) * Q (the UV qword's z w, no texture matrix), colour
//                    and XYZF of pass 1; context 0x80 (blend type 8: frame * texture alpha)
//   0x05b8 pass 3    the base again: tag (count | EOP, mem[31].x, mem[30].z, mem[30].w), ST of pass 1, colour = the
//                    slot written by the combine; context 0x8e (blend type 6: added with FIX)
constexpr int kVu1LightmapEntry[4] = {0x000, 0x0d8, 0x210, 0x2f8};  // DAT_005017d0

class Vu1Lightmap {
public:
    bool Run(const Vif1& vif, int program, Vu1Kick* pass1, Vu1Kick* pass2, Vu1Kick* pass3);
    const std::string& Error() const { return m_error; }
    Vu1Counters counters;

private:
    std::string m_error;
};

class Vu1Dual {
public:
    // `program`: 0..3 (bit 0 clip, bit 1 fog). `layers` 1 or 2: with 2, `second` receives the pass-2 packet.
    bool Run(const Vif1& vif, int program, int layers, Vu1Kick* first, Vu1Kick* second);
    const std::string& Error() const { return m_error; }
    Vu1Counters counters;

private:
    std::string m_error;
};

}  // namespace MMI

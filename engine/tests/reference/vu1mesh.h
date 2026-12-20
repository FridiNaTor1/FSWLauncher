#pragma once
// The VU1 mesh microprogram "vu1u" (vu1u_DmaTag 0x4e7120, uploaded by PS2STATE::UploadVU1 0x4e0780) as CPU code:
// what one MSCAL / MSCNT of a mesh packet (engine/mmi/vif.h) turns into GS vertices.
//
// MMI::MESH::Draw 0x4e12a0 picks the entry from DAT_00501790 = {P 0x900, PC 0x978, PF 0xa00, PFC 0xa88}: index bit 0
// = the mesh needs clipping (param & 0x3f: it crosses the clip frustum), bit 1 = fog (gDisplay + 0x88 bit 4 and
// iGpffffa1cc). Each entry runs, per batch (XTOP), the subroutines:
//   0x0bb0 decode   header (top+0): x flags, y vertex count, z single colour, w backface sign; top+1 scale, top+2
//                   offset; vertices at top+3, 4 qwords each: position (V3-16: dequantised ITOF0 * scale + offset;
//                   flags bit 1: already float), normal (V4-5: ITOF0 / 124 - 1), colour (V4-5 / V4-8 integers),
//                   UV (V2-32 floats). Output buffer = 0x5e1 - mem[0].w (double buffer), GIF tag NLOOP = count | EOP,
//                   rest of the tag from mem[30].
//   0x1918 lighting (model space; rows 41..43 = the four directional lights' directions, colours 16..19, ambient
//                   15, point lights at 44..46 (x, y, z of four lights), colours 20..23, attenuation 24..26; mem[15].w
//                   = unlit, mem[20].w directional on, mem[21].w point light count, mem[22].w spot lights) and the
//                   colour combine 0x2748 (vertex colour * light * material colour mem[36]; mem[1].y light only,
//                   mem[1].z additive; header z: one colour for every vertex).
//   0x0f70 view     position = world (32..35) x view (10..13), built once per mesh by 0x0b20.
//   0x10d8 project  clip = rows 2..5 (the GS projection, MATRIX::SetPerspective 0x3c8c58), Q = 1 / clip.w, XYZ by
//                   FTOI4, ST = (U * Q, V * Q, Q); ADC from the normal's w (V4-5 alpha bit: strip restarts) and, unless mem[31].w
//                   bit 0, the backface test (screen cross product, sign alternating along the strip, start sign =
//                   header w, negated by mem[31].w bit 1).
//   0x0fe8 fog      (PF, PFC) F = clamp(view z * mem[14].x + mem[14].y, 0, 255).
//   0x15f0 / 0x2f98 (PC, PFC) clipping on VU1: here the vertices keep their homogeneous clip coordinates and the
//                   GPU clips (Vertex::w, engine/render/display_list.h); the picture inside the frustum is the same.
#include <cstdint>
#include <string>
#include <vector>

#include "reference/vif.h"

namespace MMI {

enum Vu1uProgram : int { kVu1uP = 0, kVu1uPC = 1, kVu1uPF = 2, kVu1uPFC = 3 };
// DAT_00501790: the micro-memory entry of each program (MSCAL address / 8 in the packet)
constexpr int kVu1uEntry[4] = {0x900, 0x978, 0xa00, 0xa88};

struct Vu1Vertex {
    float s = 0, t = 0, q = 1;      // ST qword (S = U * Q, T = V * Q, Q = 1 / w)
    uint8_t rgba[4] = {0, 0, 0, 0}; // RGBAQ bytes
    int32_t x = 0, y = 0;           // XYZF2 X, Y (12.4 fixed point, GS primitive coordinates)
    uint32_t z = 0;                 // Z (24 bits)
    uint8_t fog = 0;                // F
    bool adc = false;               // ADC: the vertex does not draw a triangle
    float clip[4] = {0, 0, 0, 1};   // GS-space homogeneous position (before the divide)
    float u = 0, v = 0;             // texture coordinate before the divide
};

struct Vu1Kick {
    uint32_t tag[4] = {0, 0, 0, 0}; // GIF tag (PACKED, REGS ST RGBAQ XYZF2, PRIM from mem[30])
    std::vector<Vu1Vertex> v;
    bool homogeneous = false;       // PC / PFC: clip coordinates are what the GPU should use
};

struct Vu1Counters {
    int batches = 0, vertices = 0;
    int unlit = 0, ambientOnly = 0, directional = 0, pointLights = 0, spotLights = 0;
};

// Runs program `program` on the batch at vif.top (VU1 data memory as the VIF left it). Appends the GIF packet to
// `out`. False on a batch the port cannot run (Error): a count past the buffer, or the spot-light path (mem[22].w,
// 0x21a8), which is not ported.
class Vu1u {
public:
    bool Run(const Vif1& vif, int program, Vu1Kick* out);
    const std::string& Error() const { return m_error; }
    Vu1Counters counters;

private:
    std::string m_error;
};

// MMI::VIEWPORT::MakeActive 0x3dcd98: VIF1 BASE 0xb0, OFFSET 0xf3 (input batches alternate at 0xb0 / 0x1a3) and
// mem[0] = (target width / 2, target height / 2, 0, 0x296) (w: the output buffer the decode toggles, 0x296 / 0x34b)
void Vu1MakeActive(Vif1& vif, int targetWidth, int targetHeight);

// VU float <-> integer conversions as the VU's FTOI / ITOF do (truncation toward zero, saturating)
int32_t VuFtoi(float v, int fractionBits);
float VuItof(int32_t v, int fractionBits);

}  // namespace MMI

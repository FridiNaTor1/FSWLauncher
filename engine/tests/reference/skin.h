#pragma once
// Skinned meshes on the EE: PS2SkinMesh 0x3f4bc0 (C:/FSW/Bolt3d/Bolt3d/BBox.cpp group), the byte-coded skinning loop
// that turns a skinned "PDMA" record (type 1, XBVertexBuffer::XBVertexBuffer 0x402318: MESH+0x24 = record + 0x14,
// MESH+0x28 = the command bytes after the record's vertex qwords) and the bone matrices (g_BoneArray, scratchpad
// 0x700013b0: ZeroVideo::SetMatrices 0x431b80 copies ZeroSkinMesh+0x2c there) into the same VIF batches the static
// meshes carry, so the mesh programs (vu1u / vu1dualfsw / vu1lightmapfsw) draw them unchanged.
//
// Callers: MESH::Draw 0x4e12a0 -> FUN_004e0ea8 -> FUN_003dab70 (live: the packets go straight into the DMA buffer,
// the first tag carries MSCAL <program> + STCYCL 4,1) or MESH::ReSkin 0x3daa30 (cached into MESH+0x18, sent by
// FUN_003daac0 as a CALL). XBVideo::RenderPrimitive 0x4091f8 points MESH+0x2c at g_BoneArray and uses g_OrthoView
// (identity) as the world matrix: the skinned vertices come out in world space.
//
// Vertex qword (16 bytes, lq-aligned): x, y, z floats in the mesh's bind space, w = normal (bits 0..15, 1:5:5:5 with
// bit 15 = the strip-restart / ADC flag), weight (bits 16..23, x 2^7 then ITOF15: weight / 256), cache slot (bits
// 24..29).
// Command bytes (signed; read one ahead):
//   bit 7 set           a cached vertex: slot (bits 0..5) of the 64-slot scratch cache (0x70000900) is written
//                       again (its skinned position and normal; ADC = bit 6)
//   op = bits 2..5:
//     0x04 / 0x08 / 0x10   one matrix (A = vf16..19, B = vf20..23, C = vf24..27)
//     0x0c / 0x14 / 0x18   two matrices (A,B / A,C / B,C): second + (first - second) x the vertex weight
//     0x1c                 three: A x vertex weight + B x (next byte / 256) + C x (1 - both)
//     each: position = p * M (row vectors), normal = n * M3 renormalised to 120 and packed 1:5:5:5 (input normal =
//     5-bit field x 8 / 120 - 1). Bit 6: also store the result in the vertex's cache slot.
//     0x24..0x3c           load A / B / AB / C / AC / BC / ABC from the matrix indices that follow (64-byte
//                          matrices), then dispatch the next byte's op without the bit 7 test
//     0x20                 invalid (break 1 in the original)
//     0x00                 control byte follows: bits 6..7 = 0 end, 1 start a packet (bits 0..5 vertex count, then
//                          qwc, then the 4-byte batch header), 2 / 3 finish it (pad the normals to a qword, then a
//                          REF of bits 0..5 qwords at the current vertex pointer + u16 qwords: the batch's colours,
//                          UVs and MSCNT, in the record)
// A packet: DMA CNT, then UNPACK V4-8 header -> 0 (FLG), UNPACK V3-32 positions -> 3, UNPACK V4-5 normals -> 4 (with
// STCYCL 4,1: one qword of four per vertex), then the REF.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace MMI {

struct SkinOutput {
    // DMA packets in send order: each starts with its tag qword (words 0..1 the DMA tag, 2..3 its VIF codes), then
    // the packet's data (for the REF packets: a copy of the referenced qwords)
    std::vector<std::vector<uint8_t>> packets;
    int vertices = 0, cached = 0, batches = 0;
    std::string error;
};

// PS2SkinMesh(vertices, commands, scratch 0x70000900, vifCodes, matrices). `vertices` / `commands` with the bytes
// readable from them; `matrices` = matrixCount row-vector 4 x 4 float matrices (g_BoneArray). `vifCodes` = the VIF
// codes of the first packet's tag (FUN_003dab70: MSCAL program | STCYCL 4,1 << 32; later packets carry 0).
bool PS2SkinMesh(const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands, size_t commandBytes,
                 const float (*matrices)[16], int matrixCount, uint64_t vifCodes, SkinOutput* out);

}  // namespace MMI

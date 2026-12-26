#pragma once
// PS2 importer: the level pak's mesh records ("PDMA", XBVertexBuffer::XBVertexBuffer 0x402318) decoded once into the
// engine's mesh form (scene/mesh_data.h). Nothing of this runs per frame.
//
// Record format. A static record (type 0) is a packet the original sends to VU1 data memory as it is: its first qword
// is its own DMA tag (qwc), then 32-bit codes with inline payloads in the VIF command layout (VIF User's Manual):
// STCYCL (write cycle CL / WL; 4, 1 when the record starts: one qword of every four slots per element), STMASK /
// STROW / STCOL / STMOD (masked / offset writes), UNPACK (an element array: V4-8, V4-5 (1:5:5:5), V3-16, V3-32,
// V2-32 ... signed or unsigned, written to the batch's qword slots from an address), NOP / FLUSH / MARK, and MSCAL /
// MSCNT, which end a batch. A chain record (XBVertexBuffer+0xc, FUN_003dabd0) is a list of REF entries (qwc, offset)
// each holding such a batch; before every entry the original sends the instance's colour stream entry ("STRM": an
// UNPACK of the colours, same layout) or gWhiteColorStream 0x501690 (62 colours of 0x80).
// Batch layout (the slots the mesh programs read, relative to the batch):
//   0  header: x flags (bit 1 positions are floats, bit 2 UVs are 12-bit fixed point), y vertex count, z one colour
//      for every vertex (vertex 0's), w back-face sign (0: no culling)
//   1  position scale, 2 position offset (integer positions: p = i * scale + offset)
//   3 + 4k vertex k: position, normal (1:5:5:5: n = c * 8 / 124 - 1, alpha bit = no triangle ends at this vertex),
//      colour (0..255), UV (floats, or 12-bit fixed point: the lightmap's second pair 15-bit)
// Triangles: a strip; vertex k >= 2 ends the triangle (k-2, k-1, k) unless its normal's alpha bit is set; the
// triangle's facing alternates with k and the header sign (mesh_data.h has the native winding rule).
//
// A skinned record (type 1, PS2SkinMesh 0x3f4bc0): bind-space vertex qwords (x y z floats, w = normal 1:5:5:5 | bit
// 15 strip flag, weight byte (bits 16..23), cache slot (bits 24..29)) and command bytes (scene/mesh_shading.h and
// RE.md "Skinned meshes" describe them): matrix loads (bone indices), vertices blended by one to three matrices,
// cached repeats, packet starts (vertex count, the 4-byte batch header) and ends (a reference to the batch's own
// colour / UV codes in the record). The decoder walks them once: per vertex the bones and weights, the bind
// position and normal (c * 8 / 120 - 1), the strip flag; the batch's colours / UVs from the referenced codes.
// Ten Hammers' skins (`pieces`) have the parts that follow one bone as static packets of their own: a u16 count and
// {u16 bone, u16 qwords} per part lie before the command bytes, the packets (their DMA tag first) before the vertices.
#include <cstddef>
#include <cstdint>
#include <string>

#include "scene/mesh_data.h"

namespace fsw::import::ps2 {

struct MeshRecordStats {
    int batches = 0, vertices = 0, triangles = 0, cachedVertices = 0;
    int uncullBatches = 0;   // header sign 0
    int colourOutOfRange = 0;  // colour channels outside 0..255 (stored as their low byte)
    int staleReads = 0;      // slots a batch reads that the record did not write (the original would read what
                             // earlier draws left there)
    int staleUvReads = 0;    // the same for the UV slot (batches without UVs: untextured meshes)
};

// A static record. `record`: the "PDMA" record (its packet's tag qword at +0x10), `limit` bytes readable from it;
// `chain`: XBVertexBuffer+0xc; `colourStream` / `colourLimit`: the instance's "STRM" record or null.
bool DecodeStaticRecord(const uint8_t* record, size_t limit, bool chain, const uint8_t* colourStream,
                        size_t colourLimit, scene::MeshGeometry* geometry, scene::MeshColours* colours,
                        std::string* error, MeshRecordStats* stats = nullptr);

// A skinned record (type 1): `vertices` = record + 0x14 (MESH+0x24), `commands` = after the vertex qwords (MESH+0x28)
bool DecodeSkinnedRecord(const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands, size_t commandBytes,
                         scene::MeshGeometry* geometry, scene::MeshColours* colours, std::string* error,
                         MeshRecordStats* stats = nullptr, bool pieces = false);

}  // namespace fsw::import::ps2

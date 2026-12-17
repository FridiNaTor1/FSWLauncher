#pragma once
// PS2 importer: a skinned shadow volume record (PDMA type 2, XBVertexBuffer::XBVertexBuffer 0x402318: +0x10 u16 n,
// n vertex qwords from +0x14 (MESH+0x24), the command bytes after them (MESH+0x38)) decoded once into the engine's
// form (scene/shadow_volume.h). The original interprets the bytes every frame (DrawSkinnedShadowVol 0x3f5660); the
// decoder walks them once and keeps which vertex, matrices and face every corner uses.
//
// Vertex qword: x y z floats (bind space), byte 12 the matrix count (1, 2, anything else 3), bytes 13 / 14 the weights
// (/ 256). Commands (the first byte is the first packet's triangle count; 0xff ends):
//   0x00..0x3f  transform the next vertex of the array with the loaded matrices; it goes into the 64-entry vertex
//               cache (ring) and becomes the next corner of the current triangle
//   0x40..0x7f  load matrix slots (bits 0..2: A, B, C; one bone index byte per slot, A first); 0x40 itself is a
//               break in the original
//   0x80..0xbf  the cached vertex (bits 0..5) is the next corner
//   third corner: the triangle is emitted with its face normal (corners 0 1 2) for all three corners; the face goes
//               into the 128-entry face store (its next slot) and becomes the current face
//   0xc0..0xfe  with a parameter byte P, by bits 4..5 and 0..1 (k: the current triangle's edge (0, 1), (1, 2) or
//               (2, 0) = corners A, B): two degenerate triangles (A cur, A nb, B nb), (B nb, B cur, A cur) where cur
//               is the current face and nb a neighbour face:
//                 0x0k  nb = the face store's slot P
//                 0x1k  nb = the face (A, X, B) with X = cached vertex P
//                 0x2k  nb = the face (A, X, B) with X = array vertex P | next byte << 8, transformed now (not cached)
//                 0x30  a new packet of P triangles (no geometry)
#include <cstddef>
#include <cstdint>
#include <string>

#include "scene/shadow_volume.h"

namespace fsw::import::ps2 {

struct ShadowRecordStats {
    int packets = 0, triangles = 0, edgeQuads = 0;
    int countMismatches = 0;  // packets whose triangle count differs from what the commands emit
};

bool DecodeShadowVolumeRecord(const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands, size_t commandBytes,
                              scene::ShadowVolumeGeometry* out, std::string* error, ShadowRecordStats* stats = nullptr);

}  // namespace fsw::import::ps2

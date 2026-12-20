#pragma once
#include "import/pc/pak.h"
#include "scene/mesh_data.h"

namespace fsw::pc {
struct Draw {
    scene::MeshGeometry geometry;
    scene::MeshColours colours;
    std::vector<uint32_t> lines;
    // Each shadow vertex also carries the two neighbouring positions
    // and skin influences used for its facing test.
    std::vector<std::array<render::MeshVertex, 2>> adjacent;
    std::vector<uint32_t> secondary;
};
// `palette`: a ZeroPaletteMesh's draw (the PC's SkinMeshPC records: a vehicle's or prop's parts merged into one mesh).
// Each vertex is in the space of one object of the mesh's palette, named by its diffuse colour's alpha byte
// (ZeroPaletteMesh::SkinPrim 0x104025c0 reads it as the palette index and writes alpha 0xff in its place): the vertex
// becomes a one-bone skinned vertex (bones[0] = the index) with an opaque colour.
bool decodeDraw(const Pak& pak, uint32_t descriptor, Draw& draw, bool lightmapped = false, bool palette = false);
// Only the vertices the draw's triangles and lines use, in their first-use order (the same triangles and lines):
// a PC mesh's primitives each index into the whole vertex buffer they share, which decodeDraw gives every one of
// them. Shadow volumes (per-vertex adjacency) stay as they are. The Vita's scene memory (notes/VITA.md).
void compactDraw(Draw& draw);
}  // namespace fsw::pc

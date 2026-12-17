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
bool decodeDraw(const Pak& pak, uint32_t descriptor, Draw& draw, bool lightmapped = false);
// Only the vertices the draw's triangles and lines use, in their first-use order (the same triangles and lines):
// a PC mesh's primitives each index into the whole vertex buffer they share, which decodeDraw gives every one of
// them. Shadow volumes (per-vertex adjacency) stay as they are. The Vita's scene memory (notes/VITA.md).
void compactDraw(Draw& draw);
}  // namespace fsw::pc

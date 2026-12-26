#pragma once
// Exact submission culling for a headset eye. The game's own culling follows its camera, so a stereo view gets every
// active object and each eye rejects what its final projection cannot show, just before the draw is recorded.
#include "render/display_list.h"
#include "render/mesh_uniforms.h"

#include <span>
#include <utility>
#include <vector>

namespace fsw::render {
// A run of a rigid mesh's triangles, with its bounds in model space
struct MeshPiece {
    uint32_t first = 0, count = 0;  // indices
    float lo[3] = {}, hi[3] = {};
};
inline constexpr uint32_t kMeshPieceIndices = 192;

// The pieces of a mesh buffer without bones (MeshVertex stride), ordered by index and covering all of them
std::vector<MeshPiece> MeshPieces(const MeshBuffer& mesh);

// Which of a mesh's `count` indices from `first` can reach the viewport, in order; neighbours are joined. `map` is the
// frame to output mapping of mesh.vert (xy scale, zw offset). `right`: `uniforms` are the left eye's and one pass draws
// both, so what either of them sees is kept. False: not decidable here, draw everything.
using MeshSpans = std::vector<std::pair<uint32_t, uint32_t>>;
bool VisibleSpans(std::span<const MeshPiece> pieces, uint32_t first, uint32_t count, const MeshUniforms& uniforms,
                  const float map[4], MeshSpans& out, const stereo::EyeStep* right = nullptr);
}  // namespace fsw::render

#pragma once
// Test-only: the native mesh path (import/ps2/mesh_records.h geometry, scene/mesh_shading.h ShadeVertex) against the
// original's data path as reference code (VIF1 + the VU1 mesh programs, reference/vif.h, vu1mesh.h, vu1dual.h): the
// same parameters in both forms, every batch vertex compared (clip position, colour bytes, texture coordinates, fog)
// and every strip triangle (drawn, restarted, back-face culled).
#include <functional>
#include <string>

#include "reference/vif.h"
#include "render/display_list.h"
#include "scene/mesh_data.h"

namespace fsw::testref {

// The VU1 rows the programs read, from the native parameters (view = identity, world = the model -> view rows; the
// back-face bits from `cull`)
void RowsFromUniforms(const render::MeshUniforms& u, render::CullMode cull, MMI::Vif1& vif);

struct MeshCompare {
    int batches = 0, vertices = 0, triangles = 0, culled = 0;
    int colourMismatches = 0, fogMismatches = 0, triangleMismatches = 0, ambiguousFacing = 0, uvMismatches = 0;
    int clipMismatches = 0;
    float maxClipError = 0, maxUvError = 0;  // relative
    float maxMismatchArea = 0;  // the largest screen area (frame pixels) of a triangle drawn by only one side
    int maxColourError = 0;
    std::string firstMismatch, error;
    bool ok() const {
        return error.empty() && colourMismatches == 0 && fogMismatches == 0 && triangleMismatches == 0 &&
               uvMismatches == 0 && clipMismatches == 0;
    }
};

// `feed` sends the mesh's data through `vif` as the original does (its MSCAL / MSCNT run the program); the native
// geometry / colours are shaded with `u` (all passes of its program; `layers` the dual program's layer count) and
// `bones` (skinned)
MeshCompare CompareMesh(const scene::MeshGeometry& g, const scene::MeshColours& c, const render::MeshUniforms& u,
                        int layers, render::CullMode cull, const float (*bones)[16],
                        const std::function<bool(MMI::Vif1&, std::string*)>& feed);

// Feeds for the two record kinds, as the original's FUN_004e0ea8 / FUN_003dabd0 / FUN_003dab70 send them (chain
// records with gWhiteColorStream or `strm`)
bool FeedStaticRecord(MMI::Vif1& vif, const uint8_t* record, size_t limit, bool chain, const uint8_t* strm,
                      size_t strmLimit, std::string* error);
bool FeedSkinnedRecord(MMI::Vif1& vif, const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands,
                       size_t commandBytes, const float (*bones)[16], int boneCount, std::string* error);

}  // namespace fsw::testref

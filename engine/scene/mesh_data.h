#pragma once
// The engine's own mesh form: what an importer (engine/import/ps2 for the PS2 disc's packed records; a PC / Xbox
// importer later) produces once at load, and what the scene draws. Plain arrays, no platform layout.
//
// MeshGeometry: the vertices (render/mesh_uniforms.h MeshVertex) of one drawable, model space (static) or bind space
// (skinned), and a triangle list.
//   pos       position
//   normal    unit-ish normal as the original's vertex format gives it (the shading normalises nothing: the light
//             math uses it as stored, like the original)
//   uv        first layer U V (xy), second layer U V (zw: the dual-layer shading's second texture)
//   uvLightmap the lightmap's U V (the lightmap shading's second pass)
//   flags     kVertexUniformColour: the vertex belongs to a run of vertices that share one colour (the original's
//             "single colour" batches; the light combine of the lit path differs for them); bits 8..9 the number of
//             bones (skinned meshes)
//   bones     the bone matrices (index into the skin's bone list, Scene::SkinMatrices order) of a skinned vertex:
//             one, two or three, in the blend's order
//   weights   the blend: two bones p = p1 + (p0 - p1) * w0; three bones p = (p0 * w0 + p1 * w1) + p2 * w2 with
//             w2 = 1 - w0 - w1
// Indices: triangles, wound so that with CullMode::Back the triangles the original culls as back faces are the
// ones Vulkan's counter-clockwise front face rejects (screen y down). `runs` split the index list, in draw order,
// into the original's batches (a multi-pass shading draws every pass of a batch before the next batch, as the
// original does: overlapping batches blend differently otherwise), each run taking part in back-face culling or not
// (batches the original draws without the test); every index belongs to one run.
//
// MeshColours: one RGBA per vertex (R | G << 8 | B << 16 | A << 24), the vertex colour as the shading reads it
// (0..255 per channel, 0x80 = 1.0 for the combine): the mesh's own colours or an object instance's colour stream.
#include <cstdint>
#include <memory>
#include <vector>

#include "render/display_list.h"
#include "render/mesh_uniforms.h"
#include "scene/scene_math.h"

namespace fsw::scene {

struct IndexRun {
    uint32_t first = 0, count = 0;
    bool culled = true;
};

struct MeshGeometry {
    struct Bounds {
        Vec3 centre, half;
        bool ready = false;
    };
    // First, with `dynamic`: the submission of a visible tree reads nothing else.
    mutable Bounds bounds;  // static model-space vertices only
    bool dynamic = false;  // CPU-updated vertices cannot be part of an immutable device batch
    bool skinned = false;
    std::vector<render::MeshVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<IndexRun> runs;
    void measureBounds() const;
    mutable bool closed = false;  // a shadow volume without a hole (checkClosed in shadow_volume.h has looked)
    // ZeroPaletteMesh groups rigid pieces. An empty vector retains
    // ordinary skin submission for blends and cross-part triangles.
    std::vector<Bounds> parts;
    void measureParts(unsigned bones);
    // Per bone how far from its origin a vertex with a share in it lies: the whole skin stays within these spheres and
    // between them. Empty: unknown.
    mutable std::vector<float> reach;
    void measureReach(const Mat4* bind, size_t bones) const;
    // The immutable vertex stream fixes the required palette size.
    mutable int requiredBones = -1;
    mutable render::MeshBufferId gpu = 0;  // the MeshStore copy (made when first drawn)
    // render::meshBatchLimit copies of the vertices, copy j selecting transform slot j, and of the indices (a run of
    // the same small mesh drawn for consecutive objects in one draw: DisplayList::extendMeshDraw)
    mutable render::MeshBufferId repeat = 0;
    MeshGeometry() = default;
    MeshGeometry(const MeshGeometry&) = delete;
    MeshGeometry& operator=(const MeshGeometry&) = delete;
    ~MeshGeometry() {
        if (gpu) render::Meshes().destroy(gpu);
        if (repeat) render::Meshes().destroy(repeat);
    }
};

struct MeshColours {
    std::vector<uint32_t> rgba;
    mutable render::MeshBufferId gpu = 0;
    mutable render::MeshBufferId repeat = 0;  // render::meshBatchLimit copies (MeshGeometry::repeat)
    MeshColours() = default;
    MeshColours(const MeshColours&) = delete;
    MeshColours& operator=(const MeshColours&) = delete;
    ~MeshColours() {
        if (gpu) render::Meshes().destroy(gpu);
        if (repeat) render::Meshes().destroy(repeat);
    }
};

}  // namespace fsw::scene

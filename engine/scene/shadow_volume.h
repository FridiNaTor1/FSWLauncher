#pragma once
// Skinned shadow volumes (Bolt3d: DrawSkinnedShadowVol 0x3f5660 on the EE, the vu1shadowvolume program at 0x01a0 on
// VU1), in the engine's form: what an importer fills once (ShadowVolumeGeometry) and the per-frame volume the scene
// draws into the stencil count (BuildShadowVolume).
//
// The original transforms the volume's vertices with the skin matrices every frame, makes one normal per face from
// the transformed corners (the cross product, normalised, packed into a 5:5:5 colour: c = ftoi0((n + 1) x 15.1) & 31)
// and gives every triangle corner the colour of a face. The volume is closed by degenerate quads along the edges
// whose corners carry the normals of the two faces that meet there. VU1 decodes each corner's normal (c x 8 / 120 -
// 1), and moves the corner 50 units away from the light (the first directional light's model-space vector, rows
// 41..43 x) when the normal faces the light (dot >= 0, the MAC sign flag clear): the lit side becomes the far cap,
// the edge quads stretch into the sides. Positions are in the skin's space (world: the skinned draw's world matrix is
// the identity).
#include <cstdint>
#include <vector>

#include "scene/scene_math.h"

namespace fsw::render { struct Vertex; }

namespace fsw::scene {

// A vertex the original transforms: a bind-space position blended by one to three skin matrices (the A / B / C
// matrix slots loaded when it was transformed): one: A p; two: A p w0 + B p (1 - w0); three: A p w0 + B p w1 +
// C p ((1 - w0) - w1)
struct ShadowVertex {
    float pos[3] = {0, 0, 0};
    uint8_t count = 1;
    uint8_t bones[3] = {0, 0, 0};
    float weights[2] = {0, 0};
};
// A face normal: normalise((q - p) x (r - p)) of three transformed vertices
struct ShadowFace {
    uint32_t p = 0, q = 0, r = 0;
};
// A triangle of the volume: per corner the vertex and the face whose normal decides its extrusion
struct ShadowTriangle {
    uint32_t v[3] = {0, 0, 0};
    uint32_t face[3] = {0, 0, 0};
};
struct ShadowVolumeGeometry {
    std::vector<ShadowVertex> vertices;
    std::vector<ShadowFace> faces;
    std::vector<ShadowTriangle> triangles;
    int boneCount = 0;  // the skin matrices it needs (largest index + 1)
};

// The 5:5:5 colour of a face normal (`n` the cross product; length 0 gives 0 like the VU's RSQRT of 0 times 0) and
// the normal VU1 decodes from it
uint16_t ShadowNormalColour(const Vec3& n);
Vec3 ShadowNormalDecode(uint16_t colour);
// The extruded triangle corners (3 per triangle, the triangle order) for skin matrices `bones` (row vectors) and the
// model-space light vector `toLight`. False when a bone index is past `boneCount`.
bool BuildShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                       std::vector<Vec3>* corners);

// Same triangles, projecting the two possible positions of each shared vertex once.
bool ProjectShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                         const Mat4& view, const Mat4& projection, std::vector<render::Vertex>& vertices);

// The same volume indexed: the projected endpoints (two per vertex: 2 v the vertex, 2 v + 1 pushed away from the
// light) and per triangle corner the endpoint it uses. Expanding `corners` through `endpoints` gives exactly
// ProjectShadowVolume's vertices. False also for more than 32768 vertices (16-bit indices).
bool ProjectShadowVolumeIndexed(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount,
                                const Vec3& toLight, const Mat4& view, const Mat4& projection,
                                std::vector<render::Vertex>& endpoints, std::vector<uint16_t>& corners);

}  // namespace fsw::scene

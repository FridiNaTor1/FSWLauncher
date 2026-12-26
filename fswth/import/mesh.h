#pragma once
// The drawables of a level pak: ZeroRenderDescriptor + XBRenderCookie + the vertex and index buffers they name, unpacked
// into plain arrays (notes/th/RE.md, "Vertices"). Every attribute the file has is kept: the renderer decides what a
// material needs.
#include <array>
#include <string>
#include <vector>

#include "import/wld.h"

namespace fswth::import {
using Float2 = std::array<float, 2>;
using Float3 = std::array<float, 3>;

// ZeroFVF: the bits of a vertex format word.
enum VertexFormat : uint32_t {
    kFvfPosition4 = 0x1,
    kFvfSkin = 0x2,               // 2 weight bytes, 3 bone bytes
    kFvfNormal = 0x4,
    kFvfDiffuse = 0x10,
    kFvfLight = 0x20,             // the baked vertex light
    kFvfBasisShift = 6,           // two bits: tangent, binormal
    kFvfUvShift = 8,              // four bits: UV sets
    kFvfNoPosition = 0x10000,     // a per-instance stream
    kFvfShadow = 0x20000,         // shadow volume: the face's two other points and all three blends
    kFvfPackedPosition = 0x40000,
    kFvfPackedNormal = 0x80000,
    kFvfPackedDiffuse = 0x100000,
    kFvfPackedLight = 0x200000,
    kFvfPackedUv = 0x1000000,
    kFvfLightmapUv = 0x8000000,   // the last UV set is the lightmap's
};

struct SkinInfluence {  // the third weight is 1 - weight[0] - weight[1]
    std::array<float, 2> weight{};
    std::array<uint8_t, 3> bone{};
};

struct Geometry {
    // The arrays a format does not have stay empty; the others have one entry per vertex. Colours are
    // R | G << 8 | B << 16 | A << 24.
    std::vector<Float3> position, normal, tangent, binormal;
    std::vector<uint32_t> diffuse, light;
    std::vector<std::vector<Float2>> uv;  // the stored sets
    std::vector<uint8_t> stageUv;         // texture stage -> set; a lightmap's is the last stage
    bool lightmap = false;                // the last stage's set is the lightmap's
    std::vector<SkinInfluence> skin;
    std::vector<uint8_t> object;          // palette mesh: the index of the object the vertex moves with
    struct FacePoint { Float3 position; SkinInfluence skin; };
    std::vector<std::array<FacePoint, 2>> face;  // shadow volume: the other two points of the vertex' face
    std::vector<uint32_t> triangles;      // a list; strips are unrolled without their joining triangles
    uint32_t format = 0, instanceFormat = 0;
    uint32_t lightIndex = 0;              // the descriptor's lighting set
    // Where the streams start in the physical block: drawables share vertices. ~0: no instance stream
    uint32_t vertexData = 0, instanceData = ~0u;
    size_t size() const { return position.size(); }
};

// The render descriptor with this index. `palette`: it belongs to a ZeroPaletteMesh.
bool ReadGeometry(const WldPak& pak, uint32_t descriptor, bool palette, Geometry& out, std::string* error = nullptr);

struct Mesh {
    enum Kind : uint8_t { Static, Skin, Palette } kind = Static;
    struct Primitive { int material; int descriptor; };  // MATERIAL index (SCROLLING_MATERIAL: after them), RENDER_DESCRIPTOR index
    std::vector<Primitive> primitives;
    std::array<float, 4> extents{};       // ZeroMesh::_kExtents: half sizes, radius
    Float3 extentOffset{};
    uint32_t flags = 0;
    std::vector<uint32_t> bones;          // system offsets of the ZeroObjects (Skin, Palette)
    std::vector<std::array<float, 16>> basePose;  // Skin: one matrix per bone, row vectors
};
// A mesh by its table and index: ZERO_MESH, ZERO_SKIN_MESH or ZERO_PALETTE_MESH.
bool ReadMesh(const WldPak& pak, TObjType type, uint32_t index, Mesh& out, std::string* error = nullptr);
}  // namespace fswth::import

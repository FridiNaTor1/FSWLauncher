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
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "render/volume_stream.h"
#include "scene/scene_math.h"

namespace fsw::render { struct Vertex; struct LightColumn; }

namespace fsw::scene {
class ShadowFloor;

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
    render::VolumeStream stream;  // optional, built once from prepared face indices
    // Each point and each face once. (The original has a face's corners in another order for each neighbour, and now and then
    // the normals round to different sides: a slit in the volume for one picture.) `closed`: there is no hole in it then,
    // wherever the light is.
    void join();
    bool joined = false, closed = false;
    // How far from each bone its points are (SkinBox), 0 where it has none. `bind`: from the mesh into each bone's space; once
    // for every mesh that has this volume.
    void measureReach(const Mat4* bind, size_t bones);
    std::vector<float> reach;
};
// Numbers for things that are the same byte by byte, in the order they come
template<class T>
class Numbers {
public:
    uint32_t of(const T& what) {
        const std::string_view bytes(reinterpret_cast<const char*>(&what), sizeof what);
        return m_known.try_emplace(std::string(bytes), uint32_t(m_known.size())).first->second;
    }

private:
    std::unordered_map<std::string, uint32_t> m_known;
};
// A number of 64 bits for another one, or for things that are the same byte by byte: two of them don't get the same by chance
inline uint64_t Mixed(uint64_t h) {
    h = (h ^ h >> 30) * 0xbf58476d1ce4e5b9, h = (h ^ h >> 27) * 0x94d049bb133111eb;
    return h ^ h >> 31;
}
template<class T>
uint64_t NumberOf(const T& what) {
    static_assert(std::is_trivially_copyable_v<T>);
    constexpr size_t rest = sizeof(T) % 4;
    const auto* bytes = reinterpret_cast<const char*>(&what);
    uint64_t h = 0x9e3779b97f4a7c15;
    const auto add = [&h](uint32_t word) { h = (h ^ word) * 0x9e3779b97f4a7c15, h ^= h >> 32; };
    uint32_t word = 0;
    for (size_t i = 0; i < sizeof(T) / 4; ++i) std::memcpy(&word, bytes + 4 * i, 4), add(word);
    if constexpr (rest) word = 0, std::memcpy(&word, bytes + sizeof(T) - rest, rest), add(word);
    return Mixed(h);
}
// Whether triangles leave no hole wherever the light is. A corner is a point and the side of the caster it belongs to, by
// which the light moves it or not. Between two points each edge has to be passed as often the one way as the other. (What
// then is left are the ways between a point's own sides, along the light: they lead round.)
// No list of the edges is made, which would take longer than all the rest: each has a number of 64 bits, made of its ends, that
// is added for the one way and taken away for the other. (Edges that aren't in pairs come to 0 once in 2^64 times.)
struct SidedCorner {
    SidedCorner(uint64_t point_, uint64_t side) : point(point_), both(Mixed(point_ + Mixed(side + 1))) {}
    uint64_t point, both;
};
class Seams {
public:
    void add(const SidedCorner& a, const SidedCorner& b, const SidedCorner& c) { edge(a, b), edge(b, c), edge(c, a), m_any = true; }
    bool closed() const { return m_any && !m_sum; }

private:
    static uint64_t number(const SidedCorner& a, const SidedCorner& b) { return Mixed(a.both + (b.both << 32 | b.both >> 32)); }
    void edge(const SidedCorner& a, const SidedCorner& b) {
        if (a.point < b.point) m_sum += number(a, b);
        else if (b.point < a.point) m_sum -= number(b, a);
    }
    uint64_t m_sum = 0;
    bool m_any = false;
};
struct MeshGeometry;
void checkClosed(const MeshGeometry& volume);  // sets `closed` for a static shadow volume mesh

// Pose the points once for both passes of the GXM extrusion program.
bool ShadowVolumeRows(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& light,
                      const Mat4& view, const Mat4& projection, std::vector<render::VolumeStream::Row>& rows);

// The 5:5:5 colour of a face normal (`n` the cross product; length 0 gives 0 like the VU's RSQRT of 0 times 0) and
// the normal VU1 decodes from it
uint16_t ShadowNormalColour(const Vec3& n);
Vec3 ShadowNormalDecode(uint16_t colour);
// The extruded triangle corners (3 per triangle, the triangle order) for skin matrices `bones` (row vectors) and the
// model-space light vector `toLight`. False when a bone index is past `boneCount`. With a `floor` the volume ends below
// it instead of after 50 units.
bool BuildShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                       std::vector<Vec3>* corners, const ShadowFloor* floor = nullptr);

// Same triangles, projecting the two possible positions of each shared vertex once.
bool ProjectShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                         const Mat4& view, const Mat4& projection, std::vector<render::Vertex>& vertices,
                         const ShadowFloor* floor = nullptr);

// The same volume indexed: the projected endpoints (two per vertex: 2 v the vertex, 2 v + 1 pushed away from the
// light) and per triangle corner the endpoint it uses. Expanding `corners` through `endpoints` gives exactly
// ProjectShadowVolume's vertices, without the triangles that have no area (two corners at one endpoint: about two in
// three). False also for more than 32768 vertices (16-bit indices).
// `box`: the lowest and highest corner of the volume, `column` its sides (slope < 0: the light comes from too far down).
bool ProjectShadowVolumeIndexed(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount,
                                const Vec3& toLight, const Mat4& view, const Mat4& projection,
                                std::vector<render::Vertex>& endpoints, std::vector<uint16_t>& corners,
                                const ShadowFloor* floor = nullptr, Vec3* box = nullptr, render::LightColumn* column = nullptr);

}  // namespace fsw::scene

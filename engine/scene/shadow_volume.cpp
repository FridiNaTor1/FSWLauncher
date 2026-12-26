#include "scene/shadow_volume.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
#include <arm_neon.h>
#endif
#include "render/display_list.h"
#include "scene/float4.h"
#include "scene/mesh_data.h"
#include "scene/shadow_floor.h"

namespace fsw::scene {
namespace {

// one skin matrix (DrawSkinnedShadowVol: MULAw row 3, MADDAx row 0, MADDAy row 1, MADDz row 2), all four columns
F4 Apply(const Mat4& m, const float* p) {
    return F4::load(m.m[3]) + F4::load(m.m[0]) * p[0] + F4::load(m.m[1]) * p[1] + F4::load(m.m[2]) * p[2];
}

// the vertex through its one to three matrices, weighted as the EE code does
F4 Skin(const ShadowVertex& v, const Mat4* bones) {
    const F4 a = Apply(bones[v.bones[0]], v.pos);
    if (v.count == 1) return a;
    const float w0 = v.weights[0];
    const F4 b = Apply(bones[v.bones[1]], v.pos);
    if (v.count == 2) return a * w0 + b * (1.0f - w0);
    const float w1 = v.weights[1];
    return a * w0 + b * w1 + Apply(bones[v.bones[2]], v.pos) * ((1.0f - w0) - w1);
}

}  // namespace

bool ShadowVolumeRows(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& light,
                      const Mat4& view, const Mat4& projection, std::vector<render::VolumeStream::Row>& rows) {
    using Stream = render::VolumeStream;
    if (size_t(g.boneCount) > boneCount || g.vertices.size() > Stream::capacity - Stream::firstPoint) return false;
    rows.resize(Stream::firstPoint + g.vertices.size());
    std::memcpy(rows.data(), view.m, sizeof view.m);
    std::memcpy(rows.data() + 4, projection.m, sizeof projection.m);
    rows[8] = {light.x, light.y, light.z, 0};
    auto* out = rows.data() + Stream::firstPoint;
    for (const auto& v : g.vertices) {
        Skin(v, bones).store(out->data());
        (*out++)[3] = 1;
    }
    return true;
}

void ShadowVolumeGeometry::join() {
    if (joined) return;
    // Points: the same place with the same bones
    struct Point { float pos[3]; uint32_t count, bones[3]; float weights[2]; };
    Numbers<Point> points;
    std::vector<uint32_t> point;
    std::vector<ShadowVertex> once;
    for (const ShadowVertex& v : vertices) {
        Point p{{v.pos[0], v.pos[1], v.pos[2]}, v.count, {v.bones[0]}, {}};
        for (int i = 1; i < v.count && i < 3; ++i) p.bones[i] = v.bones[i], p.weights[i - 1] = v.weights[i - 1];
        point.push_back(points.of(p));
        if (point.back() == once.size()) once.push_back(v);
    }
    // Faces: the same three points in the same direction, whichever comes first. The one with which its own triangle is drawn
    // stays, so that this one is moved exactly as in the original.
    struct Side { uint32_t p, q, r; };
    Numbers<Side> sides;
    std::vector<ShadowFace> kept;
    std::vector<uint32_t> side(faces.size(), UINT32_MAX);
    const auto take = [&](uint32_t f) {
        if (f >= faces.size() || std::max({faces[f].p, faces[f].q, faces[f].r}) >= point.size()) return false;
        if (side[f] != UINT32_MAX) return true;
        const ShadowFace own{point[faces[f].p], point[faces[f].q], point[faces[f].r]};
        Side s{own.p, own.q, own.r};
        while (s.p > s.q || s.p > s.r) s = {s.q, s.r, s.p};
        side[f] = sides.of(s);
        if (side[f] == kept.size()) kept.push_back(own);
        return true;
    };
    std::vector<ShadowTriangle> drawn = triangles;
    for (const bool own : {true, false})
        for (const ShadowTriangle& t : triangles) {
            if (own && (t.face[0] != t.face[1] || t.face[1] != t.face[2])) continue;
            for (int k = 0; k < 3; ++k)
                if (t.v[k] >= point.size() || !take(t.face[k])) return;
        }
    Seams seams;
    for (ShadowTriangle& t : drawn) {
        for (int k = 0; k < 3; ++k) t.v[k] = point[t.v[k]], t.face[k] = side[t.face[k]];
        seams.add({t.v[0], t.face[0]}, {t.v[1], t.face[1]}, {t.v[2], t.face[2]});
    }
    vertices = std::move(once), faces = std::move(kept), triangles = std::move(drawn);
    joined = true;
    closed = seams.closed();
}

void ShadowVolumeGeometry::measureReach(const Mat4* bind, size_t bones) {
    constexpr float kAnywhere = 1e5f;
    std::vector<float> far(bones, 0.f);
    for (const ShadowVertex& v : vertices)
        for (int k = 0; k < v.count; ++k) {
            const size_t bone = v.bones[k];
            if (bone >= bones) return far.assign(bones, kAnywhere), reach.swap(far);
            const Vec3 p = TransformPoint({v.pos[0], v.pos[1], v.pos[2]}, bind[bone]);
            far[bone] = std::max({far[bone], std::sqrt(Dot(p, p)), 1e-4f});
        }
    if (!reach.empty() && reach.size() != bones) far.assign(std::max(bones, reach.size()), kAnywhere);
    for (size_t i = 0; i < reach.size(); ++i) far[i] = std::max(far[i], reach[i]);
    reach.swap(far);
}

void checkClosed(const MeshGeometry& volume) {
    volume.closed = false;
    if (volume.dynamic || volume.skinned) return;
    const auto number = [](const float* v) { return NumberOf(Vec3{v[0] + 0.f, v[1] + 0.f, v[2] + 0.f}); };
    std::vector<SidedCorner> of;
    of.reserve(volume.vertices.size());
    for (const auto& v : volume.vertices) of.emplace_back(number(v.pos), number(v.normal));
    Seams seams;
    for (size_t i = 0; i + 3 <= volume.indices.size(); i += 3) {
        const uint32_t* t = &volume.indices[i];
        if (std::max({t[0], t[1], t[2]}) >= of.size()) return;
        seams.add(of[t[0]], of[t[1]], of[t[2]]);
    }
    volume.closed = seams.closed() && volume.indices.size() % 3 == 0;
}

uint16_t ShadowNormalColour(const Vec3& n) {
    // VMUL / VADDy / VADDz: the squared length; VRSQRT; (n Q + 1) x 15.1 (0x4171999a); VFTOI0; 5 bits per channel.
    // The VU's RSQRT of 0 is the largest float, times 0 gives 0: a zero normal packs to 15 per channel.
    const float len2 = (n.x * n.x + n.y * n.y) + n.z * n.z;
    const float q = len2 > 0.0f ? 1.0f / std::sqrt(len2) : 0.0f;
    const float k = 15.1f;
    auto pack = [&](float c) { return uint16_t(int32_t((c * q + 1.0f) * k) & 0x1f); };
    return uint16_t(pack(n.x) | pack(n.y) << 5 | pack(n.z) << 10);
}

Vec3 ShadowNormalDecode(uint16_t colour) {
    // UNPACK V4-5 (channel << 3), ITOF0, x (1 / 120) - 1 (SUBAw ACC = -1, MADDw with the LOI 0.00833333)
    const float s = 1.0f / 120.0f;
    auto ch = [&](int shift) { return float((colour >> shift & 0x1f) << 3) * s - 1.0f; };
    return {ch(0), ch(5), ch(10)};
}

namespace {
// The volume as two positions per vertex (2 v: the vertex, 2 v + 1: pushed away from the light) and per triangle
// corner the endpoint it uses (2 v + extrude of the corner's face), in triangle order. `drawn`: only the triangles that
// can cover something.
template<bool drawn, class T, class Index, class Transform>
bool BuildEndpoints(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                    std::vector<T>& endpoints, std::vector<Index>& corners, Transform transform,
                    const ShadowFloor* floor, Vec3* box = nullptr, render::LightColumn* column = nullptr) {
    if (size_t(g.boneCount) > boneCount || uint64_t(g.vertices.size()) * 2 > uint64_t(Index(-1)) + 1) return false;
    thread_local std::vector<Vec3> pos;
    thread_local std::vector<uint8_t> extrude;
    pos.resize(g.vertices.size());
    for (size_t i = 0; i < g.vertices.size(); ++i) {
        float at[4];
        Skin(g.vertices[i], bones).store(at);
        pos[i] = {at[0], at[1], at[2]};
    }
    // Every use of a face has the same MAC sign. Preserve the 5:5:5
    // round trip and the sign of zero when classifying the face.
    extrude.resize(g.faces.size());
    for (size_t i = 0; i < g.faces.size(); ++i) {
        const ShadowFace& f = g.faces[i];
        if (f.p >= pos.size() || f.q >= pos.size() || f.r >= pos.size()) return false;
        const auto packed = ShadowNormalColour(Cross(pos[f.q] - pos[f.p], pos[f.r] - pos[f.p]));
        extrude[i] = !std::signbit(Dot(toLight, ShadowNormalDecode(packed)));
    }
    float reach = 50.0f;
    Vec3 lo, hi;
    if (!pos.empty()) lo = hi = pos[0];
    for (const Vec3& p : pos) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    if (floor) reach = floor->reach(lo, hi, toLight, reach);
    const Vec3 push = toLight * -reach;
    if (box) {
        box[0] = {lo.x + std::min(push.x, 0.f), lo.y + std::min(push.y, 0.f), lo.z + std::min(push.z, 0.f)};
        box[1] = {hi.x + std::max(push.x, 0.f), hi.y + std::max(push.y, 0.f), hi.z + std::max(push.z, 0.f)};
    }
    if (column) {
        if (column->from(toLight.x, toLight.y, toLight.z)) for (const Vec3& p : pos) column->add(p.x, p.y, p.z);
        else column->slope = -1;
    }
    endpoints.resize(pos.size() * 2);
    for (size_t i = 0; i < pos.size(); ++i) {
        endpoints[2 * i] = transform(pos[i]);
        endpoints[2 * i + 1] = transform(pos[i] + push);
    }
    corners.resize(g.triangles.size() * 3);
    size_t out = 0;
    for (const ShadowTriangle& t : g.triangles) {
        for (int k = 0; k < 3; ++k) {
            if (t.v[k] >= pos.size() || t.face[k] >= extrude.size()) return false;
            corners[out + size_t(k)] = Index(2 * t.v[k] + extrude[t.face[k]]);
        }
        // The sides between two faces that both face the light, or both do not, have no area: two in three triangles
        const Index a = corners[out], b = corners[out + 1], c = corners[out + 2];
        if (!drawn || (a != b && b != c && c != a)) out += 3;
    }
    corners.resize(out);
    return true;
}

render::Vertex Project(const Vec3& p, const Mat4& view, const Mat4& projection) {
    float clip[4];
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
    // Transform all columns together. Keep the two matrices separate and
    // accumulate translation, x, y, z in the same order as Apply.
    auto point = [](const Mat4& m, float32x2_t xy, float32x2_t zw) {
        auto row = vmlaq_lane_f32(vld1q_f32(m.m[3]), vld1q_f32(m.m[0]), xy, 0);
        row = vmlaq_lane_f32(row, vld1q_f32(m.m[1]), xy, 1);
        return vmlaq_lane_f32(row, vld1q_f32(m.m[2]), zw, 0);
    };
    const float xy[] = {p.x, p.y};
    const auto v = point(view, vld1_f32(xy), vld1_dup_f32(&p.z));
    vst1q_f32(clip, point(projection, vget_low_f32(v), vget_high_f32(v)));
#else
    float xyz[] = {p.x, p.y, p.z, 1};
    Apply(view, xyz).store(xyz);
    Apply(projection, xyz).store(clip);
#endif
    render::Vertex o;
    o.x = clip[0] - (2048.0f - render::kFrameWidth / 2.0f) * clip[3];
    o.y = clip[1] - (2048.0f - render::kFrameHeight / 2.0f) * clip[3];
    o.z = clip[2] * (1.0f / 16777216.0f);
    o.w = clip[3];
    return o;
}

template<class T, class Transform>
bool Build(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
           std::vector<T>& corners, Transform transform, const ShadowFloor* floor) {
    thread_local std::vector<T> endpoints;
    thread_local std::vector<uint32_t> index;
    if (!BuildEndpoints<false>(g, bones, boneCount, toLight, endpoints, index, transform, floor)) return false;
    corners.resize(index.size());
    for (size_t i = 0; i < index.size(); ++i) corners[i] = endpoints[index[i]];
    return true;
}
}  // namespace

bool BuildShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                       std::vector<Vec3>* corners, const ShadowFloor* floor) {
    corners->clear();
    return Build(g, bones, boneCount, toLight, *corners, [](Vec3 p) { return p; }, floor);
}

bool ProjectShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                         const Mat4& view, const Mat4& projection, std::vector<render::Vertex>& vertices,
                         const ShadowFloor* floor) {
    return Build(g, bones, boneCount, toLight, vertices, [&](Vec3 p) { return Project(p, view, projection); }, floor);
}

bool ProjectShadowVolumeIndexed(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount,
                                const Vec3& toLight, const Mat4& view, const Mat4& projection,
                                std::vector<render::Vertex>& endpoints, std::vector<uint16_t>& corners,
                                const ShadowFloor* floor, Vec3* box, render::LightColumn* column) {
    return BuildEndpoints<true>(g, bones, boneCount, toLight, endpoints, corners,
                                [&](Vec3 p) { return Project(p, view, projection); }, floor, box, column);
}

}  // namespace fsw::scene

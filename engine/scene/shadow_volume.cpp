#include "scene/shadow_volume.h"

#include <cmath>
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
#include <arm_neon.h>
#endif
#include "render/display_list.h"

namespace fsw::scene {
namespace {

// one skin matrix (DrawSkinnedShadowVol: MULAw row 3, MADDAx row 0, MADDAy row 1, MADDz row 2)
Vec3 Apply(const Mat4& m, const float* p) {
    float r[3];
    for (int k = 0; k < 3; ++k) r[k] = ((m.m[3][k] + m.m[0][k] * p[0]) + m.m[1][k] * p[1]) + m.m[2][k] * p[2];
    return {r[0], r[1], r[2]};
}

// the vertex through its one to three matrices, weighted as the EE code does
Vec3 Skin(const ShadowVertex& v, const Mat4* bones) {
    const Vec3 a = Apply(bones[v.bones[0]], v.pos);
    if (v.count == 1) return a;
    const float w0 = v.weights[0];
    const Vec3 b = Apply(bones[v.bones[1]], v.pos);
    if (v.count == 2) {
        const float wb = 1.0f - w0;
        return {a.x * w0 + b.x * wb, a.y * w0 + b.y * wb, a.z * w0 + b.z * wb};
    }
    const float w1 = v.weights[1];
    const float wc = (1.0f - w0) - w1;
    const Vec3 c = Apply(bones[v.bones[2]], v.pos);
    return {(a.x * w0 + b.x * w1) + c.x * wc, (a.y * w0 + b.y * w1) + c.y * wc, (a.z * w0 + b.z * w1) + c.z * wc};
}

}  // namespace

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
// corner the endpoint it uses (2 v + extrude of the corner's face), in triangle order.
template<class T, class Index, class Transform>
bool BuildEndpoints(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                    std::vector<T>& endpoints, std::vector<Index>& corners, Transform transform) {
    if (size_t(g.boneCount) > boneCount || uint64_t(g.vertices.size()) * 2 > uint64_t(Index(-1)) + 1) return false;
    thread_local std::vector<Vec3> pos;
    thread_local std::vector<uint8_t> extrude;
    pos.resize(g.vertices.size());
    for (size_t i = 0; i < g.vertices.size(); ++i) pos[i] = Skin(g.vertices[i], bones);
    // Every use of a face has the same MAC sign. Preserve the 5:5:5
    // round trip and the sign of zero when classifying the face.
    extrude.resize(g.faces.size());
    for (size_t i = 0; i < g.faces.size(); ++i) {
        const ShadowFace& f = g.faces[i];
        if (f.p >= pos.size() || f.q >= pos.size() || f.r >= pos.size()) return false;
        const auto packed = ShadowNormalColour(Cross(pos[f.q] - pos[f.p], pos[f.r] - pos[f.p]));
        extrude[i] = !std::signbit(Dot(toLight, ShadowNormalDecode(packed)));
    }
    const Vec3 push = toLight * -50.0f;
    endpoints.resize(pos.size() * 2);
    for (size_t i = 0; i < pos.size(); ++i) {
        endpoints[2 * i] = transform(pos[i]);
        endpoints[2 * i + 1] = transform(pos[i] + push);
    }
    corners.resize(g.triangles.size() * 3);
    size_t out = 0;
    for (const ShadowTriangle& t : g.triangles)
        for (int k = 0; k < 3; ++k) {
            if (t.v[k] >= pos.size() || t.face[k] >= extrude.size()) return false;
            corners[out++] = Index(2 * t.v[k] + extrude[t.face[k]]);
        }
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
    const float xyz[] = {p.x, p.y, p.z};
    const auto v = Apply(view, xyz);
    for (int k = 0; k < 4; ++k)
        clip[k] = projection.m[3][k] + projection.m[0][k] * v.x + projection.m[1][k] * v.y + projection.m[2][k] * v.z;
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
           std::vector<T>& corners, Transform transform) {
    thread_local std::vector<T> endpoints;
    thread_local std::vector<uint32_t> index;
    if (!BuildEndpoints(g, bones, boneCount, toLight, endpoints, index, transform)) return false;
    corners.resize(index.size());
    for (size_t i = 0; i < index.size(); ++i) corners[i] = endpoints[index[i]];
    return true;
}
}  // namespace

bool BuildShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                       std::vector<Vec3>* corners) {
    corners->clear();
    return Build(g, bones, boneCount, toLight, *corners, [](Vec3 p) { return p; });
}

bool ProjectShadowVolume(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount, const Vec3& toLight,
                         const Mat4& view, const Mat4& projection, std::vector<render::Vertex>& vertices) {
    return Build(g, bones, boneCount, toLight, vertices, [&](Vec3 p) { return Project(p, view, projection); });
}

bool ProjectShadowVolumeIndexed(const ShadowVolumeGeometry& g, const Mat4* bones, size_t boneCount,
                                const Vec3& toLight, const Mat4& view, const Mat4& projection,
                                std::vector<render::Vertex>& endpoints, std::vector<uint16_t>& corners) {
    return BuildEndpoints(g, bones, boneCount, toLight, endpoints, corners,
                          [&](Vec3 p) { return Project(p, view, projection); });
}

}  // namespace fsw::scene

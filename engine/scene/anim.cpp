#include "scene/anim.h"

#include <cmath>

#include "interface/crc.h"
#include "mmi/trig.h"
#include "assets/trace.h"

namespace fsw::scene {

namespace {

constexpr float kKeyScale = 3.051851e-05f;  // 1 / 32767 (CAnimQuaternion::Get / CAnimVector::Get)
constexpr float kVuKeyScale = 3.05185094e-05f;  // 0x38000100: the same factor as GetRotation loads it into VU0

Quat RotKey(const AnimTrack& tr, int i) {
    const int16_t* k = &tr.rot[size_t(i) * 4];
    return {float(k[0]) * kKeyScale, float(k[1]) * kKeyScale, float(k[2]) * kKeyScale, float(k[3]) * kKeyScale};
}
Vec3 PosKey(const AnimTrack& tr, int i) {
    const int16_t* k = &tr.pos[size_t(i) * 3];
    return {float(k[0]) * kKeyScale, float(k[1]) * kKeyScale, float(k[2]) * kKeyScale};
}

}  // namespace

int AnimationSet::Find(uint32_t nameCrc) const {
    for (size_t i = 0; i < anims.size(); ++i)
        if (anims[i].nameCrc == nameCrc) return int(i);
    return -1;
}

Quat TrackRotation(const AnimTrack& tr, float t) {
    const int n = tr.RotKeys();
    if (n <= 0) return {};
    if (n == 1) return RotKey(tr, 0);
    const int last = n - 1;
    float f = t * float(last);
    const int i = int(f);  // cvt.w.s truncates
    if (i >= last) return RotKey(tr, last);
    if (i < 0) return RotKey(tr, 0);
    // vitof0 then vmulx by 0x38000100
    const int16_t* k0 = &tr.rot[size_t(i) * 4];
    const int16_t* k1 = k0 + 4;
    const float a[4] = {float(k0[0]) * kVuKeyScale, float(k0[1]) * kVuKeyScale, float(k0[2]) * kVuKeyScale,
                        float(k0[3]) * kVuKeyScale};
    const float b[4] = {float(k1[0]) * kVuKeyScale, float(k1[1]) * kVuKeyScale, float(k1[2]) * kVuKeyScale,
                        float(k1[3]) * kVuKeyScale};
    // vmul, vaddy.x, vaddz.x, vaddw.x
    float dot = a[0] * b[0];
    dot = dot + a[1] * b[1];
    dot = dot + a[2] * b[2];
    dot = dot + a[3] * b[3];
    f = f - float(i);
    float sign = 1.0f;
    if (!(0.0f <= dot)) dot = -dot, sign = -1.0f;
    float ca, cb;
    if (dot < 0.999f) {  // 0x3f7fbe77
        const float theta = MMI::TrigAcos(dot);
        float s, sa, sb;
        MMI::Vu0SinCos(theta, &s, nullptr);
        MMI::Vu0SinCos((1.0f - f) * theta, &sa, nullptr);
        MMI::Vu0SinCos(f * theta, &sb, nullptr);
        const float inv = 1.0f / s;
        ca = inv * sa;
        cb = sign * (inv * sb);
    } else {  // ACC = a - a f + b f (no sign flip in this branch)
        Quat r;
        r.x = a[0] - a[0] * f + b[0] * f;
        r.y = a[1] - a[1] * f + b[1] * f;
        r.z = a[2] - a[2] * f + b[2] * f;
        r.w = a[3] - a[3] * f + b[3] * f;
        return r;
    }
    return {a[0] * ca + b[0] * cb, a[1] * ca + b[1] * cb, a[2] * ca + b[2] * cb, a[3] * ca + b[3] * cb};
}

Vec3 TrackPosition(const AnimTrack& tr, float t) {
    const float s = std::fabs(tr.scale);
    const int n = tr.PosKeys();
    if (n <= 0) return {};
    if (n != 1) {
        const int last = n - 1;
        float f = t * float(last);
        const int i = int(f);
        if (i < last && i >= 0) {
            f = f - float(i);
            const Vec3 a = PosKey(tr, i), b = PosKey(tr, i + 1);
            const float g = 1.0f - f;
            return {(a.x * g + b.x * f) * s, (a.y * g + b.y * f) * s, (a.z * g + b.z * f) * s};
        }
        const Vec3 k = PosKey(tr, i < 0 ? 0 : last);
        return {k.x * s, k.y * s, k.z * s};
    }
    const Vec3 k = PosKey(tr, 0);
    return {k.x * s, k.y * s, k.z * s};
}

Quat Interpolate(const Quat& a, const Quat& b, float t) {
    float dot = a.x * b.x;
    dot = dot + a.y * b.y;
    dot = dot + a.z * b.z;
    dot = dot + a.w * b.w;
    float sign = 1.0f;
    if (!(0.0f <= dot)) dot = -dot, sign = -1.0f;
    float ca, cb;
    if (1.0f - dot < 1.1920929e-07f) {  // 0x34000000
        ca = 1.0f - t;
        cb = sign * t;
    } else {
        const float theta = MMI::TrigAcos(dot);
        float s, sa, sb;
        MMI::Vu0SinCos(theta, &s, nullptr);
        const float inv = 1.0f / s;
        MMI::Vu0SinCos((1.0f - t) * theta, &sa, nullptr);
        ca = sa * inv;
        MMI::Vu0SinCos(t * theta, &sb, nullptr);
        cb = sign * (sb * inv);
    }
    return {ca * a.x + cb * b.x, ca * a.y + cb * b.y, ca * a.z + cb * b.z, ca * a.w + cb * b.w};
}

Quat QuatFromMatrix(const Mat4& m) {
    Quat q;
    const float tr = m.m[0][0] + m.m[1][1] + m.m[2][2];
    if (0.0f < tr) {
        const float s = std::sqrt(tr + 1.0f), f = 0.5f / s;
        q.w = s * 0.5f;
        q.x = (m.m[1][2] - m.m[2][1]) * f;
        q.y = (m.m[2][0] - m.m[0][2]) * f;
        q.z = (m.m[0][1] - m.m[1][0]) * f;
        return q;
    }
    static const int kNext[3] = {1, 2, 0};
    int i = m.m[0][0] < m.m[1][1] ? 1 : 0;
    if (m.m[i][i] < m.m[2][2]) i = 2;
    const int j = kNext[i], k = kNext[j];
    const float s = std::sqrt((m.m[i][i] - (m.m[j][j] + m.m[k][k])) + 1.0f), f = 0.5f / s;
    float v[4];
    v[3] = (m.m[j][k] - m.m[k][j]) * f;
    v[i] = s * 0.5f;
    v[j] = (m.m[i][j] + m.m[j][i]) * f;
    v[k] = (m.m[i][k] + m.m[k][i]) * f;
    q.x = v[0], q.y = v[1], q.z = v[2], q.w = v[3];
    return q;
}

Mat4 PoseMatrix(const Quat& q, const Vec3& pos) {
    const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
    const float xx = q.x * x2, wx = q.w * x2;
    Mat4 m;
    m.m[0][0] = 1.0f - (q.y * y2 + q.z * z2);
    m.m[0][1] = q.x * y2 + q.w * z2;
    m.m[0][2] = q.x * z2 - q.w * y2;
    m.m[0][3] = 0;
    m.m[1][0] = q.x * y2 - q.w * z2;
    m.m[1][1] = 1.0f - (xx + q.z * z2);
    m.m[1][2] = q.y * z2 + wx;
    m.m[1][3] = 0;
    m.m[2][0] = q.x * z2 + q.w * y2;
    m.m[2][1] = q.y * z2 - wx;
    m.m[2][2] = 1.0f - (xx + q.y * y2);
    m.m[2][3] = 0;
    m.m[3][0] = pos.x;
    m.m[3][1] = pos.y;
    m.m[3][2] = pos.z;
    m.m[3][3] = 1.0f;
    return m;
}

void EvaluatePose(const AnimationSet& set, const Animation& a, const Animation* b, float t, float blend,
                  const std::vector<BonePose>* previous, float fade, std::vector<BonePose>* pose,
                  const std::vector<bool>* animatedBones) {
    FSW_ASSET_TRACE("anim", set.id, a.nameCrc);
    if (b) FSW_ASSET_TRACE("anim", set.id, b->nameCrc);
    const size_t n = set.bones.size();
    if (pose->size() < n) pose->resize(n);
    for (size_t i = 1; i < n; ++i) {
        if (animatedBones && i < animatedBones->size() && !(*animatedBones)[i]) {
            (*pose)[i].pos = set.bones[i].pos;
            (*pose)[i].rot = set.bones[i].rot;
            continue;
        }
        if (i >= a.tracks.size()) continue;
        Vec3 p = TrackPosition(a.tracks[i], t);
        Quat r = TrackRotation(a.tracks[i], t);
        if (b && blend > 0.0f && i < b->tracks.size()) {
            const Vec3 pb = TrackPosition(b->tracks[i], t);
            const Quat rb = TrackRotation(b->tracks[i], t);
            const float g = 1.0f - blend;
            p = {p.x * g + pb.x * blend, p.y * g + pb.y * blend, p.z * g + pb.z * blend};
            r = Interpolate(r, rb, blend);
        }
        if (previous && fade < 1.0f && i < previous->size()) {
            const float f = fade, g = 1.0f - f;
            const BonePose& o = (*previous)[i];
            p = {p.x * f + o.pos.x * g, p.y * f + o.pos.y * g, p.z * f + o.pos.z * g};
            r = Interpolate(o.rot, r, f);
        }
        (*pose)[i].pos = p;
        (*pose)[i].rot = r;
    }
}

std::vector<bool> SoldierAnimatedBones(const AnimationSet& set, bool far) {
    std::vector<bool> animated(set.bones.size(), true);
    if (!far) return animated;
    static const char* const kLOD[] = {
        "sld1_ct_rt_thumbA", "sld1_ct_rt_thumbB", "sld1_ct_rt_indexA", "sld1_ct_rt_indexB", "sld1_ct_rt_indexC",
        "sld1_ct_rt_ringA",  "sld1_ct_rt_ringB",  "sld1_ct_rt_ringC",  "sld1_ct_rt_toes_eff_root",
        "sld1_ct_lf_thumbA", "sld1_ct_lf_thumbB", "sld1_ct_lf_indexA", "sld1_ct_lf_indexB", "sld1_ct_lf_indexC",
        "sld1_ct_lf_ringA",  "sld1_ct_lf_ringB",  "sld1_ct_lf_ringC",  "sld1_ct_lf_toes_eff_root"};
    for (const char* name : kLOD) {
        const uint32_t crc = CalcStrCRC(name);
        for (size_t i = 0; i < set.bones.size(); ++i)
            if (set.bones[i].nameCrc == crc) {
                animated[i] = false;
                break;
            }
    }
    return animated;
}

bool SoldierFar(const Vec3& camera, const Vec3& soldier, float lodScale) {
    const float dx = camera.x - soldier.x, dy = camera.y - soldier.y, dz = camera.z - soldier.z;
    return 5.0f < std::sqrt(dx * dx + dy * dy + dz * dz) / lodScale;
}

Mat4 SkinBind(const Mat4& meshWorld, const Mat4& boneWorld) {
    Mat4 inv;
    Inverse(boneWorld, &inv);
    return Mul(meshWorld, inv);
}

}  // namespace fsw::scene

#include "fswth/libraries/zero/ZeroMatrix.h"

#include "engine/once.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace fswth {

void ZeroMatrix::TransformVectors(
        void *dstPtr, int dstStrideInBytes, const void *srcPtr, int srcStrideInBytes, int count) const {
    const char *src = static_cast<const char *>(srcPtr);
    char *dst = static_cast<char *>(dstPtr);
    for (int i = 0; i < count; i++, src += srcStrideInBytes & ~3, dst += dstStrideInBytes & ~3) {
        ZeroVector3 v = TransformVector(ZeroVector3(reinterpret_cast<const float *>(src)));
        std::memcpy(dst, &v.x, sizeof(float) * 3);
    }
}

void ZeroTransform(ZeroVector3a &Dst, const ZeroVector3a &Src, const ZeroMatrix &Mtx) {
    const ZeroVector4 v = Mtx.FullTransformVector(ZeroVector4(Src, 1.0f));
    Dst = v;
    Dst._Padding = v.w;
}

void ZeroRotate(ZeroVector3a &Dst, const ZeroVector3a &Src, const ZeroMatrix &Mtx) {
    const ZeroVector4 v = Mtx.FullTransformVector(ZeroVector4(Src, 0.0f));
    Dst = v;
    Dst._Padding = v.w;
}

#if defined(__ARM_NEON)
// The product four numbers at a time, each worked out as in the slow way below: products added one after the other, every
// one of them rounded. False: not done. The 32-bit chips' vector unit takes numbers below 1.2e-38 for 0 and nobody else
// does; none can arise when all that go in are 0 or not smaller than 2^-50.
static bool MultiplyFour(ZeroMatrix &c, const ZeroMatrix &a, const ZeroMatrix &b) {
    const float32x4_t a0 = vld1q_f32(&a.front___.x), a1 = vld1q_f32(&a.up___.x), a2 = vld1q_f32(&a.right___.x),
                      a3 = vld1q_f32(&a.posit___.x);
    const float32x4_t b0 = vld1q_f32(&b.front___.x), b1 = vld1q_f32(&b.up___.x), b2 = vld1q_f32(&b.right___.x),
                      b3 = vld1q_f32(&b.posit___.x);
#if !defined(__aarch64__)
    // Without the sign, and 0 as the largest of all
    const auto Size = [](float32x4_t v) { return vsubq_u32(vshlq_n_u32(vreinterpretq_u32_f32(v), 1), vdupq_n_u32(1)); };
    const uint32x4_t least = vminq_u32(vminq_u32(vminq_u32(Size(a0), Size(a1)), vminq_u32(Size(a2), Size(a3))),
            vminq_u32(vminq_u32(Size(b0), Size(b1)), vminq_u32(Size(b2), Size(b3))));
    const uint32x2_t two = vpmin_u32(vget_low_u32(least), vget_high_u32(least));
    if (vget_lane_u32(vpmin_u32(two, two), 0) < ((127u - 50u) << 24) - 1)
        return false;
#endif
    const auto Row = [&](float32x4_t v) {
        const float32x2_t xy = vget_low_f32(v), zw = vget_high_f32(v);
        const float32x4_t x = vmulq_lane_f32(b0, xy, 0), y = vmulq_lane_f32(b1, xy, 1), z = vmulq_lane_f32(b2, zw, 0),
                          w = vmulq_lane_f32(b3, zw, 1);
        return vaddq_f32(vaddq_f32(vaddq_f32(x, y), z), w);
    };
    const float32x4_t c0 = Row(a0), c1 = Row(a1), c2 = Row(a2), c3 = Row(a3);
    vst1q_f32(&c.front___.x, c0);
    vst1q_f32(&c.up___.x, c1);
    vst1q_f32(&c.right___.x, c2);
    vst1q_f32(&c.posit___.x, c3);
    return true;
}
#endif

// c = a * b: first a, then b
void MatrixMultiply(ZeroMatrix &c, const ZeroMatrix &a, const ZeroMatrix &b) {
#if defined(__ARM_NEON)
    if (MultiplyFour(c, a, b))
        return;
#endif
    ZeroMatrix r;
    for (int i = 0; i < 4; i++)
        r[i] = b.FullTransformVector(a[i]);
    c = r;
}

const ZeroMatrix &ZeroMatrix::Scale(float x, float y, float z) {
    front___.ZeroVector3::Scale(x);
    up___.ZeroVector3::Scale(y);
    right___.ZeroVector3::Scale(z);
    return *this;
}

const ZeroMatrix &ZeroMatrix::SetSkew(const ZeroVector3 &vector) {
    front___.Set(0.0f, vector.z, 0.0f - vector.y, 0.0f);
    up___.Set(0.0f - vector.z, 0.0f, vector.x, 0.0f);
    right___.Set(vector.y, 0.0f - vector.x, 0.0f, 0.0f);
    posit___.Set(0.0f, 0.0f, 0.0f, 0.0f);
    return *this;
}

ZeroMatrix operator*(const ZeroMatrix &A, const ZeroMatrix &B) {
    ZeroMatrix r;
    MatrixMultiply(r, A, B);
    return r;
}

void ZeroMatrix::operator*=(const ZeroMatrix &m) {
    MatrixMultiply(*this, *this, m);
}

ZeroMatrix::ZeroMatrix(const ZeroQuaternion &rotation, const ZeroVector4 &position) {
    const float x2 = rotation.x * 2.0f, y2 = rotation.y * 2.0f, z2 = rotation.z * 2.0f;
    const float xx = rotation.x * x2, xy = rotation.x * y2, xz = rotation.x * z2;
    const float yy = rotation.y * y2, yz = rotation.y * z2, zz = rotation.z * z2;
    const float sx = rotation.s * x2, sy = rotation.s * y2, sz = rotation.s * z2;
    front___.Set(1.0f - (zz + yy), sz + xy, xz - sy, 0.0f);
    up___.Set(xy - sz, 1.0f - (zz + xx), sx + yz, 0.0f);
    right___.Set(sy + xz, yz - sx, 1.0f - (yy + xx), 0.0f);
    posit___.Set(position.x, position.y, position.z, 1.0f);
}

// The projection: x of view space is the depth
ZeroMatrix::ZeroMatrix(float Nplane, float Fplane, float FovY, float Aspect) {
    const float cot = 1.0f / Zero_tan(FovY * 0.5f), depth = Fplane / (Fplane - Nplane);
    right___.x = cot;
    up___.y = cot / Aspect;
    front___.z = depth;
    posit___.z = 0.0f - depth * Nplane;
    front___.w = 1.0f;
}

const ZeroMatrix &ZeroMatrix::SetRotation(const ZeroQuaternion &q, const ZeroVector3 &pos) {
    MatrixMultiply(*this, *this, ZeroMatrix(q, ZeroVector4(pos, 1.0f)));
    return *this;
}

static void ROT(ZeroMatrix &a, int i, int j, int k, int l, float s, float tau) {
    const float g = a[i][j], h = a[k][l];
    a[i][j] = g - (g * tau + h) * s;
    a[k][l] = (g - h * tau) * s + h;
}

// Eigenvectors of the symmetric 3x3 part, by Jacobi rotations
ZeroMatrix ZeroMatrix::EigenVectors(ZeroVector4 &eigenvalues) const {
    ZeroMatrix mat(*this), eigen(GetIdentityMatrix());
    float d[3] = {mat[0][0], mat[1][1], mat[2][2]};
    static const int pairs[3][2] = {{0, 1}, {0, 2}, {1, 2}};
    for (int pass = 0; pass < 50; pass++) {
        const float sum = Zero_abs(mat[0][2]) + Zero_abs(mat[1][2]) + Zero_abs(mat[0][1]);
        if (sum < 1e-9f) {
            if (eigen.front___.Cross(eigen.up___).Dot(eigen.right___) < 0.0f) {
                const ZeroVector3 n = -eigen.front___;
                eigen.front___ = n;
            }
            eigenvalues.Set(d[0], d[1], d[2], 1.0f);
            return eigen.GetTranspose();
        }
        const float threshold = pass < 3 ? sum * 0.022222223f : 0.0f;
        const float before[3] = {d[0], d[1], d[2]};
        float change[3] = {};
        for (const auto &[i, j] : pairs) {
            float &off = mat[i][j];
            const float g = Zero_abs(off) * 100.0f;
            if (pass >= 4 && Zero_abs(d[i]) == g + Zero_abs(d[i]) && Zero_abs(d[j]) == g + Zero_abs(d[j])) {
                off = 0.0f;
                continue;
            }
            if (Zero_abs(off) <= threshold)
                continue;
            const float h = d[j] - d[i];
            float t;
            if (Zero_abs(h) == g + Zero_abs(h)) {
                t = off / h;
            } else {
                const float theta = h / off * 0.5f;
                t = 1.0f / (Zero_abs(theta) + Zero_sqrt(theta * theta + 1.0f));
                if (theta < 0.0f)
                    t = 0.0f - t;
            }
            const float move = off * t, c = 1.0f / Zero_sqrt(t * t + 1.0f), s = c * t, tau = s / (c + 1.0f);
            change[i] -= move;
            change[j] += move;
            d[i] -= move;
            d[j] += move;
            off = 0.0f;
            for (int k = 0; k < i; k++)
                ROT(mat, k, i, k, j, s, tau);
            for (int k = i + 1; k < j; k++)
                ROT(mat, i, k, k, j, s, tau);
            for (int k = j + 1; k < 3; k++)
                ROT(mat, i, k, j, k, s, tau);
            for (int k = 0; k < 3; k++)
                ROT(eigen, k, i, k, j, s, tau);
        }
        for (int k = 0; k < 3; k++)
            d[k] = change[k] + before[k];
    }
    eigenvalues.Set(d[0], d[1], d[2], 1.0f);
    return GetIdentityMatrix();
}

ZeroMatrix YawMatrix(float yaw) {
    const float s = Zero_sin(yaw), c = Zero_cos(yaw);
    return ZeroMatrix(ZeroVector4(c, 0.0f, 0.0f - s, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f),
            ZeroVector4(s, 0.0f, c, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
}

ZeroMatrix PitchMatrix(float pitch) {
    const float s = Zero_sin(pitch), c = Zero_cos(pitch);
    return ZeroMatrix(ZeroVector4(c, s, 0.0f, 0.0f), ZeroVector4(0.0f - s, c, 0.0f, 0.0f),
            ZeroVector4(0.0f, 0.0f, 1.0f, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
}

ZeroMatrix RollMatrix(float roll) {
    const float s = Zero_sin(roll), c = Zero_cos(roll);
    return ZeroMatrix(ZeroVector4(1.0f, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, c, s, 0.0f), ZeroVector4(0.0f, -s, c, 0.0f),
            ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
}

ZeroMatrix PitchYawMatrix(float pitch, float yaw, const ZeroVector4 &pos) {
    ZeroMatrix m = PitchMatrix(pitch) * YawMatrix(yaw);
    m.posit___ = pos;
    return m;
}

ZeroMatrix PitchYawRollMatrix(float pitch, float yaw, float roll, const ZeroVector4 &pos) {
    ZeroMatrix m = PitchMatrix(pitch) * YawMatrix(yaw) * RollMatrix(roll);
    m.posit___ = pos;
    return m;
}

ZeroMatrix YawPitchRollMatrix(float Yaw, float Pitch, float Roll, const ZeroVector4 &pos) {
    const float cr = Zero_cos(Roll), sr = Zero_sin(Roll), cy = Zero_cos(Yaw), sy = Zero_sin(Yaw);
    const float cp = Zero_cos(Pitch), sp = Zero_sin(Pitch);
    return ZeroMatrix(ZeroVector4(cp * cy, sp * cy * cr + sy * sr, sp * cy * sr - sy * cr, 0.0f),
            ZeroVector4(-sp, cp * cr, cp * sr, 0.0f), ZeroVector4(cp * sy, sp * sy * cr - cy * sr, sp * sy * sr + cy * cr, 0.0f),
            pos);
}

const ZeroMatrix &GetIdentityMatrix() {
    return fsw::Once([]() -> auto & {
        static const ZeroMatrix identityMatrix(ZeroVector4(1.0f, 0.0f, 0.0f, 0.0f), ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f),
                ZeroVector4(0.0f, 0.0f, 1.0f, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
        return identityMatrix;
    });
}

const ZeroMatrix &GetNullMatrix() {
    return fsw::Once([]() -> auto & {
        static const ZeroMatrix zeroMatrix;
        return zeroMatrix;
    });
}

// A matrix without an inverse gives the identity
ZeroMatrix ZeroMatrix::GetInverse() const {
    const ZeroVector4 &f = front___, &u = up___, &r = right___, &p = posit___;
    // 2 x 2 determinants of the rows f, u and r, p
    const float s0 = f.x * u.y - f.y * u.x, s1 = f.x * u.z - f.z * u.x, s2 = f.x * u.w - f.w * u.x;
    const float s3 = f.y * u.z - f.z * u.y, s4 = f.y * u.w - f.w * u.y, s5 = f.z * u.w - f.w * u.z;
    const float c0 = r.x * p.y - r.y * p.x, c1 = r.x * p.z - r.z * p.x, c2 = r.x * p.w - r.w * p.x;
    const float c3 = r.y * p.z - r.z * p.y, c4 = r.y * p.w - r.w * p.y, c5 = r.z * p.w - r.w * p.z;
    const float det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (Zero_abs(det) < 1.1920929e-07f)
        return GetIdentityMatrix();
    const float d = 1.0f / det;
    return ZeroMatrix(ZeroVector4((u.y * c5 - u.z * c4 + u.w * c3) * d, (f.z * c4 - f.y * c5 - f.w * c3) * d,
                              (p.y * s5 - p.z * s4 + p.w * s3) * d, (r.z * s4 - r.y * s5 - r.w * s3) * d),
            ZeroVector4((u.z * c2 - u.x * c5 - u.w * c1) * d, (f.x * c5 - f.z * c2 + f.w * c1) * d,
                    (p.z * s2 - p.x * s5 - p.w * s1) * d, (r.x * s5 - r.z * s2 + r.w * s1) * d),
            ZeroVector4((u.x * c4 - u.y * c2 + u.w * c0) * d, (f.y * c2 - f.x * c4 - f.w * c0) * d,
                    (p.x * s4 - p.y * s2 + p.w * s0) * d, (r.y * s2 - r.x * s4 - r.w * s0) * d),
            ZeroVector4((u.y * c1 - u.x * c3 - u.z * c0) * d, (f.x * c3 - f.y * c1 + f.z * c0) * d,
                    (p.y * s1 - p.x * s3 - p.z * s0) * d, (r.x * s3 - r.y * s1 + r.z * s0) * d));
}

ZeroMatrix ZeroMatrix::GetTranspose() const {
    return ZeroMatrix(ZeroVector4(front___.x, up___.x, right___.x, 0.0f), ZeroVector4(front___.y, up___.y, right___.y, 0.0f),
            ZeroVector4(front___.z, up___.z, right___.z, 0.0f), ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f));
}

ZeroMatrix ZeroMatrix::GetFullTranspose() const {
    ZeroMatrix r;
    for (int i = 0; i < 16; i++)
        r.Element(i) = Element((i & 3) * 4 + (i >> 2));
    return r;
}

// Looks along front. An up along it is moved a little to have a right at all.
ZeroMatrix DirectionMatrix(const ZeroVector4 &front, const ZeroVector4 &up, const ZeroVector4 &pos) {
    const ZeroVector3 f = front * (1.0f / front.GetLength());
    ZeroVector3 r = front.Cross(up);
    if (r == ZeroVector3()) {
        ZeroVector3 other(up.x + 0.1f, up.y, up.z);
        r = front.Cross(other);
        if (r == ZeroVector3()) {
            other.y += 0.1f;
            r = front.Cross(other);
        }
    }
    r = r * (1.0f / r.GetLength());
    return ZeroMatrix(ZeroVector4(f, 0.0f), ZeroVector4(r.Cross(f), 0.0f), ZeroVector4(r, 0.0f), pos);
}

// Stands on up, faces front as far as that allows
ZeroMatrix NormalMatrix(const ZeroVector4 &front, const ZeroVector4 &up, const ZeroVector4 &pos) {
    const ZeroVector3 u = up * (1.0f / up.GetLength());
    ZeroVector3 r = front.Cross(up);
    r = r * (1.0f / r.GetLength());
    return ZeroMatrix(ZeroVector4(u.Cross(r), 1.0f), ZeroVector4(u, 1.0f), ZeroVector4(r, 1.0f), pos);
}

ZeroMatrix ZeroMatrix::Orthonormalize() {
    front___.Normalize();
    right___.Sub(front___.GetScale(right___.Dot(front___)));
    right___.Normalize();
    up___.Set(right___.Cross(front___), 0.0f);
    return *this;
}

ZeroVector3 ZeroMatrix::CalcYawPitchRollAngles() const {
    if (up___.x > 0.9999f)
        return ZeroVector3(Zero_atan2(-right___.y, -front___.y), -1.5707964f, 0.0f);
    if (up___.x < -0.9999f)
        return ZeroVector3(Zero_atan2(right___.y, front___.y), 1.5707964f, 0.0f);
    return ZeroVector3(Zero_atan2(right___.x, front___.x), Zero_asin(-up___.x), Zero_atan2(up___.z, up___.y));
}

}  // namespace fswth

#pragma once
// Matrix and vector types of the scene code. Zero and Bolt3d both use the row-vector convention (ZeroMatrix,
// MMI::MATRIX: a point is a row, p' = p * M, the translation is the fourth row), 4 x 4 floats.
#include <cmath>
#include <cstring>

namespace fsw::scene {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};
struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
};

inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator*(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Vec3 Normalize(const Vec3& a) {
    const float l = std::sqrt(Dot(a, a));
    return l != 0.0f ? a * (1.0f / l) : a;
}

struct Mat4 {
    float m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    static Mat4 FromFloats(const float* f) {
        Mat4 r;
        std::memcpy(r.m, f, sizeof r.m);
        return r;
    }
    Vec3 Row(int i) const { return {m[i][0], m[i][1], m[i][2]}; }
    Vec3 Translation() const { return Row(3); }
};

// a * b (row vectors: first a, then b): ZeroMatrix operator* / MatrixMultiply
inline Mat4 Mul(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    return r;
}

// p * M with w = 1
inline Vec3 TransformPoint(const Vec3& p, const Mat4& a) {
    return {p.x * a.m[0][0] + p.y * a.m[1][0] + p.z * a.m[2][0] + a.m[3][0],
            p.x * a.m[0][1] + p.y * a.m[1][1] + p.z * a.m[2][1] + a.m[3][1],
            p.x * a.m[0][2] + p.y * a.m[1][2] + p.z * a.m[2][2] + a.m[3][2]};
}
// v * M with w = 0
inline Vec3 TransformVector(const Vec3& v, const Mat4& a) {
    return {v.x * a.m[0][0] + v.y * a.m[1][0] + v.z * a.m[2][0], v.x * a.m[0][1] + v.y * a.m[1][1] + v.z * a.m[2][1],
            v.x * a.m[0][2] + v.y * a.m[1][2] + v.z * a.m[2][2]};
}

// General 4 x 4 inverse (the VU0 micro subroutine 0xe50 the original calls for it: cofactors / determinant).
// Returns false (and the identity) for a singular matrix.
bool Inverse(const Mat4& a, Mat4* out);

}  // namespace fsw::scene

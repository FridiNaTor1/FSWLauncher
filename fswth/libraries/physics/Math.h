#pragma once
// The physics library's types. The original links Havok 3.1; this folder is an own library behind the calls the game
// makes, under the names the game uses. Nothing of the original library is in it: the solver, the trees and the
// narrow phase are new. Everything is plain float code in a fixed order, so every platform gets the same results.
#include <cmath>
#include <utility>

#include "fswth/fwd.h"

namespace fswth {

class hkBool {
public:
    hkBool(bool b = false) : m_bool(b) {}
    operator bool() const { return m_bool != 0; }

    char m_bool;
};

// Operators act on x, y and z only
class hkVector4 {
public:
    constexpr hkVector4() : x(0), y(0), z(0), w(0) {}
    constexpr hkVector4(float fx, float fy, float fz, float fw = 0) : x(fx), y(fy), z(fz), w(fw) {}
    explicit hkVector4(const ZeroVector3 &v);
    float operator[](int i) const {
        const float *p = &x;  // (not (&x)[i]: see ZeroVector2)
        return p[i];
    }
    float &operator[](int i) {
        float *p = &x;
        return p[i];
    }
    hkVector4 operator+(const hkVector4 &b) const { return {x + b.x, y + b.y, z + b.z}; }
    hkVector4 operator-(const hkVector4 &b) const { return {x - b.x, y - b.y, z - b.z}; }
    hkVector4 operator-() const { return {-x, -y, -z}; }
    hkVector4 operator*(float f) const { return {x * f, y * f, z * f}; }
    hkVector4 &operator+=(const hkVector4 &b) { return *this = *this + b; }
    hkVector4 &operator-=(const hkVector4 &b) { return *this = *this - b; }
    hkVector4 &operator*=(float f) { return *this = *this * f; }
    float dot3(const hkVector4 &b) const { return x * b.x + y * b.y + z * b.z; }
    hkVector4 cross(const hkVector4 &b) const { return {y * b.z - z * b.y, z * b.x - x * b.z, x * b.y - y * b.x}; }
    float lengthSquared3() const { return dot3(*this); }
    float length3() const { return std::sqrt(dot3(*this)); }
    float normalize3();  // the old length; a zero vector stays
    // 1 / length, of the length's square above 0. The original refines the processor's guess of the reciprocal root once. Here the
    // guess is as good as a float gets (every processor has another one), and the same step after it.
    static float perLength(float square) {
        const float guess = 1.0f / std::sqrt(square);
        return guess * 0.5f * (3.0f - square * guess * guess);
    }
    ZeroVector3 zero3() const;

    float x, y, z, w;
};

// Columns
class hkMatrix3 {
public:
    hkVector4 operator*(const hkVector4 &v) const { return m_col0 * v.x + m_col1 * v.y + m_col2 * v.z; }
    hkVector4 transposed(const hkVector4 &v) const { return {m_col0.dot3(v), m_col1.dot3(v), m_col2.dot3(v)}; }
    hkMatrix3 operator*(const hkMatrix3 &b) const;
    hkMatrix3 transpose() const;
    hkMatrix3 inverse() const;  // zero when singular
    static hkMatrix3 diagonal(float x, float y, float z);
    const hkVector4 *columns() const { return &m_col0; }
    hkVector4 *columns() { return &m_col0; }

    hkVector4 m_col0, m_col1, m_col2;
};

class hkRotation : public hkMatrix3 {
public:
    hkRotation();  // identity
    explicit hkRotation(const hkMatrix3 &m) : hkMatrix3(m) {}
    explicit hkRotation(const hkQuaternion &q) { set(q); }
    void set(const hkQuaternion &q);
};

class hkQuaternion {
public:
    hkQuaternion() : m_vec(0, 0, 0, 1) {}
    hkQuaternion(float x, float y, float z, float w) : m_vec(x, y, z, w) {}
    explicit hkQuaternion(const hkMatrix3 &m) { set(m); }
    void set(const hkMatrix3 &m);
    void setAxisAngle(const hkVector4 &axis, float angle);
    void setMul(const hkQuaternion &a, const hkQuaternion &b);
    void normalize();
    hkQuaternion inverse() const { return {-m_vec.x, -m_vec.y, -m_vec.z, m_vec.w}; }
    float getAngle() const;  // 0 .. pi
    void getAxis(hkVector4 &axis) const;
    // The angle about the axis, and what is left of the rotation
    void decomposeRestAxis(const hkVector4 &axis, hkQuaternion &rest, float &angle) const;
    // By the rotation v over the time
    void addAngularVelocity(const hkVector4 &v, float dt);

    hkVector4 m_vec;
};

class hkTransform {
public:
    hkTransform() = default;  // identity
    hkTransform(const hkMatrix3 &r, const hkVector4 &t) : m_rotation(r), m_translation(t) {}
    explicit hkTransform(const ZeroMatrix &m) { set4x4ColumnMajor(&reinterpret_cast<const float &>(m)); }
    // The order of the sum is the original's: of two sides that are the same but for the last digit it decides
    hkVector4 transform(const hkVector4 &p) const {
        return m_rotation.m_col0 * p.x + m_rotation.m_col1 * p.y + (m_rotation.m_col2 * p.z + m_translation);
    }
    hkVector4 inverseTransform(const hkVector4 &p) const { return m_rotation.transposed(p - m_translation); }
    void setMul(const hkTransform &a, const hkTransform &b);
    void setMulInverseMul(const hkTransform &a, const hkTransform &b);  // inverse(a) * b
    void set4x4ColumnMajor(const float *p);
    void get4x4ColumnMajor(float *p) const;

    hkRotation m_rotation;
    hkVector4 m_translation;
};

class hkAabb {
public:
    hkAabb();  // empty
    hkAabb(const hkVector4 &mn, const hkVector4 &mx) : m_min(mn), m_max(mx) {}
    void include(const hkVector4 &p);
    void include(const hkAabb &b);
    void expandBy(float f);
    bool overlaps(const hkAabb &b) const {
        return m_min.x <= b.m_max.x && m_max.x >= b.m_min.x && m_min.y <= b.m_max.y && m_max.y >= b.m_min.y &&
               m_min.z <= b.m_max.z && m_max.z >= b.m_min.z;
    }
    bool contains(const hkAabb &b) const {
        return m_min.x <= b.m_min.x && m_max.x >= b.m_max.x && m_min.y <= b.m_min.y && m_max.y >= b.m_max.y &&
               m_min.z <= b.m_min.z && m_max.z >= b.m_max.z;
    }

    hkVector4 m_min, m_max;
};

// The segment from + t * dir and the boxes in its way. A tree asks for hundreds of them, so what hangs on the segment alone is
// worked out before: a division takes a small processor longer than all the rest of a box.
class hkBoxRay {
public:
    hkBoxRay(const hkVector4 &from, const hkVector4 &dir) {
        for (int i = 0; i < 3; i++) {
            m_from[i] = from[i];
            m_still[i] = dir[i] == 0;
            m_inverse[i] = m_still[i] ? 0 : 1.0f / dir[i];
            m_plain &= std::isfinite(from[i]) && (m_still[i] || (std::isfinite(m_inverse[i]) && m_inverse[i] != 0));
        }
    }
    // Then a box around another one is entered no later than that one: each bound of t goes only outwards with the box's side, also
    // after rounding. What a tree finds doesn't hang on how it is built, as long as all that may hide something is such a box.
    // Otherwise 0 times infinity can come up: a way so small that its inverse is infinite, from a point on a side of the box.
    bool plain() const { return m_plain; }
    // Where it enters the box, for t in 0 .. fMax
    bool enters(const float *low, const float *high, float fMax, float &tEnter) const {
        float t0 = 0, t1 = fMax;
        for (int i = 0; i < 3; i++) {
            if (m_still[i]) {
                if (m_from[i] < low[i] || m_from[i] > high[i])
                    return false;
                continue;
            }
            float a = (low[i] - m_from[i]) * m_inverse[i], b = (high[i] - m_from[i]) * m_inverse[i];
            if (a > b)
                std::swap(a, b);
            if (a > t0)
                t0 = a;
            if (b < t1)
                t1 = b;
            if (t0 > t1)
                return false;
        }
        tEnter = t0;
        return true;
    }
    bool enters(const hkAabb &box, float fMax, float &tEnter) const { return enters(&box.m_min.x, &box.m_max.x, fMax, tEnter); }
    const float *from() const { return m_from; }
    const float *inverse() const { return m_inverse; }  // 0: no way along this axis

private:
    float m_from[3], m_inverse[3];
    bool m_still[3];  // no way along this axis
    bool m_plain = true;
};

}  // namespace fswth

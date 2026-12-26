#include "fswth/libraries/physics/Math.h"

#include <cfloat>

#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

hkVector4::hkVector4(const ZeroVector3 &v) : x(v.x), y(v.y), z(v.z), w(0) {}

ZeroVector3 hkVector4::zero3() const {
    return ZeroVector3(x, y, z);
}

float hkVector4::normalize3() {
    const float square = lengthSquared3();
    if (!(square > 0))
        return 0;
    *this = *this * perLength(square);
    return std::sqrt(square);
}

hkMatrix3 hkMatrix3::operator*(const hkMatrix3 &b) const {
    hkMatrix3 r;
    r.m_col0 = *this * b.m_col0;
    r.m_col1 = *this * b.m_col1;
    r.m_col2 = *this * b.m_col2;
    return r;
}

hkMatrix3 hkMatrix3::transpose() const {
    hkMatrix3 r;
    r.m_col0 = {m_col0.x, m_col1.x, m_col2.x};
    r.m_col1 = {m_col0.y, m_col1.y, m_col2.y};
    r.m_col2 = {m_col0.z, m_col1.z, m_col2.z};
    return r;
}

hkMatrix3 hkMatrix3::inverse() const {
    const hkVector4 r0 = m_col1.cross(m_col2), r1 = m_col2.cross(m_col0), r2 = m_col0.cross(m_col1);
    const float det = m_col0.dot3(r0);
    hkMatrix3 r;
    if (det == 0)
        return r;
    const float inv = 1.0f / det;
    r.m_col0 = r0 * inv;
    r.m_col1 = r1 * inv;
    r.m_col2 = r2 * inv;
    return r.transpose();
}

hkMatrix3 hkMatrix3::diagonal(float x, float y, float z) {
    hkMatrix3 r;
    r.m_col0.x = x;
    r.m_col1.y = y;
    r.m_col2.z = z;
    return r;
}

hkRotation::hkRotation() : hkMatrix3(diagonal(1, 1, 1)) {}

void hkRotation::set(const hkQuaternion &q) {
    const hkVector4 &v = q.m_vec;
    m_col0 = {1 - 2 * (v.y * v.y + v.z * v.z), 2 * (v.x * v.y + v.w * v.z), 2 * (v.x * v.z - v.w * v.y)};
    m_col1 = {2 * (v.x * v.y - v.w * v.z), 1 - 2 * (v.x * v.x + v.z * v.z), 2 * (v.y * v.z + v.w * v.x)};
    m_col2 = {2 * (v.x * v.z + v.w * v.y), 2 * (v.y * v.z - v.w * v.x), 1 - 2 * (v.x * v.x + v.y * v.y)};
}

void hkQuaternion::set(const hkMatrix3 &m) {
    const float xx = m.m_col0.x, yy = m.m_col1.y, zz = m.m_col2.z, trace = xx + yy + zz;
    if (trace > 0) {
        float s = std::sqrt(trace + 1.0f);
        m_vec.w = 0.5f * s;
        s = 0.5f / s;
        m_vec.x = (m.m_col1.z - m.m_col2.y) * s;
        m_vec.y = (m.m_col2.x - m.m_col0.z) * s;
        m_vec.z = (m.m_col0.y - m.m_col1.x) * s;
        return;
    }
    const hkVector4 *c = m.columns();
    int i = yy > xx ? 1 : 0;
    if (zz > c[i][i])
        i = 2;
    const int j = (i + 1) % 3, k = (j + 1) % 3;
    float s = std::sqrt(std::fmax(0.0f, c[i][i] - c[j][j] - c[k][k] + 1.0f));
    m_vec[i] = 0.5f * s;
    s = s > 0 ? 0.5f / s : 0;
    m_vec.w = (c[j][k] - c[k][j]) * s;
    m_vec[j] = (c[i][j] + c[j][i]) * s;
    m_vec[k] = (c[i][k] + c[k][i]) * s;
}

void hkQuaternion::setAxisAngle(const hkVector4 &axis, float angle) {
    const float s = Zero_sin(angle * 0.5f);
    m_vec = {axis.x * s, axis.y * s, axis.z * s, Zero_cos(angle * 0.5f)};
}

void hkQuaternion::setMul(const hkQuaternion &qa, const hkQuaternion &qb) {
    const hkVector4 a = qa.m_vec, b = qb.m_vec;
    const hkVector4 v = b * a.w + a * b.w + a.cross(b);
    m_vec = {v.x, v.y, v.z, a.w * b.w - a.dot3(b)};
}

void hkQuaternion::normalize() {
    const float l = std::sqrt(m_vec.dot3(m_vec) + m_vec.w * m_vec.w);
    if (!(l > 0)) {
        m_vec = {0, 0, 0, 1};
        return;
    }
    const float s = 1.0f / l;
    m_vec = {m_vec.x * s, m_vec.y * s, m_vec.z * s, m_vec.w * s};
}

float hkQuaternion::getAngle() const {
    const float w = std::fabs(m_vec.w);
    return w < 1.0f ? 2.0f * Zero_acos(w) : 0.0f;
}

void hkQuaternion::getAxis(hkVector4 &axis) const {
    axis = m_vec.w < 0 ? -m_vec : m_vec;
    axis.w = 0;
    axis.normalize3();
}

void hkQuaternion::decomposeRestAxis(const hkVector4 &axis, hkQuaternion &rest, float &angle) const {
    angle = 2.0f * Zero_atan2(m_vec.dot3(axis), m_vec.w);
    hkQuaternion turn;
    turn.setAxisAngle(axis, -angle);
    rest.setMul(*this, turn);
}

void hkQuaternion::addAngularVelocity(const hkVector4 &v, float dt) {
    // Half the turn as the vector, and its length times its cotangent: a turn of the right size once normalized
    const float half = dt * 0.5f;
    const hkVector4 h = v * half;
    const float x = h.lengthSquared3() * 0.4052847f;  // 1 at half a turn
    hkQuaternion d(h.x, h.y, h.z, 1.0f - x * 0.822948f - x * x * 0.130529f - x * x * x * 0.044408f), q = *this;
    setMul(d, q);
    normalize();
}

void hkTransform::setMul(const hkTransform &a, const hkTransform &b) {
    const hkVector4 t = a.transform(b.m_translation);
    static_cast<hkMatrix3 &>(m_rotation) = a.m_rotation * b.m_rotation;
    m_translation = t;
}

void hkTransform::setMulInverseMul(const hkTransform &a, const hkTransform &b) {
    const hkVector4 t = a.inverseTransform(b.m_translation);
    static_cast<hkMatrix3 &>(m_rotation) = a.m_rotation.transpose() * b.m_rotation;
    m_translation = t;
}

void hkTransform::set4x4ColumnMajor(const float *p) {
    m_rotation.m_col0 = {p[0], p[1], p[2]};
    m_rotation.m_col1 = {p[4], p[5], p[6]};
    m_rotation.m_col2 = {p[8], p[9], p[10]};
    m_translation = {p[12], p[13], p[14]};
}

void hkTransform::get4x4ColumnMajor(float *p) const {
    const hkVector4 *c[4] = {&m_rotation.m_col0, &m_rotation.m_col1, &m_rotation.m_col2, &m_translation};
    for (int i = 0; i < 4; i++) {
        p[4 * i] = c[i]->x;
        p[4 * i + 1] = c[i]->y;
        p[4 * i + 2] = c[i]->z;
        p[4 * i + 3] = i == 3 ? 1.0f : 0.0f;
    }
}

hkAabb::hkAabb() : m_min(FLT_MAX, FLT_MAX, FLT_MAX), m_max(-FLT_MAX, -FLT_MAX, -FLT_MAX) {}

void hkAabb::include(const hkVector4 &p) {
    for (int i = 0; i < 3; i++) {
        if (p[i] < m_min[i])
            m_min[i] = p[i];
        if (p[i] > m_max[i])
            m_max[i] = p[i];
    }
}

void hkAabb::include(const hkAabb &b) {
    include(b.m_min);
    include(b.m_max);
}

void hkAabb::expandBy(float f) {
    m_min -= {f, f, f};
    m_max += {f, f, f};
}

}  // namespace fswth

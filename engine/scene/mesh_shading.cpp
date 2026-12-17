#include "scene/mesh_shading.h"

#include <cfloat>
#include <cmath>
#include <cstring>
#include <limits>

namespace fsw::scene {

using render::MeshUniforms;
using render::MeshVertex;

namespace {

struct V4 {
    float x = 0, y = 0, z = 0, w = 0;
};
V4 Row(const float* r) { return {r[0], r[1], r[2], r[3]}; }
float Lane(const float* r, int i) { return r[i]; }
float Min1(float v) { return v < 1.0f ? v : 1.0f; }
float Max0(float v) { return v > 0.0f ? v : 0.0f; }
float Max1(float v) { return v > 1.0f ? v : 1.0f; }
float Min255(float v) { return v < 255.0f ? v : 255.0f; }

// truncation toward zero, saturating (the programs' FTOI0)
int32_t Trunc(float v) {
    if (!(v == v)) return 0;
    if (v >= 2147483520.0f) return std::numeric_limits<int32_t>::max();
    if (v <= -2147483648.0f) return std::numeric_limits<int32_t>::min();
    return int32_t(v);
}
uint8_t Byte(float v) { return uint8_t(Trunc(v)); }

// the multi point-light inverse square root: the float's bits as a number, 0x5f3759df - bits / 2 truncated back to
// bits, one Newton step
float FastRsqrt(float x) {
    int32_t bits;
    std::memcpy(&bits, &x, 4);
    const float guess = 1597463007.0f + float(bits) * -0.5f;
    const int32_t ybits = Trunc(guess);
    float y;
    std::memcpy(&y, &ybits, 4);
    const float xyyy = (y * y) * (y * x);
    return y * 1.5f - xyyy * 0.5f;
}

V4 Directional4(const MeshUniforms& u, const float n[3], bool clampSum, V4 start) {
    V4 s = start;
    for (int i = 0; i < 4; ++i) {
        const float d = Max0(Lane(u.dirAxis[0], i) * n[0] + Lane(u.dirAxis[1], i) * n[1] + Lane(u.dirAxis[2], i) * n[2]);
        s.x += u.dirColour[i][0] * d, s.y += u.dirColour[i][1] * d, s.z += u.dirColour[i][2] * d;
    }
    if (clampSum) s = {Min1(s.x), Min1(s.y), Min1(s.z), 0};
    return s;
}

// kMeshLit lighting (vu1u 0x1918): the light before the colour combine
V4 LightLit(const MeshUniforms& u, const float p[3], const float n[3]) {
    const int points = u.lights[1];
    V4 lit;
    if (points > 0) {
        lit = Directional4(u, n, false, V4{});
        const int lanes = points == 1 ? 1 : 4;
        for (int j = 0; j < lanes; ++j) {
            const float dx = Lane(u.pointAxis[0], j) - p[0], dy = Lane(u.pointAxis[1], j) - p[1], dz = Lane(u.pointAxis[2], j) - p[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            const float rs = points == 1 ? 1.0f / std::sqrt(d2) : FastRsqrt(d2);
            const float dist = d2 * rs;
            const float ndl = Max0((dx * n[0] + dy * n[1] + dz * n[2]) * rs);
            float att = Lane(u.atten[0], j) + Lane(u.atten[2], j) * d2 + Lane(u.atten[1], j) * dist;
            if (att < 1.0f) att = 1.0f;
            const float in = ndl / att;
            lit.x += u.pointColour[j][0] * in, lit.y += u.pointColour[j][1] * in, lit.z += u.pointColour[j][2] * in;
        }
    } else if (u.lights[0] != 0) {
        lit = Directional4(u, n, false, V4{});
    }
    return {Min1(lit.x + u.ambient[0]), Min1(lit.y + u.ambient[1]), Min1(lit.z + u.ambient[2]), 0};
}

float PointTerm(const MeshUniforms& u, int j, const float p[3], const float n[3]) {
    const float lx = Lane(u.pointAxis[0], j) - p[0], ly = Lane(u.pointAxis[1], j) - p[1], lz = Lane(u.pointAxis[2], j) - p[2];
    const float d2 = lx * lx + ly * ly + lz * lz;
    return Max0(lx * n[0] + ly * n[1] + lz * n[2]) / Max1(Lane(u.atten[1], j) * d2);
}

// kMeshDual lighting (vu1dualfsw 0x13f8)
V4 LightDual(const MeshUniforms& u, const float p[3], const float n[3]) {
    const int points = u.lights[1];
    const V4 a = Row(u.ambient);
    if (points == 1) {
        const float lx = u.pointAxis[0][0] - p[0], ly = u.pointAxis[1][0] - p[1], lz = u.pointAxis[2][0] - p[2];
        const float d2 = lx * lx + ly * ly + lz * lz;
        const float q = Max0(lx * n[0] + ly * n[1] + lz * n[2]) / Max1(d2 * u.atten[1][0]);
        const float dl = Max0(u.dirAxis[0][0] * n[0] + u.dirAxis[1][0] * n[1] + u.dirAxis[2][0] * n[2]);
        const float* c20 = u.pointColour[0];
        const float* c16 = u.dirColour[0];
        return {Min1(a.x + c20[0] * q + c16[0] * dl), Min1(a.y + c20[1] * q + c16[1] * dl), Min1(a.z + c20[2] * q + c16[2] * dl), 0};
    }
    if (points > 1) {
        V4 sum = a;
        for (int j = 0; j < 4; ++j) {
            const float q = PointTerm(u, j, p, n);
            sum.x += u.pointColour[j][0] * q, sum.y += u.pointColour[j][1] * q, sum.z += u.pointColour[j][2] * q;
        }
        const float dl = Max0(u.dirAxis[0][0] * n[0] + u.dirAxis[1][0] * n[1] + u.dirAxis[2][0] * n[2]);
        const float* c16 = u.dirColour[0];
        return {Min1(sum.x + c16[0] * dl), Min1(sum.y + c16[1] * dl), Min1(sum.z + c16[2] * dl), 0};
    }
    if (u.lights[0] != 0) return Directional4(u, n, true, a);
    return {a.x, a.y, a.z, 0};
}

// kMeshLightmap lighting (vu1lightmapfsw 0x1408)
V4 LightLightmap(const MeshUniforms& u, const float p[3], const float n[3]) {
    const int points = u.lights[1];
    const V4 a = Row(u.ambient);
    if (points == 1) {
        const float q = PointTerm(u, 0, p, n);
        const float* c = u.pointColour[0];
        return {Min1(a.x + c[0] * q), Min1(a.y + c[1] * q), Min1(a.z + c[2] * q), 0};
    }
    if (points > 1) {
        V4 sum;
        for (int j = 0; j < 4; ++j) {
            const float q = PointTerm(u, j, p, n);
            sum.x += u.pointColour[j][0] * q, sum.y += u.pointColour[j][1] * q, sum.z += u.pointColour[j][2] * q;
        }
        return {Min1(sum.x + a.x), Min1(sum.y + a.y), Min1(sum.z + a.z), 0};
    }
    return a;
}

void Point(const float* m, const float p[3], float r[3]) {
    r[0] = m[12] + m[0] * p[0] + m[4] * p[1] + m[8] * p[2];
    r[1] = m[13] + m[1] * p[0] + m[5] * p[1] + m[9] * p[2];
    r[2] = m[14] + m[2] * p[0] + m[6] * p[1] + m[10] * p[2];
}
void Vector(const float* m, const float n[3], float r[3]) {
    r[0] = m[0] * n[0] + m[4] * n[1] + m[8] * n[2];
    r[1] = m[1] * n[0] + m[5] * n[1] + m[9] * n[2];
    r[2] = m[2] * n[0] + m[6] * n[1] + m[10] * n[2];
}

}  // namespace

void SkinVertex(const MeshVertex& v, const float (*bones)[16], float pos[3], float normal[3]) {
    const int count = int(v.flags >> 8 & 3);
    // The first influence goes straight to the output. Most vertices
    // need only that matrix, with no weight interpolation.
    Point(bones[v.bones[0]], v.pos, pos);
    Vector(bones[v.bones[0]], v.normal, normal);
    if (count <= 1) return;
    float p[3], n[3];
    Point(bones[v.bones[1]], v.pos, p);
    Vector(bones[v.bones[1]], v.normal, n);
    const float w0 = v.weights[0];
    if (count == 2) {
        for (int k = 0; k < 3; ++k) {
            pos[k] = p[k] + (pos[k] - p[k]) * w0;
            normal[k] = n[k] + (normal[k] - n[k]) * w0;
        }
        return;
    }
    float q[3], m[3];
    Point(bones[v.bones[2]], v.pos, q);
    Vector(bones[v.bones[2]], v.normal, m);
    const float w1 = v.weights[1], w2 = 1.0f - w0 - w1;
    for (int k = 0; k < 3; ++k) {
        pos[k] = (pos[k] * w0 + p[k] * w1) + q[k] * w2;
        normal[k] = (normal[k] * w0 + n[k] * w1) + m[k] * w2;
    }
}

void QuantiseSkinnedNormal(const float in[3], float out[3]) {
    float len2 = in[0] * in[0];
    len2 = len2 + in[1] * in[1];
    len2 = len2 + in[2] * in[2];
    const float q = len2 > 0.0f ? 120.0f / std::sqrt(len2) : FLT_MAX;
    for (int k = 0; k < 3; ++k) {
        const uint32_t c = uint32_t(Trunc(in[k] * q + 120.0f)) >> 3 & 31;
        out[k] = float(int32_t(c << 3)) * 0.00806452f - 1.0f;
    }
}

ShadedVertex ShadeVertex(const MeshUniforms& u, const MeshVertex& v, uint32_t colour, const float (*bones)[16]) {
    ShadedVertex o;
    const int program = u.mode[0], pass = u.mode[1], fl = u.mode[2];
    const bool unlit = (fl & render::kMeshUnlit) != 0, lightOnly = (fl & render::kMeshLightOnly) != 0;
    const bool additive = (fl & render::kMeshAdditive) != 0;
    float p[3] = {v.pos[0], v.pos[1], v.pos[2]}, n[3] = {v.normal[0], v.normal[1], v.normal[2]};
    if ((fl & render::kMeshSkinned) && bones) {
        float sn[3];
        SkinVertex(v, bones + u.mode[3], p, sn);
        QuantiseSkinnedNormal(sn, n);
    }
    const V4 vc{float(colour & 0xff), float(colour >> 8 & 0xff), float(colour >> 16 & 0xff), float(colour >> 24)};
    const V4 mat = Row(u.material);
    V4 c;  // the colour before the bytes
    if (program == render::kMeshLit) {
        V4 l = unlit ? V4{1, 1, 1, 0} : LightLit(u, p, n);
        if (unlit) {
            c = lightOnly ? V4{255.0f, 255.0f, 255.0f, 128.0f} : vc;
        } else if (lightOnly) {
            c = {255.0f * l.x, 255.0f * l.y, 255.0f * l.z, 128.0f};
        } else if (additive) {
            if (v.flags & render::kVertexUniformColour)
                c = {std::fmin(vc.x + l.x * 128.0f, 128.0f), std::fmin(vc.y + l.y * 128.0f, 128.0f),
                     std::fmin(vc.z + l.z * 128.0f, 128.0f), std::fmin(vc.w, 128.0f)};
            else
                c = {std::fmin(vc.x + l.x * 255.0f, 128.0f), std::fmin(vc.y + l.y * 255.0f, 128.0f),
                     std::fmin(vc.z + l.z * 255.0f, 128.0f), std::fmin(vc.w + 128.0f, 128.0f)};
        } else {
            c = {vc.x * l.x, vc.y * l.y, vc.z * l.z, vc.w};
        }
        o.rgba[0] = Byte(c.x * mat.x), o.rgba[1] = Byte(c.y * mat.y), o.rgba[2] = Byte(c.z * mat.z), o.rgba[3] = Byte(c.w * mat.w);
    } else if (program == render::kMeshDual) {
        bool clampIt = true;
        if (unlit) {
            c = lightOnly ? V4{128, 128, 128, 128} : vc;
            clampIt = false;
        } else {
            const V4 l = LightDual(u, p, n);
            if (lightOnly) {
                c = {128.0f * l.x, 128.0f * l.y, 128.0f * l.z, 128.0f};
                clampIt = false;
            } else if (additive) {
                c = {vc.x + l.x * 128.0f, vc.y + l.y * 128.0f, vc.z + l.z * 128.0f, vc.w};
            } else {
                c = {vc.x * l.x, vc.y * l.y, vc.z * l.z, vc.w};
            }
        }
        const V4 cm{c.x * mat.x, c.y * mat.y, c.z * mat.z, c.w * mat.w};
        if (clampIt && pass == 0) {
            o.rgba[0] = Byte(Min255(cm.x)), o.rgba[1] = Byte(Min255(cm.y));
            o.rgba[2] = Byte(Min255(cm.z)), o.rgba[3] = Byte(Min255(cm.w));
        } else {
            o.rgba[0] = Byte(cm.x), o.rgba[1] = Byte(cm.y), o.rgba[2] = Byte(cm.z), o.rgba[3] = Byte(cm.w);
        }
    } else {  // kMeshLightmap
        if (pass == 2) {
            const V4 l = LightLightmap(u, p, n);
            o.rgba[0] = Byte(Min255(vc.x * l.x)), o.rgba[1] = Byte(Min255(vc.y * l.y));
            o.rgba[2] = Byte(Min255(vc.z * l.z)), o.rgba[3] = Byte(Min255(vc.w));
        } else {
            o.rgba[0] = Byte(vc.x * mat.x), o.rgba[1] = Byte(vc.y * mat.y);
            o.rgba[2] = Byte(vc.z * mat.z), o.rgba[3] = Byte(vc.w * mat.w);
        }
    }

    // view and projection
    const float(*mv)[4] = u.modelView;
    const float vp[3] = {mv[3][0] + mv[0][0] * p[0] + mv[1][0] * p[1] + mv[2][0] * p[2],
                         mv[3][1] + mv[0][1] * p[0] + mv[1][1] * p[1] + mv[2][1] * p[2],
                         mv[3][2] + mv[0][2] * p[0] + mv[1][2] * p[1] + mv[2][2] * p[2]};
    for (int k = 0; k < 4; ++k)
        o.clip[k] = u.proj[3][k] + u.proj[0][k] * vp[0] + u.proj[1][k] * vp[1] + u.proj[2][k] * vp[2];

    // texture coordinates
    const float(*tm)[4] = u.texMatrix;
    if (program == render::kMeshLit) {
        o.u = v.uv[0], o.v = v.uv[1];
    } else if (program == render::kMeshDual && pass == 1) {
        const float(*t2)[4] = u.texMatrix2;
        o.u = t2[2][0] + t2[0][0] * v.uv[2] + t2[1][0] * v.uv[3];
        o.v = t2[2][1] + t2[0][1] * v.uv[2] + t2[1][1] * v.uv[3];
    } else if (program == render::kMeshLightmap && pass == 1) {
        o.u = v.uvLightmap[0], o.v = v.uvLightmap[1];
    } else {
        o.u = tm[2][0] + tm[0][0] * v.uv[0] + tm[1][0] * v.uv[1];
        o.v = tm[2][1] + tm[0][1] * v.uv[0] + tm[1][1] * v.uv[1];
    }

    if (fl & render::kMeshFog) {
        float f = vp[2] * u.frame[2] + u.frame[3];
        f = f < 0.0f ? 0.0f : (f > 255.0f ? 255.0f : f);
        o.fog = uint8_t(Trunc(f * 16.0f) >> 4);
    }
    return o;
}

}  // namespace fsw::scene

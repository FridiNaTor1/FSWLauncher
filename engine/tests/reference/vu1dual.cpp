#include "reference/vu1dual.h"

#include <cmath>
#include <cstring>

namespace MMI {

namespace {
struct V4 {
    float x = 0, y = 0, z = 0, w = 0;
};
V4 F(const VuQword& q) { return {q.f(0), q.f(1), q.f(2), q.f(3)}; }
V4 Itof0(const VuQword& q) {
    return {float(int32_t(q.w[0])), float(int32_t(q.w[1])), float(int32_t(q.w[2])), float(int32_t(q.w[3]))};
}
V4 Itof12(const VuQword& q) {
    return {VuItof(int32_t(q.w[0]), 12), VuItof(int32_t(q.w[1]), 12), VuItof(int32_t(q.w[2]), 12),
            VuItof(int32_t(q.w[3]), 12)};
}
// vu1lightmapfsw's decode (0x0a08): ITOF12 for the base UV (x y), ITOF15 for the lightmap UV (z w)
V4 Itof12x15(const VuQword& q) {
    return {VuItof(int32_t(q.w[0]), 12), VuItof(int32_t(q.w[1]), 12), VuItof(int32_t(q.w[2]), 15),
            VuItof(int32_t(q.w[3]), 15)};
}
// The backface test's z = (p1 - p2) x (p0 - p1) of the screen positions (the project part, 0x0ca8: the new edge
// crossed with the previous one), from the homogeneous clip coordinates: -det(x y w) / (w0 w1 w2) has the same sign
// as the screen cross product when every w is positive, and for a triangle reaching behind the eye it is the facing
// of the visible part, which the VU1 clipping routines (0x1090 / 0x2398) test on the clipped polygon.
float FacingZ(const float* c0, const float* c1, const float* c2) {
    const float det = c0[0] * (c1[1] * c2[3] - c1[3] * c2[1]) - c0[1] * (c1[0] * c2[3] - c1[3] * c2[0]) +
                      c0[3] * (c1[0] * c2[1] - c1[1] * c2[0]);
    return -det;
}
float Max0(float v) { return v > 0.0f ? v : 0.0f; }
float Min1(float v) { return v < 1.0f ? v : 1.0f; }
float Min255(float v) { return v < 255.0f ? v : 255.0f; }
float Max1(float v) { return v > 1.0f ? v : 1.0f; }
uint8_t Byte(float v) { return uint8_t(VuFtoi(v, 0)); }
float Lane(const V4& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : i == 2 ? v.z : v.w; }
}  // namespace

bool Vu1Dual::Run(const Vif1& vif, int program, int layers, Vu1Kick* first, Vu1Kick* second) {
    const VuQword* m = vif.mem;
    const uint32_t top = vif.top;
    const VuQword& hdr = m[top & 1023];
    const uint32_t flags = hdr.w[0];
    const int count = int(hdr.w[1] & 0xffff);
    const bool single = (hdr.w[2] & 0xffff) != 0;
    if (top + 3 + uint32_t(count) * 4 > uint32_t(Vif1::kMemQwords)) {
        m_error = "batch past the end of VU memory";
        return false;
    }
    const bool clipProgram = (program & 1) != 0, fogProgram = (program & 2) != 0;
    ++counters.batches;
    counters.vertices += count;

    // 0x0700: model -> view
    V4 vrow[4], wrow[4];
    for (int i = 0; i < 4; ++i) vrow[i] = F(m[10 + i]), wrow[i] = F(m[32 + i]);
    auto rot = [&](const V4& a) {
        return V4{a.x * vrow[0].x + a.y * vrow[1].x + a.z * vrow[2].x, a.x * vrow[0].y + a.y * vrow[1].y + a.z * vrow[2].y,
                  a.x * vrow[0].z + a.y * vrow[1].z + a.z * vrow[2].z, 0};
    };
    const V4 m0 = rot(wrow[0]), m1 = rot(wrow[1]), m2 = rot(wrow[2]);
    V4 mt = rot(wrow[3]);
    mt.x += vrow[3].x, mt.y += vrow[3].y, mt.z += vrow[3].z;

    // 0x0790: tag, sign, cull
    Vu1Kick kick;
    kick.homogeneous = clipProgram;
    kick.tag[0] = uint32_t(count) | 0x8000u;
    kick.tag[1] = m[30].w[1];
    kick.tag[2] = m[30].w[2];
    kick.tag[3] = m[30].w[3];
    float sign = float(int32_t(hdr.w[3]));
    if ((m[31].w[3] & 2) != 0) sign = -sign;
    const bool cull = (m[31].w[3] & 1) == 0;
    const V4 scale = F(m[(top + 1) & 1023]), offset = F(m[(top + 2) & 1023]);
    const bool floatPositions = (flags & 2) != 0, fixedUv = (flags & 4) != 0;

    const bool unlit = (m[15].w[3] & 0xffff) != 0;
    const int pointCount = int(m[21].w[3] & 0xffff);
    const bool directional = (m[20].w[3] & 0xffff) != 0;
    const bool lightOnly = (m[1].w[1] & 0xffff) != 0, additive = (m[1].w[2] & 0xffff) != 0;
    const V4 ambient = F(m[15]), material = F(m[36]), fogParams = F(m[14]);
    const V4 dX = F(m[41]), dY = F(m[42]), dZ = F(m[43]);
    const V4 pX = F(m[44]), pY = F(m[45]), pZ = F(m[46]), att = F(m[25]);
    const V4 tm0 = F(m[38]), tm1 = F(m[39]), tm2 = F(m[40]);
    if (unlit) ++counters.unlit;
    else if (pointCount) ++counters.pointLights;
    else if (directional) ++counters.directional;
    else ++counters.ambientOnly;

    const V4 rows[4] = {F(m[2]), F(m[3]), F(m[4]), F(m[5])};
    const V4 vc0 = Itof0(m[(top + 5) & 1023]);
    kick.v.resize(size_t(count));
    std::vector<V4> stored(static_cast<size_t>(count)), uv2(static_cast<size_t>(count));
    float prevClip[2][4] = {};
    for (int k = 0; k < count; ++k) {
        const uint32_t b = top + 3 + uint32_t(k) * 4;
        // decode
        V4 p;
        if (floatPositions) p = F(m[b]);
        else {
            const V4 i = Itof0(m[b]);
            p = {i.x * scale.x + offset.x, i.y * scale.y + offset.y, i.z * scale.z + offset.z, 0};
        }
        const V4 ni = Itof0(m[b + 1]);
        const float n124 = 0.00806452f;  // LOI 0.00806452
        const V4 n{ni.x * n124 - 1.0f, ni.y * n124 - 1.0f, ni.z * n124 - 1.0f, 0};
        const V4 uv = fixedUv ? Itof12(m[b + 3]) : F(m[b + 3]);
        uv2[size_t(k)] = {uv.z, uv.w, 0, 0};

        // lighting (0x13f8)
        V4 light;
        if (unlit) {
        } else if (pointCount == 1) {
            const float lx = pX.x - p.x, ly = pY.x - p.y, lz = pZ.x - p.z;
            const float d2 = lx * lx + ly * ly + lz * lz;
            const float q = Max0(lx * n.x + ly * n.y + lz * n.z) / Max1(d2 * att.x);
            const float dl = Max0(dX.x * n.x + dY.x * n.y + dZ.x * n.z);
            const V4 c20 = F(m[20]), c16 = F(m[16]);
            light = {Min1(ambient.x + c20.x * q + c16.x * dl), Min1(ambient.y + c20.y * q + c16.y * dl),
                     Min1(ambient.z + c20.z * q + c16.z * dl), 0};
        } else if (pointCount > 1) {
            V4 sum = ambient;
            for (int j = 0; j < 4; ++j) {
                const float lx = Lane(pX, j) - p.x, ly = Lane(pY, j) - p.y, lz = Lane(pZ, j) - p.z;
                const float d2 = lx * lx + ly * ly + lz * lz;
                const float q = Max0(lx * n.x + ly * n.y + lz * n.z) / Max1(Lane(att, j) * d2);
                const V4 c = F(m[20 + j]);
                sum.x += c.x * q, sum.y += c.y * q, sum.z += c.z * q;
            }
            const float dl = Max0(dX.x * n.x + dY.x * n.y + dZ.x * n.z);
            const V4 c16 = F(m[16]);
            light = {Min1(sum.x + c16.x * dl), Min1(sum.y + c16.y * dl), Min1(sum.z + c16.z * dl), 0};
        } else if (directional) {
            V4 sum = ambient;
            for (int j = 0; j < 4; ++j) {
                const float dl = Max0(Lane(dX, j) * n.x + Lane(dY, j) * n.y + Lane(dZ, j) * n.z);
                const V4 c = F(m[16 + j]);
                sum.x += c.x * dl, sum.y += c.y * dl, sum.z += c.z * dl;
            }
            light = {Min1(sum.x), Min1(sum.y), Min1(sum.z), 0};
        } else {
            light = {ambient.x, ambient.y, ambient.z, 0};
        }

        // combine (0x1ba0 lit, 0x21a8 unlit)
        const V4 vc = single ? vc0 : Itof0(m[b + 2]);
        V4 c;
        bool clamp = true;
        if (unlit) {
            c = lightOnly ? V4{128, 128, 128, 128} : vc;
            clamp = false;
        } else if (lightOnly) {
            c = {128.0f * light.x, 128.0f * light.y, 128.0f * light.z, 128.0f};
            clamp = false;
        } else if (additive) {
            c = {vc.x + light.x * 128.0f, vc.y + light.y * 128.0f, vc.z + light.z * 128.0f, vc.w};
        } else {
            c = {vc.x * light.x, vc.y * light.y, vc.z * light.z, vc.w};
        }
        stored[size_t(k)] = c;
        Vu1Vertex& o = kick.v[size_t(k)];
        const V4 cm{c.x * material.x, c.y * material.y, c.z * material.z, c.w * material.w};
        if (clamp) {
            o.rgba[0] = Byte(Min255(cm.x)), o.rgba[1] = Byte(Min255(cm.y));
            o.rgba[2] = Byte(Min255(cm.z)), o.rgba[3] = Byte(Min255(cm.w));
        } else {
            o.rgba[0] = Byte(cm.x), o.rgba[1] = Byte(cm.y), o.rgba[2] = Byte(cm.z), o.rgba[3] = Byte(cm.w);
        }

        // view (0x0b40) and project (0x0ca8)
        const V4 vp{mt.x + m0.x * p.x + m1.x * p.y + m2.x * p.z, mt.y + m0.y * p.x + m1.y * p.y + m2.y * p.z,
                    mt.z + m0.z * p.x + m1.z * p.y + m2.z * p.z, 0};
        const float cl[4] = {rows[3].x + rows[0].x * vp.x + rows[1].x * vp.y + rows[2].x * vp.z,
                             rows[3].y + rows[0].y * vp.x + rows[1].y * vp.y + rows[2].y * vp.z,
                             rows[3].z + rows[0].z * vp.x + rows[1].z * vp.y + rows[2].z * vp.z,
                             rows[3].w + rows[0].w * vp.x + rows[1].w * vp.y + rows[2].w * vp.z};
        std::memcpy(o.clip, cl, sizeof cl);
        const float q = 1.0f / cl[3];
        const float sx = cl[0] * q, sy = cl[1] * q, sz = cl[2] * q;
        o.x = VuFtoi(sx, 4);
        o.y = VuFtoi(sy, 4);
        o.z = uint32_t(VuFtoi(sz, 4)) >> 4 & 0xffffffu;
        const float tu = tm2.x + tm0.x * uv.x + tm1.x * uv.y, tv = tm2.y + tm0.y * uv.x + tm1.y * uv.y;
        o.u = tu;
        o.v = tv;
        o.s = tu * q;
        o.t = tv * q;
        o.q = q;
        uint32_t flag = m[b + 1].w[3] & 0xffff;
        if (cull && k >= 2) {
            const float s = (k & 1) ? -sign : sign;
            if (FacingZ(prevClip[0], prevClip[1], cl) * s < 0.0f) flag |= 0x20;
        }
        o.adc = ((flag + 0x7fffu) & 0x8000u) != 0;
        std::memcpy(prevClip[0], prevClip[1], sizeof prevClip[0]);
        std::memcpy(prevClip[1], cl, sizeof prevClip[1]);
        if (fogProgram) {  // 0x0bb8
            float f = vp.z * fogParams.x + fogParams.y;
            f = f < 0.0f ? 0.0f : (f > 255.0f ? 255.0f : f);
            o.fog = uint8_t(VuFtoi(f, 4) >> 4);
        }
    }

    if (layers == 2 && second) {  // 0x0580
        Vu1Kick k2;
        k2.homogeneous = clipProgram;
        k2.tag[0] = uint32_t(count) | 0x8000u;
        k2.tag[1] = m[31].w[0];
        k2.tag[2] = m[30].w[2];
        k2.tag[3] = m[30].w[3];
        const V4 t0 = F(m[50]), t1 = F(m[51]), t3 = F(m[53]);
        k2.v = kick.v;
        for (int k = 0; k < count; ++k) {
            Vu1Vertex& o = k2.v[size_t(k)];
            const V4& u = uv2[size_t(k)];
            const float su = t3.x + t0.x * u.x + t1.x * u.y, sv = t3.y + t0.y * u.x + t1.y * u.y;
            o.u = su;
            o.v = sv;
            o.s = su * o.q;
            o.t = sv * o.q;
            const V4& c = stored[size_t(k)];
            o.rgba[0] = Byte(c.x * material.x), o.rgba[1] = Byte(c.y * material.y);
            o.rgba[2] = Byte(c.z * material.z), o.rgba[3] = Byte(c.w * material.w);
        }
        *second = std::move(k2);
    }
    *first = std::move(kick);
    return true;
}

}  // namespace MMI

namespace MMI {

bool Vu1Lightmap::Run(const Vif1& vif, int program, Vu1Kick* pass1, Vu1Kick* pass2, Vu1Kick* pass3) {
    const VuQword* m = vif.mem;
    const uint32_t top = vif.top;
    const VuQword& hdr = m[top & 1023];
    const uint32_t flags = hdr.w[0];
    const int count = int(hdr.w[1] & 0xffff);
    const bool single = (hdr.w[2] & 0xffff) != 0;
    if (top + 3 + uint32_t(count) * 4 > uint32_t(Vif1::kMemQwords)) {
        m_error = "batch past the end of VU memory";
        return false;
    }
    const bool clipProgram = (program & 1) != 0, fogProgram = (program & 2) != 0;
    ++counters.batches;
    counters.vertices += count;

    V4 vrow[4], wrow[4];
    for (int i = 0; i < 4; ++i) vrow[i] = F(m[10 + i]), wrow[i] = F(m[32 + i]);
    auto rot = [&](const V4& a) {
        return V4{a.x * vrow[0].x + a.y * vrow[1].x + a.z * vrow[2].x, a.x * vrow[0].y + a.y * vrow[1].y + a.z * vrow[2].y,
                  a.x * vrow[0].z + a.y * vrow[1].z + a.z * vrow[2].z, 0};
    };
    const V4 m0 = rot(wrow[0]), m1 = rot(wrow[1]), m2 = rot(wrow[2]);
    V4 mt = rot(wrow[3]);
    mt.x += vrow[3].x, mt.y += vrow[3].y, mt.z += vrow[3].z;

    Vu1Kick k1;
    k1.homogeneous = clipProgram;
    k1.tag[0] = uint32_t(count) | 0x8000u;
    k1.tag[1] = m[30].w[1];
    k1.tag[2] = m[30].w[2];
    k1.tag[3] = m[30].w[3];
    float sign = float(int32_t(hdr.w[3]));
    if ((m[31].w[3] & 2) != 0) sign = -sign;
    const bool cull = (m[31].w[3] & 1) == 0;
    const V4 scale = F(m[(top + 1) & 1023]), offset = F(m[(top + 2) & 1023]);
    const bool floatPositions = (flags & 2) != 0, fixedUv = (flags & 4) != 0;
    const int pointCount = int(m[21].w[3] & 0xffff);
    const V4 ambient = F(m[15]), material = F(m[36]), fogParams = F(m[14]);
    const V4 pX = F(m[44]), pY = F(m[45]), pZ = F(m[46]), att = F(m[25]);
    const V4 tm0 = F(m[38]), tm1 = F(m[39]), tm2 = F(m[40]);
    if (pointCount) ++counters.pointLights;
    else ++counters.ambientOnly;
    const V4 rows[4] = {F(m[2]), F(m[3]), F(m[4]), F(m[5])};
    const V4 vc0 = Itof0(m[(top + 5) & 1023]);
    k1.v.resize(size_t(count));
    Vu1Kick k2 = k1, k3 = k1;
    k3.tag[1] = m[31].w[0];
    float prevClip[2][4] = {};
    for (int k = 0; k < count; ++k) {
        const uint32_t b = top + 3 + uint32_t(k) * 4;
        V4 p;
        if (floatPositions) p = F(m[b]);
        else {
            const V4 i = Itof0(m[b]);
            p = {i.x * scale.x + offset.x, i.y * scale.y + offset.y, i.z * scale.z + offset.z, 0};
        }
        const V4 ni = Itof0(m[b + 1]);
        const float n124 = 0.00806452f;
        const V4 n{ni.x * n124 - 1.0f, ni.y * n124 - 1.0f, ni.z * n124 - 1.0f, 0};
        const V4 uv = fixedUv ? Itof12x15(m[b + 3]) : F(m[b + 3]);

        V4 light = ambient;  // 0x1408
        if (pointCount == 1) {
            const float lx = pX.x - p.x, ly = pY.x - p.y, lz = pZ.x - p.z;
            const float d2 = lx * lx + ly * ly + lz * lz;
            const float q = Max0(lx * n.x + ly * n.y + lz * n.z) / Max1(d2 * att.x);
            const V4 c20 = F(m[20]);
            light = {Min1(ambient.x + c20.x * q), Min1(ambient.y + c20.y * q), Min1(ambient.z + c20.z * q), 0};
        } else if (pointCount > 1) {
            V4 sum{0, 0, 0, 0};
            for (int j = 0; j < 4; ++j) {
                const float lx = Lane(pX, j) - p.x, ly = Lane(pY, j) - p.y, lz = Lane(pZ, j) - p.z;
                const float d2 = lx * lx + ly * ly + lz * lz;
                const float q = Max0(lx * n.x + ly * n.y + lz * n.z) / Max1(Lane(att, j) * d2);
                const V4 c = F(m[20 + j]);
                sum.x += c.x * q, sum.y += c.y * q, sum.z += c.z * q;
            }
            light = {Min1(sum.x + ambient.x), Min1(sum.y + ambient.y), Min1(sum.z + ambient.z), 0};
        }
        // combine (0x1920)
        const V4 vc = single ? vc0 : Itof0(m[b + 2]);
        Vu1Vertex& o = k1.v[size_t(k)];
        o.rgba[0] = Byte(vc.x * material.x), o.rgba[1] = Byte(vc.y * material.y);
        o.rgba[2] = Byte(vc.z * material.z), o.rgba[3] = Byte(vc.w * material.w);
        const uint8_t lit[4] = {Byte(Min255(vc.x * light.x)), Byte(Min255(vc.y * light.y)), Byte(Min255(vc.z * light.z)),
                                Byte(Min255(vc.w))};

        const V4 vp{mt.x + m0.x * p.x + m1.x * p.y + m2.x * p.z, mt.y + m0.y * p.x + m1.y * p.y + m2.y * p.z,
                    mt.z + m0.z * p.x + m1.z * p.y + m2.z * p.z, 0};
        const float cl[4] = {rows[3].x + rows[0].x * vp.x + rows[1].x * vp.y + rows[2].x * vp.z,
                             rows[3].y + rows[0].y * vp.x + rows[1].y * vp.y + rows[2].y * vp.z,
                             rows[3].z + rows[0].z * vp.x + rows[1].z * vp.y + rows[2].z * vp.z,
                             rows[3].w + rows[0].w * vp.x + rows[1].w * vp.y + rows[2].w * vp.z};
        std::memcpy(o.clip, cl, sizeof cl);
        const float q = 1.0f / cl[3];
        const float sx = cl[0] * q, sy = cl[1] * q, sz = cl[2] * q;
        o.x = VuFtoi(sx, 4);
        o.y = VuFtoi(sy, 4);
        o.z = uint32_t(VuFtoi(sz, 4)) >> 4 & 0xffffffu;
        const float tu = tm2.x + tm0.x * uv.x + tm1.x * uv.y, tv = tm2.y + tm0.y * uv.x + tm1.y * uv.y;
        o.u = tu, o.v = tv, o.s = tu * q, o.t = tv * q, o.q = q;
        uint32_t flag = m[b + 1].w[3] & 0xffff;
        if (cull && k >= 2) {
            const float s = (k & 1) ? -sign : sign;
            if (FacingZ(prevClip[0], prevClip[1], cl) * s < 0.0f) flag |= 0x20;
        }
        o.adc = ((flag + 0x7fffu) & 0x8000u) != 0;
        std::memcpy(prevClip[0], prevClip[1], sizeof prevClip[0]);
        std::memcpy(prevClip[1], cl, sizeof prevClip[1]);
        if (fogProgram) {
            float f = vp.z * fogParams.x + fogParams.y;
            f = f < 0.0f ? 0.0f : (f > 255.0f ? 255.0f : f);
            o.fog = uint8_t(VuFtoi(f, 4) >> 4);
        }
        Vu1Vertex& o2 = k2.v[size_t(k)];
        o2 = o;
        o2.u = uv.z, o2.v = uv.w, o2.s = uv.z * q, o2.t = uv.w * q;
        Vu1Vertex& o3 = k3.v[size_t(k)];
        o3 = o;
        std::memcpy(o3.rgba, lit, 4);
    }
    *pass1 = std::move(k1);
    *pass2 = std::move(k2);
    *pass3 = std::move(k3);
    return true;
}

}  // namespace MMI

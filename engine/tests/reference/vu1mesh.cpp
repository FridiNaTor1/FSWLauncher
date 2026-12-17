#include "reference/vu1mesh.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace MMI {

int32_t VuFtoi(float v, int fractionBits) {
    const double d = double(v) * double(1 << fractionBits);
    if (!(d == d)) return 0;
    if (d >= 2147483647.0) return std::numeric_limits<int32_t>::max();
    if (d <= -2147483648.0) return std::numeric_limits<int32_t>::min();
    return int32_t(d);  // truncation toward zero
}

float VuItof(int32_t v, int fractionBits) { return float(v) / float(1 << fractionBits); }

void Vu1MakeActive(Vif1& vif, int targetWidth, int targetHeight) {
    vif.base = 0xb0;
    vif.offset = 0xf3;
    vif.dbf = false;
    vif.tops = vif.base;
    const float f[2] = {float(targetWidth >> 1), float(targetHeight >> 1)};
    std::memcpy(&vif.mem[0].w[0], &f[0], 4);
    std::memcpy(&vif.mem[0].w[1], &f[1], 4);
    vif.mem[0].w[2] = 0;
    vif.mem[0].w[3] = 0x296;
}

namespace {
struct V4 {
    float x = 0, y = 0, z = 0, w = 0;
};
V4 F(const VuQword& q) { return {q.f(0), q.f(1), q.f(2), q.f(3)}; }
V4 Itof0(const VuQword& q) {
    return {float(int32_t(q.w[0])), float(int32_t(q.w[1])), float(int32_t(q.w[2])), float(int32_t(q.w[3]))};
}
float Min1(float v) { return v < 1.0f ? v : 1.0f; }
float Max0(float v) { return v > 0.0f ? v : 0.0f; }

// The fast inverse square root of the multi point-light path (0x1d10): the float's bits as an integer through
// ITOF0, I = 1597463007 (0x5f3759df) - bits / 2, FTOI0 back to bits, one Newton step y (1.5 - 0.5 x y^2).
float FastRsqrt(float x) {
    int32_t bits;
    std::memcpy(&bits, &x, 4);
    const float guess = 1597463007.0f + float(bits) * -0.5f;
    const int32_t ybits = VuFtoi(guess, 0);
    float y;
    std::memcpy(&y, &ybits, 4);
    const float xyyy = (y * y) * (y * x);
    return y * 1.5f - xyyy * 0.5f;
}

struct Light {
    float r = 0, g = 0, b = 0;
};

// 0x19e8 / 0x1b40 / 0x1d10: the light reaching a vertex (model space), before the clamp to 1.
Light DirectionalSum(const VuQword* m, const V4& n) {
    const V4 l0 = F(m[41]), l1 = F(m[42]), l2 = F(m[43]);
    const float d[4] = {Max0(l0.x * n.x + l1.x * n.y + l2.x * n.z), Max0(l0.y * n.x + l1.y * n.y + l2.y * n.z),
                        Max0(l0.z * n.x + l1.z * n.y + l2.z * n.z), Max0(l0.w * n.x + l1.w * n.y + l2.w * n.z)};
    Light out;
    for (int i = 0; i < 4; ++i) {
        const V4 c = F(m[16 + i]);
        out.r += c.x * d[i];
        out.g += c.y * d[i];
        out.b += c.z * d[i];
    }
    return out;
}
}  // namespace

bool Vu1u::Run(const Vif1& vif, int program, Vu1Kick* out) {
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
    if ((m[22].w[3] & 0xffff) != 0) {
        m_error = "spot-light path (0x21a8) not ported";
        ++counters.spotLights;
        return false;
    }
    const bool clipProgram = (program & 1) != 0, fogProgram = (program & 2) != 0;
    ++counters.batches;
    counters.vertices += count;

    // 0x0b20: model -> view = world (32..35) then view (10..13), row-vector convention
    V4 vrow[4], wrow[4];
    for (int i = 0; i < 4; ++i) {
        vrow[i] = F(m[10 + i]);
        wrow[i] = F(m[32 + i]);
    }
    auto rot = [&](const V4& a) {  // a.x * view0 + a.y * view1 + a.z * view2
        return V4{a.x * vrow[0].x + a.y * vrow[1].x + a.z * vrow[2].x, a.x * vrow[0].y + a.y * vrow[1].y + a.z * vrow[2].y,
                  a.x * vrow[0].z + a.y * vrow[1].z + a.z * vrow[2].z, 0};
    };
    const V4 m0 = rot(wrow[0]), m1 = rot(wrow[1]), m2 = rot(wrow[2]);
    V4 mt = rot(wrow[3]);
    mt.x += vrow[3].x;
    mt.y += vrow[3].y;
    mt.z += vrow[3].z;

    // 0x0bb0: GIF tag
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
    const bool floatPositions = (flags & 2) != 0;  // decode table 0x1d4 + (flags & 2): 0x0d70 normals only
    const V4 ambient = F(m[15]);
    const bool unlit = (m[15].w[3] & 0xffff) != 0;
    const int pointCount = int(m[21].w[3] & 0xffff);
    const bool directional = (m[20].w[3] & 0xffff) != 0;
    const bool lightOnly = (m[1].w[1] & 0xffff) != 0, additive = (m[1].w[2] & 0xffff) != 0;
    const V4 material = F(m[36]);
    const V4 fogParams = F(m[14]);
    if (unlit) ++counters.unlit;
    else if (pointCount) ++counters.pointLights;
    else if (directional) ++counters.directional;
    else ++counters.ambientOnly;

    const V4 rows[4] = {F(m[2]), F(m[3]), F(m[4]), F(m[5])};
    kick.v.resize(size_t(count));
    float prevX[2] = {0, 0}, prevY[2] = {0, 0};
    const V4 col0 = Itof0(m[(top + 5) & 1023]);
    for (int k = 0; k < count; ++k) {
        const uint32_t b = top + 3 + uint32_t(k) * 4;
        const VuQword& qp = m[b];
        V4 p;
        if (floatPositions) p = F(qp);
        else {
            const V4 i = Itof0(qp);
            p = {i.x * scale.x + offset.x, i.y * scale.y + offset.y, i.z * scale.z + offset.z, 0};
        }
        const V4 ni = Itof0(m[b + 1]);
        const float n124 = 0.00806452f;  // LOI 0.00806452 (1 / 124)
        const V4 n{ni.x * n124 - 1.0f, ni.y * n124 - 1.0f, ni.z * n124 - 1.0f, 0};

        // lighting (0x1918)
        Light lit;
        if (unlit) {
        } else if (pointCount > 0) {
            lit = DirectionalSum(m, n);
            const V4 px = F(m[44]), py = F(m[45]), pz = F(m[46]);
            const V4 a0 = F(m[24]), a1 = F(m[25]), a2 = F(m[26]);
            const float lx[4] = {px.x, px.y, px.z, px.w}, ly[4] = {py.x, py.y, py.z, py.w}, lz[4] = {pz.x, pz.y, pz.z, pz.w};
            const float c0[4] = {a0.x, a0.y, a0.z, a0.w}, c1[4] = {a1.x, a1.y, a1.z, a1.w}, c2[4] = {a2.x, a2.y, a2.z, a2.w};
            const int lights = pointCount == 1 ? 1 : 4;
            for (int j = 0; j < lights; ++j) {
                const float dx = lx[j] - p.x, dy = ly[j] - p.y, dz = lz[j] - p.z;
                const float d2 = dx * dx + dy * dy + dz * dz;
                const float rs = pointCount == 1 ? 1.0f / std::sqrt(d2) : FastRsqrt(d2);  // RSQRT / 0x1d10
                const float dist = d2 * rs;
                const float ndl = Max0((dx * n.x + dy * n.y + dz * n.z) * rs);
                float att = c0[j] + c2[j] * d2 + c1[j] * dist;
                if (att < 1.0f) att = 1.0f;
                const float in = ndl / att;
                const V4 c = F(m[20 + j]);
                lit.r += c.x * in;
                lit.g += c.y * in;
                lit.b += c.z * in;
            }
        } else if (directional) {
            lit = DirectionalSum(m, n);
        }
        Light l{Min1(lit.r + ambient.x), Min1(lit.g + ambient.y), Min1(lit.b + ambient.z)};
        if (unlit) l = {1, 1, 1};

        // colour combine (0x2748 lit, 0x2da0 unlit)
        const V4 vc = single ? col0 : Itof0(m[b + 2]);
        V4 c;
        if (unlit) {
            c = lightOnly ? V4{255.0f, 255.0f, 255.0f, 128.0f} : vc;
        } else if (lightOnly) {
            c = {255.0f * l.r, 255.0f * l.g, 255.0f * l.b, 128.0f};
        } else if (additive) {
            if (single) {  // 0x2b70: I = 128
                c = {std::fmin(vc.x + l.r * 128.0f, 128.0f), std::fmin(vc.y + l.g * 128.0f, 128.0f),
                     std::fmin(vc.z + l.b * 128.0f, 128.0f), std::fmin(vc.w, 128.0f)};
            } else {  // 0x29e0: light * (255, 255, 255, 128) added, clamped to I = 128
                c = {std::fmin(vc.x + l.r * 255.0f, 128.0f), std::fmin(vc.y + l.g * 255.0f, 128.0f),
                     std::fmin(vc.z + l.b * 255.0f, 128.0f), std::fmin(vc.w + 128.0f, 128.0f)};
            }
        } else {
            c = {vc.x * l.r, vc.y * l.g, vc.z * l.b, vc.w};
        }
        Vu1Vertex& o = kick.v[size_t(k)];
        o.rgba[0] = uint8_t(VuFtoi(c.x * material.x, 0));
        o.rgba[1] = uint8_t(VuFtoi(c.y * material.y, 0));
        o.rgba[2] = uint8_t(VuFtoi(c.z * material.z, 0));
        o.rgba[3] = uint8_t(VuFtoi(c.w * material.w, 0));

        // view (0x0f70) and projection (0x10d8)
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
        const V4 uv = (flags & 4) ? V4{VuItof(int32_t(m[b + 3].w[0]), 12), VuItof(int32_t(m[b + 3].w[1]), 12), 0, 0}
                                  : F(m[b + 3]);
        o.u = uv.x;
        o.v = uv.y;
        o.s = uv.x * q;
        o.t = uv.y * q;
        o.q = q;
        // ADC: the normal's w (the V4-5 alpha bit, 0x80: strip restarts; ILW + 0x7fff sets bit 15) and the
        // backface test
        uint32_t flag = m[b + 1].w[3] & 0xffff;
        if (cull && k >= 2) {
            const float d1x = prevX[1] - sx, d1y = prevY[1] - sy;
            const float d0x = prevX[0] - prevX[1], d0y = prevY[0] - prevY[1];
            const float cz = d1x * d0y - d0x * d1y;
            const float s = (k & 1) ? -sign : sign;
            if (cz * s < 0.0f) flag |= 0x20;
        }
        o.adc = ((flag + 0x7fffu) & 0x8000u) != 0;
        prevX[0] = prevX[1];
        prevY[0] = prevY[1];
        prevX[1] = sx;
        prevY[1] = sy;
        // fog (0x0fe8)
        if (fogProgram) {
            float f = vp.z * fogParams.x + fogParams.y;
            f = f < 0.0f ? 0.0f : (f > 255.0f ? 255.0f : f);
            o.fog = uint8_t(VuFtoi(f, 4) >> 4);
        }
    }
    *out = std::move(kick);
    return true;
}

}  // namespace MMI

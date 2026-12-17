#include "reference/skin.h"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace MMI {

namespace {

struct V3 {
    float x = 0, y = 0, z = 0;
};

uint32_t Rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

void Wr32(std::vector<uint8_t>& b, size_t at, uint32_t v) { std::memcpy(b.data() + at, &v, 4); }

// vmulaw ACC = r3 * 1; vmaddax / vmadday; vmaddz: p * M (row vectors) with the translation first, as the original
// accumulates it
V3 Point(const float* m, const V3& p) {
    V3 r;
    r.x = m[12] + m[0] * p.x + m[4] * p.y + m[8] * p.z;
    r.y = m[13] + m[1] * p.x + m[5] * p.y + m[9] * p.z;
    r.z = m[14] + m[2] * p.x + m[6] * p.y + m[10] * p.z;
    return r;
}
// vmulax / vmadday / vmaddz: n * M3
V3 Vector(const float* m, const V3& n) {
    V3 r;
    r.x = m[0] * n.x + m[4] * n.y + m[8] * n.z;
    r.y = m[1] * n.x + m[5] * n.y + m[9] * n.z;
    r.z = m[2] * n.x + m[6] * n.y + m[10] * n.z;
    return r;
}
V3 Lerp(const V3& first, const V3& second, float w) {  // vsub / vmulx / vadd: second + (first - second) * w
    return {second.x + (first.x - second.x) * w, second.y + (first.y - second.y) * w, second.z + (first.z - second.z) * w};
}
V3 Scale(const V3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
V3 Add(const V3& a, const V3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

int32_t Ftoi0(float f) {  // VU FTOI0: truncation, saturated
    if (!(f == f)) return 0;
    if (f >= 2147483520.0f) return 0x7fffffff;
    if (f <= -2147483648.0f) return int32_t(0x80000000u);
    return int32_t(f);
}

// vmul vf8 = n * n; vaddy.x; vaddz.x; vrsqrt Q = 120 / sqrt; n * Q + 120; vftoi0; ppach / ppacb / ppac5 (each byte's
// top five bits; the alpha bit is the input normal's bit 15, carried through w)
uint16_t PackNormal(const V3& n, uint32_t inputNormal) {
    float len2 = n.x * n.x;
    len2 = len2 + n.y * n.y;
    len2 = len2 + n.z * n.z;
    const float q = len2 > 0.0f ? 120.0f / std::sqrt(len2) : FLT_MAX;
    auto c = [&](float v) {
        const int32_t i = Ftoi0(v * q + 120.0f);
        return uint32_t(i) >> 3 & 31;
    };
    return uint16_t(c(n.x) | c(n.y) << 5 | c(n.z) << 10 | (inputNormal & 0x8000));
}

}  // namespace

bool PS2SkinMesh(const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands, size_t commandBytes,
                 const float (*matrices)[16], int matrixCount, uint64_t vifCodes, SkinOutput* out) {
    out->packets.clear();
    out->vertices = out->cached = out->batches = 0;
    out->error.clear();
    // the 64-slot scratch cache (0x70000900): the skinned position and the packed normal of a slot's vertex
    struct Slot {
        V3 p;
        uint32_t w = 0;
    } slots[64];
    static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float* mat[3] = {kIdentity, kIdentity, kIdentity};  // A vf16..19, B vf20..23, C vf24..27
    size_t s = 0, src = 0;
    auto fail = [&](const char* why) {
        out->error = why;
        return false;
    };
    auto next = [&](int8_t* v) {
        if (s >= commandBytes) return false;
        *v = int8_t(commands[s++]);
        return true;
    };
    std::vector<uint8_t>* pkt = nullptr;  // the open packet (tag qword + data)
    size_t posAt = 0, nrmAt = 0, pktEnd = 0;
    uint64_t codes = vifCodes;
    int8_t a0;
    if (!next(&a0)) return fail("no commands");
    for (int guard = 0; guard < 1 << 22; ++guard) {
        // LAB_003f4c48: cached vertices
        while (a0 < 0) {
            if (!pkt || posAt + 12 > pktEnd || nrmAt + 2 > pktEnd) return fail("cached vertex outside a packet");
            const Slot& sl = slots[a0 & 0x3f];
            std::memcpy(pkt->data() + posAt, &sl.p, 12);
            const uint16_t n = uint16_t((sl.w & 0x7fff) | (uint32_t(uint8_t(a0)) << 9 & 0x8000));
            std::memcpy(pkt->data() + nrmAt, &n, 2);
            posAt += 12, nrmAt += 2;
            ++out->cached;
            if (!next(&a0)) return fail("commands end inside the vertex list");
        }
        int op = a0 & 0x3c;
    dispatch:
        if (op == 0) {
            int8_t c8;
            if (!next(&c8)) return fail("commands end at a control byte");
            const uint8_t c = uint8_t(c8);
            const int kind = c >> 6;
            if (kind == 0) {
                if (pkt) return fail("commands end inside a packet");
                return true;
            }
            if (kind == 1) {  // PS2SkinStartPacket(qwc + 2): CNT tag + data
                if (pkt) return fail("packet started inside a packet");
                if (s + 5 > commandBytes) return fail("packet header past the commands");
                const uint32_t n = c & 0x3f, qwc = commands[s];
                uint32_t header;
                std::memcpy(&header, commands + s + 1, 4);
                s += 5;
                out->packets.emplace_back(16 + size_t(qwc) * 16, 0);
                pkt = &out->packets.back();
                Wr32(*pkt, 0, 0x10000000u | qwc);
                Wr32(*pkt, 4, 0);
                Wr32(*pkt, 8, uint32_t(codes));
                Wr32(*pkt, 12, uint32_t(codes >> 32));
                codes = 0;
                pktEnd = pkt->size();
                if (16 + 12 + n * 14 + 4 > pktEnd) return fail("packet too small for its vertices");
                Wr32(*pkt, 16, 0x6e018000u);  // UNPACK V4-8, 1, -> 0 (FLG)
                Wr32(*pkt, 20, header);
                Wr32(*pkt, 24, 0x68008003u | n << 16);  // UNPACK V3-32, n, -> 3 (FLG)
                posAt = 28;
                nrmAt = posAt + n * 12;
                Wr32(*pkt, nrmAt, 0x6f008004u | n << 16);  // UNPACK V4-5, n, -> 4 (FLG)
                nrmAt += 4;
                ++out->batches;
            } else {  // finish: pad the normals to a qword, REF the batch's own data in the record
                if (!pkt) return fail("packet finished outside a packet");
                while ((nrmAt & 15) != 0) {
                    if (nrmAt + 2 > pktEnd) return fail("normals past the packet");
                    pkt->at(nrmAt) = 0, pkt->at(nrmAt + 1) = 0, nrmAt += 2;
                }
                if (nrmAt != pktEnd) return fail("packet size does not match its vertices");
                if (s + 2 > commandBytes) return fail("REF past the commands");
                const size_t idx = size_t(commands[s]) | size_t(commands[s + 1]) << 8;
                s += 2;
                const size_t qwc = c & 0x3f, at = src + idx * 16;
                if (at + qwc * 16 > vertexBytes) return fail("REF past the record");
                std::vector<uint8_t> ref(16 + qwc * 16, 0);
                Wr32(ref, 0, 0x30000000u | uint32_t(qwc));
                std::memcpy(ref.data() + 16, vertices + at, qwc * 16);
                out->packets.push_back(std::move(ref));
                pkt = nullptr;
            }
            if (!next(&a0)) return fail("commands end after a control byte");
            continue;
        }
        if (op >= 0x24) {  // matrix loads: A, B, AB, C, AC, BC, ABC
            static const int kLoads[7] = {1, 2, 3, 4, 5, 6, 7};
            const int which = kLoads[(op - 0x24) >> 2];
            for (int k = 0; k < 3; ++k) {
                if (!(which & (1 << k))) continue;
                if (s >= commandBytes) return fail("matrix index past the commands");
                const int idx = commands[s++];
                if (idx >= matrixCount) return fail("matrix index past the bone matrices");
                mat[k] = matrices[idx];
            }
            if (!next(&a0)) return fail("commands end after a matrix load");
            op = a0 & 0x3c;  // the jump table straight away (no bit 7 test)
            goto dispatch;
        }
        if (op == 0x20) return fail("invalid skinning op 0x20");
        // a vertex
        if (src + 16 > vertexBytes) return fail("vertex past the record");
        if (!pkt || posAt + 12 > pktEnd || nrmAt + 2 > pktEnd) return fail("vertex outside a packet");
        V3 p;
        std::memcpy(&p, vertices + src, 12);
        const uint32_t w = Rd32(vertices + src + 12);
        const float inv120 = 1.0f / 120.0f;  // 0x3c088889
        V3 n = {float((w & 31) << 3) * inv120 - 1.0f, float((w >> 5 & 31) << 3) * inv120 - 1.0f,
                float((w >> 10 & 31) << 3) * inv120 - 1.0f};
        const float wt = float(int32_t((w >> 9) & 0x7f80)) / 32768.0f;  // ITOF15
        V3 rn, rp;
        switch (op) {
        case 0x04: rn = Vector(mat[0], n), rp = Point(mat[0], p); break;
        case 0x08: rn = Vector(mat[1], n), rp = Point(mat[1], p); break;
        case 0x10: rn = Vector(mat[2], n), rp = Point(mat[2], p); break;
        case 0x0c: rn = Lerp(Vector(mat[0], n), Vector(mat[1], n), wt), rp = Lerp(Point(mat[0], p), Point(mat[1], p), wt); break;
        case 0x14: rn = Lerp(Vector(mat[0], n), Vector(mat[2], n), wt), rp = Lerp(Point(mat[0], p), Point(mat[2], p), wt); break;
        case 0x18: rn = Lerp(Vector(mat[1], n), Vector(mat[2], n), wt), rp = Lerp(Point(mat[1], p), Point(mat[2], p), wt); break;
        case 0x1c: {
            if (s >= commandBytes) return fail("weight past the commands");
            const int32_t a = int32_t((w >> 9) & 0x7f80), b = int32_t(commands[s++]) << 7;
            const float wa = float(a) / 32768.0f, wb = float(b) / 32768.0f, wc = float(0x8000 - a - b) / 32768.0f;
            rn = Add(Add(Scale(Vector(mat[0], n), wa), Scale(Vector(mat[1], n), wb)), Scale(Vector(mat[2], n), wc));
            rp = Add(Add(Scale(Point(mat[0], p), wa), Scale(Point(mat[1], p), wb)), Scale(Point(mat[2], p), wc));
            break;
        }
        default: return fail("unknown skinning op");
        }
        const uint16_t packed = PackNormal(rn, w);
        std::memcpy(pkt->data() + posAt, &rp, 12);
        std::memcpy(pkt->data() + nrmAt, &packed, 2);
        posAt += 12, nrmAt += 2;
        src += 16;
        ++out->vertices;
        const bool store = (a0 & 0x40) != 0;
        if (store) {
            Slot& sl = slots[w >> 24 & 0x3f];
            sl.p = rp;
            sl.w = (w & 0xffff0000u) | (packed & 0x7fff);
        }
        if (!next(&a0)) return fail("commands end after a vertex");
    }
    return fail("skinning commands do not end");
}

}  // namespace MMI

#include "import/ps2/shadow_records.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace fsw::import::ps2 {

bool DecodeShadowVolumeRecord(const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands, size_t commandBytes,
                              scene::ShadowVolumeGeometry* out, std::string* error, ShadowRecordStats* stats) {
    *out = scene::ShadowVolumeGeometry{};
    ShadowRecordStats st;
    auto fail = [&](const std::string& why) {
        if (error) *error = "shadow volume: " + why;
        return false;
    };
    const size_t vertexCount = vertexBytes / 16;
    size_t pc = 0;
    auto byte = [&](int* v) {
        if (pc >= commandBytes) return false;
        *v = commands[pc++];
        return true;
    };
    int slot[3] = {-1, -1, -1};      // matrix slots A, B, C (bone indices)
    size_t next = 0;                 // s0: the next array vertex
    int corner = 0;                  // s4
    uint32_t tri[3] = {0, 0, 0};     // gSkinShadowVert: the current triangle's corners
    bool triValid[3] = {false, false, false};
    int ring[64];                    // the transformed-vertex cache (s2), s6
    std::fill(ring, ring + 64, -1);
    int ringPos = 0;
    int store[128];                  // the face store (the cache entries' w words), t9
    std::fill(store, store + 128, -1);
    int storePos = 0;
    int current = -1;                // t7: the current face
    int packetCount = 0, packetEmitted = 0;

    // a transform of array vertex `i` with the loaded slots
    auto transform = [&](size_t i, uint32_t* id) {
        if (i >= vertexCount) return fail("vertex " + std::to_string(i) + " past the array");
        const uint8_t* q = vertices + i * 16;
        scene::ShadowVertex v;
        std::memcpy(v.pos, q, 12);
        v.count = q[12] == 1 ? 1 : q[12] == 2 ? 2 : 3;
        v.weights[0] = float(q[13]) * (1.0f / 256.0f);
        v.weights[1] = float(q[14]) * (1.0f / 256.0f);
        for (int k = 0; k < v.count; ++k) {
            if (slot[k] < 0) return fail("matrix slot used before a load");
            v.bones[k] = uint8_t(slot[k]);
            out->boneCount = std::max(out->boneCount, slot[k] + 1);
        }
        *id = uint32_t(out->vertices.size());
        out->vertices.push_back(v);
        return true;
    };
    auto addFace = [&](uint32_t p, uint32_t q, uint32_t r) {
        out->faces.push_back({p, q, r});
        return int(out->faces.size()) - 1;
    };
    auto endPacket = [&]() {
        if (packetEmitted != packetCount) ++st.countMismatches;
    };
    // a corner of the current triangle; the third emits it
    auto addCorner = [&](uint32_t id) {
        tri[corner] = id;
        triValid[corner] = true;
        if (++corner < 3) return;
        corner = 0;
        const int f = addFace(tri[0], tri[1], tri[2]);
        out->triangles.push_back({{tri[0], tri[1], tri[2]}, {uint32_t(f), uint32_t(f), uint32_t(f)}});
        store[storePos] = f;
        storePos = (storePos + 1) & 0x7f;
        current = f;
        ++packetEmitted;
        ++st.triangles;
    };

    if (!byte(&packetCount)) return fail("no commands");
    ++st.packets;
    for (;;) {
        int c = 0;
        if (!byte(&c)) return fail("commands without the 0xff end");
        if (c == 0xff) break;
        const int low = c & 0x3f;
        switch (c >> 6) {
        case 0: {
            uint32_t id;
            if (!transform(next++, &id)) return false;
            ring[ringPos] = int(id);
            ringPos = (ringPos + 1) & 0x3f;
            addCorner(id);
            break;
        }
        case 1: {
            const int which = c & 7;
            if (which == 0) return fail("command 0x40 (a break in the original)");
            for (int k = 0; k < 3; ++k) {
                if (!(which & (1 << k))) continue;
                int b = 0;
                if (!byte(&b)) return fail("matrix load past the commands");
                slot[k] = b;
            }
            break;
        }
        case 2:
            if (ring[low] < 0) return fail("cached vertex " + std::to_string(low) + " not written");
            addCorner(uint32_t(ring[low]));
            break;
        default: {
            const int op = low & 0x33;
            int p = 0;
            if (!byte(&p)) return fail("edge command past the commands");
            if (op == 0x30) {  // a new packet
                endPacket();
                packetCount = p;
                packetEmitted = 0;
                ++st.packets;
                break;
            }
            const int k = op & 3, kind = op >> 4;
            if (k == 3 || kind == 3) {
                char m[48];
                std::snprintf(m, sizeof m, "command 0x%02x has no handler", c);
                return fail(m);
            }
            const int a = k, b = (k + 1) % 3;
            if (!triValid[a] || !triValid[b]) return fail("edge command before its triangle");
            if (current < 0) return fail("edge command without a current face");
            int nb = -1;
            if (kind == 0) {
                if (p >= 128 || store[p] < 0) return fail("face store slot " + std::to_string(p) + " not written");
                nb = store[p];
            } else if (kind == 1) {
                if (p >= 64 || ring[p] < 0) return fail("cached vertex " + std::to_string(p) + " not written");
                nb = addFace(tri[a], uint32_t(ring[p]), tri[b]);
            } else {
                int hi = 0;
                if (!byte(&hi)) return fail("vertex index past the commands");
                uint32_t x;
                if (!transform(size_t(p | hi << 8), &x)) return false;
                nb = addFace(tri[a], x, tri[b]);
            }
            const uint32_t A = tri[a], B = tri[b], cur = uint32_t(current), n = uint32_t(nb);
            out->triangles.push_back({{A, A, B}, {cur, n, n}});
            out->triangles.push_back({{B, B, A}, {n, cur, cur}});
            packetEmitted += 2;
            ++st.edgeQuads;
            break;
        }
        }
    }
    endPacket();
    if (stats) *stats = st;
    return true;
}

}  // namespace fsw::import::ps2

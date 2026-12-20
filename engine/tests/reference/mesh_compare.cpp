#include "reference/mesh_compare.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

#include "reference/skin.h"
#include "reference/vu1dual.h"
#include "reference/vu1mesh.h"
#include "scene/mesh_shading.h"

namespace fsw::testref {

namespace {

uint32_t Rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
void Put(MMI::Vif1& vif, int row, const float* f) { std::memcpy(vif.mem[row].w, f, 16); }
void Put(MMI::Vif1& vif, int row, float a, float b, float c, float d) {
    const float f[4] = {a, b, c, d};
    Put(vif, row, f);
}

float RelErr(float a, float b) { return std::fabs(a - b) / (1.0f + std::fabs(b)); }

}  // namespace

void RowsFromUniforms(const render::MeshUniforms& u, render::CullMode cull, MMI::Vif1& vif) {
    MMI::Vu1MakeActive(vif, 640, 448);
    for (int r = 0; r < 4; ++r) Put(vif, 2 + r, u.proj[r]);
    Put(vif, 10, 1, 0, 0, 0), Put(vif, 11, 0, 1, 0, 0), Put(vif, 12, 0, 0, 1, 0), Put(vif, 13, 0, 0, 0, 1);
    for (int r = 0; r < 3; ++r) Put(vif, 32 + r, u.modelView[r][0], u.modelView[r][1], u.modelView[r][2], 0);
    Put(vif, 35, u.modelView[3][0], u.modelView[3][1], u.modelView[3][2], 1);
    Put(vif, 14, u.frame[2], u.frame[3], 0, 0);
    Put(vif, 15, u.ambient[0], u.ambient[1], u.ambient[2], 0);
    vif.mem[15].w[3] = (u.mode[2] & render::kMeshUnlit) ? 1 : 0;
    for (int i = 0; i < 4; ++i) {
        Put(vif, 16 + i, u.dirColour[i][0], u.dirColour[i][1], u.dirColour[i][2], 0);
        Put(vif, 20 + i, u.pointColour[i][0], u.pointColour[i][1], u.pointColour[i][2], 0);
    }
    vif.mem[20].w[3] = uint32_t(u.lights[0]);
    vif.mem[21].w[3] = uint32_t(u.lights[1]);
    vif.mem[22].w[3] = 0;
    for (int r = 0; r < 3; ++r) {
        Put(vif, 24 + r, u.atten[r]);
        Put(vif, 41 + r, u.dirAxis[r]);
        Put(vif, 44 + r, u.pointAxis[r]);
    }
    Put(vif, 36, u.material);
    vif.mem[1].w[0] = 0;
    vif.mem[1].w[1] = (u.mode[2] & render::kMeshLightOnly) ? 1 : 0;
    vif.mem[1].w[2] = (u.mode[2] & render::kMeshAdditive) ? 1 : 0;
    vif.mem[31].w[3] = cull == render::CullMode::None ? 1u : cull == render::CullMode::Front ? 2u : 0u;
    for (int r = 0; r < 3; ++r) Put(vif, 38 + r, u.texMatrix[r]);
    Put(vif, 50, u.texMatrix2[0]), Put(vif, 51, u.texMatrix2[1]), Put(vif, 52, 0, 0, 1, 0), Put(vif, 53, u.texMatrix2[2]);
    vif.mem[30].w[1] = vif.mem[31].w[0] = 0x300e4000u;
    vif.mem[30].w[2] = 0x412;
}

MeshCompare CompareMesh(const scene::MeshGeometry& g, const scene::MeshColours& c, const render::MeshUniforms& u,
                        int layers, render::CullMode cull, const float (*bones)[16],
                        const std::function<bool(MMI::Vif1&, std::string*)>& feed) {
    MeshCompare r;
    MMI::Vif1 vif;
    RowsFromUniforms(u, cull, vif);
    const int program = u.mode[0];
    const int entry = 1 | ((u.mode[2] & render::kMeshFog) ? 2 : 0);
    const int passes = program == render::kMeshLit ? 1 : program == render::kMeshDual ? (layers >= 2 ? 2 : 1) : 3;
    // the native triangles by their last vertex (the importer ends every strip triangle on its vertex k)
    std::map<uint32_t, std::pair<size_t, bool>> triAt;  // last index -> (first index of the triangle, culled run)
    for (const scene::IndexRun& run : g.runs)
        for (uint32_t i = run.first; i + 2 < run.first + run.count + 0 && i < g.indices.size(); i += 3)
            triAt[g.indices[i + 2]] = {i, run.culled};
    size_t base = 0;  // native vertex of the batch's vertex 0
    MMI::Vu1u vu;
    MMI::Vu1Dual dual;
    MMI::Vu1Lightmap lm;
    auto mismatch = [&](const char* what, size_t v, int pass) {
        if (r.firstMismatch.empty()) {
            char b[128];
            std::snprintf(b, sizeof b, "%s at vertex %zu pass %d", what, v, pass);
            r.firstMismatch = b;
        }
    };
    vif.onStart = [&](MMI::Vif1& v, int) {
        if (!r.error.empty()) return;
        MMI::Vu1Kick k[3];
        bool ok = false;
        if (program == render::kMeshLit) ok = vu.Run(v, entry, &k[0]);
        else if (program == render::kMeshDual) ok = dual.Run(v, entry, passes, &k[0], &k[1]);
        else ok = lm.Run(v, entry, &k[0], &k[1], &k[2]);
        if (!ok) {
            r.error = program == render::kMeshLit ? vu.Error() : program == render::kMeshDual ? dual.Error() : lm.Error();
            return;
        }
        const size_t n = k[0].v.size();
        ++r.batches;
        if (base + n > g.vertices.size() || base + n > c.rgba.size()) {
            r.error = "the native mesh has fewer vertices than the batches";
            return;
        }
        for (int pass = 0; pass < passes; ++pass) {
            render::MeshUniforms pu = u;
            pu.mode[1] = pass;
            for (size_t i = 0; i < n; ++i) {
                const MMI::Vu1Vertex& rv = k[pass].v[i];
                const scene::ShadedVertex sv = scene::ShadeVertex(pu, g.vertices[base + i], c.rgba[base + i], bones);
                float ce = 0;
                for (int j = 0; j < 4; ++j) ce = std::fmax(ce, RelErr(sv.clip[j], rv.clip[j]));
                r.maxClipError = std::fmax(r.maxClipError, ce);
                if (ce > 1e-4f) ++r.clipMismatches, mismatch("clip", base + i, pass);
                int cd = 0;
                for (int j = 0; j < 4; ++j) cd = std::max(cd, std::abs(int(sv.rgba[j]) - int(rv.rgba[j])));
                r.maxColourError = std::max(r.maxColourError, cd);
                if (cd) ++r.colourMismatches, mismatch("colour", base + i, pass);
                const float ue = std::fmax(RelErr(sv.u, rv.u), RelErr(sv.v, rv.v));
                r.maxUvError = std::fmax(r.maxUvError, ue);
                if (ue > 1e-5f) ++r.uvMismatches, mismatch("uv", base + i, pass);
                if ((entry & 2) && sv.fog != rv.fog) ++r.fogMismatches, mismatch("fog", base + i, pass);
                if (pass) continue;
                ++r.vertices;
                // the triangle ending here: drawn by the original (no ADC) vs present and facing the right way
                if (i < 2) continue;
                const bool refDrawn = !rv.adc;
                const auto t = triAt.find(uint32_t(base + i));
                bool nativeDrawn = t != triAt.end();
                if (nativeDrawn && t->second.second && cull != render::CullMode::None) {
                    float sx[3], sy[3];
                    bool behind = false;
                    for (int j = 0; j < 3; ++j) {
                        const uint32_t vi = g.indices[t->second.first + size_t(j)];
                        const scene::ShadedVertex tv = scene::ShadeVertex(pu, g.vertices[vi], c.rgba[vi], bones);
                        behind = behind || tv.clip[3] <= 0.0f;
                        sx[j] = tv.clip[0] / tv.clip[3], sy[j] = tv.clip[1] / tv.clip[3];
                    }
                    // Vulkan's signed area in framebuffer coordinates (y down, as the frame): a > 0 = counter-clockwise
                    const float a = -0.5f * ((sx[0] * sy[1] - sx[1] * sy[0]) + (sx[1] * sy[2] - sx[2] * sy[1]) +
                                             (sx[2] * sy[0] - sx[0] * sy[2]));
                    const float scale = std::fabs(sx[0] - sx[2]) + std::fabs(sy[0] - sy[2]) + std::fabs(sx[1] - sx[2]) +
                                        std::fabs(sy[1] - sy[2]);
                    // facing that float rounding decides (the original's cross product and Vulkan's area are formed
                    // differently): slivers under one frame pixel, triangles reaching behind the eye
                    if (behind || std::fabs(a) <= 1e-4f * scale * scale || std::fabs(a) < 1.0f) {
                        ++r.ambiguousFacing;
                        continue;
                    }
                    const bool front = a > 0.0f;
                    nativeDrawn = cull == render::CullMode::Back ? front : !front;
                    if (nativeDrawn != refDrawn) r.maxMismatchArea = std::fmax(r.maxMismatchArea, std::fabs(a));
                }
                if (!nativeDrawn && refDrawn) mismatch("triangle missing", base + i, 0);
                if (nativeDrawn && !refDrawn) mismatch("triangle extra", base + i, 0);
                if (nativeDrawn != refDrawn) ++r.triangleMismatches;
                r.triangles += refDrawn ? 1 : 0;
                r.culled += t != triAt.end() && !refDrawn ? 1 : 0;
            }
        }
        base += n;
    };
    std::string err;
    vif.cl = 4;
    vif.wl = 1;
    if (!feed(vif, &err) && r.error.empty()) r.error = err.empty() ? "feed failed" : err;
    vif.onStart = nullptr;
    if (r.error.empty() && base != g.vertices.size()) r.error = "vertex counts differ";
    return r;
}

bool FeedStaticRecord(MMI::Vif1& vif, const uint8_t* record, size_t limit, bool chain, const uint8_t* strm,
                      size_t strmLimit, std::string* error) {
    static const std::vector<uint8_t> white = [] {
        std::vector<uint8_t> s(16 * 16, 0x80);
        const uint32_t code = 0x6e3ec005u;
        std::memcpy(s.data(), &code, 4);
        std::memset(s.data() + 15 * 16 + 4 * 3, 0, 4);
        return s;
    }();
    if (!chain) {
        const size_t qwc = Rd32(record + 16) & 0xffff;
        if (32 + qwc * 16 > limit) return *error = "packet past the end", false;
        if (!vif.Run(record + 32, qwc, false)) return *error = vif.Error(), false;
        return true;
    }
    const uint8_t* base = record + 16;
    const uint32_t entries = Rd32(base);
    if (strm && (strmLimit < 16 || Rd32(strm) != 0x4d525453)) strm = nullptr;
    const uint32_t strmCount = strm ? Rd32(strm + 4) : 0, strmBase = strm ? Rd32(strm + 8) : 0;
    for (uint32_t i = 0; i < entries; ++i) {
        if (24 + size_t(i) * 8 + 8 > limit) return *error = "chain entry past the end", false;
        const uint32_t tag = Rd32(base + 8 + i * 8), addr = Rd32(base + 12 + i * 8);
        const size_t qwc = tag & 0xffff;
        if (16 + size_t(addr) + qwc * 16 > limit) return *error = "chain data past the end", false;
        auto start = vif.onStart;
        vif.onStart = nullptr;
        bool sent = false;
        if (strm && i < strmCount && 16 + size_t(i) * 8 + 8 <= strmLimit) {
            const uint32_t ctag = Rd32(strm + 16 + i * 8), caddr = Rd32(strm + 20 + i * 8);
            const size_t cq = ctag & 0xffff;
            if (size_t(strmBase) + caddr + cq * 16 <= strmLimit) {
                vif.Run(strm + strmBase + caddr, cq, false);
                sent = true;
            }
        }
        if (!sent) vif.Run(white.data(), 16, false);
        vif.onStart = start;
        if (!vif.Run(base + addr, qwc, false)) return *error = vif.Error(), false;
    }
    return true;
}

bool FeedSkinnedRecord(MMI::Vif1& vif, const uint8_t* vertices, size_t vertexBytes, const uint8_t* commands,
                       size_t commandBytes, const float (*bones)[16], int boneCount, std::string* error) {
    MMI::SkinOutput so;
    const uint64_t codes = uint64_t(0x14000000u) | uint64_t(0x01000104u) << 32;
    if (!MMI::PS2SkinMesh(vertices, vertexBytes, commands, commandBytes, bones, boneCount, codes, &so))
        return *error = "skin: " + so.error, false;
    for (const auto& pk : so.packets)
        if (!vif.Run(pk.data() + 16, (pk.size() - 16) / 16, false)) return *error = vif.Error(), false;
    return true;
}

}  // namespace fsw::testref

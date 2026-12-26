#include "import/gpu_mesh.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <ranges>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>

#include "import/xbox/vertex.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
constexpr uint32_t kUvs = 15u << kFvfUvShift, kNoMap = 0xffffffff;
constexpr unsigned kNoCode = 3;  // the codec's scale 0

// Writes one attribute after the other
struct Writer {
    uint8_t* p;

    void add(const void* data, size_t bytes) { std::memcpy(p, data, bytes), p += bytes; }
    void position(const Float3& v, bool packed, float scale) {
        if (!packed) return add(v.data(), 12);
        // The shorts of the file (PackedPosition). The lowest one would come out as the one above it on the GPU, where
        // both ends stand for the same number.
        int16_t s[4] = {};
        for (size_t i = 0; i < 3; ++i) s[i] = int16_t(std::clamp(std::lround((v[i] / scale - 1.0f) * 0.5f), -32767l, 32767l));
        add(s, 8);
    }
    void direction(const Float3& v, bool packed) {
        if (!packed) return add(v.data(), 12);
        uint8_t b[4] = {};
        for (size_t i = 0; i < 3; ++i) b[i] = uint8_t(std::clamp(std::lround((v[i] + 1.0f) * 127.5f), 0l, 255l));
        add(b, 4);
    }
    void colour(uint32_t rgba) {
        const uint32_t argb = (rgba & 0xff00ff00) | (rgba & 0xff) << 16 | (rgba >> 16 & 0xff);
        add(&argb, 4);
    }
    void uv(const Float2& v, bool packed, unsigned code) {
        if (!packed) return add(v.data(), 8);
        const auto codec = PackedUvCodec(code);
        int16_t s[2];
        for (size_t i = 0; i < 2; ++i)
            s[i] = int16_t(codec.scale > 0.0f ? std::clamp(std::lround((v[i] - codec.bias) / codec.scale), -32768l, 32767l) : 0);
        add(s, 4);
    }
    void weights(const SkinInfluence* skin, size_t count) {
        uint8_t b[4] = {};
        for (size_t i = 0; i < count * 2; ++i) b[i] = uint8_t(std::lround(skin[i / 2].weight[i & 1] * 255.0f));
        add(b, 4);
    }
    void bones(const SkinInfluence& skin) {
        const uint8_t b[4] = {skin.bone[0], skin.bone[1], skin.bone[2], 0};
        add(b, 4);
    }
};

// The smallest range the positions fit in: a selector of PositionScale
bool PositionCode(const Geometry& g, uint32_t& code) {
    float most = 0;
    const auto look = [&](const Float3& v) { for (float f : v) most = std::max(most, std::fabs(f)); };
    for (const auto& v : g.position) look(v);
    for (const auto& f : g.face)
        for (const auto& point : f) look(point.position);
    for (code = 0; code < 16; ++code)
        if (most <= PackedPosition(32767, PositionScale(code))) return true;
    return false;
}
// The same for a UV set. A texture repeats: whole numbers may go.
bool UvCode(std::vector<Float2>& uv, unsigned& code) {
    Float2 low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
    for (const auto& v : uv)
        for (size_t i = 0; i < 2; ++i) low[i] = std::min(low[i], v[i]), high[i] = std::max(high[i], v[i]);
    if (uv.empty()) return code = 2, true;
    if (low[0] >= 0 && low[1] >= 0 && high[0] <= 1 && high[1] <= 1) return code = 2, true;
    code = 1;
    for (size_t i = 0; i < 2; ++i) {
        if (low[i] >= -16 && high[i] <= 16) continue;
        const float move = std::round((low[i] + high[i]) / 2);
        if (low[i] - move < -16 || high[i] - move > 16) return false;
        for (auto& v : uv) v[i] -= move;
    }
    return true;
}
// A texture stage that needs no UVs reads those of the first one; its own set goes when no other stage reads it.
void ShareUv(Geometry& g, size_t stage, uint32_t& codec) {
    if (!stage || stage >= g.stageUv.size() || g.stageUv[stage] == g.stageUv[0]) return;
    const uint8_t set = std::exchange(g.stageUv[stage], g.stageUv[0]);
    codec = (codec & ~(3u << 2 * stage)) | (codec & 3) << 2 * stage;
    if (std::ranges::find(g.stageUv, set) != g.stageUv.end()) return;
    g.uv.erase(g.uv.begin() + set);
    for (uint8_t& s : g.stageUv) s = uint8_t(s - (s > set));
}

// The draws of things that stay where they are. Each has a few triangles and most have a material in common with their
// neighbours: their vertices are written into the world, sorted by what a draw is set up with and then by place, so that
// the renderer can draw those it sees with one call (Device::Add). The positions stay floats: packed ones would have a
// range of their own in every part of a level.
class StillMeshes {
    static constexpr size_t kMost = 128;  // triangles. A draw of more is worth its setup, and would only take memory here.

    struct Piece {
        uint32_t descriptor, object;
        int32_t material;
        uint32_t format, map, codec;
        uint32_t spot;
        auto setup() const { return std::tuple(material, format, map); }
        auto key() const { return std::tuple(material, format, map, spot, object, descriptor); }
    };

public:
    StillMeshes(const WldPak& pak, const GpuMeshOptions& options, GpuMeshes& out) : m_pak(pak), m_options(options), m_out(out) {}

    // Takes a descriptor over, or leaves it to the others
    bool take(uint32_t d, Geometry& g, uint32_t codec) {
        if (d >= m_options.still.size() || m_options.still[d].material < 0 || g.format & (kFvfShadow | kFvfSkin | kFvfPosition4)) return false;
        if (g.triangles.empty() || g.triangles.size() / 3 > kMost) return false;
        const GpuStill& still = m_options.still[d];
        for (int a = 0; a < 3; ++a)  // neither larger nor smaller than its vertices say
            for (int b = 0; b <= a; ++b) {
                float dot = 0;
                for (int i = 0; i < 3; ++i) dot += still.rest[i][a] * still.rest[i][b];
                if (!(std::fabs(dot - (a == b ? 1.0f : 0.0f)) < 1e-3f)) return false;
            }
        float low[3] = {INFINITY, INFINITY, INFINITY}, high[3] = {-INFINITY, -INFINITY, -INFINITY};
        for (uint32_t v : g.triangles) {
            const Float3 at = Place(still, g.position[v]);
            for (size_t i = 0; i < 3; ++i) {
                if (!std::isfinite(at[i])) return false;
                low[i] = std::min(low[i], at[i]), high[i] = std::max(high[i], at[i]);
            }
        }
        Piece p{d, still.object, still.material, 0, 0, codec, Spot((low[0] + high[0]) / 2, (low[2] + high[2]) / 2)};
        p.format = Format(g, p.map);
        if (m_options.pack) {
            if (p.format & kFvfNormal) p.format |= kFvfPackedNormal;
            std::vector<unsigned> codes(g.uv.size());
            bool all = !g.uv.empty();
            for (size_t s = 0; s < g.uv.size(); ++s) all = UvCode(g.uv[s], codes[s]) && all;
            if (all) {  // of all with this setup: the finer range only when it is enough for each
                p.format |= kFvfPackedUv;
                auto& common = m_codes.try_emplace(p.setup(), codes).first->second;
                for (size_t s = 0; s < codes.size(); ++s) common[s] = std::min(common[s], codes[s]);
            }
        }
        m_pieces.push_back(p);
        return true;
    }

    bool write(std::string* error) {
        std::ranges::sort(m_pieces, [](const Piece& a, const Piece& b) { return a.key() < b.key(); });
        std::map<uint32_t, int32_t> places;  // by object
        std::unordered_map<std::string, uint16_t> known;  // the vertices of the stream
        const Piece* last = nullptr;
        Geometry g;
        for (const Piece& p : m_pieces) {
            if (!ReadGeometry(m_pak, p.descriptor, false, g, error)) return false;
            const GpuStill& still = m_options.still[p.descriptor];
            uint32_t codec = p.codec;
            if (p.descriptor < m_options.flat.size() && m_options.flat[p.descriptor] >= 0) ShareUv(g, size_t(m_options.flat[p.descriptor]), codec);
            const uint32_t stride = VertexStride(p.format, p.map);
            if (!last || p.setup() != last->setup() || known.size() + g.triangles.size() > 0xffff) {
                m_out.vertices.resize((m_out.vertices.size() + GpuMeshes::kAlign - 1) & ~size_t(GpuMeshes::kAlign - 1));
                m_out.streams.push_back({p.format, p.map, stride, 0, uint32_t(m_out.vertices.size())});
                known.clear();
            }
            last = &p;
            const auto [place, added] = places.emplace(p.object, int32_t(m_out.places.size()));
            if (added) std::memcpy(m_out.places.emplace_back().rest, still.rest, sizeof still.rest);
            const auto turned = [&](const Float3& v) {
                Float3 to;
                for (size_t i = 0; i < 3; ++i) to[i] = still.rest[i][0] * v[0] + still.rest[i][1] * v[1] + still.rest[i][2] * v[2];
                return to;
            };
            const bool uvs = p.format & kFvfPackedUv;
            std::vector<unsigned> codes(g.uv.size(), kNoCode);
            if (uvs) {
                for (size_t s = 0; s < g.uv.size(); ++s) UvCode(g.uv[s], codes[s]);
                codes = m_codes[p.setup()];
            }
            if (m_options.pack) {
                codec &= ~0xffffu;
                for (size_t i = 0; i < g.stageUv.size(); ++i) codec |= codes[g.stageUv[i]] << 2 * i;
                codec &= ~0xf0000u;  // nothing reads the range of positions that are floats
            }
            GpuDraw& draw = m_out.draws[p.descriptor];
            draw = {{int32_t(m_out.streams.size()) - 1, -1}, 0, uint32_t(m_out.indices.size()), uint32_t(g.triangles.size()), codec, place->second};
            for (uint32_t v : g.triangles) {
                std::string vertex(stride, '\0');
                Writer w{reinterpret_cast<uint8_t*>(vertex.data())};
                w.position(Place(still, g.position[v]), false, 0);
                if (p.format & kFvfNormal) w.direction(turned(g.normal[v]), p.format & kFvfPackedNormal);
                if (p.format & kFvfDiffuse) w.colour(g.diffuse[v]);
                if (p.format & kFvfLight) w.colour(g.light[v]);
                for (size_t s = 0; s < g.uv.size(); ++s) w.uv(g.uv[s][v], uvs, codes[s]);
                for (uint32_t b = 0; b < (p.format >> kFvfBasisShift & 3); ++b) w.direction(turned((b ? g.binormal : g.tangent)[v]), false);
                const auto [index, fresh] = known.emplace(vertex, uint16_t(known.size()));
                if (fresh) m_out.vertices.insert(m_out.vertices.end(), vertex.begin(), vertex.end());
                m_out.indices.push_back(index->second);
            }
            draw.vertices = m_out.streams.back().count = uint32_t(known.size());
        }
        return true;
    }

private:
    static Float3 Place(const GpuStill& still, const Float3& v) {
        Float3 to;
        for (size_t i = 0; i < 3; ++i) to[i] = still.rest[i][0] * v[0] + still.rest[i][1] * v[1] + still.rest[i][2] * v[2] + still.rest[i][3];
        return to;
    }
    // Along a curve that fills the ground, so that neighbours follow each other
    static uint32_t Spot(float x, float z) {
        uint32_t spot = 0;
        const float at[2] = {x, z};
        for (int axis = 0; axis < 2; ++axis) {
            const auto v = uint32_t(std::clamp((at[axis] + 2048.0f) * 16.0f, 0.0f, 65535.0f));
            for (int b = 0; b < 16; ++b) spot |= (v >> b & 1) << (2 * b + axis);
        }
        return spot;
    }
    // One stream with what an object had of its own (light, the lightmap's UVs) behind the rest
    uint32_t Format(const Geometry& g, uint32_t& map) const {
        map = kNoMap;
        for (size_t i = 0; i < g.stageUv.size(); ++i) map = (map & ~(15u << 4 * i)) | uint32_t(g.stageUv[i]) << 4 * i;
        uint32_t f = g.format & ~(kUvs | kFvfPackedPosition | kFvfPackedNormal | kFvfPackedUv);
        if (!m_options.vectors) f &= ~(3u << kFvfBasisShift);
        if (g.instanceData != ~0u) f |= g.instanceFormat & kFvfLight;
        return f | uint32_t(g.stageUv.size()) << kFvfUvShift;
    }

    const WldPak& m_pak;
    const GpuMeshOptions& m_options;
    GpuMeshes& m_out;
    std::vector<Piece> m_pieces;
    std::map<std::tuple<int32_t, uint32_t, uint32_t>, std::vector<unsigned>> m_codes;  // of the packed UV sets
};
}  // namespace

int CountUvSets(uint32_t format, uint32_t uvMap) {
    uint32_t sets = 0;
    for (uint32_t i = 0; i < (format >> kFvfUvShift & 15); ++i) sets |= 1u << (uvMap >> 4 * i & 15);
    return std::popcount(sets);
}

uint32_t VertexStride(uint32_t format, uint32_t uvMap) {
    uint32_t stride = 0;
    ForEachAttribute(format, uvMap, [&](int, fsw::gpu::Attribute, int bytes) { stride += uint32_t(bytes); });
    return stride;
}

bool BuildMeshes(const WldPak& pak, GpuMeshes& out, const GpuMeshOptions& options, std::string* error) {
    out = {};
    const uint32_t count = pak.count(ZERO_RENDER_DESCRIPTOR);
    // By the place in the pak, the format, the UV map and the number of vertices
    struct Known { int32_t stream; uint32_t codec; };
    std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, bool>, Known> streams;
    std::unordered_multimap<size_t, std::pair<uint32_t, uint32_t>> lists;
    StillMeshes still(pak, options, out);
    Geometry g;
    for (uint32_t d = 0; d < count; ++d) {
        const auto fail = [&](const std::string& what) {
            if (error) *error = "render descriptor " + std::to_string(d) + ": " + what;
            return false;
        };
        std::string what;
        if (!ReadGeometry(pak, d, false, g, &what)) return fail(what);
        GpuDraw draw{{-1, -1}, uint32_t(g.size()), 0, 0, U32(pak.record(ZERO_RENDER_DESCRIPTOR, d), 0x20), -1};
        if (d < options.flat.size() && options.flat[d] >= 0) ShareUv(g, size_t(options.flat[d]), draw.codec);
        if (still.take(d, g, draw.codec)) {
            out.draws.push_back(draw);
            continue;
        }
        const auto vertices = uint32_t(g.size());
        const bool pack = options.pack && !(d < options.keep.size() && options.keep[d]);
        const bool instance = g.instanceData != ~0u;
        const size_t own = instance && (g.instanceFormat & kUvs) ? 1 : 0;  // the lightmap's UV set
        const size_t sets = g.uv.size() - own, stages = g.stageUv.size() - own;
        // Each stage has a code of its own for the packed coordinates; stages that read the same set have the same
        std::vector<unsigned> codes(g.uv.size(), kNoCode);
        for (size_t i = 0; i < g.stageUv.size(); ++i) codes[g.stageUv[i]] = draw.codec >> 2 * i & 3;
        uint32_t position = draw.codec >> 16 & 15;
        uint32_t map = kNoMap;
        for (size_t i = 0; i < stages; ++i) map = (map & ~(15u << 4 * i)) | uint32_t(g.stageUv[i]) << 4 * i;
        if (!options.vectors && !(g.format & kFvfShadow)) g.format &= ~(3u << kFvfBasisShift);

        const auto stream = [&](int slot, uint32_t place, uint32_t format, uint32_t uvMap, size_t firstSet, size_t setCount, auto write) {
            const auto key = std::make_tuple(place, format, uvMap, vertices, pack);
            auto known = streams.find(key);
            if (known == streams.end()) {
                uint32_t codec = 0;
                if (pack) {  // what has no codes yet gets its own; the codec of a stream has them by its sets
                    if (!(format & (kFvfPackedPosition | kFvfPosition4 | kFvfNoPosition)) && PositionCode(g, position)) format |= kFvfPackedPosition;
                    if (format & kFvfNormal) format |= kFvfPackedNormal;
                    if (setCount && !(format & kFvfPackedUv)) {
                        std::vector<unsigned> found(setCount);
                        bool all = true;
                        for (size_t s = 0; s < setCount; ++s) all = UvCode(g.uv[firstSet + s], found[s]) && all;
                        if (all) format |= kFvfPackedUv, std::ranges::copy(found, codes.begin() + ptrdiff_t(firstSet));
                    }
                }
                for (size_t s = 0; s < setCount; ++s) codec |= codes[firstSet + s] << 2 * s;
                codec |= position << 16;
                GpuStream made{format, uvMap, VertexStride(format, uvMap), vertices, uint32_t(out.vertices.size())};
                out.vertices.resize(out.vertices.size() + ((size_t(made.stride) * vertices + GpuMeshes::kAlign - 1) & ~size_t(GpuMeshes::kAlign - 1)));
                Writer w{out.vertices.data() + made.at};
                for (uint32_t i = 0; i < vertices; ++i) write(w, i, format);
                known = streams.emplace(key, Known{int32_t(out.streams.size()), codec}).first;
                out.streams.push_back(made);
            }
            for (size_t s = 0; s < setCount; ++s) codes[firstSet + s] = known->second.codec >> 2 * s & 3;
            if (!(format & kFvfNoPosition)) position = known->second.codec >> 16;
            draw.stream[slot] = known->second.stream;
        };
        if (instance)
            stream(0, g.instanceData, g.instanceFormat, own ? 0xfffffff0 : kNoMap, sets, own, [&](Writer& w, uint32_t i, uint32_t format) {
                if (format & kFvfLight) w.colour(g.light[i]);
                if (own) w.uv(g.uv.back()[i], format & kFvfPackedUv, codes.back());
            });
        // The number of UV sets of a format is that of the stages
        stream(instance, g.vertexData, (g.format & ~kUvs) | uint32_t(stages) << kFvfUvShift, map, 0, sets, [&](Writer& w, uint32_t i, uint32_t format) {
            const bool packed = format & kFvfPackedPosition;
            const float scale = PositionScale(position);
            w.position(g.position[i], packed, scale);
            if (format & kFvfPosition4) w.p += 4;
            if (format & kFvfShadow) {
                for (const auto& corner : g.face[i]) w.position(corner.position, packed, scale);
                const SkinInfluence skin[3] = {g.skin[i], g.face[i][0].skin, g.face[i][1].skin};
                w.weights(skin, 2);
                w.weights(skin + 2, 1);
                for (const auto& s : skin) w.bones(s);
                return;
            }
            if (format & kFvfSkin) w.weights(&g.skin[i], 1), w.bones(g.skin[i]);
            if (format & kFvfNormal) w.direction(g.normal[i], format & kFvfPackedNormal);
            if (format & kFvfDiffuse) w.colour(g.diffuse[i]);
            if (format & kFvfLight) w.colour(g.light[i]);
            for (size_t s = 0; s < sets; ++s) w.uv(g.uv[s][i], format & kFvfPackedUv, codes[s]);
            for (uint32_t v = 0; v < (format >> kFvfBasisShift & 3); ++v) w.direction((v ? g.binormal : g.tangent)[i], packed);
        });
        if (pack) {
            draw.codec = (draw.codec & ~0xfffffu) | position << 16;
            for (size_t i = 0; i < g.stageUv.size(); ++i) draw.codec |= codes[g.stageUv[i]] << 2 * i;
        }

        if (std::ranges::equal(g.triangles, std::views::iota(uint32_t(0), uint32_t(g.triangles.size())))) {
            draw.vertices = uint32_t(g.triangles.size());  // vertices behind the last triangle are nobody's
        } else {
            if (std::ranges::any_of(g.triangles, [](uint32_t i) { return i > 0xffff; })) return fail("more vertices than an index can name");
            const std::vector<uint16_t> list(g.triangles.begin(), g.triangles.end());
            const size_t hash = std::hash<std::string_view>()({reinterpret_cast<const char*>(list.data()), list.size() * 2});
            draw.indices = uint32_t(list.size());
            draw.first = uint32_t(out.indices.size());
            const auto [from, to] = lists.equal_range(hash);
            for (auto i = from; i != to; ++i)
                if (i->second.second == draw.indices && std::equal(list.begin(), list.end(), out.indices.begin() + i->second.first)) draw.first = i->second.first;
            if (draw.first == out.indices.size()) {
                lists.emplace(hash, std::pair(draw.first, draw.indices));
                out.indices.insert(out.indices.end(), list.begin(), list.end());
            }
        }
        out.draws.push_back(draw);
    }
    return still.write(error);
}
}  // namespace fswth::import

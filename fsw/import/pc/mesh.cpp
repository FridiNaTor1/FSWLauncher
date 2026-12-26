#include "import/pc/mesh.h"
#include "import/xbox/vertex.h"
#ifndef __vita__
#include "prepared/level.h"
#endif
#include <bit>
#include <cmath>

namespace fsw::pc {
namespace {
uint16_t half(const uint8_t* p) { return p[0] | (p[1] << 8); }
uint32_t word(Bytes data, size_t pos) {
    auto p = data.data() + pos;
    return half(p) | uint32_t(half(p + 2)) << 16;
}

bool position(Bytes data, float* out, bool packed, unsigned selectors) {
    // Xbox descriptors store the power-of-two range in the second selector
    // byte. Map signed endpoints to +/-range, as for the compressed UVs.
    if (packed) {
        if (data.size() < 6) return false;
        const float scale = import::xbox::PositionScale(selectors >> 8);
        for (int i = 0; i < 3; ++i) out[i] = import::xbox::PackedPosition(int16_t(half(data.data() + 2 * i)), scale);
        return true;
    }
    if (data.size() < 12) return false;
    for (int i = 0; i < 3; ++i) {
        out[i] = std::bit_cast<float>(word(data, i * 4));
        if (!std::isfinite(out[i])) return false;
    }
    return true;
}

// 0x104647c0 uses the two-bit selector per coordinate set with the
// (scale, bias) pairs at 0x10680b84.
bool uv(Bytes data, unsigned flags, float* out) {
    if (data.size() < 4) return false;
    const auto [scale, bias] = import::xbox::PackedUvCodec(flags);
    for (int i = 0; i < 2; ++i) out[i] = int16_t(half(data.data() + 2 * i)) * scale + bias;
    return true;
}

// 0x10464680 expands the reserved magenta vertex colour to white.
uint32_t colour(Bytes data, bool diffuse = false) {
    unsigned g = data[0] == 255 && data[1] == 0 && data[2] == 255 ? 255 : data[1];
    // D3D diffuse is a normalised multiplier. The native mesh pipeline
    // uses 128 for unity. Baked secondary lighting is additive.
    auto channel = [diffuse](unsigned c) { return diffuse ? (c + 1) / 2 : c; };
    return channel(data[0]) | (channel(g) << 8) | (channel(data[2]) << 16) |
           (((unsigned(data.size() == 3 ? 255 : data[3]) + 1) / 2) << 24);
}

void skin(render::MeshVertex& v, const uint8_t* weights, const uint8_t* bones) {
    v.flags = 3 << 8;
    v.weights[0] = weights[0] / 255.f;
    v.weights[1] = weights[1] / 255.f;
    for (int i = 0; i < 3; ++i) v.bones[i] = bones[i];
}

// The two extra points in shadow faces have their own three-bone blends (0x104648f0).
bool vertex(Bytes src, uint32_t format, unsigned selectors, Draw& draw, size_t index, bool palette) {
    auto& v = draw.geometry.vertices[index];
    const bool packed = format & 0x40000;
    const size_t point = packed ? 6 : 12;
    if (!position(src, v.pos, packed, selectors)) return false;
    src = src.subspan(point);
    if ((format & ~0x40000u) == 0x20080) {
        if (src.size() != 2 * point + 15) return false;
        auto& adjacent = draw.adjacent[index];
        if (!position(src, adjacent[0].pos, packed, selectors) ||
            !position(src.subspan(point), adjacent[1].pos, packed, selectors)) return false;
        auto* p = src.data() + 2 * point;
        skin(v, p, p + 6);
        skin(adjacent[0], p + 2, p + 9);
        skin(adjacent[1], p + 4, p + 12);
        return true;
    }
    if (format & 2) {
        if (src.size() < 5) return false;
        skin(v, src.data(), src.data() + 2);
        src = src.subspan(5);
    }
    if (format & 4) {
        if (src.size() < 3 || !(format & 0x80000)) return false;
        for (int i = 0; i < 3; ++i) v.normal[i] = import::xbox::PackedNormal(src[i]);
        src = src.subspan(3);
    }
    for (unsigned bit : {16u, 32u}) {
        if (!(format & bit)) continue;
        const size_t bytes = packed ? 3 : 4;
        if (src.size() < bytes) return false;
        if (bit == 16 && palette) {
            // ZeroPaletteMesh::SkinPrim: the alpha byte is the palette index, the colour's alpha is 0xff
            if (bytes != 4) return false;
            const uint8_t opaque[4] = {src[0], src[1], src[2], 255};
            draw.colours.rgba[index] = colour(Bytes(opaque, 4), true);
            v.flags = 1 << 8;
            v.weights[0] = 1.f;
            v.bones[0] = src[3];
        } else {
            (bit == 16 ? draw.colours.rgba : draw.secondary)[index] = colour(src.first(bytes), bit == 16);
        }
        src = src.subspan(bytes);
    }
    const unsigned sets = (format >> 8) & 15;
    if (sets > 3) return false;
    for (unsigned i = 0; i < sets; ++i) {
        if (!(format & (0x1000000u << i)) ||
            !uv(src, selectors >> (2 * i), i == 2 ? v.uvLightmap : &v.uv[2 * i])) return false;
        src = src.subspan(4);
    }
    // Additional trailing attribute on the non-shadow 0x80 streams.
    // The shared vertex layout has no consumer for those twelve bytes.
    return src.size() == (packed && (format & 0x80) ? 12u : 0u);
}

Bytes stream(const Pak& pak, Bytes cookie, int slot, unsigned n) {
    auto vb = pak.resolve(word(cookie, 56 + slot * 4), 48);
    if (vb.empty()) return {};
    uint32_t stride = word(cookie, 28 + slot * 12);
    uint64_t start = uint64_t(word(vb, 32)) + word(cookie, 32 + slot * 12);
    auto data = pak.textures();
    if (start > data.size() || uint64_t(stride) * n > data.size() - start ||
        uint64_t(stride) * n > word(vb, 20)) return {};
    return data.subspan(start, size_t(stride) * n);
}
}  // namespace

// The render descriptor names a cookie with one packed stream, or a
// per-instance colour/UV stream followed by shared vertices (0x104649d0).
bool decodeDraw(const Pak& pak, uint32_t descriptor, Draw& draw, bool lightmapped, bool palette) {
#ifndef __vita__
    if (auto* level = prepared::current(pak); level && level->draw(draw)) return true;
#endif
    auto desc = pak.record(Pak::Descriptor, descriptor);
    if (desc.size() != 40) return false;
    auto cookie = pak.resolve(word(desc, 36), 72);
    if (cookie.empty()) return false;
    const auto n = word(desc, 24) & 0x1ffff, streams = word(cookie, 16);
    if (streams != 1 && streams != 2) return false;
    const auto format = word(cookie, 48 + 4 * (streams - 1));
    const auto stride = word(cookie, 28 + 12 * (streams - 1));
    const auto extraFormat = streams == 2 ? word(cookie, 48) : 0x10000;
    auto vertices = stream(pak, cookie, streams - 1, n);
    auto extra = stream(pak, cookie, 0, n);
    if (!stride || vertices.empty()) return false;
    const size_t extraStride = extraFormat == 0x210020 && (format & 0x40000) ? 3 : 4;
    if (extraFormat != 0x10000 && (extra.size() != size_t(n) * extraStride ||
        (extraFormat != 0x210020 && extraFormat != 0x1010100))) return false;
    // a palette draw needs its index byte (a full diffuse colour) and has no blend weights of its own
    if (palette && (!(format & 16) || (format & 0x40000) || (format & 2) || (format & ~0x40000u) == 0x20080)) return false;
    auto& geom = draw.geometry;
    geom.skinned = palette || (format & 2) || (format & ~0x40000u) == 0x20080;
    geom.vertices.assign(n, {});
    geom.indices.clear();
    geom.runs.clear();
    draw.lines.clear();
    draw.adjacent.resize((format & ~0x40000u) == 0x20080 ? n : 0);
    draw.colours.rgba.assign(n, 0x80808080);
    draw.secondary.assign((format & 32) || extraFormat == 0x210020 ? n : 0, 0);
    const auto selectors = half(desc.data() + 32);
    for (size_t i = 0; i < n; ++i) {
        if (!vertex(vertices.subspan(i * stride, stride), format, selectors, draw, i, palette)) return false;
        if (extraFormat == 0x210020) draw.secondary[i] = colour(extra.subspan(i * extraStride, extraStride));
        if (!draw.secondary.empty()) {
            auto& diffuse = draw.colours.rgba[i];
            const auto light = draw.secondary[i];
            auto lit = [&](int shift) {
                return (((diffuse >> shift) & 255) * ((light >> shift) & 255) + 64) >> 7;
            };
            diffuse = lit(0) | lit(8) << 8 | lit(16) << 16 | (light & 0xff000000);
        }
        // 0x104649d0 appends the instance UV after all shared sets.
        // With a single stream the last set is already the lightmap.
        if (lightmapped && streams == 1 && ((format >> 8) & 15) == 2) {
            auto& v = geom.vertices[i];
            v.uvLightmap[0] = v.uv[2];
            v.uvLightmap[1] = v.uv[3];
        }
        if (extraFormat == 0x1010100 &&
            !uv(extra.subspan(i * 4), selectors >> (2 * ((format >> 8) & 15)), geom.vertices[i].uvLightmap)) return false;
    }
    const auto type = word(cookie, 4);
    const auto ib = word(cookie, 20);
    auto indices = pak.resolve(ib, 12);
    unsigned count = n;
    Bytes list;
    if (ib) {
        if (indices.empty()) return false;
        count = half(indices.data() + 4);
        list = pak.resolve(word(indices, 0), size_t(count) * 2);
        if (list.empty()) return false;
    }
    if (type != 2 && type != 5 && type != 6) return false;
    if (type == 5) {
        const auto triangles = word(cookie, 8);
        if (triangles > count / 3) return false;
        count = 3 * triangles;  // non-indexed buffers can have unused trailing vertices
    }
    uint32_t a = 0, b = 0;
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t c = ib ? half(list.data() + i * 2) : i;
        if (c >= n) return false;
        if (type == 2) draw.lines.push_back(c);
        else if (type == 5) geom.indices.push_back(c);
        else if (i >= 2 && a != b && a != c && b != c) {
            geom.indices.push_back(i & 1 ? b : a);
            geom.indices.push_back(i & 1 ? a : b);
            geom.indices.push_back(c);
        }
        a = b;
        b = c;
    }
    if (geom.indices.size() % 3 || draw.lines.size() % 2) return false;
    if (!geom.indices.empty()) geom.runs.push_back({0, uint32_t(geom.indices.size()), true});
    return true;
}
void compactDraw(Draw& draw) {
    auto& g = draw.geometry;
    if (!draw.adjacent.empty() || g.vertices.empty()) return;
    constexpr uint32_t unused = ~0u;
    std::vector<uint32_t> map(g.vertices.size(), unused);
    uint32_t next = 0;
    for (auto* list : {&g.indices, &draw.lines})
        for (uint32_t& v : *list) {
            if (map[v] == unused) map[v] = next++;
            v = map[v];
        }
    if (next == g.vertices.size()) {
        bool identity = true;
        for (uint32_t v = 0; v < next && identity; ++v) identity = map[v] == v;
        if (identity) return;
    }
    auto pick = [&](auto& values) {
        if (values.size() != map.size()) return;
        std::remove_reference_t<decltype(values)> kept(next);
        for (size_t v = 0; v < map.size(); ++v)
            if (map[v] != unused) kept[map[v]] = values[v];
        values = std::move(kept);
    };
    pick(g.vertices);
    pick(draw.colours.rgba);
    pick(draw.secondary);
    g.indices.shrink_to_fit();
}
}  // namespace fsw::pc

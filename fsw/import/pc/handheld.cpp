#include "import/pc/handheld.h"
#include "import/pc/pak.h"
#include "scene/mesh_bounds.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace fsw::pc::handheld {
bool Reader::begin(const Pak& pak) {
    Header h;
    // The draw flags are additive. FSM1 through FSM4 precede the
    // omitted-body table. FSM5 has the table but no Xbox boxes.
    constexpr uint32_t first = 0x314d5346, bodies = 0x354d5346;
    if (!file.read(reinterpret_cast<char*>(&h), sizeof h) || h.magic < first || h.magic > Header{}.magic ||
        (h.magic & 0xffffff) != (first & 0xffffff) ||
        h.materials != pak.count(Pak::Material) || h.descriptors != pak.count(Pak::Descriptor) ||
        h.meshes != pak.count(Pak::Mesh) + pak.count(Pak::SkinMesh) + pak.count(Pak::SkinMeshPC)) return false;
    extrude = gpuExtrusion && preparedShadows && !pak.xbox();
    known.clear();
    boxes.clear();
    materials.resize(h.materials);
    if (!file.read(reinterpret_cast<char*>(materials.data()), h.materials) ||
        std::any_of(materials.begin(), materials.end(), [](unsigned m) { return m > EnvironmentLightmap; })) return false;
    if (h.magic < bodies) omitted.assign(h.meshes, 0);
    else if (!bodyTable(h.meshes)) return false;
    constexpr uint32_t walls = 0x364d5346;
    return h.magic < walls || !pak.xbox() || boxTable();
}

bool Reader::boxTable() {
    uint32_t count;
    if (!file.read(reinterpret_cast<char*>(&count), sizeof count) || count > maxDrawBoxes) return false;
    boxes.resize(count);
    if (count && !file.read(reinterpret_cast<char*>(boxes.data()), count * sizeof(DrawBox))) return false;
    for (const auto& b : boxes) {
        if (!(std::abs(b.x) <= 4096 && std::abs(b.z) <= 4096 && b.top > 0 && b.top <= 24 &&
              b.halfX > 0 && b.halfX <= 512 && b.halfZ > 0 && b.halfZ <= 512)) return false;
    }
    return true;
}

// A short table follows the materials. Only a near body with a
// verified substitute and no other users may omit its vertex data.
bool Reader::bodyTable(uint32_t meshes) {
    uint32_t count;
    if (!file.read(reinterpret_cast<char*>(&count), sizeof count) || count > meshes) return false;
    omitted.assign(meshes, 0);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t row[2];
        if (!file.read(reinterpret_cast<char*>(&row), sizeof row) || row[0] >= meshes ||
            omitted[row[0]] || !row[1] || row[1] % 3) return false;
        omitted[row[0]] = row[1];
    }
    return true;
}

namespace {
// Consume a complete, size-checked payload with no alignment assumption.
struct Payload {
    const uint8_t* at;
    template<class T> void operator()(T& v) {
        std::memcpy(&v, at, sizeof v);
        at += sizeof v;
    }
    template<unsigned N> void coordinates(float* values, Coordinates encoding) {
        if (!encoding.scale) {
            std::memcpy(values, at, N * sizeof(float));
            at += N * sizeof(float);
        } else {
            int16_t packed[N];
            (*this)(packed);
            for (unsigned i = 0; i < N; ++i) values[i] = encoding.decode(packed[i]);
        }
    }
};

bool readShadow(Reader& reader, const DrawHeader& h, size_t bones,
                std::shared_ptr<const scene::ShadowVolumeGeometry>& output) {
    // The indexed renderer projects two endpoints per point. A corner
    // selects both the normal and its point, so it cannot refer to a
    // vertex outside the specified face.
    if (!bones || !h.vertices || h.vertices > 32768 || !h.geometry || h.geometry > UINT16_MAX / 3 ||
        !h.indices || h.indices > 3 * UINT16_MAX || h.indices % 3) return false;
    reader.bytes.resize(h.vertices * (sizeof(float[3]) + sizeof(Skin)) +
                        (3 * h.geometry + h.indices) * sizeof(uint16_t));
    if (!reader.file.read(reinterpret_cast<char*>(reader.bytes.data()), reader.bytes.size())) return false;
    Payload take{reader.bytes.data()};
    auto volume = std::make_shared<scene::ShadowVolumeGeometry>();
    volume->vertices.resize(h.vertices);
    for (auto& v : volume->vertices) {
        Skin s;
        take(v.pos);
        take(s);
        for (float p : v.pos) if (!std::isfinite(p)) return false;
        if (!s.count || s.count > 3 || !s.weights[0] ||
            (s.count == 1 && s.weights[0] != 255) || (s.count > 1 && !s.weights[1]) ||
            (s.count == 3 ? s.weights[0] + s.weights[1] >= 255 : s.weights[0] + s.weights[1] != 255)) return false;
        v.count = s.count;
        for (unsigned i = 0; i < v.count; ++i) {
            if (s.bones[i] >= bones) return false;
            v.bones[i] = s.bones[i];
            volume->boneCount = std::max(volume->boneCount, int(v.bones[i]) + 1);
        }
        v.weights[0] = s.weights[0] / 255.f;
        v.weights[1] = s.weights[1] / 255.f;
    }
    volume->faces.resize(h.geometry);
    for (auto& f : volume->faces) {
        uint16_t points[3];
        take(points);
        for (auto p : points) if (p >= h.vertices) return false;
        f = {points[0], points[1], points[2]};
    }
    // Each prepared index already selects one of a face's three corners.
    // Retain the original order. Larger volumes use the CPU endpoint path.
    using Stream = render::VolumeStream;
    auto& stream = volume->stream;
    if (reader.extrude && h.vertices <= Stream::capacity - Stream::firstPoint && h.indices <= 63996) {
        stream.corners.reserve(3 * h.geometry);
        stream.indices.reserve(h.indices);
        for (const auto& f : volume->faces) {
            const auto p = uint16_t(Stream::firstPoint + f.p);
            const auto q = uint16_t(Stream::firstPoint + f.q);
            const auto r = uint16_t(Stream::firstPoint + f.r);
            for (auto v : {p, q, r}) stream.corners.push_back({v, p, q, r});
        }
    }
    volume->triangles.resize(h.indices / 3);
    for (auto& t : volume->triangles) {
        uint16_t corners[3];
        take(corners);
        for (int k = 0; k < 3; ++k) {
            if (corners[k] >= h.geometry * 3) return false;
            if (!stream.corners.empty()) stream.indices.push_back(corners[k]);
            t.face[k] = corners[k] / 3;
            const auto& f = volume->faces[t.face[k]];
            t.v[k] = corners[k] % 3 == 0 ? f.p : corners[k] % 3 == 1 ? f.q : f.r;
        }
    }
    output = std::move(volume);
    return true;
}
}  // namespace

bool Reader::next(bool palette, size_t bones, std::shared_ptr<const scene::MeshGeometry>& geometry,
                  std::shared_ptr<const scene::MeshColours>& colours,
                  std::shared_ptr<const scene::ShadowVolumeGeometry>* shadow) {
    if (shadow) shadow->reset();
    geometry.reset();
    colours.reset();
    DrawHeader h;
    if (!file.read(reinterpret_cast<char*>(&h), sizeof h)) return false;
    if (h.flags == DrawHeader::Shadow)
        return !palette && shadow && readShadow(*this, h, bones, *shadow);
    if (!h.vertices) return !h.indices && !h.geometry && !h.flags;
    if (h.geometry > known.size() || h.vertices > UINT16_MAX || (h.flags & DrawHeader::Shadow) ||
        h.flags >= 2 * DrawHeader::Extrema || h.positionCode() > 16 ||
        ((h.flags & DrawHeader::HeadShadow) && (h.flags & DrawHeader::Skin)) ||
        (!(h.flags & DrawHeader::SecondUv) && h.uv(DrawHeader::Uv1).scale) ||
        (!(h.flags & DrawHeader::MapUv) && h.uv(DrawHeader::UvMap).scale)) return false;
    const bool skin = h.flags & DrawHeader::Skin;
    const bool extrema = h.flags & DrawHeader::Extrema;
    if (extrema && (skin || !h.indices)) return false;
    if ((skin && !bones) || (palette && !skin)) return false;
    if (h.geometry < known.size()) {
        geometry = known[h.geometry];
        if (h.indices || geometry->vertices.size() != h.vertices || geometry->skinned != skin ||
            (skin && size_t(geometry->requiredBones) > bones)) return false;
    } else {
        // A PC strip has at most 65535 source indices. Expansion gives
        // fewer than three times that many triangle-list entries.
        if (!h.indices || h.indices > 3 * UINT16_MAX || h.indices % 3) return false;
        const auto pos = h.position(), uv = h.uv(DrawHeader::Uv0);
        const auto second = h.uv(DrawHeader::Uv1), map = h.uv(DrawHeader::UvMap);
        const size_t stride = 3 * pos.bytes() + 2 * uv.bytes() + 4 +
            ((h.flags & DrawHeader::SecondUv) ? 2 * second.bytes() : 0) +
            ((h.flags & DrawHeader::MapUv) ? 2 * map.bytes() : 0) + (skin ? sizeof(Skin) : 0);
        bytes.resize(h.vertices * stride + h.indices * sizeof(uint16_t) +
                     (extrema ? sizeof(scene::MeshExtrema) : 0));
        if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;
        Payload take{bytes.data()};
        auto g = std::make_shared<scene::MeshGeometry>();
        g->skinned = skin;
        g->requiredBones = 0;
        g->vertices.resize(h.vertices);
        for (auto& v : g->vertices) {
            take.coordinates<3>(v.pos, pos);
            take.coordinates<2>(v.uv, uv);
            uint8_t normal[4];
            take(normal);
            if (normal[3] > 1) return false;
            for (unsigned k = 0; k < 3; ++k) {
                if (!std::isfinite(v.pos[k])) return false;
                if (normal[3]) v.normal[k] = (2 * normal[k]) / 255.f - 1.f;
            }
            if (h.flags & DrawHeader::SecondUv) take.coordinates<2>(v.uv + 2, second);
            if (h.flags & DrawHeader::MapUv) take.coordinates<2>(v.uvLightmap, map);
            for (float uv : v.uv) if (!std::isfinite(uv)) return false;
            for (float uv : v.uvLightmap) if (!std::isfinite(uv)) return false;
            if (skin) {
                Skin s;
                take(s);
                if (!s.count || s.count > 3 || (palette && s.count != 1)) return false;
                for (unsigned k = 0; k < s.count; ++k) {
                    if (s.bones[k] >= bones) return false;
                    v.bones[k] = s.bones[k];
                    g->requiredBones = std::max(g->requiredBones, int(s.bones[k]) + 1);
                }
                v.flags = uint32_t(s.count) << 8;
                v.weights[0] = s.weights[0] / 255.f;
                v.weights[1] = s.weights[1] / 255.f;
            }
        }
        g->indices.resize(h.indices);
        for (auto& index : g->indices) {
            uint16_t local;
            take(local);
            if (local >= h.vertices) return false;
            index = local;
        }
        if (extrema) {
            scene::MeshExtrema box;
            take(box);
            if (!box.apply(*g)) return false;
        }
        g->runs.push_back({0, h.indices, true});
        if (palette) g->measureParts(unsigned(bones));
        geometry = g;
        known.push_back(std::move(g));
    }
    auto c = std::make_shared<scene::MeshColours>();
    c->rgba.resize(h.flags & DrawHeader::OneColour ? 1 : h.vertices);
    if (!file.read(reinterpret_cast<char*>(c->rgba.data()), c->rgba.size() * 4)) return false;
    c->rgba.resize(h.vertices, c->rgba.front());
    colours = std::move(c);
    // Even when disabled, populate known for later references to the
    // same geometry. An empty result asks buildScene for the pak draw.
    if ((h.flags & DrawHeader::HeadShadow) && !preparedShadows) {
        geometry.reset();
        colours.reset();
    }
    return true;
}
}  // namespace fsw::pc::handheld

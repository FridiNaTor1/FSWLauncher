#include "import/pc/handheld.h"
#include "import/pc/pak.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace fsw::pc::handheld {
bool Reader::begin(const Pak& pak) {
    Header h;
    if (!file.read(reinterpret_cast<char*>(&h), sizeof h) || h.magic != Header{}.magic ||
        h.materials != pak.count(Pak::Material) || h.descriptors != pak.count(Pak::Descriptor) ||
        h.meshes != pak.count(Pak::Mesh) + pak.count(Pak::SkinMesh) + pak.count(Pak::SkinMeshPC)) return false;
    known.clear();
    materials.resize(h.materials);
    return file.read(reinterpret_cast<char*>(materials.data()), h.materials) &&
           std::all_of(materials.begin(), materials.end(), [](unsigned m) { return m <= EnvironmentLightmap; });
}

bool Reader::next(bool palette, size_t bones, std::shared_ptr<const scene::MeshGeometry>& geometry,
                  std::shared_ptr<const scene::MeshColours>& colours) {
    geometry.reset();
    colours.reset();
    DrawHeader h;
    if (!file.read(reinterpret_cast<char*>(&h), sizeof h)) return false;
    if (!h.vertices) return !h.indices && !h.geometry && !h.flags;
    if (h.geometry > known.size() || h.vertices > UINT16_MAX || (h.flags & ~15u)) return false;
    const bool skin = h.flags & DrawHeader::Skin;
    if ((skin && !bones) || (palette && !skin)) return false;
    if (h.geometry < known.size()) {
        geometry = known[h.geometry];
        if (h.indices || geometry->vertices.size() != h.vertices || geometry->skinned != skin ||
            (skin && size_t(geometry->requiredBones) > bones)) return false;
    } else {
        // A PC strip has at most 65535 source indices. Expansion gives
        // fewer than three times that many triangle-list entries.
        if (!h.indices || h.indices > 3 * UINT16_MAX || h.indices % 3) return false;
        const size_t stride = sizeof(Vertex) + ((h.flags & DrawHeader::SecondUv) ? 8 : 0) +
            ((h.flags & DrawHeader::MapUv) ? 8 : 0) + (skin ? sizeof(Skin) : 0);
        bytes.resize(h.vertices * stride + h.indices * sizeof(uint16_t));
        if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) return false;
        const uint8_t* at = bytes.data();
        auto take = [&](auto& v) {
            std::memcpy(&v, at, sizeof v);
            at += sizeof v;
        };
        auto g = std::make_shared<scene::MeshGeometry>();
        g->skinned = skin;
        g->requiredBones = 0;
        g->vertices.resize(h.vertices);
        for (auto& v : g->vertices) {
            Vertex packed;
            take(packed);
            for (unsigned k = 0; k < 3; ++k) {
                if (!std::isfinite(packed.pos[k])) return false;
                v.pos[k] = packed.pos[k];
                if (packed.hasNormal) v.normal[k] = (2 * packed.normal[k]) / 255.f - 1.f;
            }
            std::copy_n(packed.uv, 2, v.uv);
            if (h.flags & DrawHeader::SecondUv) { take(v.uv[2]); take(v.uv[3]); }
            if (h.flags & DrawHeader::MapUv) take(v.uvLightmap);
            if (packed.hasNormal > 1) return false;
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
    return true;
}
}  // namespace fsw::pc::handheld

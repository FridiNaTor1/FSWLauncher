// Build a second, PS2-style scene from the same PC or Xbox level. Nothing
// here rewrites the pak's gameplay tables, sound banks or animation keys.
#include "vita.h"
#include "import/pc/handheld.h"
#include "import/pc/scene.h"
#include "interface/crc.h"
#include "render/mesh_indices.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_set>

namespace fsw::vita {
bool sunMask(render::TextureImage& image, const float* sun) {
    // PSH_T1_Diffuse_TL baked RGB = intensity * sun. InternalUpdate
    // 0x4051a0 sets DecalTL's first layer to 2 * sun and multiplies by
    // the second layer's alpha. Project onto the sun vector to recover
    // intensity even when one channel is dark. Ignore the DXT5 alpha
    // completely (CAnimTrack::GetRotation uses it for rotation keys).
    const float energy = sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2];
    if (!std::isfinite(energy) || image.width <= 0 || image.height <= 0 || image.levels.empty() ||
        image.levels.front().size() != size_t(image.width) * image.height) return false;
    const int width = std::min(512, image.width), height = std::min(512, image.height);
    if (image.width % width || image.height % height) return false;
    const int dx = image.width / width, dy = image.height / height;
    const float scale = energy > 0 ? 128.f / (255.f * energy * dx * dy) : 0.f;
    std::vector<uint32_t> mask(size_t(width) * height);
    const auto& rgb = image.levels.front();
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint32_t r = 0, g = 0, b = 0;
            for (int j = 0; j < dy; ++j) {
                const auto* at = &rgb[size_t(y * dy + j) * image.width + x * dx];
                for (int k = 0; k < dx; ++k) {
                    r += at[k] & 255;
                    g += (at[k] >> 8) & 255;
                    b += (at[k] >> 16) & 255;
                }
            }
            const float intensity = (r * sun[0] + g * sun[1] + b * sun[2]) * scale;
            const auto alpha = uint32_t(std::clamp(intensity, 0.f, 128.f) + 0.5f);
            mask[size_t(y) * width + x] = 0xffffff | (alpha << 24);
        }
    }
    image.width = width;
    image.height = height;
    image.levels.resize(1);
    image.levels.front() = std::move(mask);
    return true;
}

namespace {
using namespace pc::handheld;

template<class T> void put(std::ostream& out, const T& input) {
    out.write(reinterpret_cast<const char*>(&input), sizeof input);
}

// PC and Xbox store three bone slots even for a one-bone vertex. Keep
// exactly the nonzero weights in source order, using the PS2 renderer's
// one-, two- and three-transform variants. A palette index remains local
// to the vehicle part which owns it.
Skin packSkin(const render::MeshVertex& v) {
    Skin s{};
    const int a = int(std::lround(v.weights[0] * 255)), b = int(std::lround(v.weights[1] * 255));
    const int weights[] = {a, b, 255 - a - b};
    for (unsigned i = 0; i < ((v.flags >> 8) & 3); ++i) {
        if (!weights[i]) continue;
        if (s.count < 2) s.weights[s.count] = uint8_t(weights[i]);
        s.bones[s.count++] = v.bones[i];
    }
    return s;
}

struct Geometry {
    // Include vertex attributes and triangle order, but not the instance
    // colour stream. Equal opaque objects then use the existing repeated
    // mesh batches and the same resident buffers as PS2 instances.
    std::vector<uint8_t> data;
    template<class T> void append(const T& item) {
        const auto* p = reinterpret_cast<const uint8_t*>(&item);
        data.insert(data.end(), p, p + sizeof item);
    }
    void vertex(const render::MeshVertex& v, unsigned flags) {
        Vertex out{};
        for (unsigned i = 0; i < 3; ++i) {
            out.pos[i] = v.pos[i];
            out.normal[i] = uint8_t(std::lround((v.normal[i] + 1.f) * 127.5f));
            out.hasNormal |= v.normal[i] != 0.f;
        }
        std::copy_n(v.uv, 2, out.uv);
        append(out);
        if (flags & DrawHeader::SecondUv) { append(v.uv[2]); append(v.uv[3]); }
        if (flags & DrawHeader::MapUv) append(v.uvLightmap);
        if (flags & DrawHeader::Skin) append(packSkin(v));
    }
};

struct Streams {
    std::map<std::vector<uint8_t>, uint32_t> known;
    bool write(std::ostream& out, const scene::Primitive& prim, const scene::Scene& sc) {
        DrawHeader h;
        if (!prim.geometry || prim.geometry->indices.empty()) {
            put(out, h);
            return bool(out);
        }
        const auto& g = *prim.geometry;
        const auto& colours = prim.colours->rgba;
        if (g.vertices.size() != colours.size() || g.indices.size() > 3 * UINT16_MAX) return false;
        std::vector<render::MeshVertex> vertices;
        std::vector<uint32_t> rgba;
        auto indices = g.indices;
        std::vector<uint32_t> local(g.vertices.size(), ~0u);
        for (auto& ix : indices) {
            if (ix >= local.size()) return false;
            if (local[ix] == ~0u) {
                local[ix] = uint32_t(vertices.size());
                vertices.push_back(g.vertices[ix]);
                rgba.push_back(colours[ix]);
            }
            ix = local[ix];
        }
        if (vertices.size() > UINT16_MAX || !render::CompactMeshVertices(vertices, rgba, indices)) return false;
        h.vertices = uint32_t(vertices.size());
        h.indices = uint32_t(indices.size());
        if (g.skinned) h.flags |= DrawHeader::Skin;
        for (const auto& v : vertices) {
            if (v.uv[2] || v.uv[3]) h.flags |= DrawHeader::SecondUv;
            if (v.uvLightmap[0] || v.uvLightmap[1]) h.flags |= DrawHeader::MapUv;
        }
        Geometry geo;
        geo.data.reserve(sizeof h + vertices.size() * sizeof(Vertex) + 2 * indices.size());
        geo.append(h);
        for (const auto& v : vertices) geo.vertex(v, h.flags);
        for (auto ix : indices) geo.append(uint16_t(ix));
        const auto [it, added] = known.try_emplace(std::move(geo.data), uint32_t(known.size()));
        h.geometry = it->second;
        if (!added) h.indices = 0;
        // Mode 2 adds the baked secondary input before applying white2x.
        // The PS2 stream uses 128 for unity where the PC secondary uses 255.
        if (prim.material >= 0 && sc.materials[prim.material].m.lightingMode() == 2)
            for (auto& c : rgba) c = (c & 0xff000000) | (((c & 0xfefefe) >> 1) + (c & 0x010101));
        if (std::all_of(rgba.begin(), rgba.end(), [&](uint32_t x) { return x == rgba.front(); })) {
            h.flags |= DrawHeader::OneColour;
            rgba.resize(1);
        }
        put(out, h);
        if (added) out.write(reinterpret_cast<const char*>(it->first.data()) + sizeof h, it->first.size() - sizeof h);
        out.write(reinterpret_cast<const char*>(rgba.data()), rgba.size() * 4);
        return bool(out);
    }
};
}  // namespace

bool writeHandheldScene(const pc::Pak& pak, std::ostream& geometry, std::ostream& textures,
                        const std::function<bool()>& progress) {
    scene::Scene sc;
    if (!pc::buildScene(pak, sc, false, false).ok) return false;
    Header header;
    header.materials = uint32_t(sc.materials.size());
    header.meshes = uint32_t(sc.meshes.size());
    header.descriptors = pak.count(pc::Pak::Descriptor);
    put(geometry, header);
    std::unordered_set<uint32_t> environment;
    for (auto name : pak.names())
        if (name.find("evm_") != std::string_view::npos)
            environment.insert(CalcLowerCRC(static_cast<const void*>(name.data()), name.size()));
    auto plan = planPcTextures(pak);
    std::vector<bool> meshTexture(plan.entries.size());
    for (const auto& sm : sc.materials) {
        uint8_t flags = environment.contains(sm.m.desc.nameCrc) ? Environment : Standard;
        if (sm.combine == render::TextureCombine::Lightmap) flags |= Lightmap;
        put(geometry, flags);
        for (int j = 0; j < sm.surfaceCount; ++j) {
            if (sm.surfaces[j] < 0) continue;
            const int index = pak.surfaceTexture(sm.surfaces[j]);
            if (unsigned(index) >= plan.entries.size()) continue;
            if ((flags & Lightmap) && j == sm.surfaceCount - 1)
                plan.entries[index].kind = PcTexturePlan::SunMask;
            else meshTexture[index] = true;
        }
    }
    for (size_t i = 0; i < plan.entries.size(); ++i) {
        auto& e = plan.entries[i];
        if (!meshTexture[i] || e.kind != PcTexturePlan::Blocks) continue;
        // Matched surfaces in both chapters: mostly 128-square scenery,
        // 256x128 heads, 512-square largest actor and ground maps. Use the
        // authored mip directly. Keep 2D artwork and overrides unchanged.
        const unsigned w = 1u << ((e.packed >> 20) & 15), h = 1u << ((e.packed >> 24) & 15);
        const unsigned side = std::max(w, h);
        const unsigned limit = side >= 1024 ? 512 : w != h ? 256 : 128;
        const unsigned levels = (e.packed >> 16) & 15;
        while (e.dropped + 1 < levels && (side >> e.dropped) > limit) ++e.dropped;
        e.topOnly = true;
    }
    Streams streams;
    for (const auto& mesh : sc.meshes) {
        if (progress && !progress()) return false;
        for (const auto& prim : mesh.prims)
            if (!streams.write(geometry, prim, sc)) return false;
    }
    return geometry && writePcTextures(pak, plan, textures, progress);
}
}  // namespace fsw::vita

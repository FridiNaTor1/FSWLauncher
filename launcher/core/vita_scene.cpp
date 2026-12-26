// Build a second, PS2-style scene from the same PC or Xbox level. Nothing
// here rewrites the pak's gameplay tables, sound banks or animation keys.
#include "vita_scene.h"
#include <ostream>
#include "import/pc/handheld.h"
#include "import/pc/scene.h"
#include "interface/crc.h"
#include "render/mesh_indices.h"
#include "scene/mesh_bounds.h"
#include <algorithm>
#include <array>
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
Skin packSkin(const uint8_t* bones, const float* blend, unsigned count) {
    Skin s{};
    const int a = int(std::lround(blend[0] * 255)), b = int(std::lround(blend[1] * 255));
    const int weights[] = {a, b, 255 - a - b};
    for (unsigned i = 0; i < count; ++i) {
        if (!weights[i]) continue;
        if (s.count < 2) s.weights[s.count] = uint8_t(weights[i]);
        s.bones[s.count++] = bones[i];
    }
    return s;
}

using VertexList = std::vector<render::MeshVertex>;

// Pick a code only if every component decodes to the original float,
// including signed zero. A mesh can mix packed and full-precision sets.
template<unsigned Count, class Get>
unsigned coordinateCode(const VertexList& vertices, Get get) {
    for (unsigned i = 1; i <= (Count == 3 ? 16u : 3u); ++i) {
        const auto code = Count == 3 ? Coordinates::position(i) : Coordinates::uv(i);
        if (std::all_of(vertices.begin(), vertices.end(), [&](const auto& v) {
            int16_t packed;
            const float* first = get(v);
            for (unsigned k = 0; k < Count; ++k) if (!code.encode(first[k], packed)) return false;
            return true;
        })) return i;
    }
    return 0;
}

unsigned coordinateFlags(const VertexList& vertices, unsigned flags) {
    const auto pos = coordinateCode<3>(vertices, [](const auto& v) { return v.pos; });
    flags |= pos << DrawHeader::Position;
    flags |= coordinateCode<2>(vertices, [](const auto& v) { return v.uv; }) << DrawHeader::Uv0;
    if (flags & DrawHeader::SecondUv)
        flags |= coordinateCode<2>(vertices, [](const auto& v) { return v.uv + 2; }) << DrawHeader::Uv1;
    if (flags & DrawHeader::MapUv)
        flags |= coordinateCode<2>(vertices, [](const auto& v) { return v.uvLightmap; }) << DrawHeader::UvMap;
    return flags;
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
    template<unsigned N> bool components(const float* values, Coordinates encoding) {
        if (!encoding.scale) {
            for (unsigned i = 0; i < N; ++i) append(values[i]);
        } else {
            for (unsigned i = 0; i < N; ++i) {
                int16_t packed;
                if (!encoding.encode(values[i], packed)) return false;
                append(packed);
            }
        }
        return true;
    }
    bool vertex(const render::MeshVertex& v, const DrawHeader& h) {
        if (!components<3>(v.pos, h.position()) || !components<2>(v.uv, h.uv(DrawHeader::Uv0))) return false;
        uint8_t normal[4]{};
        for (unsigned i = 0; i < 3; ++i) {
            normal[i] = uint8_t(std::lround((v.normal[i] + 1.f) * 127.5f));
            normal[3] |= v.normal[i] != 0.f;
        }
        append(normal);
        if ((h.flags & DrawHeader::SecondUv) && !components<2>(v.uv + 2, h.uv(DrawHeader::Uv1))) return false;
        if ((h.flags & DrawHeader::MapUv) && !components<2>(v.uvLightmap, h.uv(DrawHeader::UvMap))) return false;
        if (h.flags & DrawHeader::Skin) append(packSkin(v.bones, v.weights, (v.flags >> 8) & 3));
        return true;
    }
};
}  // namespace

bool MeshStreams::write(std::ostream& out, const scene::Primitive& prim, bool halfSecondary, bool headShadow) {
    if (prim.shadow) return writeHandheldShadow(*prim.shadow, out);
    DrawHeader h;
    if (!prim.geometry || prim.geometry->indices.empty()) {
        put(out, h);
        return bool(out);
    }
    const auto& g = *prim.geometry;
    if (!prim.colours) return false;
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
    h.flags = coordinateFlags(vertices, h.flags);
    Geometry geo;
    geo.data.reserve(sizeof h + vertices.size() * sizeof(Vertex) + 2 * indices.size());
    geo.append(h);
    for (const auto& v : vertices) if (!geo.vertex(v, h)) return false;
    for (auto ix : indices) geo.append(uint16_t(ix));
    const auto [it, added] = known.try_emplace(std::move(geo.data), uint32_t(known.size()));
    h.geometry = it->second;
    // Tag only this slot. The second slot shares the same geometry
    // and must remain available with prepared shadows disabled.
    if (headShadow) h.flags |= DrawHeader::HeadShadow;
    if (!added) h.indices = 0;
    // A short run already fits in the cache. For larger rigid draws
    // save the six extrema once, regardless of instance colour count.
    if (added && !g.skinned && vertices.size() >= 16) h.flags |= DrawHeader::Extrema;
    // Mode 2 adds the baked secondary input before applying white2x.
    // The PS2 stream uses 128 for unity where the PC secondary uses 255.
    if (halfSecondary)
        for (auto& c : rgba) c = (c & 0xff000000) | (((c & 0xfefefe) >> 1) + (c & 0x010101));
    if (std::all_of(rgba.begin(), rgba.end(), [&](uint32_t x) { return x == rgba.front(); })) {
        h.flags |= DrawHeader::OneColour;
        rgba.resize(1);
    }
    put(out, h);
    if (added) out.write(reinterpret_cast<const char*>(it->first.data()) + sizeof h, it->first.size() - sizeof h);
    if (h.flags & DrawHeader::Extrema) {
        scene::MeshExtrema box;
        if (!box.select(vertices)) return false;
        put(out, box);
    }
    out.write(reinterpret_cast<const char*>(rgba.data()), rgba.size() * 4);
    return bool(out);
}

// InitInstance (0x1068f0) binds these two slots under the same actor.
// The smaller model matches the disc's near volume. Keep the near node,
// visibility, palette and bounds. Remap only the shadow's skin inputs.
std::vector<bool> selectShadowLods(scene::Scene& sc) {
    const auto first = CalcLowerCRC("lod1_shadow"), second = CalcLowerCRC("lod2_shadow");
    const auto head1 = CalcLowerCRC("lod1_head_shadow"), head2 = CalcLowerCRC("lod2_head_shadow");
    std::vector<bool> replaced(sc.meshes.size());
    std::vector<unsigned> users(sc.meshes.size());
    for (const auto& n : sc.nodes) if (n.mesh >= 0) ++users[n.mesh];
    for (const auto& high : sc.nodes) {
        const bool head = high.nameCrc == head1;
        if ((!head && high.nameCrc != first) || high.mesh < 0 || high.parent < 0 || users[high.mesh] != 1) continue;
        const scene::Node* low = nullptr;
        for (int i = sc.nodes[high.parent].child; i >= 0; i = sc.nodes[i].sibling) {
            const auto& n = sc.nodes[i];
            if (n.nameCrc != (head ? head2 : second) || n.parent != high.parent || n.mesh < 0) continue;
            if (low) { low = nullptr; break; }
            low = &n;
        }
        if (!low || std::memcmp(&high.local, &low->local, sizeof high.local)) continue;
        auto& a = sc.meshes[high.mesh];
        const auto& b = sc.meshes[low->mesh];
        if (a.prims.size() != 1 || b.prims.size() != 1 ||
            a.prims.front().material != b.prims.front().material) continue;
        if (head) {
            // SetupHeadsAndWeaponLods attaches these rigid volumes to
            // the same neck bone. Keep both slots and their bounds.
            auto& near = a.prims.front();
            const auto& other = b.prims.front();
            if (!(a.flags & 1) || a.flags != b.flags || a.skin || b.skin || a.palette || b.palette ||
                near.kind != scene::PrimitiveKind::Static || other.kind != near.kind ||
                !near.geometry || !other.geometry || other.geometry->indices.empty() ||
                other.geometry->indices.size() >= near.geometry->indices.size()) continue;
            near.geometry = other.geometry;
            near.colours = other.colours;
            replaced[high.mesh] = true;
            continue;
        }
        if (!a.skin || !b.skin || a.bind.size() != high.bones.size() || b.bind.size() != low->bones.size()) continue;
        auto& dest = a.prims.front().shadow;
        const auto& src = b.prims.front().shadow;
        if (!dest || !src || src->triangles.empty() || src->triangles.size() >= dest->triangles.size() ||
            size_t(src->boneCount) > low->bones.size()) continue;
        std::vector<uint8_t> remap;
        for (size_t i = 0; i < low->bones.size(); ++i) {
            const auto it = std::find(high.bones.begin(), high.bones.end(), low->bones[i]);
            const auto index = size_t(it - high.bones.begin());
            if (it == high.bones.end() || index > UINT8_MAX ||
                std::memcmp(&a.bind[index], &b.bind[i], sizeof(scene::Mat4))) break;
            remap.push_back(uint8_t(index));
        }
        if (remap.size() != low->bones.size()) continue;
        auto volume = std::make_shared<scene::ShadowVolumeGeometry>(*src);
        volume->boneCount = 0;
        for (auto& v : volume->vertices) {
            for (unsigned k = 0; k < v.count; ++k) {
                v.bones[k] = remap[v.bones[k]];
                volume->boneCount = std::max(volume->boneCount, int(v.bones[k]) + 1);
            }
        }
        dest = std::move(volume);
    }
    return replaced;
}

bool writeHandheldShadow(const scene::ShadowVolumeGeometry& source, std::ostream& out) {
    // 0x104648f0 supplies (p,q,r), (q,r,p) and (r,p,q). Keep the
    // first winding and evaluate its 5:5:5 normal once (0x3f5660).
    // The opposite winding must receive a separate extrusion decision.
    if (source.vertices.empty() || source.triangles.empty() || source.triangles.size() > UINT16_MAX) return false;
    const size_t n = source.vertices.size();
    for (const auto& v : source.vertices) if (!v.count || v.count > 3) return false;
    for (const auto& f : source.faces) if (f.p >= n || f.q >= n || f.r >= n) return false;
    for (const auto& t : source.triangles)
        for (int k = 0; k < 3; ++k)
            if (t.face[k] >= source.faces.size() || t.v[k] != source.faces[t.face[k]].p) return false;
    auto volume = source;
    pc::compactShadow(volume);
    if (volume.vertices.size() > 32768) return false;
    using Triple = std::array<uint16_t, 3>;
    std::map<Triple, uint16_t> slots;
    std::vector<Triple> faces;
    for (auto f : volume.faces) {
        Triple points{uint16_t(f.p), uint16_t(f.q), uint16_t(f.r)};
        if (slots.contains(points)) continue;
        if (faces.size() == UINT16_MAX / 3) return false;
        const auto base = unsigned(faces.size() * 3);
        faces.push_back(points);
        for (unsigned i = 0; i < 3; ++i) {
            slots.try_emplace(points, uint16_t(base + i));
            std::rotate(points.begin(), points.begin() + 1, points.end());
        }
    }
    put(out, DrawHeader{uint32_t(faces.size()), uint32_t(volume.vertices.size()),
                        uint32_t(volume.triangles.size() * 3), DrawHeader::Shadow});
    for (const auto& v : volume.vertices) {
        put(out, v.pos);
        put(out, packSkin(v.bones, v.weights, v.count));
    }
    for (const auto& f : faces) put(out, f);
    for (const auto& t : volume.triangles) {
        for (int k = 0; k < 3; ++k) {
            const auto& f = volume.faces[t.face[k]];
            put(out, slots.at({uint16_t(f.p), uint16_t(f.q), uint16_t(f.r)}));
        }
    }
    return bool(out);
}

bool writeHandheldGeometry(const pc::Pak& pak, scene::Scene& sc, std::ostream& geometry,
                           const std::function<bool()>& progress) {
    Header header;
    header.materials = uint32_t(sc.materials.size());
    header.meshes = uint32_t(sc.meshes.size());
    header.descriptors = pak.count(pc::Pak::Descriptor);
    put(geometry, header);
    std::unordered_set<uint32_t> environment;
    for (auto name : pak.names())
        if (name.find("evm_") != std::string_view::npos)
            environment.insert(CalcLowerCRC(static_cast<const void*>(name.data()), name.size()));
    for (const auto& sm : sc.materials) {
        uint8_t flags = environment.contains(sm.m.desc.nameCrc) ? Environment : Standard;
        if (sm.combine == render::TextureCombine::Lightmap) flags |= Lightmap;
        put(geometry, flags);
    }
    // The light tree names rigid meshes only. Of the near skins, omit
    // only those used by a single node with a permanent replacement.
    // Keep the optional material-order matches for the original mode.
    std::vector<unsigned> users(sc.meshes.size());
    for (const auto& n : sc.nodes) if (n.mesh >= 0) ++users[n.mesh];
    std::vector<uint32_t> omit(sc.meshes.size());
    for (const auto& slot : pc::bodySlots(sc, {}, false)) {
        const int i = sc.nodes[slot.nearNode].mesh;
        if (users[i] == 1) omit[i] = slot.indices;
    }
    put(geometry, uint32_t(std::count_if(omit.begin(), omit.end(), [](uint32_t n) { return n != 0; })));
    for (uint32_t i = 0; i < omit.size(); ++i) {
        if (!omit[i]) continue;
        put(geometry, i);
        put(geometry, omit[i]);
    }
    if (pak.xbox()) {
        pc::Bytes walls;
        const auto crc = CalcStrCRC("level.occ");
        for (const auto& system : pak.fileSystems())
            for (const auto& file : system)
                if (file.crc == crc) walls = file.data;
        writeDrawBoxes(geometry, walls);
    }
    const auto headShadows = selectShadowLods(sc);
    MeshStreams streams;
    for (size_t i = 0; i < sc.meshes.size(); ++i) {
        const auto& mesh = sc.meshes[i];
        if (progress && !progress()) return false;
        if (omit[i]) continue;
        for (const auto& prim : mesh.prims) {
            const bool half = prim.material >= 0 && size_t(prim.material) < sc.materials.size() &&
                              sc.materials[prim.material].m.lightingMode() == 2;
            if (!streams.write(geometry, prim, half, headShadows[i])) return false;
        }
    }
    return bool(geometry);
}
}  // namespace fsw::vita

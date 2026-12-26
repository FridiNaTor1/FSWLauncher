#include "import/pc/scene.h"
#include "import/pc/mesh.h"
#include "game/level_data.h"
#include "import/pc/handheld.h"
#include "scene/shadow_volume.h"
#ifdef __vita__
#include "main/level.h"
#include "mmi/system.h"
#include "render/mesh_indices.h"
#include <fstream>
#endif
#include <algorithm>
#include <bit>
#include <cstring>
#include <map>
#include <unordered_set>

#include "interface/crc.h"

namespace fsw::pc {
namespace {
uint32_t word(Bytes b, size_t off) {
    auto p = b.data() + off;
    return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
scene::Mat4 matrix(Bytes b, size_t offset) {
    float f[16];
    std::memcpy(f, b.data() + offset, sizeof f);
    return scene::Mat4::FromFloats(f);
}

std::shared_ptr<scene::ShadowVolumeGeometry> shadow(const Draw& draw) {
    auto result = std::make_shared<scene::ShadowVolumeGeometry>();
    auto add = [&](const render::MeshVertex& v) {
        auto& s = result->vertices.emplace_back();
        std::copy_n(v.pos, 3, s.pos);
        s.count = 3;
        std::copy_n(v.bones, 3, s.bones);
        std::copy_n(v.weights, 2, s.weights);
        for (auto bone : s.bones) result->boneCount = std::max(result->boneCount, bone + 1);
    };
    for (size_t i = 0; i < draw.adjacent.size(); ++i) {
        const auto first = uint32_t(result->vertices.size());
        result->faces.push_back({first, first + 1, first + 2});
        add(draw.geometry.vertices[i]);
        add(draw.adjacent[i][0]);
        add(draw.adjacent[i][1]);
    }
    auto& indices = draw.geometry.indices;
    for (size_t i = 0; i < indices.size(); i += 3) {
        auto& tri = result->triangles.emplace_back();
        for (int k = 0; k < 3; ++k) {
            tri.v[k] = 3 * indices[i + k];
            tri.face[k] = indices[i + k];
        }
    }
#ifdef __vita__
    compactShadow(*result);
#endif
    return result;
}

// Validate each tree before the renderer walks it. The skin stores node
// addresses, while clones use indices in the template's depth-first order.
bool bindSkeletons(scene::Scene& sc, const std::vector<std::vector<int>>& bones) {
    std::vector<int> order(sc.nodes.size(), -1);
    for (size_t i = 0; i < sc.nodes.size(); ++i) {
        if (sc.nodes[i].parent >= 0) continue;
        std::vector<int> stack{int(i)};
        int next = 0;
        while (!stack.empty()) {
            int node = stack.back();
            stack.pop_back();
            if (order[node] >= 0) return false;
            order[node] = next++;
            auto& n = sc.nodes[node];
            if (n.parent >= 0 && n.sibling >= 0) stack.push_back(n.sibling);
            if (n.child >= 0) stack.push_back(n.child);
        }
    }
    for (size_t i = 0; i < sc.nodes.size(); ++i) {
        if (order[i] < 0) return false;
        const int index = sc.nodes[i].mesh;
        if (index < 0 || !sc.meshes[index].skin) continue;
        auto& mesh = sc.meshes[index];
        if (mesh.boneIndex.empty()) {
            for (int bone : bones[index]) {
                if (bone < 0) return false;
                mesh.boneIndex.push_back(order[bone]);
                if (mesh.bind.size() < mesh.boneIndex.size()) {
                    scene::Mat4 inverse;
                    if (!scene::Inverse(sc.World(bone), &inverse)) return false;
                    mesh.bind.push_back(scene::Mul(sc.World(int(i)), inverse));
                }
            }
        }
        if (!sc.BindSkin(int(i))) return false;
    }
    return true;
}
}  // namespace

// InitInstance 0x1068f0 binds the three body slots. The middle skin
// matches the disc's near skin. Move a whole mesh with its own bone
// order and material assignments. Never reorder individual draws.
std::vector<BodySlot> bodySlots(const scene::Scene& sc, std::span<const uint32_t> omitted, bool matchMaterials) {
    if (!omitted.empty() && omitted.size() != sc.meshes.size()) return {};
    const auto first = CalcLowerCRC("us01_body_lod1"), second = CalcLowerCRC("us01_body_lod2");
    const auto third = CalcLowerCRC("us01_body_lod3");
    std::vector<BodySlot> slots;
    for (size_t i = 0; i < sc.nodes.size(); ++i) {
        const auto& near = sc.nodes[i];
        if (near.nameCrc != first || near.parent < 0 || near.mesh < 0) continue;
        int middle = -1;
        bool distant = false;
        for (int j = sc.nodes[near.parent].child; j >= 0; j = sc.nodes[j].sibling) {
            const auto& n = sc.nodes[j];
            if (n.parent != near.parent || n.mesh < 0) continue;
            if (n.nameCrc == second) {
                if (middle >= 0) { middle = -1; break; }
                middle = j;
            }
            if (n.nameCrc == third) distant = true;
        }
        if (middle < 0 || !distant) continue;
        const auto& other = sc.nodes[middle];
        if (other.bones.empty() || std::memcmp(&near.local, &other.local, sizeof near.local)) continue;
        const auto& a = sc.meshes[near.mesh];
        const auto& b = sc.meshes[other.mesh];
        if (!a.skin || !b.skin || a.palette || b.palette || a.prims.size() != b.prims.size()) continue;
        const auto same = [](const auto& x, const auto& y) { return x.material == y.material; };
        const uint32_t saved = omitted.empty() ? 0 : omitted[near.mesh];
        if (!std::equal(a.prims.begin(), a.prims.end(), b.prims.begin(), same) &&
            (!matchMaterials || saved || !std::is_permutation(a.prims.begin(), a.prims.end(), b.prims.begin(), same)))
            continue;
        uint64_t high = saved, mid = 0;
        for (size_t j = 0; j < a.prims.size(); ++j) {
            const auto& x = a.prims[j];
            const auto& y = b.prims[j];
            if ((!saved && !x.geometry) || !y.geometry) { mid = 0; break; }
            if (!saved) high += x.geometry->indices.size();
            mid += y.geometry->indices.size();
        }
        if (mid && mid < high && high <= UINT32_MAX) slots.push_back({int(i), middle, uint32_t(high)});
    }
    return slots;
}

// PC shadow records (0x104648f0) repeat the two other face points for
// each corner. The indexed projector skins and projects two endpoints per
// point. Share only exact copies, including bone order and signed zero.
void compactShadow(scene::ShadowVolumeGeometry& volume) {
    using Key = std::array<uint32_t, 6>;
    static_assert(sizeof(Key) == sizeof(scene::ShadowVertex));
    std::map<Key, uint32_t> unique;
    std::vector<uint32_t> remap(volume.vertices.size());
    uint32_t count = 0;
    for (size_t i = 0; i < volume.vertices.size(); ++i) {
        const auto& v = volume.vertices[i];
        auto [it, inserted] = unique.emplace(std::bit_cast<Key>(v), count);
        remap[i] = it->second;
        if (inserted) volume.vertices[count++] = v;
    }
    for (auto& f : volume.faces) {
        f.p = remap[f.p];
        f.q = remap[f.q];
        f.r = remap[f.r];
    }
    for (auto& t : volume.triangles)
        for (auto& v : t.v) v = remap[v];
    volume.vertices.resize(count);
    volume.vertices.shrink_to_fit();
}

ScenePakResult buildScene(const Pak& pak, scene::Scene& sc, bool withTextures, bool addRoots,
                          handheld::Reader* prepared, std::vector<game::LevelOccluder>* drawBoxes) {
    ScenePakResult res;
    auto fail = [&](const char* why) { res.error = why; return res; };
#ifdef __vita__
    std::vector<char> buffer;
    std::ifstream file;
    handheld::Reader cache(file);
    if (!prepared && handheld::enabled && pak.count(Pak::Descriptor)) {
        auto* level = CurrentLevel();
        if (!level || level->pak.Pc() != &pak) return fail("no active handheld level");
        buffer.resize(64 * 1024);
        file.rdbuf()->pubsetbuf(buffer.data(), buffer.size());
        file.open(std::filesystem::path(level->pcCache).replace_extension(".mesh"), std::ios::binary);
        if (!file) return fail("missing handheld geometry: prepare the data again in the launcher");
        prepared = &cache;
    }
#endif
    if (prepared && !prepared->begin(pak)) return fail("invalid handheld scene header");
    sc.textures.clear();
    sc.textures.resize(pak.count(Pak::Surface));
    sc.surfaceNames.resize(sc.textures.size());
    for (unsigned i = 0; i < sc.textures.size(); ++i) {
        auto surf = pak.record(Pak::Surface, i);
        if (surf.size() != 0xc4) return fail("bad PC surface");
        sc.surfaceNames[i] = word(surf, 12);
        if (!withTextures) continue;
        render::TextureImage img;
#ifdef __vita__
        // the level's cached texture (level.cpp InitPcTextures), shared with its UI surface as on disc levels
        auto* level = CurrentLevel();
        const int ti = pak.surfaceTexture(i);
        if (level && level->pak.Pc() == &pak && unsigned(ti) < level->textures.size()) {
            const auto* image = render::Textures().get(level->textures[ti]);
            if (!image) continue;
            auto& tex = sc.textures[i];
            if (!pak.textureSize(uint32_t(ti), &tex.width, &tex.height)) tex.width = image->width, tex.height = image->height;
            tex.sampling.levels = prepared && unsigned(ti) < level->pcMipCounts.size() ?
                level->pcMipCounts[ti] : int(image->levels.size());
            // Single-mip mesh maps use the GS path. Keep native gradients for
            // multi-level images such as the two moving sky layers. They use
            // plain mesh UVs, so the sampler can select a mip directly.
            tex.sampling.gradients = !prepared || tex.sampling.levels > 1;
            tex.id = render::Textures().retain(level->textures[ti]);
            continue;
        }
#endif
        if (!pak.decodeTexture(pak.surfaceTexture(i), img)) continue;
        auto& tex = sc.textures[i];
        if (!pak.textureSize(uint32_t(pak.surfaceTexture(i)), &tex.width, &tex.height)) {  // the original's texel space
            tex.width = img.width;
            tex.height = img.height;
        }
        tex.sampling.levels = int(img.levels.size());
        tex.sampling.gradients = true;
        tex.id = render::Textures().create(img.width, img.height, std::move(img.levels));
    }
    // XBVideo::ConstructMaterial: the "evm_" materials (XBEnvMaterial; base, environment map[, lightmap]), by name
    std::unordered_set<uint32_t> envNames;
    if (!prepared) {
        for (auto name : pak.names())
            if (name.find("evm_") != std::string_view::npos) envNames.insert(CalcLowerCRC(static_cast<const void*>(name.data()), name.size()));
    }
    sc.materials.assign(pak.count(Pak::Material), {});
    for (unsigned i = 0; i < sc.materials.size(); ++i) {
        auto mat = pak.record(Pak::Material, i);
        if (mat.size() != 0xd8) return fail("bad PC material");
        auto& m = sc.materials[i];
        scene::MaterialDesc d;
        d.nameCrc = word(mat, 12);
        d.surfaceCount = m.surfaceCount = int(std::min(4u, word(mat, 0x2c)));
        d.colour = word(mat, 0x58);
        d.b5c = mat[0x60];
        d.type = mat[0x61];
        d.b5e = mat[0x62];
        d.b5f = mat[0x63];
        d.w60 = word(mat, 0x64);
        d.textured = false;
        for (int j = 0; j < m.surfaceCount; ++j) {
            m.surfaces[j] = pak.indexOf(Pak::Surface, word(mat, 0x48 + j * 4));
            d.textured |= m.surfaces[j] >= 0;
        }
        if (prepared) {
            // ConstructMaterial 0x403cc0 and XBEnvMaterial::Create 0x40ba50.
            // Keep the native surface group. DecalTL consumes its last
            // surface as a sun mask, including on the three-surface windows.
            if (prepared->materials[i] & handheld::Environment) {
                d.type = 0x11;
                if ((d.b5c & 3) == 1 && m.surfaceCount < 4) ++m.surfaceCount;
            }
            m.m = scene::CreateMaterial(d);
            if (bool(prepared->materials[i] & handheld::Lightmap) !=
                (m.m.lightingMode() == 3 && d.surfaceCount >= 2)) return fail("invalid handheld material");
            continue;
        }
        m.m = scene::CreateMaterial(d);
        // the environment map the PC build draws (FSW.dll PSH_T1_*_Env t1; scene.h SceneMaterial::envSurface)
        if (envNames.count(d.nameCrc) && (d.b5c & 3) != 1 && m.surfaceCount >= 2 && m.surfaces[1] >= 0) m.envSurface = 1;
        if (m.m.lightingMode() == 3 && m.surfaceCount >= 2)
            m.combine = render::TextureCombine::Lightmap;
    }
    constexpr Pak::Type objects[] = {Pak::Object, Pak::GameObject, Pak::SoldierObject, Pak::Window,
                                     Pak::CsgLocation, Pak::CsgObject};
    constexpr Pak::Type meshes[] = {Pak::Mesh, Pak::SkinMesh, Pak::SkinMeshPC};
    auto index = [&](const auto& tables, uint32_t ptr) {
        int base = 0;
        for (auto type : tables) {
            int entry = pak.indexOf(type, ptr);
            if (entry >= 0) return base + entry;
            base += int(pak.count(type));
        }
        return -1;
    };
    for (auto type : objects) {
        for (unsigned i = 0; i < pak.count(type); ++i) {
            auto o = pak.record(type, i);
            if (o.size() < 0xd0) return fail("short PC object");
            auto& n = sc.nodes.emplace_back();
            res.nodeOffset.push_back(uint32_t(o.data() - pak.main().data()));
            n.nameCrc = word(o, 12);
            n.parent = index(objects, word(o, 16));
            n.child = index(objects, word(o, 20));
            n.sibling = index(objects, word(o, 24));
            n.local = matrix(o, 32);
            std::memcpy(n.dims, o.data() + 96, sizeof n.dims);
            n.radius = std::bit_cast<float>(word(o, 108));
            n.mesh = index(meshes, word(o, 192));
            n.flags = word(o, 200);
        }
    }
    res.meshTable = pak.tableOffset(Pak::Mesh);
    res.meshCount = pak.count(Pak::Mesh);
    res.skinTable = pak.tableOffset(Pak::SkinMesh);
    res.skinCount = pak.count(Pak::SkinMesh) + pak.count(Pak::SkinMeshPC);
    std::vector<std::vector<int>> bones;
    for (auto type : meshes) {
        for (unsigned i = 0; i < pak.count(type); ++i) {
            auto rec = pak.record(type, i);
            if (rec.size() < (type == Pak::Mesh ? 36u : 48u)) return fail("short PC mesh");
            auto& mesh = sc.meshes.emplace_back();
            bones.emplace_back();
            mesh.flags = word(rec, 32);
            mesh.skin = type != Pak::Mesh;
            // ZeroPaletteMesh (FSW.dll; the PC's own exporter merges a model's rigid parts into one): +0x24 the
            // palette's objects, +0x28 their count. RenderSetup 0x104023c0 sets matrix i to object i's world matrix
            // (+0x80) as it is, so a vertex is in its object's space: no bind matrix (identity here)
            mesh.palette = type == Pak::SkinMeshPC;
            if (mesh.skin) {
                const auto n = word(rec, 40) & 65535;
                auto list = pak.resolve(word(rec, 36), 4 * n);
                if (n && list.empty()) return fail("bad PC bone table");
                auto bindPose = type == Pak::SkinMesh ? pak.resolve(word(rec, 44), 64 * n) : Bytes{};
                for (unsigned b = 0; b < n; ++b) {
                    bones.back().push_back(index(objects, word(list, b * 4)));
                    if (!bindPose.empty()) mesh.bind.push_back(matrix(bindPose, b * 64));
                    else if (mesh.palette) mesh.bind.emplace_back();
                }
            }
            const auto count = word(rec, 20) & 65535;
            auto materials = pak.resolve(word(rec, 16), count * 4);
            auto descriptors = pak.resolve(word(rec, 24), count * 4);
            if (count && (materials.empty() || descriptors.empty())) return fail("bad PC primitive lists");
            for (unsigned j = 0; j < count; ++j) {
                auto& prim = mesh.prims.emplace_back();
                prim.material = pak.indexOf(Pak::Material, word(materials, j * 4));
                const auto addr = word(descriptors, j * 4);
                int di = pak.indexOf(Pak::Descriptor, addr);
                if (di < 0) return fail("bad PC render descriptor");
                res.descriptors[addr] = {int(sc.meshes.size() - 1), int(j)};
                if (prepared) {
                    // Keep the descriptor and material so the slot can
                    // be verified after binding its original skeleton.
                    if (prepared->omitted[sc.meshes.size() - 1]) {
                        if (type != Pak::SkinMesh) return fail("invalid handheld body slot");
                        continue;
                    }
                    if (!prepared->next(mesh.palette, bones.back().size(), prim.geometry, prim.colours, &prim.shadow))
                        return fail("invalid handheld geometry");
                    if (prim.shadow) {
                        if (handheld::preparedShadows) {
                            prim.kind = scene::PrimitiveKind::ShadowVolume;
                            ++res.shadowVolumes;
                            continue;
                        }
                        prim.shadow.reset();
                    }
                    if (prim.geometry) {
                        prim.kind = prim.geometry->skinned ? scene::PrimitiveKind::Skinned : scene::PrimitiveKind::Static;
                        continue;
                    }
                }
                auto draw = std::make_shared<Draw>();
                const bool lightmapped = prim.material >= 0 &&
                    sc.materials[prim.material].combine == render::TextureCombine::Lightmap;
                if (!decodeDraw(pak, di, *draw, lightmapped, mesh.palette)) return fail("bad PC draw data");
                if (mesh.palette)
                    for (const auto& v : draw->geometry.vertices)
                        if (v.bones[0] >= bones.back().size()) return fail("bad PC palette index");
#ifdef __vita__
                compactDraw(*draw);
                auto& g = draw->geometry;
                if (!g.skinned && draw->adjacent.empty() && draw->lines.empty()) {
                    // decodeDraw already folded secondary lighting into RGBA.
                    std::vector<uint32_t>().swap(draw->secondary);
                    if (!render::CompactMeshVertices(g.vertices, draw->colours.rgba, g.indices))
                        return fail("invalid static mesh indices or colours");
                }
#endif
                if (!draw->adjacent.empty()) {
                    prim.kind = scene::PrimitiveKind::ShadowVolume;
                    prim.shadow = shadow(*draw);
                    ++res.shadowVolumes;
                } else {
                    prim.kind = draw->geometry.skinned ? scene::PrimitiveKind::Skinned : scene::PrimitiveKind::Static;
                    prim.geometry = {draw, &draw->geometry};
                    prim.colours = {draw, &draw->colours};
                }
            }
        }
    }
    if (prepared && (prepared->file.peek() != EOF || prepared->file.bad())) return fail("invalid handheld scene end");
    if (!bindSkeletons(sc, bones)) return fail("invalid PC object hierarchy or skin");
    [[maybe_unused]] unsigned bodies = 0;
    if (prepared) {
        const auto slots = bodySlots(sc, prepared->omitted, handheld::bodyMaterials);
        bodies = unsigned(slots.size());
        size_t matched = 0;
        for (const auto& slot : slots) {
            auto& near = sc.nodes[slot.nearNode];
            const auto& middle = sc.nodes[slot.middleNode];
            if (prepared->omitted[near.mesh]) ++matched;
            near.mesh = middle.mesh;
            near.bones = middle.bones;
        }
        if (matched != size_t(std::count_if(prepared->omitted.begin(), prepared->omitted.end(),
                                             [](uint32_t n) { return n != 0; })))
            return fail("unmatched handheld body");
        // No live node can use an omitted slot, even with a damaged cache.
        for (const auto& n : sc.nodes)
            if (n.mesh >= 0 && prepared->omitted[n.mesh]) return fail("missing handheld body geometry");
    }
    if (drawBoxes && prepared && pak.xbox() && handheld::xboxOcclusion) {
        for (const auto& b : prepared->boxes) {
            scene::Mat4 transform;
            transform.m[3][0] = b.x;
            transform.m[3][1] = b.top * .5f;
            transform.m[3][2] = b.z;
            const scene::Vec3 half{b.halfX, b.top * .5f, b.halfZ};
            drawBoxes->push_back({transform, half, std::sqrt(scene::Dot(half, half))});
        }
    }
    if (addRoots) {
        for (size_t i = 0; i < sc.nodes.size(); ++i)
            if (sc.nodes[i].parent < 0) { sc.AddObject(int(i)); ++res.roots; }
    }
#ifdef __vita__
    if (prepared) {
        const auto mipmapped = std::count_if(sc.textures.begin(), sc.textures.end(),
            [](const auto& t) { return t.sampling.gradients && t.sampling.levels > 1; });
        unsigned faces = 0, extruded = 0;
        for (const auto& mesh : sc.meshes)
            for (const auto& p : mesh.prims) if (p.shadow) {
                faces += unsigned(p.shadow->faces.size());
                if (!p.shadow->stream.indices.empty()) ++extruded;
            }
        MMI::BootLog("Vita PS2 look: %zu materials, %zu geometry streams for %zu descriptors, %u body skins, "
                     "%u mip chains, %u shadow faces, %u GPU volumes",
                     sc.materials.size(), prepared->known.size(), res.descriptors.size(), bodies, unsigned(mipmapped), faces, extruded);
    }
#endif
    res.ok = true;
    return res;
}
}  // namespace fsw::pc

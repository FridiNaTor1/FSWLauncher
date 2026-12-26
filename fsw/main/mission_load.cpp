#include "main/mission_load.h"
#ifndef __vita__
#include "render/compact_texture.h"
#include "prepared/level.h"
#endif
#include "main/content.h"
#include "main/collision_patch.h"
#include "main/level.h"
#include "game/cinematic.h"
#include "game/pc_art.h"
#include "import/pc/scene.h"
#include "import/pc/handheld.h"
#include "import/pc/files.h"
#ifdef __vita__
#include "platform/gxm_renderer.h"
#include "prepared/gxm_cache.h"
#endif

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include "effects/effects_level.h"
#include "interface/crc.h"
#include "render/mesh_batch.h"
#include "main/boot.h"
#include "main/fswfile.h"
#include "import/xbox/light_tree.h"
#include "import/ps2/scene_pak.h"
#include "sky/sky.h"
#include "mmi/system.h"
#include "main/wld.h"
#include "assets/trace.h"

namespace fsw {

namespace {
uint32_t MainU32(const PakView& pak, uint32_t off) {
    if (size_t(off) + 4 > pak.MainSize()) return 0;
    uint32_t v;
    std::memcpy(&v, pak.Main() + off, 4);
    return v;
}

uint32_t MainReference(const PakView& pak, uint32_t field) {
    const auto value = MainU32(pak, field);
    return pak.Pc() ? pak.Pc()->mainOffset(value) : value;
}

scene::Vec3 HeaderVec3(const PakView& pak, int off) {
    float f[3];
    for (int i = 0; i < 3; ++i) {
        const uint32_t u = pak.Header(off + i * 4);
        std::memcpy(&f[i], &u, 4);
    }
    return {f[0], f[1], f[2]};
}
}  // namespace

// GetTRI 0x16c8a0 = WldHeader+0x190 (relocated): {int vertex count, int triangle count, int (CHavokManager+0x9c: the
// projector polygon budget, not collision), float[3] per vertex, {u16 v0, v1, v2, material} per triangle}
bool DecodeCollision(const PakView& pak, game::LevelCollision* out) {
    out->vertices.clear();
    out->triangles.clear();
    const uint32_t off = pak.Pc() ? pak.Pc()->collisionOffset() : pak.Header(0x190);
    if (!off) return true;  // (no collision: CHavokManager::Setup would build an empty mesh)
    if (size_t(off) + 12 > pak.MainSize()) return false;
    const uint32_t nv = MainU32(pak, off), nt = MainU32(pak, off + 4);
    out->objectTableBase = MainU32(pak, off + 8);
    const size_t vbase = size_t(off) + 12, tbase = vbase + size_t(nv) * 12;
    if (nv > 0x10000 || tbase + size_t(nt) * 8 > pak.MainSize()) return false;
    out->vertices.resize(nv);
    for (uint32_t i = 0; i < nv; ++i) std::memcpy(&out->vertices[i], pak.Main() + vbase + i * 12, 12);
    out->triangles.resize(nt);
    for (uint32_t i = 0; i < nt; ++i) {
        uint16_t t[4];
        std::memcpy(t, pak.Main() + tbase + i * 8, 8);
        if (t[0] >= nv || t[1] >= nv || t[2] >= nv) return false;
        out->triangles[i] = {{t[0], t[1], t[2]}, t[3]};
    }
    return true;
}

// LoadWLD's Havok descriptor tables (CHavokManager::AddRBDescriptor / AddPRDescriptor over WldHeader+0xc4 / +0xc8,
// counts +0x13c / +0x140)
bool DecodeHavokDescriptors(const PakView& pak, game::ZeroWorld& world, game::LevelData* out) {
    out->havokBodies.clear();
    out->havokShapes.clear();
    out->hinges.clear();
    out->ragdoll = {};
    const size_t size = pak.MainSize();
    auto f32 = [&pak](uint32_t off) {
        const uint32_t u = MainU32(pak, off);
        float f;
        std::memcpy(&f, &u, 4);
        return f;
    };
    auto vec = [&](uint32_t off) { return scene::Vec3{f32(off), f32(off + 4), f32(off + 8)}; };
    const uint32_t rt = pak.Pc() ? pak.Pc()->tableOffset(pc::Pak::Body) : pak.Header(0xc4);
    const uint32_t rc = pak.Pc() ? pak.Pc()->count(pc::Pak::Body) : pak.Header(0x13c);
    if (rt && size_t(rt) + size_t(rc) * 0xb0 > size) return false;
    for (uint32_t i = 0; rt && i < rc; ++i) {
        const uint32_t r = rt + i * 0xb0;
        game::LevelHavokBody b;
        for (int k = 0; k < 16; ++k) b.matrix.m[k / 4][k % 4] = f32(r + uint32_t(k) * 4);
        b.id = MainU32(pak, r + 0x40);
        const uint32_t n = MainU32(pak, r + 0x48), l = MainReference(pak, r + 0x4c);
        if (n > 256 || size_t(l) + size_t(n) * 4 > size) return false;
        for (uint32_t k = 0; k < n; ++k) b.shapes.push_back(MainU32(pak, l + k * 4));
        b.mass = f32(r + 0x58);
        b.objectCrc = MainU32(pak, r + 0x80), b.templateCrc = MainU32(pak, r + 0x84);
        out->havokBodies.push_back(std::move(b));
    }
    const uint32_t pt = pak.Pc() ? pak.Pc()->tableOffset(pc::Pak::Shape) : pak.Header(0xc8);
    const uint32_t pc = pak.Pc() ? pak.Pc()->count(pc::Pak::Shape) : pak.Header(0x140);
    if (pt && size_t(pt) + size_t(pc) * 0x74 > size) return false;
    for (uint32_t i = 0; pt && i < pc; ++i) {
        const uint32_t p = pt + i * 0x74;
        game::LevelHavokShape s;
        s.nameCrc = MainU32(pak, p), s.mass = f32(p + 4), s.material = int32_t(MainU32(pak, p + 0xc));
        const scene::Vec3 t = vec(p + 0x10), r0 = vec(p + 0x1c), r1 = vec(p + 0x28), r2 = vec(p + 0x34);
        const float rows[4][3] = {{r0.x, r0.y, r0.z}, {r1.x, r1.y, r1.z}, {r2.x, r2.y, r2.z}, {t.x, t.y, t.z}};
        for (int a = 0; a < 4; ++a) {
            for (int c = 0; c < 3; ++c) s.transform.m[a][c] = rows[a][c];
            s.transform.m[a][3] = a == 3 ? 1.0f : 0.0f;
        }
        s.type = int32_t(MainU32(pak, p + 0x40));
        s.halfExtents = vec(p + 0x44);
        s.radius = f32(p + 0x50);
        if (s.type == 3) {
            const uint32_t nv = MainU32(pak, p + 0x54), np = MainU32(pak, p + 0x58);
            const uint32_t vp = MainReference(pak, p + 0x5c), pp = MainReference(pak, p + 0x60);
            if (nv > 4096 || np > 4096 || size_t(vp) + size_t(nv) * 12 > size || size_t(pp) + size_t(np) * 16 > size)
                return false;
            for (uint32_t k = 0; k < nv; ++k) s.vertices.push_back(vec(vp + k * 12));
            for (uint32_t k = 0; k < np; ++k)
                s.planes.push_back({f32(pp + k * 16), f32(pp + k * 16 + 4), f32(pp + k * 16 + 8), f32(pp + k * 16 + 12)});
        }
        s.bodyCrc = MainU32(pak, p + 0x64);
        out->havokShapes.push_back(std::move(s));
    }

    // CRagdollSkeleton::Load 0x148f60. Preserve descriptor order, including the endpoint
    // order (the elbows and knees have the proximal body first, the shoulders have it second).
    auto& skeleton = out->ragdoll;
    const uint32_t target = CalcStrID("ragdoll_target");
    for (size_t i = 0; i < out->havokBodies.size(); ++i)
        if (out->havokBodies[i].templateCrc == target) skeleton.bodies.push_back(i);

    const uint32_t ct = pak.Pc() ? pak.Pc()->tableOffset(pc::Pak::Constraint) : pak.Header(0xcc);
    const uint32_t count = pak.Pc() ? pak.Pc()->count(pc::Pak::Constraint) : pak.Header(0x144);
    if (count && pak.Pc() && pak.Pc()->record(pc::Pak::Constraint, 0).size() != 0xf0) return false;
    if (count && (!ct || ct > size || count > (size - ct) / 0xf0)) return false;
    const int mesh = world.Template(target);
    using Joint = game::LevelRagdoll::Joint;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t c = ct + i * 0xf0;
        const uint32_t owner = MainU32(pak, c + 0xe4);
        const bool prop = owner != target;
        // CreateCSFromDescriptor 0x188ee8. Limited hinges use the same
        // local frames as the skeleton, with indices into the full table.
        if (prop && (MainU32(pak, c + 0x24) != 0 || !MainU32(pak, c + 0x88))) continue;
        // CreateRDCSFromDescriptor 0x1897e0 checks both the entity and object CRC.
        auto bind = [&](Joint::End& end, uint32_t offset, uint32_t row) {
            const size_t n = prop ? out->havokBodies.size() : skeleton.bodies.size();
            for (size_t k = 0; k < n; ++k) {
                const auto& body = out->havokBodies[prop ? k : skeleton.bodies[k]];
                if (body.templateCrc != owner) continue;
                if (body.id != MainU32(pak, c + offset) || body.objectCrc != MainU32(pak, c + offset + 4)) continue;
                end = {k, vec(c + 0x9c + row), vec(c + 0xb4 + row), vec(c + 0xcc + row)};
                return true;
            }
            return false;
        };
        Joint j;
        if (!bind(j.a, 0, 0) || !bind(j.b, 8, 12)) {
            if (prop) continue;
            return false;
        }
        // The unused part of each union contains allocator fill, not valid angles.
        switch (MainU32(pak, c + 0x24)) {
        case 0:
            j.hinge = true;
            j.hingeAngle.max = f32(c + 0x90);
            j.hingeAngle.min = j.hingeAngle.max - f32(c + 0x8c);
            break;
        case 2:
            j.twist = {f32(c + 0x34), f32(c + 0x38)};
            j.cone = {f32(c + 0x40), f32(c + 0x44)};
            j.plane = {f32(c + 0x48), f32(c + 0x4c)};
            break;
        default: return false;
        }
        if (prop) {
            out->hinges.push_back(j);
            continue;
        }
        // CRagdollSkeleton::Load stores five normal and six carry frames. The spine
        // connects torso to hip, so its target, like the thighs, is in hip space.
        if (!j.hinge && mesh >= 0) {
            const auto& a = out->havokBodies[skeleton.bodies[j.a.body]];
            const auto& b = out->havokBodies[skeleton.bodies[j.b.body]];
            struct Motor { const char *a, *b, *bone; };
            static constexpr Motor motors[] = {
                {"rightupperarmentity", "torsoentity", "rt_humerus_root"},
                {"leftupperarmentity", "torsoentity", "lf_humerus_root"},
                {"torsoentity", "hipentity", "cog"},
                {"rightupperlegentity", "hipentity", "rt_femur_root"},
                {"leftupperlegentity", "hipentity", "lf_femur_root"},
                {"headentity", "torsoentity", "cervA"},
            };
            for (const auto& motor : motors) {
                if (a.id != CalcStrID(motor.a) || b.id != CalcStrID(motor.b)) continue;
                scene::Mat4 inverse;
                if (!scene::Inverse(b.matrix, &inverse)) return false;
                const auto name = std::string("rb_sld1_ct_") + motor.bone + "_ta_target";
                auto load = [&](const std::string& key, std::optional<scene::Mat4>& frame) {
                    const int node = world.Find(mesh, CalcStrID(key.c_str()));
                    if (node >= 0) frame = scene::Mul(world.World(node), inverse);
                };
                if (a.id != CalcStrID("headentity")) load(name, j.target);
                load(name + "_carry", j.carryTarget);
                break;
            }
        }
        skeleton.joints.push_back(j);
    }
    return true;
}

// Share the world and local prototype names with the lobby. Leave
// CurrentLevel and the running mission's script managers untouched.
static bool LoadCampaign(const PakView& pak, const char* levelName, game::LevelData& level, std::string& error,
                         game::ZeroWorld* world = nullptr) {
    // LoadWLD: the world memory file
    const uint8_t* data = nullptr;
    size_t size = 0;
    const std::string worldName = pak.Pc() ? pc::levelName(levelName) : levelName;
    if (!pak.FindMemFile(worldName.c_str(), &data, &size)) {
        error = std::string("world file \"") + levelName + "\" not in the pak";
        return false;
    }
    WldFile wld;
    if (!ParseWld(data, size, &wld)) {
        error = wld.error;
        return false;
    }
    DecodeLevel(wld, &level);
    if (!UnifyContent(levelName, level)) {
        error = "Invalid campaign edit";
        return false;
    }
    // LoadWLD: CAIDynamicCellPrototype::Setup(WldHeader+0xf4, +0x16c)
    {
        auto f32 = [&pak](uint32_t off) {
            const uint32_t u = MainU32(pak, off);
            float f;
            std::memcpy(&f, &u, 4);
            return f;
        };
        const uint32_t pt = pak.Pc() ? pak.Pc()->tableOffset(pc::Pak::CellPrototype) : pak.Header(0xf4);
        const uint32_t pc = pak.Pc() ? pak.Pc()->count(pc::Pak::CellPrototype) : pak.Header(0x16c);
        for (uint32_t i = 0; pt && i < pc && size_t(pt) + (i + 1) * 0xc <= pak.MainSize(); ++i) {
            game::LevelCellPrototype p;
            p.nameCrc = MainU32(pak, pt + i * 0xc);
            const int32_t n = int32_t(MainU32(pak, pt + i * 0xc + 4));
            const uint32_t e = MainReference(pak, pt + i * 0xc + 8);
            for (int32_t k = 0; k < n && size_t(e) + size_t(k + 1) * 0x20 <= pak.MainSize(); ++k) {
                const uint32_t r = e + uint32_t(k) * 0x20;
                game::LevelCellPrototype::Edge ed;
                ed.a = {f32(r), f32(r + 4), f32(r + 8)};
                ed.b = {f32(r + 0xc), f32(r + 0x10), f32(r + 0x14)};
                ed.parm = f32(r + 0x18);
                ed.flags = MainU32(pak, r + 0x1c);
                p.edges.push_back(ed);
            }
            level.cellPrototypes.push_back(std::move(p));
        }
    }
    if (world && !DecodeHavokDescriptors(pak, *world, &level)) {
        error = "Invalid physics descriptor tables";
        return false;
    }
    const auto patch = CollisionPatch(levelName);
    if (patch.empty() && pak.FindMemFile("level.cell", &data, &size)) level.cellMap.assign(data, data + size);
    if (patch.empty() ? !DecodeCollision(pak, &level.collision) : !ApplyCollision(patch, level)) {
        error = "Invalid level collision";
        return false;
    }
    // Epilogue 3 has no collision reference. No triangle names its mesh's last two vertices: they hold what the
    // exporter's memory held, one byte repeated, and the discs of Japan and Korea hold another one than PAL's.
    auto& mesh = level.collision;
    if (patch.empty() && CalcLowerCRC(levelName) == CalcLowerCRC("Epilogue3") && mesh.vertices.size() > 2) {
        const size_t used = mesh.vertices.size() - 2;
        if (std::ranges::all_of(mesh.triangles, [used](const auto& t) {
                return std::ranges::all_of(t.v, [used](auto v) { return v < used; });
            }))
            std::memset(static_cast<void*>(&mesh.vertices[used]), 0x8b, 2 * sizeof(mesh.vertices[0]));
    }
    // (the patched mesh keeps the install's own object table count)
    const uint32_t off = pak.Pc() ? pak.Pc()->collisionOffset() : pak.Header(0x190);
    if (off && size_t(off) + 12 <= pak.MainSize()) level.collision.objectTableBase = MainU32(pak, off + 8);
    return true;
}

std::optional<uint64_t> MissionContentVersion(const char* name, const game::SessionGameplay* gameplay) try {
    const auto path = GetPakFilePath(name);
#ifdef __vita__
    // The shell is still resident. Borrow the world from a temporary
    // level block just as LoadLevel does, without loading any graphics.
    LoadedLevel probe;
    auto& pak = probe.pak;
    if (pc::pcLevel(name)) {
        if (!probe.LoadHandheldPak(path.c_str(), false)) return std::nullopt;
    } else if (!pak.Load(ReadFSWFile(DirectStreamPath(path.c_str()).c_str()))) return std::nullopt;
#else
    PakView pak;
    if (!pak.Load(pc::pcLevel(name) ? pc::readFile(path) : ReadFSWFile(DirectStreamPath(path.c_str()).c_str())))
        return std::nullopt;
#endif
    game::LevelData level;
    std::string error;
    game::CCinematicManager cinema;
    if (!LoadCampaign(pak, name, level, error) || !cinema.CacheCinFiles(true, name) ||
        !cinema.CacheCinFiles(false, name)) return std::nullopt;
    return ContentVersion(level, &cinema, gameplay);
} catch (const std::bad_alloc&) {
    // Never enter a room without a verified campaign.
    return std::nullopt;
}

namespace {
// FSW_DEV_ASSETTRACE: what the level holds (engine/assets/trace.h), for the comparison with what is used
void TraceInventory(const scene::Scene& sc, const std::vector<scene::AnimationSet>& sets) {
    char note[160];
    for (size_t i = 0; i < sc.nodes.size(); ++i) {
        const scene::Node& n = sc.nodes[i];
        std::snprintf(note, sizeof note, "mesh=%d parent=%d table=%d flags=%x", n.mesh, n.parent, int(n.objectTable),
                      n.flags);
        assettrace::Line("inv-node", n.nameCrc, uint32_t(i), note);
    }
    for (size_t i = 0; i < sc.meshes.size(); ++i) {
        const scene::Mesh& m = sc.meshes[i];
        std::string surf;
        for (const scene::Primitive& p : m.prims) {
            if (p.material < 0 || size_t(p.material) >= sc.materials.size()) continue;
            const scene::SceneMaterial& mat = sc.materials[size_t(p.material)];
            for (int k = 0; k < mat.surfaceCount && k < 4; ++k) surf += std::to_string(mat.surfaces[k]) + ",";
        }
        std::snprintf(note, sizeof note, "skin=%d flags=%x surfaces=", int(m.skin), m.flags);
        assettrace::Line("inv-mesh", uint32_t(i), uint32_t(m.prims.size()), (note + surf).c_str());
    }
    for (const scene::AnimationSet& set : sets)
        for (const scene::Animation& a : set.anims) {
            std::snprintf(note, sizeof note, "%.3f", a.duration);
            assettrace::Line("inv-anim", set.id, a.nameCrc, note);
        }
}
}  // namespace

bool LoadMission(const PakView& pak, const char* levelName, bool withTextures, game::MissionLevel* out,
                 const char* lightmapPath, game::StartMissionReplay startReplay) {
    out->levelName = levelName;
    // LoadLevel: the level's name list
    RecordPakNames(pak);
    // InitLevel: the templates and the name tree
    out->world.Reset();
    out->drawBoxes.clear();
    bool shareImages = false;
#ifndef __vita__
    shareImages = pak.Pc() && withTextures && prepared::current(pak);
#endif
    ScenePakResult pr;
#ifdef __vita__
    auto* level = CurrentLevel();
    if (level && &level->pak == &pak && level->geometry) {
        pr = level->geometry->buildScene(out->world.Scene(), withTextures, &out->drawBoxes);
        level->geometry.reset();
    } else
#endif
    {
        pr = pak.Pc()
            ? pc::buildScene(*pak.Pc(), out->world.Scene(), withTextures && !shareImages, false, nullptr, &out->drawBoxes)
            : BuildScene(pak, &out->world.Scene(), withTextures, false);
    }
    if (!pr.ok) {
        out->error = pr.error;
        return false;
    }
#ifndef __vita__
    if (shareImages) prepared::bindTextures(pak, out->world.Scene());
#endif
    if (pak.Pc()) game::MarkPcOnlyProps(levelName, out->world.Scene());
    game::importFingers(out->world.Scene(), out->world.fingers);
    if (render::weldMeshes) out->world.Scene().JoinVertices();
#ifdef __vita__
    ReportLoadPhase("scene");
#endif
    std::unordered_map<uint32_t, int> byOffset;
    for (size_t i = 0; i < pr.nodeOffset.size(); ++i) byOffset.emplace(pr.nodeOffset[i], int(i));
    const uint32_t table = pak.Pc() ? pak.Pc()->tableOffset(pc::Pak::NamedMesh) : pak.Header(0xec);
    const uint32_t count = pak.Pc() ? pak.Pc()->count(pc::Pak::NamedMesh) : pak.Header(0x164);
    for (uint32_t i = 0; i < count; ++i) {
        const auto it = byOffset.find(MainReference(pak, table + i * 8 + 4));
        if (it == byOffset.end()) continue;
        out->world.AddTemplateName(MainU32(pak, table + i * 8), it->second);
        assettrace::Line("inv-template", MainU32(pak, table + i * 8), uint32_t(it->second), nullptr);
    }
    if (withTextures && lightmapPath && !pak.Pc()) {
        std::string err;
        const auto lm = ReadFSWFile(lightmapPath);
        if (lm.empty() || !LoadSceneLightmap(lm, &out->world.Scene(), &err))
            MMI::BootLog("LoadMission: %s: %s", lightmapPath, lm.empty() ? "not found" : err.c_str());
    }
    // InitLevel's FUN_0016b538: the animation sets
    if (!LoadAnimationSets(pak, &out->sets, &out->error)) return false;
    if (assettrace::Enabled()) TraceInventory(out->world.Scene(), out->sets);
#ifdef __vita__
    ReleasePcTextureBlock();  // (the scene's vertex buffers and these rotation keys were its last readers)
#endif
    if (!LoadCampaign(pak, levelName, out->data, out->error, &out->world)) return false;
    // CHavokManager::Setup 0x184110, +0xa4. Name CRCs follow the last triangle of this pak,
    // including when a collision patch supplied the vertices and triangles for simulation.
    auto& collision = out->data.collision;
    const uint32_t tri = pak.Pc() ? pak.Pc()->collisionOffset() : pak.Header(0x190);
    if (tri && size_t(tri) + 12 <= pak.MainSize()) {
        const uint64_t objects = uint64_t(tri) + 12 + 12ull * MainU32(pak, tri) + 8ull * MainU32(pak, tri + 4);
        const auto entries = std::min(collision.objectTableBase, 4096u);
        if (objects + 4 * entries <= pak.MainSize()) {
            collision.objectCrcs.reserve(entries);
            for (uint32_t i = 0; i < entries; ++i)
                collision.objectCrcs.push_back(MainU32(pak, uint32_t(objects) + 4 * i));
        }
    }
#ifdef __vita__
    ReportLoadPhase("campaign");
#endif
    // CFlag constructs its own material. Some of these surfaces have
    // no references from the level's static meshes (e.g. Chapter2_2).
    if (withTextures && !pak.Pc()) {
        auto& sc = out->world.Scene();
        for (const auto& flag : out->data.flags) {
            const auto it = std::find(sc.surfaceNames.begin(), sc.surfaceNames.end(), flag.texture);
            if (it != sc.surfaceNames.end()) MakeSurfaceTexture(pak, int(it - sc.surfaceNames.begin()), &sc, nullptr);
        }
    }
    // CAICellmap::UpdateStaticProps(+0xf8, +0x170). With the embedded PAL navigation reference the cells come from
    // its placements; the objects' health fields still come from this pak (staticPropObjects)
    {
        const bool patched = !CollisionPatch(levelName).empty();
        const uint32_t st = pak.Pc() ? pak.Pc()->tableOffset(pc::Pak::StaticProp) : pak.Header(0xf8);
        const uint32_t sc = pak.Pc() ? pak.Pc()->count(pc::Pak::StaticProp) : pak.Header(0x170);
        for (uint32_t i = 0; st && i < sc && size_t(st) + (i + 1) * 0x18 <= pak.MainSize(); ++i) {
            const uint32_t r = st + i * 0x18;
            game::LevelStaticProp s;
            const uint32_t obj = MainReference(pak, r);
            const auto it = obj ? byOffset.find(obj) : byOffset.end();
            s.node = it == byOffset.end() ? -1 : it->second;
            s.prototype = int32_t(MainU32(pak, r + 4));
            const uint32_t pct = MainU32(pak, r + 8), lod = MainU32(pak, r + 0x10);
            std::memcpy(&s.healthPercent, &pct, 4);
            std::memcpy(&s.lod, &lod, 4);
            const uint32_t flags = MainU32(pak, r + 0x14);  // (little-endian: +0x14 the low byte, +0x17 the high)
            s.degradable = (flags & 0xff) != 0;
            s.removeCellOnBreak = ((flags >> 24) & 1) != 0;
            if (s.node >= 0) out->data.staticPropObjects.push_back(s);
            if (!patched) out->data.staticProps.push_back(s);
        }
    }
    // PerMissionInit: CSceneManager::LoadLightTree("level.ltr") (the descriptors it names are the ZeroMesh table's)
    {
        const uint8_t* ltr = nullptr;
        size_t ltrSize = 0;
        std::string err;
        if (pak.FindMemFile("level.ltr", &ltr, &ltrSize) &&
            !DecodeLightTree(ltr, ltrSize, [&pr](uint32_t off, int* mesh, int* prim) {
                const auto it = pr.descriptors.find(off);
                if (it == pr.descriptors.end()) return false;
                *mesh = it->second.first, *prim = it->second.second;
                return true;
            }, &out->data.lightTree, &err, pak.Pc() != nullptr))
            MMI::BootLog("LoadMission: %s", err.c_str());
    }
    if (auto* pc = pak.Pc()) {
        const auto& light = pc->lighting;
        out->data.ambient = {light[0], light[1], light[2]};
        out->data.sunColour = {light[4], light[5], light[6]};
        out->data.sunDirection = {light[8], light[9], light[10]};
    } else {
        out->data.ambient = HeaderVec3(pak, 0x19c);
        out->data.sunColour = HeaderVec3(pak, 0x1ac);
        out->data.sunDirection = HeaderVec3(pak, 0x1bc);
    }
    // ZeroVideo::s_pVideo for the sky (Load_Sky / Build_Sky run in LoadAll): the scene, the level's surfaces and the
    // importer's CLUT change; the load-time hooks are dropped again after the load (they refer to `pak`)
    sky::SkyVideo video;
    video.layeredDome = pak.Pc() && !pc::handheld::enabled;
    video.layeredClouds = video.layeredDome;
#ifdef __vita__
    // The converted sky keeps the PS2 dome. Only the two RGB cloud
    // passes share a draw, with their original pair of UV transforms.
    if (pak.Pc() && gxm::gsClouds) video.layeredClouds = true;
#endif
    video.scene = &out->world.Scene();
    if (withTextures) {
        video.findSurface = [&pak, out](const char* name) {  // XBVideo::UseSurface
            const int s = pak.FindSurface(name);
            if (s >= 0 && !pak.Pc()) MakeSurfaceTexture(pak, s, &out->world.Scene(), nullptr);
            return s;
        };
        video.makeClutOpaque = [&pak, out](int surface, float* brightness) {
            std::string err;
            if (pak.Pc()) {
                auto* image = render::Textures().get(out->world.Scene().textures[surface].id);
                if (!image) return false;
                const std::vector<uint32_t>* top = image->levels.empty() ? nullptr : &image->levels.front();
#ifdef __vita__
                // the Vita's cached texture (level.cpp InitPcTextures): no CPU texels until decoded here
                render::TextureImage decoded;
                if (!top || top->empty()) {
                    if (!CachedPcTexels(out->world.Scene().textures[surface].id, decoded)) return false;
                    image = &decoded;
                    top = &image->levels.front();
                }
#else
                std::vector<uint32_t> cloud;
                if (top && top->empty() && image->compact) {
                    cloud = render::ExpandCompact(*image->compact, image->width, image->height, 1);
                    top = &cloud;
                }
#endif
                if (!top || top->empty()) return false;
                unsigned best = 0;
                for (auto c : *top)
                    best = std::max(best, (c & 255) + ((c >> 8) & 255) + ((c >> 16) & 255));
                *brightness = best / (3.f * 255.f);
                if (pc::handheld::enabled) {
                    // SkyDome::Build writes 0xff over every CLUT alpha.
                    // Even an opaque DXT1 texel decodes to 0x80, and
                    // some DXT5 domes use the alpha for unrelated data.
                    // Only the dome's scene surface gets the bloom mask.
                    int w = image->width, h = image->height;
                    size_t mip = 0;
                    while ((w > 512 || h > 256) && mip + 1 < image->levels.size()) {
                        w = std::max(1, w / 2);
                        h = std::max(1, h / 2);
                        ++mip;
                    }
                    std::vector<std::vector<uint32_t>> pixels{image->levels[mip]};
                    for (auto& c : pixels.front()) c |= 0xff000000;
                    auto& t = out->world.Scene().textures[surface];
                    const auto id = render::Textures().create(w, h, std::move(pixels));
                    if (!id) return false;
                    render::Textures().destroy(t.id);
                    t.id = id;
                    t.width = w;
                    t.height = h;
                    t.sampling.levels = 1;
                }
                return true;
            }
            return MakeSurfaceClutOpaque(pak, surface, &out->world.Scene(), brightness, &err);
        };
    }
    video.setVisibilityRange = [out](float r) {
        game::ZeroCamera& c = out->camera;
        c.SetZoom(c.fov, c.nearZ, r, c.zoom);
    };
    out->world.Scene().fog.denser = g_TrainingLevel != 0;  // (g_ParticleStorm: Scene::particleStorm)
    sky::SetVideo(video);
    // LoadWLD: CParticleManager::Setup with the pak's particle descriptors (before LoadGame: LoadAll creates the wind)
    {
        std::string err;
        effects::SetupLevel(pak, &out->world.Scene(), withTextures, &err);
    }
#ifdef __vita__
    ReportLoadPhase("effects");
#endif
    const bool ok = game::SetupMission(out, startReplay);
#ifdef __vita__
    ReportLoadPhase("mission");
#endif
    video.findSurface = nullptr;
    video.makeClutOpaque = nullptr;
    video.setVisibilityRange = nullptr;
    sky::SetVideo(video);
    return ok;
}

}  // namespace fsw

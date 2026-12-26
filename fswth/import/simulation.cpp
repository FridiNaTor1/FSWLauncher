#include "import/simulation.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <type_traits>
#include <unordered_map>

#include "import/animation.h"
#include "import/collision.h"
#include "import/corrections.h"
#include "import/mesh.h"
#include "import/text.h"
#include "import/world.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
void PutBytes(std::vector<uint8_t>& out, const void* data, size_t size) {
    const auto* p = static_cast<const uint8_t*>(data);
    out.insert(out.end(), p, p + size);
}
template <class T> void Put(std::vector<uint8_t>& out, const T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    PutBytes(out, &v, sizeof v);
}
template <class T> void PutList(std::vector<uint8_t>& out, const std::vector<T>& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    PutBytes(out, v.data(), v.size() * sizeof(T));
}
// Each corner as the way from the one before, so that a part of a mesh looks the same wherever its vertices lie
void PutTriangles(std::vector<uint8_t>& out, const std::vector<CollisionTriangle>& triangles) {
    uint16_t last = 0;
    for (const auto& t : triangles) {
        Put(out, std::array<uint16_t, 4>{uint16_t(t.a - last), uint16_t(t.b - t.a), uint16_t(t.c - t.a), t.info});
        last = t.a;
    }
}

// What the simulation makes nothing of
constexpr uint32_t kSeenOrHeard[] = {
    WorldTag("FLAG"), WorldTag("LGHT"), WorldTag("SOCC"), WorldTag("EMT2"), WorldTag("PRTC"),
    WorldTag("SND2"), WorldTag("SND3"), WorldTag("IMU2"), WorldTag("OCCC"),
};

constexpr std::string_view kLevels[] = {
    "ac_artscenter", "ac_mpartscenter", "bd_endbusdepot", "bd_mpbusdepot", "bd_mpendbusdepot", "bd_startbusdepot", "bh_mpoldtownbathhouse",
    "bh_oldtownbathhouse", "br_bridge", "hb_houseboats", "mo_endmonastery", "mo_mpmonastery", "mo_mpstartmonastery", "mo_startmonastery",
    "ot_oldtownridealong", "pa_mpparliament", "pa_parliament", "pr_mpprojectsridealong", "pr_projectsridealong", "sr_suburbanridealong",
};
}  // namespace

uint64_t SimUnit::number() const {
    uint64_t state = 0xcbf29ce484222325;
    const auto word = [&](uint64_t v) { state = (state ^ v) * 0x100000001b3, state ^= state >> 29; };
    word(uint64_t(part)), word(name), word(set), word(data.size());
    size_t at = 0;
    for (; at + 4 <= data.size(); at += 4) word(U32(data, at));
    for (; at < data.size(); ++at) word(data[at]);
    return state;
}

bool SimulatedChunk(uint32_t tag) {
    const auto* info = FindWorldChunk(tag);
    return info && info->loaded && std::ranges::find(kSeenOrHeard, tag) == std::end(kSeenOrHeard);
}

std::span<const std::string_view> LevelNames() { return kLevels; }
std::string_view LevelName(const WldPak& pak) {
    for (const auto name : kLevels)
        if (pak.findFile(name)) return name;
    return {};
}

BodyNames ReadBodyNames(const WldPak& pak) {
    BodyNames out;
    for (uint32_t i = 0; i < pak.count(HK_RB_DESCRIPTOR); ++i) {
        ZeroHavokRBDescriptor r;
        if (ReadRecord(pak.record(HK_RB_DESCRIPTOR, i), r)) out.insert(r._transFormCRC);
    }
    out.erase(0);
    return out;
}

namespace {
uint32_t BodyName(const WldPak& pak, const Object& o) { return U32(pak.sys(), size_t(o.offset) + kBodyName); }

// Whether an object or something below it moves with a body; a prop below it counts on its own
bool LeadsToBody(const WldPak& pak, const ObjectTree& tree, const BodyNames& bodies, int object) {
    const Object& o = tree.objects[size_t(object)];
    if (o.flags & Object::kOwn) return false;
    if (bodies.contains(BodyName(pak, o))) return true;
    for (int c = o.child; c >= 0; c = tree.objects[size_t(c)].sibling)
        if (!(tree.objects[size_t(c)].flags & Object::kStaticProp) && LeadsToBody(pak, tree, bodies, c)) return true;
    return false;
}
// The same for the places of a prop that scenes name, `places` being the prop's
using Places = std::span<const ScenePlace>;
bool LeadsToPlace(const ObjectTree& tree, Places places, int object) {
    if (places.empty()) return false;
    const Object& o = tree.objects[size_t(object)];
    if (std::ranges::any_of(places, [&](const ScenePlace& p) { return p.place == o.nameCrc; })) return true;
    for (int c = o.child; c >= 0; c = tree.objects[size_t(c)].sibling)
        if (!(tree.objects[size_t(c)].flags & Object::kStaticProp) && LeadsToPlace(tree, places, c)) return true;
    return false;
}
std::vector<ScenePlace> PlacesOf(const WldPak& pak) {
    const std::string_view level = LevelName(pak);
    return BuiltInCorrections().places(CalcLowerCRC(static_cast<const void*>(level.data()), level.size()));
}
Places OfProp(const std::vector<ScenePlace>& all, uint32_t prop) {
    const auto [from, to] = std::ranges::equal_range(all, prop, {}, &ScenePlace::prop);
    return {from, to};
}
}  // namespace

void ReadNodes(const WldPak& pak, const ObjectTree& tree, const BodyNames& bodies, int object, bool prop, std::vector<SimNode>& out,
               std::vector<int>& objects, uint32_t name) {
    out.clear();
    objects.clear();
    const auto add = [&](int index, uint32_t depth) {
        const Object& o = tree.objects[size_t(index)];
        SimNode n{};
        n.name = o.nameCrc, n.kind = uint32_t(o.type) | depth << 8 | uint32_t(o.mesh >= 0) << 16, n.flags = o.flags;
        n.kind |= (U32(pak.sys(), size_t(o.offset) + kLimit) & 0x7f) << SimNode::kLimitShift;
        std::memcpy(n.local, &o.local, sizeof n.local);
        std::memcpy(n.size, &o.size, sizeof n.size);
        std::memcpy(n.centre, &o.centre, sizeof n.centre);
        n.health = o.health, n.maxHealth = o.maxHealth, n.originalHealth = o.originalHealth, n.damage = o.damage, n.meshCrc = o.meshCrc;
        if (o.mesh >= 0) {
            const Bytes mesh = pak.at(U32(pak.at(o.offset, 0xd0), 0xc0), 0x40);
            std::memcpy(n.extents, &mesh[0x20], sizeof n.extents);
            std::memcpy(n.offset, &mesh[0x30], sizeof n.offset);
        } else if (o.flags & Object::kExtents) {  // of the skins that have it as a bone
            const uint32_t which = U32(pak.sys(), size_t(o.offset) + kLimit) >> 7 & 0x1ff;
            ZeroPaletteMeshExtents e;
            if (which && which <= pak.count(ZERO_PALETTE_MESH_EXTENTS) && ReadRecord(pak.record(ZERO_PALETTE_MESH_EXTENTS, which - 1), e))
                std::memcpy(n.extents, &e._kSize, sizeof n.extents), std::memcpy(n.offset, &e._kOffset, sizeof n.offset);
        }
        if (const uint32_t body = BodyName(pak, o); bodies.contains(body)) n.body = body;
        out.push_back(n);
        objects.push_back(index);
    };
    const auto walk = [&](int index, uint32_t depth, bool siblings, const auto& self) -> void {
        for (; index >= 0; index = siblings ? tree.objects[size_t(index)].sibling : -1) {
            if (tree.objects[size_t(index)].flags & Object::kOwn) continue;
            add(index, depth);
            self(tree.objects[size_t(index)].child, depth + 1, true, self);
        }
    };
    if (!prop) return walk(object, 0, true, walk);
    std::vector<int> above;
    for (int o = tree.objects[size_t(object)].parent; o >= 0; o = tree.objects[size_t(o)].parent) above.push_back(o);
    std::ranges::reverse(above);
    for (const int o : above) add(o, uint32_t(out.size()));
    const auto all = name ? PlacesOf(pak) : std::vector<ScenePlace>();
    const Places places = OfProp(all, name);
    const auto below = [&](int index, uint32_t depth, const auto& self) -> void {
        add(index, depth);
        for (int c = tree.objects[size_t(index)].child; c >= 0; c = tree.objects[size_t(c)].sibling)
            if (!(tree.objects[size_t(c)].flags & Object::kStaticProp) && (LeadsToBody(pak, tree, bodies, c) || LeadsToPlace(tree, places, c)))
                self(c, depth + 1, self);
    };
    below(object, uint32_t(out.size()), below);
}

SimVoices ReadVoices(const WldPak& pak) {
    SimVoices out;
    const Bytes table = pak.voTable() ? pak.sys().subspan(pak.voTable()) : Bytes{};
    const uint32_t lines = U32(table, 4), several = U32(table, 8);
    if (!Fits(table, 16, uint64_t(lines) * 12 + uint64_t(several) * 8)) return out;
    std::unordered_set<uint32_t> ways;
    for (uint32_t i = 0; i < several; ++i) {
        const size_t at = 16 + size_t(lines) * 12 + size_t(i) * 8;
        const uint32_t key = U32(table, at);
        out.several.push_back({key, uint32_t(VOVariations(U32(table, at + 4)).count)});
        for (uint32_t k = 1; k <= out.several.back().count; ++k) ways.insert(CalcLowerCRC(("." + std::to_string(k)).c_str(), key));
    }
    for (uint32_t i = 0; i < lines; ++i)
        if (const uint32_t key = U32(table, 16 + size_t(i) * 12); !ways.contains(key)) out.single.push_back(key);
    return out;
}

std::vector<uint32_t> SimulatedProps(const WldPak& pak, std::string_view level, const std::vector<StaticProp>& props) {
    std::unordered_set<uint32_t> named;  // by a script or a scene
    World world;
    if (const auto* file = pak.findFile(level); file && world.read(file->data))
        for (const auto& chunk : world.chunks) {
            if (chunk.tag != WorldTag("BEHV")) continue;
            const std::string_view text(reinterpret_cast<const char*>(chunk.data.data()), chunk.data.size());
            for (size_t at = 0; (at = text.find('"', at)) != text.npos;) {
                const size_t end = text.find('"', at + 1);
                if (end == text.npos) break;
                named.insert(CalcLowerCRC(static_cast<const void*>(text.data() + at + 1), end - at - 1));
                at = end + 1;
            }
        }
    std::vector<uint32_t> out;
    ObjectTree tree;
    if (!tree.read(pak)) return out;
    const BodyNames bodies = ReadBodyNames(pak);
    for (const auto& place : PlacesOf(pak)) named.insert(place.prop);
    for (uint32_t i = 0; i < props.size(); ++i)
        if (const auto& r = props[i].record; r.cell >= 0 || r.degradable || named.contains(r.name) ||
            LeadsToBody(pak, tree, bodies, tree.find(props[i].objectOffset))) out.push_back(i);
    return out;
}

std::vector<uint32_t> CommonObjects(const WldPak& pak, std::string_view level) {
    ObjectTree tree;
    std::vector<StaticProp> props;
    std::vector<uint32_t> out;
    if (!tree.read(pak) || !ReadStaticProps(pak, props)) return out;
    const BodyNames bodies = ReadBodyNames(pak);
    const uint32_t own = CalcLowerCRC(static_cast<const void*>(level.data()), level.size());
    std::map<std::array<uint32_t, 3>, int> roots;
    for (const auto& mesh : tree.meshes)
        if (mesh.nameCrc != own) roots.emplace(std::array{0u, mesh.nameCrc, 0u}, mesh.object);
    for (const uint32_t i : SimulatedProps(pak, level, props)) roots.emplace(std::array{1u, props[i].record.name, 0u}, tree.find(props[i].objectOffset));
    for (const int o : TilesWithBodies(pak, tree, bodies)) roots.emplace(std::array{2u, tree.objects[size_t(o)].nameCrc, TileSet(tree, o)}, o);
    std::vector<bool> had(tree.objects.size());
    std::vector<SimNode> nodes;
    std::vector<int> objects;
    for (const auto& [key, root] : roots) {
        ReadNodes(pak, tree, bodies, root, key[0] != 0, nodes, objects, key[0] == 1 ? key[1] : 0);
        // What is above a prop is each copy's own matter: props that have it in common here may have one each there.
        const auto from = std::ranges::find(objects, root);
        for (const int o : std::ranges::subrange(from, objects.end()))
            if (!had[size_t(o)]) had[size_t(o)] = true, out.push_back(uint32_t(o));
    }
    return out;
}

Vec3 PlaceOf(const ObjectTree& tree, int object) {
    Vec3 at{};
    for (int o = object; o >= 0; o = tree.objects[size_t(o)].parent) {
        const auto& m = tree.objects[size_t(o)].local.m;
        at = {at.x * m[0][0] + at.y * m[1][0] + at.z * m[2][0] + m[3][0], at.x * m[0][1] + at.y * m[1][1] + at.z * m[2][1] + m[3][1],
              at.x * m[0][2] + at.y * m[1][2] + at.z * m[2][2] + m[3][2]};
    }
    return at;
}

uint32_t TileSet(const ObjectTree& tree, int object) {
    const Vec3 at = PlaceOf(tree, object);
    const auto step = [](float v) { return uint32_t(int32_t(std::floor(v * 2 + 0.25f))) & 0x7ff; };
    return 1 | step(at.x) << 21 | (step(at.y) & 0x1ff) << 12 | step(at.z) << 1;
}

std::vector<int> TilesWithBodies(const WldPak& pak, const ObjectTree& tree, const BodyNames& bodies) {
    std::vector<int> out;
    for (size_t i = 0; i < tree.objects.size(); ++i) {
        const Object& o = tree.objects[i];
        if (o.parent >= 0 || !(o.flags & Object::kLevelTile)) continue;
        bool leads = false;
        for (int c = o.child; c >= 0 && !leads; c = tree.objects[size_t(c)].sibling)
            leads = !(tree.objects[size_t(c)].flags & Object::kStaticProp) && LeadsToBody(pak, tree, bodies, c);
        if (leads) out.push_back(int(i));
    }
    return out;
}

bool ReadSimulation(const WldPak& pak, std::string_view level, std::vector<SimUnit>& out, std::string* error) {
    out.clear();
    const auto unit = [&](SimPart part, uint32_t name, uint32_t set = 0) -> std::vector<uint8_t>& {
        return out.emplace_back(SimUnit{part, name, set, {}}).data;
    };
    {
        const auto* file = pak.findFile(level);
        World world;
        if (!world.read(file ? file->data : Bytes{}, error)) return false;
        auto& data = unit(SimPart::World, 0);
        for (const auto& chunk : world.chunks) {
            if (!SimulatedChunk(chunk.tag)) continue;
            auto bytes = CleanChunk(chunk);
            // The films and the menu's camera are only seen.
            if (chunk.tag == WorldTag("WRLD")) bytes.resize(offsetof(WLDWorld, introMovie));
            Put(data, chunk.tag), Put(data, uint32_t(bytes.size())), PutList(data, bytes);
        }
    }
    {
        auto& data = unit(SimPart::Cells, 0);
        if (const auto* cells = pak.findFile("level.cell")) data.assign(cells->data.begin(), cells->data.end());
        DynamicCells dynamic;
        if (!dynamic.read(pak, error)) return false;
        auto& props = unit(SimPart::Cells, 1);
        for (const auto& cell : dynamic.cells) Put(props, cell.nameCrc), Put(props, uint32_t(cell.edges.size())), PutList(props, cell.edges);
    }
    LevelCollision c;
    ObjectTree tree;
    std::vector<StaticProp> props;
    if (!c.read(pak, error) || !tree.read(pak, error) || !ReadStaticProps(pak, props, error)) return false;
    const BodyNames bodies = ReadBodyNames(pak);
    const auto simulated = SimulatedProps(pak, level, props);
    std::unordered_map<uint32_t, uint32_t> hit;  // the name that a triangle knows a prop by -> the prop's
    for (const uint32_t i : simulated) hit.emplace(BodyName(pak, tree.objects[size_t(tree.find(props[i].objectOffset))]), props[i].record.name);
    hit.erase(0);
    for (uint32_t i = 0; i < c.world.size(); ++i) {
        const auto& mesh = c.world[i];
        auto& data = unit(SimPart::Collision, i);  // not the file's tree: the game builds its own
        Put(data, uint32_t(mesh.references.size())), Put(data, uint32_t(mesh.vertices.size())), Put(data, uint32_t(mesh.triangles.size()));
        for (const uint32_t r : mesh.references) Put(data, hit.contains(r) ? hit[r] : 0u);
        PutList(data, mesh.vertices), PutTriangles(data, mesh.triangles);
    }
    {
        // By model and name, as the physics looks for them. The members a kind does not use hold the exporter's memory.
        struct Of { std::map<uint32_t, const HavokBody*> bodies; std::map<uint32_t, const HavokShape*> shapes; std::vector<const ZeroHavokCSDescriptor*> joints; };
        std::map<uint32_t, Of> models;
        for (const auto& b : c.bodies) models[b.record._MSHNameCRC].bodies.try_emplace(b.record._transFormCRC, &b);
        for (const auto& s : c.shapes) models[s.record._MSHNameCRC].shapes.try_emplace(s.record._nameCRC, &s);
        for (const auto& j : c.constraints) models[j._MSHNameCRC].joints.push_back(&j);
        for (const auto& [name, of] : models) {
            auto& data = unit(SimPart::Bodies, name);
            Put(data, uint32_t(of.bodies.size())), Put(data, uint32_t(of.shapes.size())), Put(data, uint32_t(of.joints.size()));
            for (const auto& [key, b] : of.bodies) {
                auto r = b->record;
                r._pPrmitiveCRC.offset = 0;
                Put(data, r), PutList(data, b->shapes);
            }
            for (const auto& [key, s] : of.shapes) {
                auto r = s->record;
                if (r._etype != HavokShape::kBox) r._halfExtents = {};
                if (r._etype != HavokShape::kSphere) r._radius = 0;
                r._nVertices = int32_t(s->vertices.size()), r._nPlanes = int32_t(s->planes.size()), r._nPolygons = int32_t(s->triangles.size());
                r._pVertices.offset = r._pPlaneEquations.offset = r._pIndices.offset = r._pMOPP.offset = 0, r._moppSize = 0;
                Put(data, r), PutList(data, s->vertices), PutList(data, s->planes), PutTriangles(data, s->triangles);
            }
            for (const auto* j : of.joints) {
                // The members each kind reads (CHavokManager::CreateConstraint)
                const auto& r = *j;
                ZeroHavokCSDescriptor n;
                std::memset(static_cast<void*>(&n), 0, sizeof n);
                n._RB1TransformCRC = r._RB1TransformCRC, n._RB2TransformCRC = r._RB2TransformCRC, n._strength = r._strength, n._tau = r._tau;
                n._bIsBreakable = r._bIsBreakable, n._linBreakingStrength = r._linBreakingStrength, n._angBreakingStrength = r._angBreakingStrength;
                n._etype = r._etype, n._MSHNameCRC = r._MSHNameCRC;
                n._PositionA = r._PositionA, n._PositionB = r._PositionB, n._DirectionA = r._DirectionA, n._DirectionB = r._DirectionB;
                const bool ragdoll = r._etype == 2 || r._etype == 4 || r._etype == 5, hinge = r._etype == 3 || (r._etype == 0 && r._bIsLimited);
                if (ragdoll) n._twistMin = r._twistMin, n._twistMax = r._twistMax, n._planeMin = r._planeMin, n._planeMax = r._planeMax;
                if (hinge) n._range = r._range, n._maxLimitAngleA = r._maxLimitAngleA, n._limitFriction = r._limitFriction;
                if (ragdoll && r._etype != 2) n._limitFriction = r._limitFriction;
                if (r._etype == 0) n._bIsLimited = r._bIsLimited;
                if (ragdoll || hinge) n._planeAxisA = r._planeAxisA, n._planeAxisB = r._planeAxisB;
                Put(data, n);
            }
        }
    }
    {
        std::vector<SimNode> nodes;
        std::vector<int> objects;
        const uint32_t own = CalcLowerCRC(static_cast<const void*>(level.data()), level.size());
        for (const auto& mesh : tree.meshes) {
            if (mesh.nameCrc == own) continue;  // the level's own blocks: what is solid of them is above
            ReadNodes(pak, tree, bodies, mesh.object, false, nodes, objects);
            PutList(unit(SimPart::Models, mesh.nameCrc), nodes);
        }
        // Of the objects what lies in the way of a body: where they are
        const auto put = [&](std::vector<uint8_t>& data, SimProp p, size_t self) {
            for (size_t i = 0; i < nodes.size(); ++i) {
                SimNode& n = nodes[i];
                SimNode place{};
                place.kind = n.kind & 0xffff, place.body = n.body;
                if (i >= self) place.name = n.name, place.kind = n.kind & ~(1u << 16);
                std::memcpy(place.local, n.local, sizeof place.local);
                if (p.record.degradable && i == self) std::memcpy(place.size, n.size, sizeof place.size), std::memcpy(place.centre, n.centre, sizeof place.centre);
                n = place;
            }
            Put(data, p), PutList(data, nodes);
        };
        for (const uint32_t i : simulated) {
            const int object = tree.find(props[i].objectOffset);
            const auto& r = props[i].record;
            ReadNodes(pak, tree, bodies, object, true, nodes, objects, r.name);
            SimProp p{};
            p.record.name = r.name, p.record.mesh = r.mesh, p.record.subtype = r.subtype, p.record.parameter = r.parameter, p.record.cell = r.cell;
            p.record.health = r.health, p.record.maxHealth = r.maxHealth, p.record.degradable = r.degradable, p.record.ownGroup = r.ownGroup;
            p.record.pinned = r.pinned, p.record.killCover = r.killCover, p.record.dmgFlags = r.dmgFlags;
            p.above = uint32_t(std::ranges::find(objects, object) - objects.begin());
            put(unit(SimPart::Props, r.name), p, p.above);
        }
        for (const int object : TilesWithBodies(pak, tree, bodies)) {
            ReadNodes(pak, tree, bodies, object, true, nodes, objects);
            SimProp p{};
            p.record.name = tree.objects[size_t(object)].nameCrc, p.above = SimProp::kTile;
            put(unit(SimPart::Props, p.record.name, TileSet(tree, object)), p, 0);
        }
    }
    for (uint32_t i = 0; i < pak.count(ANIMATION_SET); ++i) {
        AnimationSetFile set;
        if (!set.read(pak, i, error)) return false;
        PutList(unit(SimPart::Clips, 0, set.nameCrc), set.bones);
        for (const auto& clip : set.clips) {
            auto& data = unit(SimPart::Clips, clip.nameCrc, set.nameCrc);
            Put(data, clip.duration), Put(data, clip.rootTravel), Put(data, clip.rootTravelLength), Put(data, uint32_t(clip.primary));
            const size_t at = data.size();
            data.resize(at + clip.unpackedSize);
            if (!UnpackClipData(clip, std::span(data).subspan(at), error)) return false;
        }
    }
    {
        const SimVoices voices = ReadVoices(pak);
        auto& data = unit(SimPart::Voices, 0);
        Put(data, uint32_t(voices.several.size())), PutList(data, voices.several), PutList(data, voices.single);
    }
    return true;
}
}  // namespace fswth::import

// Cells, occluders, sound map, light tree, vehicle streams, particle effects, prop footprints and the collision:
// made-up files, damaged ones, every level of the build.
#include <cmath>
#include <map>
#include <set>
#include <string>

#include "import/collision.h"
#include "import/leveldata.h"
#include "test_pak.h"

using namespace fswth::test;

namespace {
struct BitWriter {  // CBitStream: highest bit first
    Buffer b;
    size_t n = 0;
    BitWriter& put(uint32_t v, unsigned bits) {
        while (bits--) {
            if (!(n & 7)) b.push_back(0);
            b.back() |= uint8_t((v >> bits & 1) << (7 - (n & 7)));
            ++n;
        }
        return *this;
    }
    BitWriter& f32(float v) { return put(std::bit_cast<uint32_t>(v), 32); }
};

void CellRules() {
    Writer w;
    w.u32(0x4c4543).u16(2).u16(3);
    for (const char* name : {"yard", "a"}) {
        Buffer n(32);
        std::memcpy(n.data(), name, std::strlen(name));
        w.bytes(n).u16(name[1] ? 2 : 0).f32(1.5f);
    }
    w.u8(2);
    w.u16(1).u16(64 | 1024).f32(.25f).floats({0, 0, 4, 0});
    w.u16(0xffff).u16(512).f32(0).floats({4, 0, 4, 4});
    w.u8(1).u16(0).u16(0).f32(0).floats({4, 0, 0, 0});
    CellMap map;
    std::string error;
    CHECK(map.read(w.b, &error) && map.cells.size() == 2 && map.cells[0].name == "yard" && map.cells[0].flags == CellMap::kIndoor);
    CHECK(map.cells[0].edges.size() == 2 && map.cells[0].edges[0].cell == 1 && map.cells[0].edges[1].cell == -1);
    CHECK(map.cells[0].edges[0].flags == (CellMap::kCover | CellMap::kCornerHigh) && map.cells[0].edges[0].b.x == 4);
    CHECK(map.cells[1].edges.at(0).cell == 0 && map.cells[1].plane == 1.5f);
    Damage(w.b, [&](Bytes f) { return map.read(f); });
}
void OccluderRules() {
    Writer w;
    w.words({0x3243434f, 4, 4, 20, 28}).u16(0).u16(1).u16(2).u16(3).floats({0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0});
    Occluders o;
    CHECK(o.read(w.b) && o.strip.size() == 4 && o.vertices.size() == 4 && o.vertices[3].y == 1);
    Damage(w.b, [&](Bytes f) { return o.read(f); });
}
void SoundMapRules() {
    Writer w;
    w.u32(0x32504d53).u16(2).floats({0, 1, 2, 3}).u16(2);
    w.u8(5).u16(1).u16(0).u16(1).u16(1).u8(0).u16(0);
    SoundMap m;
    CHECK(m.read(w.b) && m.nodes.size() == 2 && m.nodes[1].y == 3 && m.rooms.size() == 2);
    CHECK(m.rooms[0].environment == 5 && m.rooms[0].walls.at(0).room == 1 && m.rooms[1].walls.empty());
    Damage(w.b, [&](Bytes f) { return m.read(f); });
}
void StreamRules() {
    BitWriter w;
    w.put(0x34525453, 32);
    w.put(1, 1).put(uint32_t(-30) & 127, 7).put(0, 1).put(31, 6).put(1, 1).put(0, 1);
    w.put(1, 1).f32(1).f32(2).f32(3).put(1, 1).f32(0).f32(1).f32(0).f32(0).put(1, 1).put(0x1234, 32);
    w.put(0, 4);
    w.put(0, 1).put(1, 1).f32(4).f32(5).f32(6).put(0, 2);
    VehicleStream s;
    std::string error;
    CHECK(s.read(w.b, &error) && s.version == 4 && s.frames.size() >= 3);
    if (s.frames.size() >= 3) {
        CHECK(s.frames[0].steer == -.5f && s.frames[0].throttle == 31 && s.frames[0].turbo && !s.frames[0].handbrake);
        CHECK(s.frames[0].sound == 0x1234 && s.frames[1].sound == 0 && s.frames[1].position.z == 3 && s.frames[1].rotation.y == 1);
        CHECK(s.frames[2].position.x == 4);
    }
    Damage(w.b, [&](Bytes f) { return s.read(f); }, 20000, false);
    // the first version: whole frames, no tag
    BitWriter one;
    one.f32(.5f).f32(1).f32(2).f32(3).f32(1).f32(0).f32(0).f32(0).f32(1);
    for (int i = 0; i < 8; ++i) one.put(uint32_t(i), 32);
    CHECK(one.b.size() == 68 && s.read(one.b, &error) && s.version == 1 && s.frames.size() == 1 && s.frames[0].steer == .5f && s.frames[0].position.y == 2);
    Damage(one.b, [&](Bytes f) { return s.read(f); }, 20000, false);
    CHECK(!s.read({}));
}
void PakRules() {
    TestPak t;
    t.sys.resize(0x800);
    auto put = [&](size_t at, const auto& r) { std::memcpy(&t.sys[at], &r, sizeof r); };
    CParticleDesc d{};
    d._lName = 7, d._pFirstState.offset = 0x540;
    CParticleState a{}, b{};
    a._pNextState.offset = uint32_t(0x540 + sizeof a);
    t.table(PSE_DESCRIPTOR, sizeof d, 0x400, 1), t.table(PSE_STATE, sizeof a, 0x540, 2);
    put(0x400, d), put(0x540, a), put(0x540 + sizeof a, b);
    CAIDynamicCellPrototype c{9, 1, {0x740}};
    t.table(DYNAMIC_CELL_DESCRIPTOR, sizeof c, 0x700, 1);
    put(0x700, c);
    put(0x740, CAIDynamicCellPrototype::CEdge{{{1, 2, 3}, {4, 5, 6}}, .5f, 64, 11});
    WldPak pak;
    std::string error;
    CHECK(pak.load(t.file(false), &error));
    ParticleEffects p;
    CHECK(p.read(pak, &error) && p.find(7) && !p.find(8) && p.find(7)->firstState == 0 && p.find(7)->nested == -1);
    CHECK(p.states.size() == 2 && p.states[0].next == 1 && p.states[1].next == -1);
    DynamicCells cells;
    CHECK(cells.read(pak, &error) && cells.cells.size() == 1 && cells.cells[0].edges.at(0)._akNodes[1].x == 4 && cells.cells[0].edges[0]._kName == 11);
    // the states in a circle, a state that is no state, edges past the end
    b._pNextState.offset = 0x540;
    put(0x540 + sizeof a, b);
    CHECK(pak.load(t.file(false)) && !p.read(pak, &error) && error.find("circle") != std::string::npos);
    b._pNextState.offset = 0x544;
    put(0x540 + sizeof a, b);
    CHECK(pak.load(t.file(false)) && !p.read(pak));
    c._nEdges = 1000;
    put(0x700, c);
    CHECK(pak.load(t.file(false)) && !cells.read(pak));
}
void CollisionRules() {
    Writer h, m;
    h.u32(0x54524900);
    h.u16(1).u16(3).u32(1).u32(0xabc).floats({0, 0, 0, 1, 0, 0, 0, 0, 1}).u16(0).u16(1).u16(2).u16(0x3000);
    h.u16(0).u16(0).u32(0).u16(0).u16(0).u32(0);
    m.u32(0x4d4f5030).u8(1).u8(0).u8(0).floats({1, 2, 3, 64}).u32(3).u8(1).u8(2).u8(3);
    std::array<CollisionMesh, 3> out;
    std::string error;
    CHECK(ReadCollisionWorld(h.b, m.b, out, &error) && out[0].triangles.size() == 1 && out[1].triangles.empty());
    CHECK(out[0].references.at(0) == 0xabc && out[0].triangles.at(0).info >> 12 == 3 && out[0].triangles[0].reference() == 0);
    CHECK(out[0].mopp.scale == 64 && out[0].mopp.code.size() == 3 && out[0].mopp.offset.z == 3);
    CHECK(ReadCollisionWorld({}, {}, out) && out[0].vertices.empty());
    Damage(h.b, [&](Bytes f) { return ReadCollisionWorld(f, m.b, out); });
    Damage(m.b, [&](Bytes f) { return ReadCollisionWorld(h.b, f, out); });
}
}  // namespace

void LevelDataRules() {
    CellRules();
    OccluderRules();
    SoundMapRules();
    StreamRules();
    PakRules();
    CollisionRules();
}

// Everything but the .stream files, which the coverage goes through.
void LevelDataData(const std::string& name, const WldPak& pak) {
    std::string error;
    auto good = [&](bool ok, const char* what) {
        if (!ok) ++failures, std::cerr << name << ": " << what << ": " << error << "\n";
        return ok;
    };
    ParticleEffects particles;
    good(particles.read(pak, &error), "particles");
    DynamicCells dynamic;
    good(dynamic.read(pak, &error), "dynamic cells");
    std::vector<StaticProp> props;
    good(ReadStaticProps(pak, props, &error), "static props");
    if (pak.shell()) return;

    CellMap cells;
    Occluders occluders;
    SoundMap sounds;
    fsw::scene::LightTree lights;
    LevelCollision collision;
    auto file = [&](const char* file) {
        const auto* f = pak.findFile(file);
        if (!f) error = "missing";
        return f ? f->data : Bytes{};
    };
    good(cells.read(file("level.cell"), &error), "level.cell");
    good(occluders.read(file("level.occ"), &error), "level.occ");
    good(sounds.read(file("level.smp"), &error), "level.smp");
    good(ReadLightTree(pak, lights, &error), "level.ltr");
    good(collision.read(pak, &error), "collision");

    // A cell's edges go once around it; a link and the edge it leads back over belong together.
    size_t edges = 0, open = 0, oneWay = 0, links = 0;
    for (size_t i = 0; i < cells.cells.size(); ++i) {
        const auto& c = cells.cells[i];
        for (size_t k = 0; k < c.edges.size(); ++k) {
            const auto& e = c.edges[k];
            const auto& next = c.edges[(k + 1) % c.edges.size()];
            ++edges;
            open += std::hypot(e.b.x - next.a.x, e.b.y - next.a.y) > .01f;
            if (e.cell < 0) continue;
            ++links;
            bool back = false;
            for (const auto& o : cells.cells[size_t(e.cell)].edges) back |= o.cell == int(i);
            oneWay += !back;
        }
    }
    size_t bytes = 0, shapesMissing = 0;
    for (const auto& m : collision.world) bytes += m.mopp.code.size();
    std::set<uint32_t> shapes;
    std::map<uint32_t, int> types;
    for (const auto& s : collision.shapes) shapes.insert(s.record._nameCRC), ++types[s.record._etype];
    for (const auto& b : collision.bodies)
        for (uint32_t s : b.shapes) shapesMissing += !shapes.contains(s);
    const auto* temp = pak.findFile("havok_temp");
    size_t used = 0;
    for (const auto& s : collision.shapes)
        if (s.record._etype == HavokShape::kConcave) used = std::max(used, size_t(s.record._pMOPP.offset) + size_t(s.record._moppSize));
    std::cout << name << ": " << cells.cells.size() << " cells with " << edges << " edges (" << open << " gaps, " << links << " links, " << oneWay
              << " one way), " << occluders.strip.size() << " occluder indices, " << sounds.rooms.size() << " sound rooms, "
              << lights.segments.size() << " light segments, " << particles.descs.size() << " effects, " << dynamic.cells.size() << " footprints, "
              << props.size() << " static props\n"
              << name << ": collision: " << collision.world[0].triangles.size() << " + " << collision.world[1].triangles.size() << " + "
              << collision.world[2].triangles.size() << " triangles, " << bytes << " bytes of trees, " << collision.bodies.size() << " bodies, "
              << types[0] << " boxes, " << types[1] << " spheres, " << types[3] << " hulls, " << types[4] << " concave, "
              << collision.constraints.size() << " constraints; bodies' shapes not in the pak: " << shapesMissing << "; not read: "
              << (temp ? temp->data.size() - used : 0) << " bytes at the end of havok_temp\n";
}

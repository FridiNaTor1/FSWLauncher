// Materials, the object hierarchy and the world file.
#include <map>
#include <random>
#include <set>
#include <string>

#include "import/level.h"
#include "import/world.h"
#include "test_pak.h"

using namespace fswth::test;

namespace {
void Chunk(Buffer& f, const char (&tag)[5], size_t size) {
    Put(f, f.size(), WorldTag(tag));
    Put(f, f.size(), uint32_t(size));
    f.resize(f.size() + size);
}
Buffer TestWorld() {
    Buffer f;
    Put(f, 0, World::kVersion), Put(f, 4, 2);
    for (char c : {'a', 'b', '\0', '\0'}) f.push_back(uint8_t(c));  // "ab" and an empty name
    const size_t at = f.size();
    Put(f, at, 0);
    Chunk(f, "PROP", 112);
    Put(f, f.size() - 112 + 0x44, 0x1234);
    Chunk(f, "SLDR", 172);
    Put(f, at, uint32_t(f.size() - at - 4));
    return f;
}

// A root with a child that has a sibling; the root's own sibling; the root named.
TestPak TreePak() {
    TestPak t;
    t.sys.resize(0xa00);
    t.table(ZERO_OBJECT, 0xd0, 0x400, 3);
    t.table(CLOD_OBJECT, 0x100, 0x680, 1);
    t.table(NAMED_MESH, 8, 0x780, 1);
    t.table(MATERIAL, 0x11c, 0x800, 1);
    Put(t.sys, 0x400 + 0x14, 0x4d0), Put(t.sys, 0x400 + 0x18, 0x680);
    Put(t.sys, 0x4d0 + 0x10, 0x400), Put(t.sys, 0x4d0 + 0x18, 0x5a0);
    Put(t.sys, 0x5a0 + 0x10, 0x400);
    Put(t.sys, 0x680 + 0xf4, 0x5a0), Put(t.sys, 0x680 + 0xf0, 45u << 16);
    Put(t.sys, 0x780, 77), Put(t.sys, 0x784, 0x400);
    Put(t.sys, 0x800 + 0x98, 0x04041803), Put(t.sys, 0x800 + 0xa4, 2), Put(t.sys, 0x800 + 0x54, 0x60);
    return t;
}
}  // namespace

void LevelRules() {
    const Buffer f = TestWorld();
    World world;
    std::string error;
    CHECK(world.read(f, &error) && world.names.size() == 2 && world.names[0] == "ab" && world.names[1].empty());
    CHECK(world.chunks.size() == 2 && world.chunks[0].tag == WorldTag("PROP"));
    WLDProp prop;
    CHECK(ReadRecord(world.chunks[0].data, prop) && prop.mesh == 0x1234);
    WLDVehicle vehicle;
    CHECK(!ReadRecord(world.chunks[1].data, vehicle));
    for (size_t n = 0; n < f.size(); ++n) CHECK(!world.read(Bytes(f).first(n)));
    std::mt19937 random(9);
    for (int round = 0; round < 20000; ++round) {
        Buffer bad = f;
        bad[random() % bad.size()] = uint8_t(random());
        (void)world.read(bad);
    }

    const TestPak t = TreePak();
    WldPak pak;
    ObjectTree tree;
    std::vector<MaterialDesc> materials;
    CHECK(pak.load(t.file(false), &error) && tree.read(pak, &error) && ReadMaterials(pak, materials, &error));
    CHECK(tree.objects.size() == 4 && tree.objects[0].child == 1 && tree.objects[1].sibling == 2 && tree.objects[0].sibling == 3);
    CHECK(tree.objects[3].type == CLOD_OBJECT && tree.objects[3].lodObject == 2 && tree.objects[3].lodDistance == 45);
    CHECK(tree.findMesh(77) == 0 && tree.findMesh(78) == -1);
    CHECK(materials[0].flags == 3 && materials[0].type == 0x18 && materials[0].data == 4 && materials[0].textures[0] == -1 && materials[0].textures[1] == 0);
    for (int round = 0; round < 20000; ++round) {
        TestPak bad = t;
        const size_t at = 0x400 + (random() % 0x540 & ~3u);
        Put(bad.sys, at, random() % 2 ? random() % 0xa00 : 0x400 + 0xd0 * (random() % 3));
        if (!pak.load(bad.file(false))) continue;
        (void)tree.read(pak);
        (void)ReadMaterials(pak, materials);
    }
}

void LevelData(const std::string& name, const WldPak& pak) {
    std::string error;
    auto fail = [&](const std::string& what) { ++failures, std::cerr << name << ": " << what << "\n"; };
    std::vector<MaterialDesc> materials;
    ObjectTree tree;
    if (!ReadMaterials(pak, materials, &error)) fail(error);
    if (!tree.read(pak, &error)) return fail(error);
    if (pak.shell()) return;
    std::set<uint32_t> known;
    for (auto n : pak.names()) known.insert(CalcLowerCRC(static_cast<const void*>(n.data()), n.size()));
    size_t unnamed = 0;
    for (const auto& o : tree.objects) unnamed += o.nameCrc && !known.contains(o.nameCrc);
    const auto* file = pak.findFile(name.substr(0, name.size() - 4));
    World world;
    if (!file || !world.read(file->data, &error)) return fail("world: " + error);
    std::map<uint32_t, int> tags;
    size_t missing = 0;
    for (const auto& c : world.chunks) {
        ++tags[c.tag];
        uint32_t mesh = 0;
        if (WLDWorld w; c.tag == WorldTag("WRLD") && ReadRecord(c.data, w)) mesh = w.mesh;
        if (WLDProp p; (c.tag == WorldTag("PROP") || c.tag == WorldTag("SWPN") || c.tag == WorldTag("VHCL")) && ReadRecord(c.data, p)) mesh = p.mesh;
        if (WLDAnimProp p; c.tag == WorldTag("APRP") && ReadRecord(c.data, p)) mesh = p.mesh;
        if (mesh && tree.findMesh(mesh) < 0) ++missing;
    }
    if (tags[WorldTag("WRLD")] != 1) fail("not one WRLD chunk");
    // HB_houseboats places one static prop that its table does not have, and so do two levels of the PC's.
    const bool one = name == "HB_houseboats.pak" || name == "MO_MPmonastery.pak" || name == "MO_endmonastery.pak";
    const int uncompiled = tags[WorldTag("SPRP")] - int(pak.count(STATIC_PROP_DESCRIPTOR));
    if (uncompiled < 0 || uncompiled > one) fail(std::to_string(uncompiled) + " static props that were not compiled");
    if (uint32_t(tags[WorldTag("DCEL")]) != pak.count(DYNAMIC_CELL_DESCRIPTOR)) fail("dynamic cells that were not compiled");
    std::cout << name << ": " << materials.size() << " materials, " << tree.objects.size() << " objects (" << unnamed << " without a known name), "
              << tree.meshes.size() << " named meshes, " << world.chunks.size() << " world chunks, " << missing << " without their mesh"
              << (tree.badMatrices ? ", 1 hidden object without a matrix" : "") << "\n";
}

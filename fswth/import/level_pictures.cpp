// Nothing solid in a level goes unseen, whatever a release lacks. A cover whose picture became an object of its own (a
// desk in the PS2's parliament, there gone from ten metres on) gets it back; what has none looks like something alike.
// (The covers that the common game adds have the picture of another prop of their model: level_corrections.cpp.)
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>
#include <set>
#include <unordered_set>

#include "import/canonical.h"
#include "import/level.h"
#include "import/leveldata.h"
#include "import/mesh.h"
#include "import/world.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
// A model that has no body, but should be seen: it looks like the props whose objects have that name
struct Alike { std::string_view level, model, like; };
constexpr Alike kAlike[] = {
    {"bd_startbusdepot", "gb_prp_decalimpact_01", "gb_prp_scorchdecal_01"},  // what the blast leaves on the road
};

struct Box { std::array<float, 3> low, high; };

uint32_t Name(std::string_view s) { return CalcLowerCRC(static_cast<const void*>(s.data()), s.size()); }

struct Pictures {
    explicit Pictures(const WldPak& p) : pak(p) {}
    bool read(std::string* error) {
        if (!tree.read(pak, error) || !ReadStaticProps(pak, props, error)) return false;
        for (uint32_t i = 0; i < pak.count(ZERO_PALETTE_MESH); ++i)
            if (Mesh m; ReadMesh(pak, ZERO_PALETTE_MESH, i, m) && !m.primitives.empty()) drawnBones.insert(m.bones.begin(), m.bones.end());
        return true;
    }
    // Has a mesh with something in it; a skin or a palette counts for the objects that carry it
    bool drawn(const Object& o, bool plain = false) const {
        const uint32_t meshes = pak.count(ZERO_MESH), skins = pak.count(ZERO_SKIN_MESH);
        if (!plain && drawnBones.contains(o.offset)) return true;
        if (o.mesh < 0 || (plain && uint32_t(o.mesh) >= meshes)) return false;
        const uint32_t i = uint32_t(o.mesh);
        Mesh m;
        return (i < meshes ? ReadMesh(pak, ZERO_MESH, i, m) : i < meshes + skins ? ReadMesh(pak, ZERO_SKIN_MESH, i - meshes, m)
            : ReadMesh(pak, ZERO_PALETTE_MESH, i - meshes - skins, m)) && !m.primitives.empty();
    }
    bool seen(int object) const {
        if (drawn(tree.objects[size_t(object)])) return true;
        for (int o = tree.objects[size_t(object)].child; o >= 0; o = tree.objects[size_t(o)].sibling)
            if (seen(o)) return true;
        return false;
    }
    static bool near(const Matrix& a, const Matrix& b) {
        for (size_t k = 0; k < 16; ++k)
            if (std::fabs(a.m[k >> 2][k & 3] - b.m[k >> 2][k & 3]) > 0.01f) return false;
        return true;
    }
    // Another object of the same parent, at the same place, that is no prop
    int apart(int object) const {
        const Object& mine = tree.objects[size_t(object)];
        if (mine.parent < 0) return -1;
        for (int i = tree.objects[size_t(mine.parent)].child; i >= 0; i = tree.objects[size_t(i)].sibling) {
            const Object& o = tree.objects[size_t(i)];
            if (i != object && o.child < 0 && o.type == mine.type && near(o.local, mine.local) && drawn(o, true)
                && std::ranges::none_of(props, [&](const StaticProp& p) { return p.objectOffset == o.offset; })) return i;
        }
        return -1;
    }
    static std::optional<Box> size(const Object& o) {
        const float* half = &o.size.x;
        const float* centre = &o.centre.x;
        Box box{};
        for (size_t k = 0; k < 3; ++k) box.low[k] = centre[k] - half[k], box.high[k] = centre[k] + half[k];
        return half[0] > 0 && half[2] > 0 ? std::optional(box) : std::nullopt;
    }

    const WldPak& pak;
    ObjectTree tree;
    std::vector<StaticProp> props;
    std::unordered_set<uint32_t> drawnBones;
};

using Place = std::array<std::array<float, 4>, 4>;  // row vectors
constexpr Place kHere{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
Place Multiply(const Place& a, const Place& b) {
    Place out{};
    for (size_t r = 0; r < 4; ++r)
        for (size_t c = 0; c < 4; ++c)
            for (size_t k = 0; k < 4; ++k) out[r][c] += a[r][k] * b[k][c];
    return out;
}
// What brings one box into the other; something flat keeps its height
Place Stretch(const Box& from, const Box& to) {
    Place out{};
    for (size_t k = 0; k < 3; ++k) {
        const float was = from.high[k] - from.low[k], is = to.high[k] - to.low[k];
        out[k][k] = was > 0.01f && is > 0.01f ? is / was : 1;
        out[3][k] = to.low[k] - from.low[k] * out[k][k];
    }
    out[3][3] = 1;
    return out;
}
struct Part { int below, mesh, like; Place local; };  // objects of the tree
}  // namespace

bool UnseenThings(const WldPak& pak, std::string_view level, std::vector<uint32_t>& out, std::string* error) {
    Pictures here(pak);
    if (!here.read(error)) return false;
    for (const StaticProp& p : here.props)
        if ((p.record.cell >= 0 || p.record.degradable) && !here.seen(here.tree.find(p.objectOffset))) out.push_back(p.record.name);
    // The props, weapons and moving things that the world file places, if they have a body
    const auto* file = pak.findFile(level);
    World world;
    if (!file || !world.read(file->data, error)) return false;
    std::set<uint32_t> bodies;
    for (uint32_t i = 0; i < pak.count(HK_RB_DESCRIPTOR); ++i) bodies.insert(U32(pak.record(HK_RB_DESCRIPTOR, i), offsetof(ZeroHavokRBDescriptor, _MSHNameCRC)));
    for (const auto& c : world.chunks) {
        const size_t at = c.tag == WorldTag("PROP") || c.tag == WorldTag("SWPN") ? 68 : c.tag == WorldTag("APRP") ? 72 : 0;
        if (!at || !Fits(c.data, at, 4)) continue;
        const uint32_t mesh = U32(c.data, at);
        bool seen = !bodies.contains(mesh);
        for (int o = here.tree.findMesh(mesh); o >= 0 && !seen; o = here.tree.objects[size_t(o)].sibling) seen = here.seen(o);
        if (!seen) out.push_back(mesh);
    }
    return true;
}

bool ShowEverything(WldPak& pak, std::string_view level, std::string* error) {
    Pictures here(pak);
    if (!here.read(error)) return false;
    std::vector<Part> parts;
    const auto show = [&](int object, const Box& box, int like, const Box& its) {
        const auto add = [&](int o, const Place& at, const auto& self) -> void {
            const Object& from = here.tree.objects[size_t(o)];
            if (here.drawn(from, true)) parts.push_back({object, o, like, at});
            for (int c = from.child; c >= 0; c = here.tree.objects[size_t(c)].sibling) {
                Place local;
                std::memcpy(local.data(), &here.tree.objects[size_t(c)].local, sizeof local);
                self(c, Multiply(local, at), self);
            }
        };
        add(like, Stretch(its, box), add);
    };
    for (const StaticProp& p : here.props) {
        const int object = here.tree.find(p.objectOffset);
        if ((p.record.cell < 0 && !p.record.degradable) || here.seen(object)) continue;
        const int apart = here.apart(object);
        if (apart < 0) continue;
        const uint32_t from = here.tree.objects[size_t(apart)].offset, to = here.tree.objects[size_t(object)].offset;
        pak.write(to + 0xc0, U32(pak.sys(), from + 0xc0), true);
        for (uint32_t k = 0x60; k < 0x7c; k += 4) pak.write(to + k, U32(pak.sys(), from + k));
        pak.write(from + 0xc0, 0);
    }
    for (const Alike& a : kAlike) {
        if (a.level != level) continue;
        const int object = here.tree.findMesh(Name(a.model));
        const auto like = std::ranges::find(here.props, Name(a.like), [&](const StaticProp& p) { return here.tree.objects[size_t(here.tree.find(p.objectOffset))].nameCrc; });
        if (object < 0 || here.seen(object) || like == here.props.end()) continue;
        const int o = here.tree.find(like->objectOffset);
        const auto box = Pictures::size(here.tree.objects[size_t(object)]), its = Pictures::size(here.tree.objects[size_t(o)]);
        if (box && its) show(object, *box, o, *its);
    }
    if (parts.empty()) return true;

    // (records move when their table grows; meshes don't)
    const auto number = [&](int object) { return uint32_t(pak.indexOf(here.tree.objects[size_t(object)].type, here.tree.objects[size_t(object)].offset)); };
    struct Step { TObjType type; uint32_t object, mesh, cull; std::vector<uint8_t> size, flags; };
    std::vector<Step> steps;
    for (const Part& p : parts) {
        const Bytes from = pak.at(here.tree.objects[size_t(p.mesh)].offset, 0xd0);
        steps.push_back({here.tree.objects[size_t(p.below)].type, number(p.below), U32(from, 0xc0), U32(from, 0xc4),
            {from.begin() + 0x60, from.begin() + 0x7c}, {from.begin(), from.begin() + 0xc}});
    }
    const uint32_t first = pak.count(ZERO_OBJECT);
    pak.growTable(ZERO_OBJECT, uint32_t(parts.size()));
    for (size_t i = 0; i < parts.size(); ++i) {
        const Step& s = steps[i];
        const uint32_t object = pak.table(ZERO_OBJECT) + (first + uint32_t(i)) * pak.stride(ZERO_OBJECT);
        const uint32_t above = pak.table(s.type) + s.object * pak.stride(s.type), next = U32(pak.sys(), above + 0x14);
        pak.write(object, s.flags);
        pak.write(object + 0x10, above, true);
        pak.write(object + 0x18, next, next != 0);
        pak.write(above + 0x14, object, true);
        pak.write(object + 0x20, Bytes(reinterpret_cast<const uint8_t*>(&parts[i].local), 64));
        pak.write(object + 0x60, s.size);
        pak.write(object + 0x80, Bytes(reinterpret_cast<const uint8_t*>(&kHere), 64));
        pak.write(object + 0xc0, s.mesh, true);
        pak.write(object + 0xc4, s.cull);
        pak.write(object + 0xc8, uint32_t(Object::kOwn));
    }
    return true;
}
}  // namespace fswth::import

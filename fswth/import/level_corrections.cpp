// Puts the common game's units (simulation.h) into a level that has others: the records and files of the pak are
// changed, so that everything behind it reads the same from every release. What a release draws stays its own: a part of
// a model that stands elsewhere there keeps its picture on an object of its own below it (Object::kOwn).
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <set>
#include <type_traits>
#include <unordered_map>

#include "import/animation.h"
#include "import/canonical.h"
#include "import/collision.h"
#include "import/corrections.h"
#include "import/text.h"
#include "import/world.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
using Data = std::vector<uint8_t>;
using Units = std::map<SimKey, const Data*>;

template <class T> requires std::is_trivially_copyable_v<T>
void Put(Data& out, const T& v) {
    const auto* p = reinterpret_cast<const uint8_t*>(&v);
    out.insert(out.end(), p, p + sizeof v);
}
void Put(Data& out, Bytes data) { out.insert(out.end(), data.begin(), data.end()); }

// Reads on; past the end everything is 0 and `good` false.
struct Reader {
    Bytes data;
    size_t at = 0;
    bool good = true;
    Bytes take(uint64_t n) {
        if (!Fits(data, at, n)) return good = false, Bytes{};
        at += size_t(n);
        return data.subspan(at - size_t(n), size_t(n));
    }
    template <class T> T get() {
        T v{};
        if (const Bytes b = take(sizeof v); !b.empty()) std::memcpy(static_cast<void*>(&v), b.data(), sizeof v);
        return v;
    }
    uint32_t u32() { return get<uint32_t>(); }
    size_t count(size_t unit) {
        const uint32_t n = u32();
        return Fits(data, at, uint64_t(n) * unit) ? n : (good = false, 0);
    }
    // simulation.cpp's PutTriangles
    Data triangles(size_t n) {
        Data out;
        uint16_t last = 0;
        for (size_t i = 0; good && i < n; ++i) {
            auto t = get<std::array<uint16_t, 4>>();
            t[0] = uint16_t(t[0] + last), t[1] = uint16_t(t[1] + t[0]), t[2] = uint16_t(t[2] + t[0]);
            last = t[0];
            Put(out, t);
        }
        return out;
    }
};

// ---- The world file: the common chunks; those that are only seen or heard are the release's, behind the ones they had before them
bool WorldFile(WldPak& pak, std::string_view level, const Data& common) {
    World own;
    const auto* file = pak.findFile(level);
    if (!file || !own.read(file->data)) return false;
    std::vector<WorldPart> chunks, out;
    for (Reader r{common}; r.at < common.size();) {
        const uint32_t tag = r.u32();
        const Bytes data = r.take(r.u32());
        if (!r.good) return false;
        chunks.push_back({tag, Data(data.begin(), data.end())});
    }
    std::vector<std::vector<const WorldChunk*>> after(chunks.size() + 1);  // [0]: before the first
    size_t place = 0;
    for (const auto& c : own.chunks) {
        if (!SimulatedChunk(c.tag)) {
            after[place].push_back(&c);
            continue;
        }
        const Data clean = CleanChunk(c);
        for (size_t i = place; i < chunks.size(); ++i) {
            Data& to = chunks[i].data;
            if (chunks[i].tag != c.tag) continue;
            if (c.tag == WorldTag("WRLD") && to.size() < clean.size()) to.insert(to.end(), clean.begin() + ptrdiff_t(to.size()), clean.end());
            else if (to != clean) continue;
            place = i + 1;
            break;
        }
    }
    for (size_t i = 0; i <= chunks.size(); ++i) {
        if (i) out.push_back(std::move(chunks[i - 1]));
        for (const auto* c : after[i]) out.push_back({c->tag, Data(c->data.begin(), c->data.end())});
    }
    pak.setFile(file->crc, WriteWorld(own.names, out));
    return true;
}

bool Footprints(WldPak& pak, const Data& common) {
    Data records;
    for (Reader r{common}; r.at < common.size();) {
        const uint32_t name = r.u32(), edges = r.u32();
        const Bytes data = r.take(uint64_t(edges) * sizeof(CAIDynamicCellPrototype::CEdge));
        if (!r.good) return false;
        Put(records, name), Put(records, edges), Put(records, edges ? pak.append(data) : 0u);
    }
    pak.newTable(DYNAMIC_CELL_DESCRIPTOR, sizeof(CAIDynamicCellPrototype), records, {offsetof(CAIDynamicCellPrototype, _pEdges)});
    return true;
}

// The static world. A triangle belongs to an object: a prop that counts is given by its name; the others are walls and
// decorations, which only marks on them ask for, so there it is the release's own object at that place.
class StaticWorld {
public:
    // Before anything is changed
    bool read(const WldPak& pak) {
        if (pak.havokData().empty()) return true;
        if (!ReadCollisionWorld(pak.havokData(), {}, m_own, nullptr, false)) return false;
        ObjectTree tree;
        if (!tree.read(pak)) return false;
        for (const Object& o : tree.objects)
            m_objects.emplace(U32(pak.sys(), size_t(o.offset) + kBodyName), std::pair{o.type, uint32_t(pak.indexOf(o.type, o.offset))});
        return true;
    }
    // When the objects are done
    bool write(WldPak& pak, std::string_view level, const std::vector<const Data*>& meshes) const {
        if (pak.havokData().empty()) return true;
        std::map<uint32_t, uint32_t> props;
        {
            std::vector<StaticProp> list;
            if (!ReadStaticProps(pak, list)) return false;
            for (const uint32_t i : SimulatedProps(pak, level, list)) props.emplace(list[i].record.name, list[i].objectOffset);
        }
        Data out;
        Put(out, 0x54524900u);
        for (size_t m = 0; m < meshes.size(); ++m) {
            Reader r{*meshes[m]};
            const uint32_t references = r.u32(), vertices = r.u32(), triangles = r.u32();
            std::vector<uint32_t> names(Fits(*meshes[m], r.at, uint64_t(references) * 4) ? references : 0);
            for (uint32_t& n : names) n = r.u32();
            const Bytes corners = r.take(uint64_t(vertices) * 12);
            const Data faces = r.triangles(triangles);
            if (!r.good || r.at != meshes[m]->size()) return false;
            const auto at = here(m, names.size(), corners, faces);
            for (size_t i = 0; i < names.size(); ++i) {
                uint32_t object = names[i] ? props.contains(names[i]) ? props[names[i]] : 0 : 0;
                if (const auto it = m_objects.find(at[i]); !names[i] && it != m_objects.end())
                    object = pak.table(it->second.first) + it->second.second * pak.stride(it->second.first);
                if (names[i] && object && !U32(pak.sys(), object + kBodyName)) pak.write(object + kBodyName, CalcLowerCRC(".own", names[i]));
                names[i] = object ? U32(pak.sys(), object + kBodyName) : 0;
                if (!names[i]) names[i] = ~0u;  // nobody's
            }
            Put(out, uint16_t(references)), Put(out, uint16_t(vertices)), Put(out, triangles);
            Put(out, Bytes(reinterpret_cast<const uint8_t*>(names.data()), names.size() * 4)), Put(out, corners), Put(out, faces);
        }
        pak.setCollision(out);
        return true;
    }

private:
    // For each reference what most of its triangles belong to in the release's own mesh, by the triangles' middles
    std::vector<uint32_t> here(size_t mesh, size_t references, Bytes corners, Bytes faces) const {
        constexpr float kGrid = 16;
        constexpr size_t kEnough = 24;
        const auto key = [](int64_t x, int64_t y, int64_t z) { return uint64_t(x & 0x1fffff) << 42 | uint64_t(y & 0x1fffff) << 21 | uint64_t(z & 0x1fffff); };
        const auto cell = [](float v) { return int64_t(std::floor(v * kGrid + 0.5f)); };
        std::unordered_map<uint64_t, uint32_t> own;
        const CollisionMesh& had = m_own[mesh];
        for (const auto& t : had.triangles) {
            const uint32_t r = t.info & 0xfff;
            if (std::max({t.a, t.b, t.c}) >= had.vertices.size() || r >= had.references.size()) continue;
            const Vec3 &a = had.vertices[t.a], &b = had.vertices[t.b], &c = had.vertices[t.c];
            own.emplace(key(cell((a.x + b.x + c.x) / 3), cell((a.y + b.y + c.y) / 3), cell((a.z + b.z + c.z) / 3)), had.references[r]);
        }
        std::vector<std::map<uint32_t, size_t>> votes(references);
        std::vector<size_t> asked(references);
        for (size_t f = 0; f + 8 <= faces.size(); f += 8) {
            const uint32_t r = U16(faces, f + 6) & 0xfff;
            if (r >= references || asked[r] >= kEnough) continue;
            Vec3 middle{};
            for (size_t k = 0; k < 3; ++k) {
                const size_t at = size_t(U16(faces, f + 2 * k)) * 12;
                middle.x += std::bit_cast<float>(U32(corners, at)) / 3, middle.y += std::bit_cast<float>(U32(corners, at + 4)) / 3;
                middle.z += std::bit_cast<float>(U32(corners, at + 8)) / 3;
            }
            for (int64_t n = 0; n < 27; ++n)
                if (const auto it = own.find(key(cell(middle.x) + n % 3 - 1, cell(middle.y) + n / 3 % 3 - 1, cell(middle.z) + n / 9 - 1)); it != own.end()) {
                    ++votes[r][it->second], ++asked[r];
                    break;
                }
        }
        std::vector<uint32_t> out(references);
        for (size_t i = 0; i < references; ++i)
            if (const auto most = std::ranges::max_element(votes[i], {}, [](const auto& v) { return v.second; }); most != votes[i].end()) out[i] = most->first;
        return out;
    }
    std::array<CollisionMesh, 3> m_own;
    std::unordered_map<uint32_t, std::pair<TObjType, uint32_t>> m_objects;  // by the name the triangles know them by
};

bool Bodies(WldPak& pak, const std::vector<const Data*>& models) {
    // What the records lead to goes behind the block first
    Data bodies, shapes, joints;
    for (uint32_t i = 0; i < pak.count(HK_PR_DESCRIPTOR); ++i) {
        ZeroHavokPRDescriptor r;
        if (!ReadRecord(pak.record(HK_PR_DESCRIPTOR, i), r)) return false;
        if (r._etype >= HavokShape::kHull) pak.drop(r._pVertices.offset, uint32_t(r._nVertices) * 12);
        if (r._etype == HavokShape::kHull) pak.drop(r._pPlaneEquations.offset, uint32_t(r._nPlanes) * 16);
        if (r._etype == HavokShape::kConcave) pak.drop(r._pIndices.offset, uint32_t(r._nPolygons) * 8);
    }
    for (const Data* common : models) {
        Reader r{*common};
        const uint32_t nBodies = r.u32(), nShapes = r.u32(), nJoints = r.u32();
        for (uint32_t i = 0; r.good && i < nBodies; ++i) {
            auto b = r.get<ZeroHavokRBDescriptor>();
            const Bytes names = r.take(uint64_t(b._nPrims) * 4);
            b._pPrmitiveCRC.offset = names.empty() ? 0 : pak.append(names);
            Put(bodies, b);
        }
        for (uint32_t i = 0; r.good && i < nShapes; ++i) {
            auto s = r.get<ZeroHavokPRDescriptor>();
            const Bytes vertices = r.take(uint64_t(uint32_t(s._nVertices)) * 12), planes = r.take(uint64_t(uint32_t(s._nPlanes)) * 16);
            const Data triangles = r.triangles(uint32_t(s._nPolygons));
            s._pVertices.offset = vertices.empty() ? 0 : pak.append(vertices);
            s._pPlaneEquations.offset = planes.empty() ? 0 : pak.append(planes);
            s._pIndices.offset = triangles.empty() ? 0 : pak.append(triangles);
            Put(shapes, s);
        }
        Put(joints, r.take(uint64_t(nJoints) * sizeof(ZeroHavokCSDescriptor)));
        if (!r.good || r.at != common->size()) return false;
    }
    pak.newTable(HK_RB_DESCRIPTOR, sizeof(ZeroHavokRBDescriptor), bodies, {offsetof(ZeroHavokRBDescriptor, _pPrmitiveCRC)});
    pak.newTable(HK_PR_DESCRIPTOR, sizeof(ZeroHavokPRDescriptor), shapes,
                 {offsetof(ZeroHavokPRDescriptor, _pVertices), offsetof(ZeroHavokPRDescriptor, _pPlaneEquations), offsetof(ZeroHavokPRDescriptor, _pIndices)});
    pak.newTable(HK_CS_DESCRIPTOR, sizeof(ZeroHavokCSDescriptor), joints);
    return true;
}

// ---- Models and props
using Place = std::array<float, 16>;
Place Multiply(const Place& a, const Place& b) {
    Place out{};
    for (size_t r = 0; r < 4; ++r)
        for (size_t c = 0; c < 4; ++c)
            for (size_t k = 0; k < 4; ++k) out[r * 4 + c] += a[r * 4 + k] * b[k * 4 + c];
    return out;
}
constexpr Place kHere{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
// Of a matrix that turns, stretches and moves; kHere when there is none
Place Inverse(const Place& m) {
    const auto cofactor = [&](size_t r, size_t c) {
        const size_t r1 = (r + 1) % 3, r2 = (r + 2) % 3, c1 = (c + 1) % 3, c2 = (c + 2) % 3;
        return double(m[r1 * 4 + c1]) * m[r2 * 4 + c2] - double(m[r1 * 4 + c2]) * m[r2 * 4 + c1];
    };
    const double size = m[0] * cofactor(0, 0) + m[1] * cofactor(0, 1) + m[2] * cofactor(0, 2);
    if (!(std::fabs(size) > 1e-12)) return kHere;
    Place out = kHere;
    for (size_t r = 0; r < 3; ++r)
        for (size_t c = 0; c < 3; ++c) out[r * 4 + c] = float(cofactor(c, r) / size);
    for (size_t c = 0; c < 3; ++c) out[12 + c] = -(m[12] * out[c] + m[13] * out[4 + c] + m[14] * out[8 + c]);
    return out;
}
bool Near(const Place& a, const Place& b) {
    for (size_t i = 0; i < 16; ++i)
        if (!(std::fabs(a[i] - b[i]) <= 1e-3f)) return false;
    return true;
}

class Objects {
public:
    explicit Objects(WldPak& pak) : m_pak(pak) {}
    bool read() { return m_tree.read(m_pak); }
    // A model's objects as the common game has them; `name` without an object: a new model
    void model(uint32_t name, const std::vector<SimNode>& common) {
        Row row{name, m_tree.findMesh(name), {}, {}};
        for (const SimNode& n : common) {
            const uint32_t depth = n.kind >> 8 & 0xff;
            int parent = int(row.nodes.size()) - 1;
            while (parent >= 0 && row.nodes[size_t(parent)].depth >= depth) parent = row.nodes[size_t(parent)].parent;
            row.nodes.push_back({n, depth, parent, -1, {}, {}});
        }
        std::vector<int> first;
        for (int o = row.object; o >= 0; o = m_tree.objects[size_t(o)].sibling) first.push_back(o);
        match(row, -1, first);
        m_rows.push_back(std::move(row));
    }
    // Whether an object and those above it stand as these do (numbers of another build may end differently)
    bool stands(int object, const std::vector<SimNode>& common, size_t above) const {
        for (; object >= 0 && above; --above, object = m_tree.objects[size_t(object)].parent) {
            Place a, b;
            std::memcpy(a.data(), &m_tree.objects[size_t(object)].local, sizeof a);
            std::memcpy(b.data(), common[above - 1].local, sizeof b);
            if (!Near(a, b)) return false;
        }
        return !above && object < 0;
    }
    // The object that a prop with these objects above it belongs below; -1: there is none. One that has props is taken first.
    int parent(const std::vector<SimNode>& common, size_t above, const std::vector<StaticProp>& props) const {
        if (!above) return -1;
        for (const auto& p : props)
            if (const int up = m_tree.objects[size_t(m_tree.find(p.objectOffset))].parent; stands(up, common, above)) return up;
        for (size_t o = 0; o < m_tree.objects.size(); ++o)
            if (stands(int(o), common, above)) return int(o);
        return -1;
    }
    // An object that a prop is, with what leads to a body below it. False: it belongs below another one, which is not there.
    bool prop(int object, const std::vector<SimNode>& common, size_t above, bool size, const std::vector<StaticProp>& props) {
        int up = m_tree.objects[size_t(object)].parent;
        if (!stands(up, common, above)) {
            up = parent(common, above, props);
            if (up < 0 && above) return false;
            m_moves.push_back({object, up});
        }
        exactly(up, common, above);
        if (above + 1 < common.size()) {
            WithBodies b{object, 0, {common.begin() + ptrdiff_t(above), common.end()}, {}};
            b.objects.assign(b.common.size(), -1);
            b.objects[0] = object;
            find(b, 0);
            m_bodies.push_back(std::move(b));
        }
        m_places.push_back({object, common[above], size});
        return true;
    }
    // A prop the release does not have: `like` is another one of the same model, if there is one, `under` the object above it
    struct NewProp { std::vector<SimNode> common; size_t above; int under; int like; bool size; };
    void add(NewProp p) {
        exactly(p.under, p.common, p.above);
        m_props.push_back(std::move(p));
    }

    const ObjectTree& tree() const { return m_tree; }
    std::vector<uint32_t> write(std::map<uint32_t, uint32_t>& models);

private:
    struct Node {
        SimNode common;
        uint32_t depth;
        int parent;                // in the row
        int object;                // of the release; -1: new
        std::vector<int> own;      // objects of the release that hang below it, too
        std::vector<int> pictures; // objects whose mesh stands elsewhere (new objects)
    };
    struct Row { uint32_t name; int object; std::vector<Node> nodes; std::vector<int> own; };
    struct AtPlace { int object; SimNode common; bool size; };
    struct WithBodies { int object; uint32_t made; std::vector<SimNode> common; std::vector<int> objects; };  // a new prop is `made`; -1: new

    void match(Row& row, int parent, std::vector<int> own);
    uint32_t at(int object) const {  // tables may have moved
        const Object& o = m_tree.objects[size_t(object)];
        return m_pak.table(o.type) + m_index.at(o.offset) * m_pak.stride(o.type);
    }
    uint32_t fresh(TObjType type) {
        const uint32_t at = m_pak.table(type) + m_next[type]++ * m_pak.stride(type);
        if (type >= ZERO_OBJECT && type <= CWINDOWS) m_pak.write(at + 0x80, Bytes(reinterpret_cast<const uint8_t*>(kHere.data()), 64));
        return at;
    }
    void put(uint32_t at, const SimNode& n);
    void body(uint32_t at, const SimNode& n) {
        if (n.body) m_pak.write(at + kBodyName, n.body);
        m_pak.write(at + kLimit, (U32(m_pak.sys(), at + kLimit) & ~0x7fu) | n.kind >> SimNode::kLimitShift);
    }
    void exactly(int object, const std::vector<SimNode>& common, size_t above) {
        for (; object >= 0 && above; --above, object = m_tree.objects[size_t(object)].parent)
            if (std::memcmp(&m_tree.objects[size_t(object)].local, common[above - 1].local, 64)) m_above[object] = common[above - 1];
    }
    static uint32_t depth(const SimNode& n) { return n.kind >> 8 & 0xff; }
    void find(WithBodies& b, size_t node) const;
    void below(uint32_t object, const WithBodies& b, size_t node);
    // Of several objects with the name and kind the one nearest to a node's place; own.size(): none
    size_t nearest(const std::vector<int>& own, const SimNode& n) const {
        size_t best = own.size();
        float least = 0;
        for (size_t i = 0; i < own.size(); ++i) {
            const Object& o = m_tree.objects[size_t(own[i])];
            if (o.nameCrc != n.name || o.type != TObjType(n.kind & 0xff)) continue;
            float away = 0;
            for (size_t k = 0; k < 16; ++k) away += std::fabs(o.local.m[k >> 2][k & 3] - n.local[k]);
            if (best == own.size() || away < least) best = i, least = away;
        }
        return best;
    }
    void extents(uint32_t object, const SimNode& n);
    uint32_t emptyMesh(const SimNode& n);

    WldPak& m_pak;
    ObjectTree m_tree;
    std::vector<Row> m_rows;
    std::vector<AtPlace> m_places;
    std::vector<WithBodies> m_bodies;
    std::vector<std::pair<int, int>> m_moves;  // objects that belong below others; -1: below none
    std::map<int, SimNode> m_above;            // the objects above props that stand a little differently
    std::vector<NewProp> m_props;
    std::map<uint32_t, uint32_t> m_index;  // old place of a record -> its number
    std::map<TObjType, uint32_t> m_next;
    std::vector<std::array<uint32_t, 7>> m_extents;  // ZeroPaletteMeshExtents
};

void Objects::match(Row& row, int parent, std::vector<int> own) {
    std::vector<int> children;
    for (size_t i = 0; i < row.nodes.size(); ++i)
        if (row.nodes[i].parent == parent && (parent >= 0 || row.nodes[i].depth == 0)) children.push_back(int(i));
    // The same name and kind; of several the nearest, in their order
    for (const int c : children) {
        Node& node = row.nodes[size_t(c)];
        const size_t best = nearest(own, node.common);
        if (best < own.size()) node.object = own[best], own.erase(own.begin() + ptrdiff_t(best));
    }
    for (const int c : children) {
        std::vector<int> below;
        if (const int object = row.nodes[size_t(c)].object; object >= 0)
            for (int o = m_tree.objects[size_t(object)].child; o >= 0; o = m_tree.objects[size_t(o)].sibling) below.push_back(o);
        match(row, c, below);
    }
    (parent < 0 ? row.own : row.nodes[size_t(parent)].own) = std::move(own);
}

void Objects::put(uint32_t at, const SimNode& n) {
    m_pak.write(at + 0xc, n.name);
    m_pak.write(at + 0x20, Bytes(reinterpret_cast<const uint8_t*>(n.local), sizeof n.local));
    m_pak.write(at + 0x60, Bytes(reinterpret_cast<const uint8_t*>(n.size), sizeof n.size));
    m_pak.write(at + 0x70, Bytes(reinterpret_cast<const uint8_t*>(n.centre), sizeof n.centre));
    m_pak.write(at + 0xc8, n.flags);
    body(at, n);
    if (n.flags & Object::kExtents && !(n.kind >> 16 & 1)) {
        std::array<uint32_t, 7> e;
        std::memcpy(e.data(), n.extents, sizeof n.extents), std::memcpy(&e[4], n.offset, sizeof n.offset);
        size_t which = 0;  // from 1 on
        if (std::ranges::any_of(e, [](uint32_t v) { return v & 0x7fffffff; })) {
            which = size_t(std::ranges::find(m_extents, e) - m_extents.begin()) + 1;
            if (which > m_extents.size()) m_extents.push_back(e);
        }
        m_pak.write(at + kLimit, (U32(m_pak.sys(), at + kLimit) & ~0xff80u) | uint32_t(which) << 7);
    }
    if (TObjType(n.kind & 0xff) == ZERO_OBJECT) return;
    m_pak.write(at + 0xe0, uint32_t(uint16_t(n.health)) | uint32_t(uint16_t(n.maxHealth)) << 16);
    m_pak.write(at + 0xe4, uint32_t(uint16_t(n.originalHealth)) | uint32_t(n.damage) << 16);
    m_pak.write(at + 0xe8, n.meshCrc);
}

uint32_t Objects::emptyMesh(const SimNode& n) {
    const uint32_t mesh = fresh(ZERO_MESH);
    if (m_pak.count(ZERO_MESH)) {
        m_pak.write(mesh, U32(m_pak.record(ZERO_MESH, 0), 0));
        m_pak.write(mesh + 4, U32(m_pak.record(ZERO_MESH, 0), 4));
        m_pak.write(mesh + 8, U32(m_pak.record(ZERO_MESH, 0), 8));
    }
    m_pak.write(mesh + 0x20, Bytes(reinterpret_cast<const uint8_t*>(n.extents), sizeof n.extents));
    m_pak.write(mesh + 0x30, Bytes(reinterpret_cast<const uint8_t*>(n.offset), sizeof n.offset));
    return mesh;
}

// The size of an object's mesh. Others may have the same mesh with the release's size: this one gets its own record.
void Objects::extents(uint32_t object, const SimNode& n) {
    const uint32_t mesh = U32(m_pak.sys(), object + 0xc0);
    const Bytes now = m_pak.at(mesh, 0x40);
    if (now.empty() || (!std::memcmp(&now[0x20], n.extents, sizeof n.extents) && !std::memcmp(&now[0x30], n.offset, sizeof n.offset))) return;
    TObjType type = ZERO_MESH;
    for (const TObjType t : {ZERO_SKIN_MESH, ZERO_PALETTE_MESH})
        if (m_pak.indexOf(t, mesh) >= 0) type = t;
    const uint32_t copy = fresh(type);
    for (uint32_t k = 0; k < m_pak.stride(type); k += 4) m_pak.write(copy + k, U32(m_pak.sys(), mesh + k), m_pak.isPointer(mesh + k));
    m_pak.write(copy + 0x20, Bytes(reinterpret_cast<const uint8_t*>(n.extents), sizeof n.extents));
    m_pak.write(copy + 0x30, Bytes(reinterpret_cast<const uint8_t*>(n.offset), sizeof n.offset));
    m_pak.write(object + 0xc0, copy, true);
}

void Objects::find(WithBodies& b, size_t node) const {
    std::vector<int> own;
    if (b.objects[node] >= 0)
        for (int o = m_tree.objects[size_t(b.objects[node])].child; o >= 0; o = m_tree.objects[size_t(o)].sibling) own.push_back(o);
    for (size_t i = node + 1; i < b.common.size() && depth(b.common[i]) > depth(b.common[node]); ++i) {
        if (depth(b.common[i]) != depth(b.common[node]) + 1) continue;
        if (const size_t best = nearest(own, b.common[i]); best < own.size()) b.objects[i] = own[best], own.erase(own.begin() + ptrdiff_t(best));
        find(b, i);
    }
}
// The objects below a prop that lead to a body: these in the common order, then the release's others. They have no picture.
void Objects::below(uint32_t object, const WithBodies& b, size_t node) {
    std::vector<uint32_t> list;
    for (size_t i = node + 1; i < b.common.size() && depth(b.common[i]) > depth(b.common[node]); ++i) {
        const SimNode& n = b.common[i];
        if (depth(n) != depth(b.common[node]) + 1) continue;
        const uint32_t o = b.objects[i] < 0 ? fresh(TObjType(n.kind & 0xff)) : at(b.objects[i]);
        if (b.objects[i] < 0) {
            for (uint32_t k = 0; k < 0xc; k += 4) m_pak.write(o + k, U32(m_pak.record(TObjType(n.kind & 0xff), 0), k));
            m_pak.write(o + 0xc, n.name);
        }
        m_pak.write(o + 0x20, Bytes(reinterpret_cast<const uint8_t*>(n.local), 64));
        body(o, n);
        list.push_back(o);
        below(o, b, i);
    }
    for (uint32_t o = U32(m_pak.sys(), object + 0x14); o; o = U32(m_pak.sys(), o + 0x18))
        if (std::ranges::find(list, o) == list.end()) list.push_back(o);
    for (size_t i = 0; i < list.size(); ++i) {
        const uint32_t next = i + 1 < list.size() ? list[i + 1] : 0;
        m_pak.write(list[i] + 0x10, object, true), m_pak.write(list[i] + 0x18, next, next != 0);
    }
    m_pak.write(object + 0x14, list.empty() ? 0 : list[0], !list.empty());
}

std::vector<uint32_t> Objects::write(std::map<uint32_t, uint32_t>& models) {
    // A picture stays where the release has it
    const auto elsewhere = [&](const Row& row, const Node& node) {
        if (node.object < 0) return false;
        const Object& o = m_tree.objects[size_t(node.object)];
        if (o.mesh < 0) return false;
        if (!(node.common.kind >> 16 & 1)) return true;
        if (m_pak.indexOf(ZERO_MESH, U32(m_pak.sys(), o.offset + 0xc0)) < 0) return false;  // (a skin is where its bones are)
        Place own = kHere, common = kHere;
        for (const Node* n = &node; n; n = n->parent < 0 ? nullptr : &row.nodes[size_t(n->parent)]) {
            Place there, here;
            std::memcpy(here.data(), n->common.local, 64);
            std::memcpy(there.data(), n->object < 0 ? n->common.local : &m_tree.objects[size_t(n->object)].local.m[0][0], 64);
            own = Multiply(own, there), common = Multiply(common, here);
        }
        return !Near(own, common);
    };
    // How many records are new
    std::map<TObjType, uint32_t> extra;
    std::vector<std::vector<bool>> moved;
    for (const Row& row : m_rows) {
        auto& m = moved.emplace_back();
        for (const Node& n : row.nodes) {
            m.push_back(elsewhere(row, n));
            if (n.object < 0) ++extra[TObjType(n.common.kind & 0xff)];
            if (m.back()) ++extra[ZERO_OBJECT];
            if (n.common.kind >> 16 & 1) ++extra[ZERO_MESH], ++extra[ZERO_SKIN_MESH], ++extra[ZERO_PALETTE_MESH];
        }
    }
    for (const NewProp& p : m_props) ++extra[TObjType(p.common[p.above].kind & 0xff)];
    for (const WithBodies& b : m_bodies)
        for (size_t i = 0; i < b.common.size(); ++i)
            if (b.objects[i] < 0) ++extra[TObjType(b.common[i].kind & 0xff)];
    for (const NewProp& p : m_props)
        for (size_t i = p.above + 1; i < p.common.size(); ++i) ++extra[TObjType(p.common[i].kind & 0xff)];
    for (const TObjType t : {ZERO_SKIN_MESH, ZERO_PALETTE_MESH})
        if (!m_pak.count(t)) extra.erase(t);
    for (const TObjType t : {ZERO_OBJECT, CGAME_OBJECT, CLOD_OBJECT, CVOXEL_OBJECT, CWINDOWS})
        for (uint32_t i = 0; i < m_pak.count(t); ++i) m_index[m_pak.table(t) + i * m_pak.stride(t)] = i;
    for (const auto& [type, n] : extra) m_next[type] = m_pak.count(type), m_pak.growTable(type, n);

    m_extents.resize(m_pak.count(ZERO_PALETTE_MESH_EXTENTS));
    for (uint32_t i = 0; i < m_extents.size(); ++i) std::memcpy(m_extents[i].data(), m_pak.record(ZERO_PALETTE_MESH_EXTENTS, i).data(), sizeof m_extents[i]);
    const size_t extentsHad = m_extents.size();

    const auto link = [&](uint32_t object, uint32_t field, uint32_t to) { m_pak.write(object + field, to, to != 0); };
    for (size_t r = 0; r < m_rows.size(); ++r) {
        Row& row = m_rows[r];
        std::vector<uint32_t> where;
        std::vector<std::vector<uint32_t>> own(row.nodes.size());
        const uint32_t above = row.object < 0 ? 0 : U32(m_pak.sys(), at(row.object) + 0x10);
        const uint32_t before = row.object < 0 ? 0 : at(row.object);
        for (size_t i = 0; i < row.nodes.size(); ++i) {
            const Node& n = row.nodes[i];
            const auto type = TObjType(n.common.kind & 0xff);
            const uint32_t object = n.object < 0 ? fresh(type) : at(n.object);
            where.push_back(object);
            if (n.object < 0 && m_index.size())
                for (uint32_t k = 0; k < 0xc; k += 4) m_pak.write(object + k, U32(m_pak.record(type, 0), k));
            for (const int o : n.own) own[i].push_back(at(o));
            uint32_t mesh = U32(m_pak.sys(), object + 0xc0);
            if (moved[r][i]) {
                const uint32_t picture = fresh(ZERO_OBJECT);
                for (uint32_t k = 0; k < 0xd0; k += 4) if (k < 0x10 || k >= 0xc4) m_pak.write(picture + k, U32(m_pak.sys(), object + k));
                Place there = kHere, here = kHere;
                for (const Node* p = &n; p; p = p->parent < 0 ? nullptr : &row.nodes[size_t(p->parent)]) {
                    Place a, b;
                    std::memcpy(b.data(), p->common.local, 64);
                    std::memcpy(a.data(), p->object < 0 ? p->common.local : &m_tree.objects[size_t(p->object)].local.m[0][0], 64);
                    there = Multiply(there, a), here = Multiply(here, b);
                }
                const Place local = Multiply(there, Inverse(here));
                m_pak.write(picture + 0x20, Bytes(reinterpret_cast<const uint8_t*>(local.data()), 64));
                m_pak.write(picture + 0x60, Data(m_pak.sys().begin() + object + 0x60, m_pak.sys().begin() + object + 0x7c));
                m_pak.write(picture + 0xc0, mesh, true);
                own[i].push_back(picture);
                mesh = 0;
            }
            put(object, n.common);
            if (!(n.common.kind >> 16 & 1)) m_pak.write(object + 0xc0, 0);
            else if (!mesh) m_pak.write(object + 0xc0, emptyMesh(n.common), true);
            else extents(object, n.common);
        }
        // The links: the common objects in their order, then the release's own under names of their own, as the game looks for
        // objects by name and from the bottom up
        const auto rename = [&](uint32_t object, const auto& self) -> void {
            m_pak.write(object + 0xc, CalcLowerCRC(".own", U32(m_pak.sys(), object + 0xc)));
            for (uint32_t o = U32(m_pak.sys(), object + 0x14); o; o = U32(m_pak.sys(), o + 0x18)) self(o, self);
        };
        const auto children = [&](int parent, const std::vector<uint32_t>& mine, uint32_t object) {
            std::vector<uint32_t> list;
            for (size_t i = 0; i < row.nodes.size(); ++i)
                if (row.nodes[i].parent == parent) list.push_back(where[i]);
            for (const uint32_t o : mine) {
                m_pak.write(o + 0xc8, U32(m_pak.sys(), o + 0xc8) | Object::kOwn);
                rename(o, rename);
                list.push_back(o);
            }
            for (size_t i = 0; i < list.size(); ++i) link(list[i], 0x10, object), link(list[i], 0x18, i + 1 < list.size() ? list[i + 1] : 0);
            return list.empty() ? 0 : list[0];
        };
        std::vector<uint32_t> first;
        for (const int o : row.own) first.push_back(at(o));
        const uint32_t head = children(-1, first, above);
        for (size_t i = 0; i < where.size(); ++i) link(where[i], 0x14, children(int(i), own[i], where[i]));
        if (above && U32(m_pak.sys(), above + 0x14) == before) link(above, 0x14, head);
        models[row.name] = head;
    }
    for (const auto& [object, to] : m_moves) {
        const uint32_t o = at(object), above = U32(m_pak.sys(), o + 0x10), next = U32(m_pak.sys(), o + 0x18), under = to < 0 ? 0 : at(to);
        for (uint32_t link = above ? above + 0x14 : 0; link && U32(m_pak.sys(), link); link = U32(m_pak.sys(), link) + 0x18)
            if (U32(m_pak.sys(), link) == o) {
                m_pak.write(link, next, next != 0);
                break;
            }
        const uint32_t first = under ? U32(m_pak.sys(), under + 0x14) : 0;
        m_pak.write(o + 0x10, under, under != 0), m_pak.write(o + 0x18, first, first != 0);
        if (under) m_pak.write(under + 0x14, o, true);
    }
    for (const auto& [object, common] : m_above) m_pak.write(at(object) + 0x20, Bytes(reinterpret_cast<const uint8_t*>(common.local), 64));
    for (const AtPlace& p : m_places) {
        const uint32_t object = at(p.object);
        m_pak.write(object + 0xc, p.common.name);
        m_pak.write(object + 0x20, Bytes(reinterpret_cast<const uint8_t*>(p.common.local), 64));
        body(object, p.common);
        if (!p.size) continue;
        m_pak.write(object + 0x60, Bytes(reinterpret_cast<const uint8_t*>(p.common.size), 16));
        m_pak.write(object + 0x70, Bytes(reinterpret_cast<const uint8_t*>(p.common.centre), 12));
    }
    std::vector<uint32_t> props;
    for (const NewProp& p : m_props) {
        const SimNode& n = p.common[p.above];
        const auto type = TObjType(n.kind & 0xff);
        const uint32_t object = fresh(type), like = p.like < 0 ? 0 : at(p.like), parent = p.under < 0 ? 0 : at(p.under);
        if (like)
            for (uint32_t k = 0; k < m_pak.stride(type); k += 4)
                if (k < 0x10 || k > 0x18) m_pak.write(object + k, U32(m_pak.sys(), like + k), m_pak.isPointer(like + k));
        m_pak.write(object + 0xc, n.name);
        m_pak.write(object + 0x20, Bytes(reinterpret_cast<const uint8_t*>(n.local), 64));
        if (p.size) {
            m_pak.write(object + 0x60, Bytes(reinterpret_cast<const uint8_t*>(n.size), 16));
            m_pak.write(object + 0x70, Bytes(reinterpret_cast<const uint8_t*>(n.centre), 12));
        }
        if (parent) link(object, 0x10, parent), link(object, 0x18, U32(m_pak.sys(), parent + 0x14)), link(parent, 0x14, object);
        m_pak.write(object + kBodyName, n.body);
        body(object, n);
        if (p.above + 1 < p.common.size()) m_bodies.push_back({-1, object, {p.common.begin() + ptrdiff_t(p.above), p.common.end()}, std::vector<int>(p.common.size() - p.above, -1)});
        props.push_back(object);
    }
    for (const WithBodies& b : m_bodies) below(b.object < 0 ? b.made : at(b.object), b, 0);
    if (m_extents.size() > extentsHad)  // (a PS2 pak has none and says another size)
        m_pak.newTable(ZERO_PALETTE_MESH_EXTENTS, sizeof(ZeroPaletteMeshExtents), Bytes(reinterpret_cast<const uint8_t*>(m_extents.data()), m_extents.size() * sizeof m_extents[0]), {});
    return props;
}
// ---- Clips: a set with a changed clip becomes one block again, its other clips stay packed as they are
bool AnimationSets(WldPak& pak, const std::vector<SimKey>& keys, const std::map<SimKey, Data>& made, const Units& units, const std::vector<SimUnit>& own) {
    std::map<uint32_t, uint32_t> index;
    for (uint32_t i = 0; i < pak.count(ANIMATION_SET); ++i) index.emplace(U32(pak.record(ANIMATION_SET, i), 0), i);
    std::map<uint32_t, size_t> clipsHad;
    for (const SimUnit& u : own)
        if (u.part == SimPart::Clips) ++clipsHad[u.set];
    Data records;
    std::set<uint32_t> kept;
    for (size_t first = 0, end; first < keys.size(); first = end) {
        const uint32_t set = std::get<1>(keys[first]);
        bool same = index.contains(set);
        for (end = first; end < keys.size() && std::get<1>(keys[end]) == set; ++end) same &= !made.contains(keys[end]);
        same &= index.contains(set) && clipsHad[set] == end - first;
        if (same) {
            kept.insert(set);
            Put(records, pak.record(ANIMATION_SET, index[set]));
            continue;
        }
        AnimationSetFile had;
        std::map<uint32_t, const AnimationClip*> clips;
        if (index.contains(set)) {
            if (!had.read(pak, index[set])) return false;
            for (const auto& c : had.clips) clips.emplace(c.nameCrc, &c);
        }
        const Data& bones = *units.at(keys[first]);
        if (std::get<2>(keys[first]) || bones.size() % sizeof(CAnimBone)) return false;
        Data list, packed;
        for (size_t i = first + 1; i < end; ++i) {
            const uint32_t name = std::get<2>(keys[i]);
            const Data& data = *units.at(keys[i]);
            CAnimation a;
            std::memset(static_cast<void*>(&a), 0, sizeof a);
            a._NameCRC = name;
            const auto old = clips.find(name);
            if (data.size() < 24 + 12) return false;
            Reader r{data};
            a._Duration = r.get<float>(), a._RootTravel = r.get<Vec3>(), a._RootTravelLen = r.get<float>();
            const bool primary = r.u32() != 0;
            a._Flags = uint8_t(primary ? 0x40 : 0);
            a._UnpackedSize = int32_t(data.size() - 24);
            if (made.contains(keys[i]) || old == clips.end()) {
                a._PackedSize = a._UnpackedSize;
                Put(packed, r.take(size_t(a._UnpackedSize)));
            } else {
                const AnimationClip& c = *old->second;
                a._Flags |= uint8_t(c.shift | (c.compressed ? 0x20 : 0));
                a._PackedSize = int32_t(c.packedSize);
                for (size_t k = 0; k < c.packedSize; k += 8)  // (interleaved: eight bytes of every sixteen)
                    Put(packed, Sub(c.packed, c.interleaved ? k * 2 : k, std::min<size_t>(8, c.packedSize - k)));
            }
            Put(list, a);
        }
        Data block;
        const auto boneCount = uint32_t(bones.size() / sizeof(CAnimBone)), clipCount = uint32_t(end - first - 1);
        Put(block, set), Put(block, boneCount), Put(block, clipCount), Put(block, uint32_t(bones.size() + list.size() + packed.size()));
        Put(block, bones), Put(block, list), Put(block, packed);
        const uint32_t at = pak.append(block);
        AnimationSet record;
        std::memset(static_cast<void*>(&record), 0, sizeof record);
        record._Name = set, record._BoneCount = int32_t(boneCount), record._AnimCount = int32_t(clipCount), record._Data.offset = at;
        Put(records, record);
    }
    for (const auto& [set, i] : index) {
        if (kept.contains(set)) continue;
        AnimationSet r;
        if (!ReadRecord(pak.record(ANIMATION_SET, i), r)) return false;
        if (r._Data.offset) {
            AnimationSetFile f;
            size_t used = 0;
            if (f.read(pak.sys().subspan(r._Data.offset), &used)) pak.drop(r._Data.offset, uint32_t(used));
            continue;
        }
        for (int32_t k = 0; k < r._AnimCount; ++k) {
            CAnimation a;
            if (ReadRecord(pak.at(r._pAnimations.offset + uint32_t(k) * sizeof a, sizeof a), a) && !(a._Flags & 0x10)) pak.drop(a._pPacked.offset, uint32_t(a._PackedSize));
        }
        pak.drop(r._pAnimations.offset, uint32_t(r._AnimCount) * sizeof(CAnimation));
        pak.drop(r._pBones.offset, uint32_t(r._BoneCount) * sizeof(CAnimBone));
    }
    // (the pointers of the kept sets stay ones)
    pak.newTable(ANIMATION_SET, sizeof(AnimationSet), records, {offsetof(AnimationSet, _Data)});
    for (uint32_t i = 0; i < pak.count(ANIMATION_SET); ++i)
        if (const Bytes r = pak.record(ANIMATION_SET, i); !U32(r, offsetof(AnimationSet, _Data)))
            for (const uint32_t f : {offsetof(AnimationSet, _pBones), offsetof(AnimationSet, _pAnimations)})
                pak.write(pak.table(ANIMATION_SET) + i * uint32_t(sizeof(AnimationSet)) + f, U32(r, f), true);
    return true;
}

// ---- The voice list: a line that the release lacks is in it without text and lip data. Of a line said in several ways
// it stands there which ones the release has; the others are there with the text of what it says instead.
bool VoiceList(WldPak& pak, const Data& common) {
    const uint32_t at = pak.voTable(), ui = pak.uiTable();
    const Bytes sys = pak.sys();
    if (!at || !ui || ui < at) return false;
    const uint32_t lines = U32(sys, at + 4), several = U32(sys, at + 8);
    const size_t lip = at + 16 + size_t(lines) * 12 + size_t(several) * 8;
    if (lip > ui || !Fits(sys, ui, 8 + uint64_t(U32(sys, ui)) * 8)) return false;
    Reader r{common};
    std::vector<SimVoices::Several> ways(r.count(8));
    for (auto& w : ways) w = r.get<SimVoices::Several>();
    std::map<uint32_t, int> own;  // line -> its number, -1: not there
    for (uint32_t i = 0; i < lines; ++i) own.emplace(U32(sys, at + 16 + size_t(i) * 12), int(i));
    std::map<uint32_t, int> list;
    const auto add = [&](uint32_t key) {
        const auto it = own.find(key);
        list.emplace(key, it == own.end() ? -1 : it->second);
        return it != own.end();
    };
    while (r.good && r.at < common.size()) add(r.u32());
    Data table, variations;
    for (const auto& w : ways) {
        if (w.count > 16) return false;
        const auto way = [&](uint32_t k) { return CalcLowerCRC(("." + std::to_string(k)).c_str(), w.key); };
        uint32_t have = 0;
        for (uint32_t k = 1; k <= w.count; ++k) have |= uint32_t(own.contains(way(k))) << (k - 1);
        const bool some = have && have != (1u << w.count) - 1;
        const uint32_t stored = some ? 1u << 31 | w.count << 16 | have : w.count;
        for (uint32_t k = 1; k <= w.count; ++k) list.emplace(way(k), have ? own.at(way(uint32_t(VOVariations(stored).pick(int(k))))) : -1);
        Put(variations, w.key), Put(variations, stored);
    }
    if (!r.good) return false;
    Put(table, U32(sys, at)), Put(table, uint32_t(list.size())), Put(table, uint32_t(ways.size())), Put(table, 0u);
    for (const auto& [key, i] : list) Put(table, key), Put(table, i < 0 ? ~0u : U32(sys, at + 16 + size_t(i) * 12 + 4)), Put(table, 0u);
    Put(table, variations);
    Put(table, sys.subspan(lip, ui - lip));
    const Data texts(sys.begin() + ui, sys.begin() + ui + 8 + size_t(U32(sys, ui)) * 8);  // (its place says where the lip data ends)
    const uint32_t to = pak.append(table), uiTo = pak.append(texts);
    pak.drop(at, ui - at);
    pak.drop(ui, uint32_t(texts.size()));
    pak.setTexts(to, uiTo);
    for (const char* language : kTextLanguages) {
        const auto* file = pak.findFile(std::string(language) + ".vo");
        if (!file) continue;
        std::vector<std::u16string> had;
        size_t used = 0;
        if (!SplitTexts(file->data, lines, had, nullptr, &used)) return false;
        Data out;
        for (const auto& [key, i] : list) {
            if (i >= 0) Put(out, Bytes(reinterpret_cast<const uint8_t*>(had[size_t(i)].data()), had[size_t(i)].size() * 2));
            Put(out, uint16_t(0));
        }
        Put(out, file->data.subspan(used));
        pak.setFile(file->crc, std::move(out));
    }
    return true;
}
}  // namespace

bool CorrectLevel(WldPak& pak, std::string_view level, const Corrections& with, std::string* error) {
    const auto fail = [&](const char* what) {
        if (error) *error = std::string("the level cannot be brought into the common form: ") + what;
        return false;
    };
    if (with.empty()) return true;
    std::vector<SimUnit> own;
    if (!ReadSimulation(pak, level, own, error)) return false;
    // The units of the common game: the copy's own, corrected ones and new ones
    std::vector<SimKey> order;
    const uint32_t which = CalcLowerCRC(static_cast<const void*>(level.data()), level.size());
    const bool others = with.names(which, own, order);
    std::map<SimKey, Data> made;
    Units units;
    for (const SimUnit& u : own) {
        if (Data data; with.change(which, u, data)) units[KeyOf(u)] = &(made[KeyOf(u)] = std::move(data));
        else units[KeyOf(u)] = &u.data;
        if (!others) order.push_back(KeyOf(u));
    }
    if (!others && made.empty()) return true;
    std::map<SimPart, std::vector<const Data*>> parts;
    std::map<SimPart, std::vector<SimKey>> keys;
    std::map<SimPart, bool> changed;
    for (const SimKey& key : order) {
        if (!units.contains(key)) {
            const Data* data = with.added(which, key);
            if (!data) return fail("a part is missing");
            units[key] = data, changed[std::get<0>(key)] = true;
        }
        changed[std::get<0>(key)] |= made.contains(key);
        parts[std::get<0>(key)].push_back(units[key]), keys[std::get<0>(key)].push_back(key);
    }
    for (const SimUnit& u : own)
        if (std::ranges::find(keys[u.part], KeyOf(u)) == keys[u.part].end()) changed[u.part] = true;

    if (changed[SimPart::World] && !WorldFile(pak, level, *parts[SimPart::World].at(0))) return fail("its world");
    if (changed[SimPart::Cells]) {
        pak.setFile(CalcLowerCRC("level.cell"), Data(*parts[SimPart::Cells].at(0)));
        if (!Footprints(pak, *parts[SimPart::Cells].at(1))) return fail("its footprints");
    }
    const bool objectsToo = changed[SimPart::Models] || changed[SimPart::Props];
    StaticWorld world;
    if ((changed[SimPart::Collision] || objectsToo) && !world.read(pak)) return fail("its collision");
    std::vector<StaticProp> props;
    if (objectsToo && !ReadStaticProps(pak, props, error)) return fail("its objects");
    const auto simulated = objectsToo ? SimulatedProps(pak, level, props) : std::vector<uint32_t>{};  // (by its own bodies' names)
    std::vector<int> tilesHad;
    if (objectsToo) {
        ObjectTree tree;
        if (!tree.read(pak, error)) return false;
        tilesHad = TilesWithBodies(pak, tree, ReadBodyNames(pak));
    }
    if (changed[SimPart::Bodies] && !Bodies(pak, parts[SimPart::Bodies])) return fail("its bodies");
    std::set<SimKey> ownKeys;
    for (const SimUnit& u : own) ownKeys.insert(KeyOf(u));
    if (objectsToo) {
        Objects objects(pak);
        if (!objects.read()) return fail("its objects");
        const auto nodes = [](const Data& data, size_t from) {
            std::vector<SimNode> out((data.size() - from) / sizeof(SimNode));
            if (!out.empty()) std::memcpy(out.data(), data.data() + from, out.size() * sizeof(SimNode));
            return out;
        };
        for (const SimKey& key : keys[SimPart::Models])
            if (made.contains(key) || objects.tree().findMesh(std::get<2>(key)) < 0) objects.model(std::get<2>(key), nodes(*units[key], 0));
        std::map<uint32_t, uint32_t> mine;  // the props that count, by name; one that does not count here may still be there
        for (const uint32_t i : simulated) mine.emplace(props[i].record.name, i);
        std::set<uint32_t> placed;
        std::set<int> tilesTaken;
        const auto placeOf = [](const std::vector<SimNode>& common, size_t node) {
            Vec3 at{};
            for (size_t i = node + 1; i--;) {
                const float* m = common[i].local;
                at = {at.x * m[0] + at.y * m[4] + at.z * m[8] + m[12], at.x * m[1] + at.y * m[5] + at.z * m[9] + m[13], at.x * m[2] + at.y * m[6] + at.z * m[10] + m[14]};
            }
            return at;
        };
        const auto away = [&](const std::vector<SimNode>& common, size_t node, int object) {  // metres
            const Vec3 at = placeOf(common, node);
            const Vec3 b = PlaceOf(objects.tree(), object);
            return std::fabs(at.x - b.x) + std::fabs(at.y - b.y) + std::fabs(at.z - b.z);
        };
        const auto near = [&](const SimProp& p, const std::vector<SimNode>& common) {
            int best = -1;
            float least = 2;
            for (uint32_t i = 0; i < props.size(); ++i)
                if (props[i].record.name == p.record.name)
                    if (const float d = away(common, p.above, objects.tree().find(props[i].objectOffset)); d < least) least = d, best = int(i);
            return best;
        };
        std::vector<SimProp> added;  // drawn as far away as their likes
        std::vector<uint32_t> records;  // by the number in the pak; from props.size() on the added ones
        std::map<uint32_t, SimKey> recordOf;
        for (const SimKey& key : keys[SimPart::Props]) {
            SimProp p;
            const Data& data = *units[key];
            if (data.size() < sizeof p + sizeof(SimNode)) return fail("a prop");
            std::memcpy(static_cast<void*>(&p), data.data(), sizeof p);
            const auto common = nodes(data, sizeof p);
            if (p.above == SimProp::kTile) {
                const auto& all = objects.tree().objects;
                int best = -1;
                float least = 2;
                for (size_t o = 0; o < all.size(); ++o)
                    if (all[o].parent < 0 && all[o].nameCrc == p.record.name && all[o].flags & Object::kLevelTile && !tilesTaken.contains(int(o)))
                        if (const float d = away(common, 0, int(o)); d < least) least = d, best = int(o);
                if (best < 0) return fail("a piece of the level");
                tilesTaken.insert(best);
                if (!ownKeys.contains(key) || made.contains(key)) objects.prop(best, common, 0, false, props);
                continue;
            }
            if (p.above >= common.size()) return fail("a prop");
            const auto it = mine.find(p.record.name);
            if (const int i = it != mine.end() ? int(it->second) : near(p, common); i >= 0) {
                placed.insert(uint32_t(i));
                records.push_back(uint32_t(i));
                recordOf.emplace(uint32_t(i), key);
                if (it == mine.end() || made.contains(key))
                    if (!objects.prop(objects.tree().find(props[size_t(i)].objectOffset), common, p.above, p.record.degradable, props)) return fail("the place of a prop");
                continue;
            }
            Objects::NewProp prop{common, p.above, objects.parent(common, p.above, props), -1, p.record.degradable != 0};
            if (prop.under < 0 && p.above) return fail("the place of a prop");
            p.record.lodDistance = 30;  // like most
            std::vector<int> alike;
            for (const auto& o : props)
                if (const int object = objects.tree().find(o.objectOffset);
                    o.record.mesh == p.record.mesh && objects.tree().objects[size_t(object)].type == TObjType(common[p.above].kind & 0xff)) alike.push_back(object);
            prop.like = LitAlike(pak, objects.tree(), placeOf(common, p.above), alike);
            for (const auto& o : props)
                if (prop.like >= 0 && objects.tree().find(o.objectOffset) == prop.like) p.record.lodDistance = o.record.lodDistance, p.record.gfxFlags = o.record.gfxFlags;
            objects.add(prop);
            records.push_back(uint32_t(props.size() + added.size()));
            added.push_back(p);
        }
        std::vector<uint32_t> offsets;
        for (const auto& p : props) offsets.push_back(uint32_t(objects.tree().find(p.objectOffset)));
        // (names first: writing moves the tables)
        std::vector<std::pair<TObjType, uint32_t>> old;
        for (const auto& p : props) {
            TObjType type = ZERO_OBJECT;
            for (const TObjType t : {CGAME_OBJECT, CLOD_OBJECT})
                if (pak.indexOf(t, p.objectOffset) >= 0) type = t;
            old.push_back({type, uint32_t(pak.indexOf(type, p.objectOffset))});
        }
        // Nothing else may be called as a body is: what is right already keeps its name, the others that need one get it below.
        {
            const BodyNames bodies = ReadBodyNames(pak);
            const ObjectTree& tree = objects.tree();
            std::set<int> right;
            std::vector<SimNode> there;
            std::vector<int> which;
            const auto keep = [&](int object, bool prop) {
                ReadNodes(pak, tree, bodies, object, prop, there, which);
                for (size_t i = 0; i < there.size(); ++i)
                    if (there[i].body) right.insert(which[i]);
            };
            for (const SimKey& key : keys[SimPart::Models])
                if (const int o = tree.findMesh(std::get<2>(key)); o >= 0 && !made.contains(key)) keep(o, false);
            for (const SimKey& key : keys[SimPart::Props])
                if (const auto it = mine.find(std::get<2>(key)); it != mine.end() && !made.contains(key)) keep(tree.find(props[it->second].objectOffset), true);
            for (const int o : tilesHad)
                if (const SimKey key{SimPart::Props, TileSet(tree, o), tree.objects[size_t(o)].nameCrc}; ownKeys.contains(key) && !made.contains(key)) keep(o, true);
            for (size_t i = 0; i < tree.objects.size(); ++i) {
                const uint32_t name = tree.objects[i].offset + kBodyName;
                if (const uint32_t had = U32(pak.sys(), name); bodies.contains(had) && !right.contains(int(i))) pak.write(name, CalcLowerCRC(".own", had));
            }
        }
        std::map<uint32_t, uint32_t> models;
        const auto fresh = objects.write(models);
        // Every prop once: those that count in the common order, then the others
        Data table;
        for (uint32_t i = 0; i < props.size(); ++i)
            if (!placed.contains(i)) records.push_back(i);
        for (const uint32_t i : records) {
            StaticPropDescriptor r;
            if (i < props.size()) {
                r = props[i].record;
                r.prop = pak.table(old[i].first) + old[i].second * pak.stride(old[i].first);
                // Cover, or something that breaks, that the others don't have: not there, nor found by the name of one that is
                if (!placed.contains(i) && std::ranges::find(simulated, i) != simulated.end()) {
                    r.cell = -1, r.degradable = 0;
                    pak.write(r.prop + 0xc8, U32(pak.sys(), size_t(r.prop) + 0xc8) | Object::kHidden | Object::kOwn);
                    pak.write(r.prop + 0xc, CalcLowerCRC(".own", U32(pak.sys(), size_t(r.prop) + 0xc)));
                }
            } else {
                r = added[i - props.size()].record;
                r.prop = fresh[i - props.size()];
            }
            if (i < props.size() && placed.contains(i)) {
                SimProp p;
                std::memcpy(static_cast<void*>(&p), units[recordOf.at(i)]->data(), sizeof p);
                p.record.prop = r.prop, p.record.lodDistance = r.lodDistance, p.record.gfxFlags = r.gfxFlags;
                r = p.record;
            }
            Put(table, r);
        }
        pak.newTable(STATIC_PROP_DESCRIPTOR, sizeof(StaticPropDescriptor), table, {offsetof(StaticPropDescriptor, prop)});
        Data named;
        const uint32_t ownName = CalcLowerCRC(static_cast<const void*>(level.data()), level.size());
        const auto name = [&](uint32_t crc, uint32_t object) { Put(named, crc), Put(named, object); };
        std::map<uint32_t, uint32_t> now;
        for (uint32_t i = 0; i < pak.count(NAMED_MESH); ++i) now[U32(pak.record(NAMED_MESH, i), 0)] = U32(pak.record(NAMED_MESH, i), 4);
        if (now.contains(ownName)) name(ownName, now[ownName]);
        for (const SimKey& key : keys[SimPart::Models]) name(std::get<2>(key), models.contains(std::get<2>(key)) ? models[std::get<2>(key)] : now[std::get<2>(key)]);
        pak.newTable(NAMED_MESH, 8, named, {4});
    }
    if ((changed[SimPart::Collision] || objectsToo) && !world.write(pak, level, parts[SimPart::Collision])) return fail("its collision");
    if (changed[SimPart::Clips] && !AnimationSets(pak, keys[SimPart::Clips], made, units, own)) return fail("its clips");
    if (changed[SimPart::Voices] && !VoiceList(pak, *parts[SimPart::Voices].at(0))) return fail("its voices");
    return true;
}
}  // namespace fswth::import

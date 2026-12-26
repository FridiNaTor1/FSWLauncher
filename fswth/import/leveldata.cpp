#include "import/leveldata.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "import/xbox/light_tree.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
// Reads on from a position; past the end every value is 0 and `ok` false.
struct Reader {
    Bytes data;
    size_t at = 0;
    bool ok = true;
    bool take(size_t n) { return ok = ok && Fits(data, at, n); }
    int8_t s8() { return take(1) ? int8_t(data[at++]) : int8_t(0); }
    int16_t s16() { return take(2) ? I16(data, (at += 2) - 2) : int16_t(0); }
    uint16_t u16() { return uint16_t(s16()); }
    uint32_t u32() { return take(4) ? U32(data, (at += 4) - 4) : 0; }
    float f32() { return std::bit_cast<float>(u32()); }
    size_t left() const { return data.size() - at; }
};
bool Finite(float a, float b) { return std::isfinite(a) && std::isfinite(b); }
}  // namespace

bool CellMap::read(Bytes file, std::string* error) {
    cells.clear();
    Reader r{file};
    if (r.u32() != 0x4c4543) return Fail(error, "level.cell: not a cell map");
    const int count = r.s16(), edges = r.s16();
    if (count < 0 || edges < 0 || size_t(count) * 0x26 > r.left()) return Fail(error, "level.cell: the cells do not fit");
    cells.resize(size_t(count));
    for (Cell& c : cells) {
        const auto* name = reinterpret_cast<const char*>(file.data() + r.at);
        c.name.assign(name, strnlen(name, 32));
        r.at += 32;
        c.flags = r.u16();
        c.plane = r.f32();
        if (!std::isfinite(c.plane)) return Fail(error, "level.cell: a cell has no height");
    }
    int total = 0;
    for (Cell& c : cells) {
        const int n = r.s8();
        if (n < 0) return Fail(error, "level.cell: negative edge count");
        total += n;
        for (int i = 0; i < n; ++i) {
            Edge e;
            e.cell = r.s16();
            e.flags = r.u16();
            e.parameter = r.f32();
            e.a.x = r.f32(), e.a.y = r.f32();
            e.b.x = r.f32(), e.b.y = r.f32();
            if (!r.ok) return Fail(error, "level.cell: the edges end early");
            if (e.cell < -1 || e.cell >= count) return Fail(error, "level.cell: an edge leads to cell " + std::to_string(e.cell));
            if (!Finite(e.a.x, e.a.y) || !Finite(e.b.x, e.b.y)) return Fail(error, "level.cell: an edge has no place");
            c.edges.push_back(e);
        }
    }
    if (!r.ok || total != edges) return Fail(error, "level.cell: the edge count is wrong");
    if (r.left()) return Fail(error, "level.cell: " + std::to_string(r.left()) + " bytes left over");
    return true;
}

bool Occluders::read(Bytes file, std::string* error) {
    strip.clear();
    vertices.clear();
    if (file.size() < 20 || U32(file, 0) != 0x3243434f) return Fail(error, "level.occ: not an occluder file");
    const uint32_t indices = U32(file, 4), count = U32(file, 8), indexAt = U32(file, 12), vertexAt = U32(file, 16);
    if (count > 0x10000 || !Fits(file, indexAt, uint64_t(indices) * 2) || !Fits(file, vertexAt, uint64_t(count) * 12))
        return Fail(error, "level.occ: the strip does not fit");
    if (vertexAt + uint64_t(count) * 12 != file.size()) return Fail(error, "level.occ: bytes left over");
    strip.resize(indices);
    for (uint32_t i = 0; i < indices; ++i)
        if ((strip[i] = U16(file, indexAt + 2 * size_t(i))) >= count) return Fail(error, "level.occ: an index has no vertex");
    vertices.resize(count);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t at = vertexAt + 12 * size_t(i);
        vertices[i] = {F32(file, at), F32(file, at + 4), F32(file, at + 8)};
        if (!Finite(vertices[i].x, vertices[i].y) || !std::isfinite(vertices[i].z)) return Fail(error, "level.occ: a vertex has no place");
    }
    return true;
}

bool SoundMap::read(Bytes file, std::string* error) {
    nodes.clear();
    rooms.clear();
    Reader r{file};
    if (r.u32() != 0x32504d53) return Fail(error, "level.smp: not a sound map");
    const int count = r.s16();
    if (count < 0 || size_t(count) * 8 > r.left()) return Fail(error, "level.smp: the nodes do not fit");
    nodes.resize(size_t(count));
    for (Vec2& n : nodes) {
        n.x = r.f32(), n.y = r.f32();
        if (!Finite(n.x, n.y)) return Fail(error, "level.smp: a node has no place");
    }
    const int n = r.s16();
    if (n < 0 || size_t(n) * 3 > r.left()) return Fail(error, "level.smp: the rooms do not fit");
    rooms.resize(size_t(n));
    for (Room& room : rooms) {
        room.environment = r.s8();
        const int walls = r.s16();
        if (walls < 0 || size_t(walls) * 6 > r.left()) return Fail(error, "level.smp: the walls do not fit");
        for (int i = 0; i < walls; ++i) {
            Wall w;
            w.a = r.s16(), w.b = r.s16(), w.room = r.s16();
            if (w.a < 0 || w.a >= count || w.b < 0 || w.b >= count || w.room < -1 || w.room >= n)
                return Fail(error, "level.smp: a wall leads nowhere");
            room.walls.push_back(w);
        }
    }
    if (!r.ok || r.left()) return Fail(error, "level.smp: the length is wrong");
    return true;
}

bool ReadLightTree(const WldPak& pak, fsw::scene::LightTree& out, std::string* error) {
    out = {};
    const auto* file = pak.findFile("level.ltr");
    if (!file) return true;
    int lost = 0;
    std::string what;
    const bool good = fsw::DecodeLightTree(file->data.data(), file->data.size(), [&](uint32_t offset, int* mesh, int* prim) {
        *mesh = pak.lightDescriptor(offset);
        *prim = 0;
        lost += *mesh < 0;
        return *mesh >= 0;
    }, &out, &what, true);
    if (!good) return Fail(error, what);
    return lost ? Fail(error, "level.ltr: " + std::to_string(lost) + " segments name no render descriptor") : true;
}

namespace {
// CBitStream: the first bit of a byte is its highest.
struct Bits {
    Bytes data;
    size_t at = 0;
    bool ok = true;
    size_t left() const { return data.size() * 8 - at; }
    uint32_t read(unsigned n) {
        if (n > left()) return ok = false, 0;
        uint32_t v = 0;
        for (; n; --n, ++at) v = v << 1 | (data[at >> 3] >> (7 - (at & 7)) & 1u);
        return v;
    }
    float f32() { return std::bit_cast<float>(read(32)); }
};
}  // namespace

bool VehicleStream::read(Bytes file, std::string* error) {
    frames.clear();
    Bits b{file};
    const uint32_t magic = b.read(32);
    version = magic == 0x34525453 ? 4 : magic == 0x33525453 ? 3 : magic == 0x46565354 ? 2 : 1;
    if (version == 2) b.read(16);
    if (version == 1) b.at = 0;
    Frame f;
    while (b.left() > 7) {  // StreamHasMoreData 0x63ce10: the last byte is padded
        if (version == 1) {
            if (b.left() < 0x120) break;
            f.steer = b.f32();
            f.position.x = b.f32(), f.position.y = b.f32(), f.position.z = b.f32();
            b.f32();
            f.rotation.x = b.f32(), f.rotation.y = b.f32(), f.rotation.z = b.f32(), f.rotation.w = b.f32();
            for (int i = 0; i < 8; ++i) b.read(32);  // (read and dropped)
        } else {
            if (b.read(1)) {
                if (version == 2) f.steer = b.f32();
                else {
                    f.steer = float(int8_t(b.read(7) << 1) >> 1) / 60;
                    b.read(1);
                    f.throttle = int8_t(b.read(6) << 2) >> 2;
                    f.turbo = b.read(1);
                    f.handbrake = b.read(1);
                }
            }
            if (b.read(1)) f.position.x = b.f32(), f.position.y = b.f32(), f.position.z = b.f32();
            if (b.read(1)) f.rotation.x = b.f32(), f.rotation.y = b.f32(), f.rotation.z = b.f32(), f.rotation.w = b.f32();
            f.sound = version == 4 && b.read(1) ? b.read(32) : 0;
        }
        if (!b.ok) return Fail(error, "the vehicle stream ends inside frame " + std::to_string(frames.size()));
        const float length = f.rotation.x * f.rotation.x + f.rotation.y * f.rotation.y + f.rotation.z * f.rotation.z + f.rotation.w * f.rotation.w;
        if (!std::isfinite(f.steer) || !Finite(f.position.x, f.position.y) || !std::isfinite(f.position.z) || !(std::abs(length - 1) < .02f))
            return Fail(error, "frame " + std::to_string(frames.size()) + " of the vehicle stream has no place");
        frames.push_back(f);
    }
    return !frames.empty() || Fail(error, "the vehicle stream is empty");
}

const ParticleEffects::Desc* ParticleEffects::find(uint32_t nameCrc) const {
    for (const Desc& d : descs)
        if (d.record._lName == nameCrc) return &d;
    return nullptr;
}

bool ParticleEffects::read(const WldPak& pak, std::string* error) {
    descs.clear();
    states.clear();
    auto link = [&](TObjType type, uint32_t offset, int& index) {
        index = offset ? pak.indexOf(type, offset) : -1;
        return !offset || index >= 0;
    };
    for (uint32_t i = 0; i < pak.count(PSE_STATE); ++i) {
        State s;
        if (!ReadRecord(pak.record(PSE_STATE, i), s.record) || !link(PSE_STATE, s.record._pNextState.offset, s.next))
            return Fail(error, "particle state " + std::to_string(i) + " is damaged");
        if (s.record._eMTT < 0 || s.record._eMTT > 3) return Fail(error, "particle state " + std::to_string(i) + " moves in an unknown way");
        states.push_back(s);
    }
    for (uint32_t i = 0; i < pak.count(PSE_DESCRIPTOR); ++i) {
        Desc d;
        if (!ReadRecord(pak.record(PSE_DESCRIPTOR, i), d.record) || !link(PSE_DESCRIPTOR, d.record._pChainedDesc.offset, d.chained) ||
            !link(PSE_DESCRIPTOR, d.record._pNestedDesc.offset, d.nested) || !link(PSE_STATE, d.record._pFirstState.offset, d.firstState))
            return Fail(error, "particle effect " + std::to_string(i) + " is damaged");
        descs.push_back(d);
    }
    // A chain that came back to itself would hang whoever follows it.
    for (size_t i = 0; i < states.size(); ++i) {
        size_t steps = 0;
        for (int s = int(i); s >= 0; s = states[size_t(s)].next)
            if (++steps > states.size()) return Fail(error, "the states of a particle effect go in a circle");
    }
    return true;
}

std::vector<uint32_t> ParticleEffects::smoke() const {
    std::vector<uint32_t> out;
    const Desc* first = find(CalcLowerCRC("smoke_grenade"));
    for (int i = first ? int(first - descs.data()) : -1; i >= 0 && out.size() < descs.size(); i = descs[size_t(i)].chained) out.push_back(uint32_t(i));
    return out;
}

bool DynamicCells::read(const WldPak& pak, std::string* error) {
    cells.clear();
    for (uint32_t i = 0; i < pak.count(DYNAMIC_CELL_DESCRIPTOR); ++i) {
        CAIDynamicCellPrototype p;
        if (!ReadRecord(pak.record(DYNAMIC_CELL_DESCRIPTOR, i), p) || p._nEdges < 0)
            return Fail(error, "dynamic cell " + std::to_string(i) + " is damaged");
        Cell c{p._crcName, {}};
        constexpr size_t kEdge = sizeof(CAIDynamicCellPrototype::CEdge);
        const Bytes edges = pak.at(p._pEdges.offset, uint64_t(p._nEdges) * kEdge);
        if (edges.size() != size_t(p._nEdges) * kEdge) return Fail(error, "the edges of dynamic cell " + std::to_string(i) + " do not fit");
        c.edges.resize(size_t(p._nEdges));
        if (p._nEdges) std::memcpy(c.edges.data(), edges.data(), edges.size());
        cells.push_back(std::move(c));
    }
    return true;
}

bool ReadStaticProps(const WldPak& pak, std::vector<StaticProp>& out, std::string* error) {
    out.clear();
    for (uint32_t i = 0; i < pak.count(STATIC_PROP_DESCRIPTOR); ++i) {
        StaticProp p;
        if (!ReadRecord(pak.record(STATIC_PROP_DESCRIPTOR, i), p.record)) return Fail(error, "static prop " + std::to_string(i) + " is damaged");
        p.objectOffset = p.record.prop;
        if (pak.indexOf(ZERO_OBJECT, p.objectOffset) < 0 && pak.indexOf(CGAME_OBJECT, p.objectOffset) < 0 &&
            pak.indexOf(CLOD_OBJECT, p.objectOffset) < 0)
            return Fail(error, "static prop " + std::to_string(i) + " has no object");
        out.push_back(p);
    }
    return true;
}
}  // namespace fswth::import

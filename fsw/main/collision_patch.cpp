#include "main/collision_patch.h"
#include "interface/crc.h"
#include <algorithm>
#include <bit>
#include <cstring>
#ifdef __vita__
#include "main/vita_patches.h"
#else
#include <zlib.h>
#endif

namespace fsw {
namespace {
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(scene::Vec3) == 12 && sizeof(game::LevelCollision::Triangle) == 8);
constexpr uint32_t MaxBytes = 16 << 20;

struct Writer {
    std::vector<char> bytes;
    void put(const void* src, size_t n) {
        if (!n) return;
        const auto* p = static_cast<const char*>(src);
        bytes.insert(bytes.end(), p, p + n);
    }
    template<class... T> void fields(const T&... v) {
        static_assert((std::is_trivially_copyable_v<T> && ...));
        (put(&v, sizeof(v)), ...);
    }
    template<class T> void array(const std::vector<T>& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        const uint32_t count = uint32_t(v.size());
        put(&count, 4);
        put(v.data(), v.size() * sizeof(T));
    }
};

struct Reader {
    std::span<const char> bytes;
    bool get(void* dst, size_t n) {
        if (n > bytes.size()) return false;
        if (n) std::memcpy(dst, bytes.data(), n);
        bytes = bytes.subspan(n);
        return true;
    }
    template<class... T> bool fields(T&... v) {
        static_assert((std::is_trivially_copyable_v<T> && ...));
        return (get(&v, sizeof(v)) && ...);
    }
    template<class T> bool array(std::vector<T>& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        uint32_t count;
        if (!get(&count, 4) || count > bytes.size() / sizeof(T)) return false;
        v.resize(count);
        return get(v.data(), count * sizeof(T));
    }
};

using namespace game;

// Prop and vehicle ordinals are local to each export. Retain their model
// bindings and apply only collision placements and prototype references.
struct Placement {
    uint32_t name;
    int prototype;
    scene::Mat4 matrix;
};
static_assert(sizeof(Placement) == 72 && sizeof(LevelCellPrototype::Edge) == 32);

[[maybe_unused]] void WriteNavigation(Writer& w, const LevelData& d) {
    w.array(d.cellMap);
    w.fields(uint32_t(d.cellPrototypes.size()));
    for (const auto& p : d.cellPrototypes) {
        w.fields(p.nameCrc);
        w.array(p.edges);
    }
    std::vector<Placement> props, fixed;
    for (const auto& p : d.props)
        if (p.cellPrototype >= 0) props.push_back({p.nameCrc, p.cellPrototype, p.matrix});
    for (const auto& p : d.staticProps)
        if (p.placement) fixed.push_back({0, p.prototype, *p.placement});
    w.array(props);
    w.array(fixed);

    // Only environmental colliders. The install's character skeleton stays
    // bound to its own bones. Hinge endpoints index the filtered body list.
    const auto skeleton = CalcStrID("ragdoll_target");
    std::vector<uint32_t> indices(d.havokBodies.size());
    uint32_t count = 0;
    for (size_t i = 0; i < indices.size(); ++i)
        if (d.havokBodies[i].templateCrc != skeleton) indices[i] = count++;
    w.fields(count);
    for (const auto& b : d.havokBodies) {
        if (b.templateCrc == skeleton) continue;
        w.fields(b.id, b.templateCrc, b.objectCrc, b.mass, b.matrix);
        w.array(b.shapes);
    }
    w.fields(uint32_t(std::count_if(d.havokShapes.begin(), d.havokShapes.end(),
                                    [&](const auto& s) { return s.bodyCrc != skeleton; })));
    for (const auto& s : d.havokShapes) {
        if (s.bodyCrc == skeleton) continue;
        w.fields(s.nameCrc, s.bodyCrc, s.type, s.material, s.mass, s.transform, s.halfExtents, s.radius);
        w.array(s.vertices);
        w.array(s.planes);
    }
    w.fields(uint32_t(d.hinges.size()));
    for (const auto& j : d.hinges) {
        for (auto& e : {j.a, j.b}) w.fields(indices.at(e.body), e.pivot, e.axis, e.plane);
        w.fields(j.hingeAngle.min, j.hingeAngle.max);
    }
}

bool ReadNavigation(Reader& r, LevelData& d) {
    auto payload = r.bytes;
    uint32_t count;
    if (!r.array(d.cellMap) || !r.fields(count) || count > 65536) return false;
    std::vector<LevelCellPrototype> prototypes(count);
    for (auto& p : prototypes)
        if (!r.fields(p.nameCrc) || !r.array(p.edges)) return false;

    std::vector<Placement> props, fixed;
    if (!r.array(props) || !r.array(fixed)) return false;
    for (auto& p : d.props) p.cellPrototype = -1;
    for (const auto& placement : props) {
        if (size_t(placement.prototype) >= prototypes.size()) return false;
        auto it = std::find_if(d.props.begin(), d.props.end(),
                               [&](const auto& p) { return p.nameCrc == placement.name; });
        if (it == d.props.end() || it->cellPrototype >= 0) return false;
        it->matrix = placement.matrix;
        it->cellPrototype = placement.prototype;
    }
    d.staticProps.clear();
    for (const auto& p : fixed) {
        if (size_t(p.prototype) >= prototypes.size()) return false;
        d.staticProps.push_back({-1, p.prototype, p.matrix});
    }
    for (auto& vehicle : d.vehicles) {
        auto& index = vehicle.prop.cellPrototype;
        if (index < 0) continue;
        if (size_t(index) >= d.cellPrototypes.size()) return false;
        const auto crc = d.cellPrototypes[index].nameCrc;
        auto it = std::find_if(prototypes.begin(), prototypes.end(), [crc](const auto& p) { return p.nameCrc == crc; });
        if (it == prototypes.end()) return false;
        index = int(it - prototypes.begin());
    }
    d.cellPrototypes = std::move(prototypes);

    if (!r.fields(count) || count > 65536) return false;
    std::vector<LevelHavokBody> bodies(count);
    for (auto& b : bodies)
        if (!r.fields(b.id, b.templateCrc, b.objectCrc, b.mass, b.matrix) || !r.array(b.shapes)) return false;
    if (!r.fields(count) || count > 65536) return false;
    std::vector<LevelHavokShape> shapes(count);
    for (auto& s : shapes)
        if (!r.fields(s.nameCrc, s.bodyCrc, s.type, s.material, s.mass, s.transform, s.halfExtents, s.radius) ||
            !r.array(s.vertices) || !r.array(s.planes)) return false;
    if (!r.fields(count) || count > 65536) return false;
    d.hinges.resize(count);
    for (auto& j : d.hinges) {
        j.hinge = true;
        for (auto* e : {&j.a, &j.b}) {
            uint32_t index;
            if (!r.fields(index, e->pivot, e->axis, e->plane) || index >= bodies.size()) return false;
            e->body = index;
        }
        if (!r.fields(j.hingeAngle.min, j.hingeAngle.max)) return false;
    }
    for (auto& index : d.ragdoll.bodies) {
        if (index >= d.havokBodies.size()) return false;
        bodies.push_back(std::move(d.havokBodies[index]));
        index = bodies.size() - 1;
    }
    const auto skeleton = CalcStrID("ragdoll_target");
    for (auto& s : d.havokShapes)
        if (s.bodyCrc == skeleton) shapes.push_back(std::move(s));
    d.havokShapes = std::move(shapes);
    d.havokBodies = std::move(bodies);
    d.navigationVersion = 14695981039346656037ull;
    for (unsigned char byte : payload) d.navigationVersion = (d.navigationVersion ^ byte) * 1099511628211ull;
    return r.bytes.empty();
}
}

#ifndef __vita__
std::vector<char> PackCollision(const game::LevelData& data) {
    Writer w;
    w.array(data.collision.vertices);
    w.array(data.collision.triangles);
    WriteNavigation(w, data);
    if (w.bytes.size() > MaxBytes) return {};
    const uint32_t size = uint32_t(w.bytes.size());
    uLongf length = compressBound(size);
    std::vector<char> result(8 + length);
    std::memcpy(result.data(), "FSC2", 4);
    std::memcpy(result.data() + 4, &size, 4);
    if (compress2(reinterpret_cast<Bytef*>(result.data() + 8), &length,
                  reinterpret_cast<const Bytef*>(w.bytes.data()), size, Z_BEST_COMPRESSION) != Z_OK) return {};
    result.resize(8 + length);
    return result;
}

#endif

bool ApplyCollision(std::span<const char> patch, game::LevelData& data) {
    if (patch.size() < 8 || std::memcmp(patch.data(), "FSC2", 4)) return false;
    uint32_t size;
    std::memcpy(&size, patch.data() + 4, 4);
    if (!size || size > MaxBytes) return false;
    std::vector<char> raw(size);
#ifdef __vita__
    if (!InflateVitaPatch(patch.subspan(8), raw)) return false;
#else
    uLongf length = size;
    uLong input = patch.size() - 8;
    if (uncompress2(reinterpret_cast<Bytef*>(raw.data()), &length,
                    reinterpret_cast<const Bytef*>(patch.data() + 8), &input) != Z_OK ||
        length != size || input != patch.size() - 8) return false;
#endif
    Reader r{raw};
    game::LevelCollision mesh;
    if (!r.array(mesh.vertices) || mesh.vertices.empty() || mesh.vertices.size() > 65536 ||
        !r.array(mesh.triangles) || mesh.triangles.empty()) return false;
    for (const auto& t : mesh.triangles)
        for (auto v : t.v) if (v >= mesh.vertices.size()) return false;
    if (!ReadNavigation(r, data)) return false;
    data.collision = std::move(mesh);
    return true;
}
}

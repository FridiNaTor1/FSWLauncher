#include "platform/frame_profile.h"
#include "scene/scene.h"
#include "render/workers.h"
#include "render/mesh_batch.h"

#include <algorithm>
#include <optional>
#include <span>
#include <utility>
#include <atomic>
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
#include <arm_neon.h>
#endif
#include <cmath>
#include <cstring>
#include <tuple>
#include <type_traits>
#include <numeric>
#include <unordered_map>
#include "assets/trace.h"
#include "platform/vita_parts.h"
#ifdef __vita__
#include "platform/vita_video.h"
#include "platform/vita_overlap.h"
#endif

namespace fsw::scene {

static_assert(sizeof(Mat4) == 64, "skin matrices are handed to the display list as 16 floats each");

namespace {

// a mesh's geometry / colours in the render mesh store (made when first drawn)
render::MeshBufferId GpuGeometry(const MeshGeometry& g) {
    if (!g.gpu && !g.vertices.empty() && !g.indices.empty()) {
        const auto* first = reinterpret_cast<const uint8_t*>(g.vertices.data());
        std::vector<uint8_t> bytes(first, first + g.vertices.size() * sizeof(render::MeshVertex));
        g.gpu = render::MeshesForCreate().create(std::move(bytes), sizeof(render::MeshVertex), g.indices);
    }
    return g.gpu;
}
render::MeshBufferId GpuColours(const MeshColours& c) {
    if (!c.gpu && !c.rgba.empty()) {
        const auto* first = reinterpret_cast<const uint8_t*>(c.rgba.data());
        std::vector<uint8_t> bytes(first, first + c.rgba.size() * sizeof(uint32_t));
        c.gpu = render::MeshesForCreate().create(std::move(bytes), 4);
    }
    return c.gpu;
}

// The repeated copies of a small rigid mesh (MeshGeometry::repeat): 0 when the mesh is too large or already uses
// the transform slot bits.
render::MeshBufferId RepeatGeometry(const MeshGeometry& g) {
    const unsigned copies = render::meshBatchLimit;
    if (g.repeat || copies < 2 || g.vertices.empty() || g.vertices.size() > 64 || g.indices.empty() ||
        g.indices.size() > 384)
        return g.repeat;
    const size_t v = g.vertices.size();
    for (const auto& vertex : g.vertices)
        if (vertex.flags >> render::meshTransformShift) return 0;
    std::vector<uint8_t> bytes(v * copies * sizeof(render::MeshVertex));
    std::vector<uint32_t> triangles;
    triangles.reserve(g.indices.size() * copies);
    for (unsigned j = 0; j < copies; ++j) {
        auto* dst = bytes.data() + j * v * sizeof(render::MeshVertex);
        std::memcpy(dst, g.vertices.data(), v * sizeof(render::MeshVertex));
        for (size_t k = 0; k < v; ++k) {
            const uint32_t flags = g.vertices[k].flags | uint32_t(j) << render::meshTransformShift;
            std::memcpy(dst + k * sizeof(render::MeshVertex) + offsetof(render::MeshVertex, flags), &flags,
                        sizeof flags);
        }
        for (uint32_t index : g.indices) {
            if (index >= v) return 0;
            triangles.push_back(uint32_t(j * v) + index);
        }
    }
    g.repeat = render::MeshesForCreate().create(std::move(bytes), sizeof(render::MeshVertex), std::move(triangles));
    return g.repeat;
}
render::MeshBufferId RepeatColours(const MeshColours& c) {
    const unsigned copies = render::meshBatchLimit;
    if (c.repeat || copies < 2 || c.rgba.empty() || c.rgba.size() > 64) return c.repeat;
    std::vector<uint8_t> bytes;
    bytes.reserve(c.rgba.size() * copies * sizeof(uint32_t));
    const auto* first = reinterpret_cast<const uint8_t*>(c.rgba.data());
    for (unsigned j = 0; j < copies; ++j) bytes.insert(bytes.end(), first, first + c.rgba.size() * sizeof(uint32_t));
    c.repeat = render::MeshesForCreate().create(std::move(bytes), 4);
    return c.repeat;
}

void Row4(float* dst, float a, float b, float c, float d) { dst[0] = a, dst[1] = b, dst[2] = c, dst[3] = d; }

}  // namespace

// ZeroBucket::QuickSort 0x42bd18: median of three moved to hi - 1, the scan stops on keys equal to the pivot, the
// left part recursed as (lo, j), the right as (i + 1, hi), each only when longer than four
static void QuickSort(std::vector<uint32_t>& k, std::vector<int>& o, int lo, int hi) {
    auto swap = [&](int a, int b) {
        std::swap(k[size_t(a)], k[size_t(b)]);
        std::swap(o[size_t(a)], o[size_t(b)]);
    };
    const int mid = (lo + hi) / 2;
    if (k[size_t(mid)] < k[size_t(lo)]) swap(lo, mid);
    if (k[size_t(hi)] < k[size_t(lo)]) swap(lo, hi);
    if (k[size_t(hi)] < k[size_t(mid)]) swap(mid, hi);
    int j = hi - 1;
    const uint32_t pivot = k[size_t(mid)];
    swap(mid, j);
    int i = lo;
    for (;;) {
        do ++i;
        while (k[size_t(i)] < pivot);
        do --j;
        while (pivot < k[size_t(j)]);
        if (j <= i) break;
        swap(i, j);
    }
    swap(i, hi - 1);
    if (j - lo > 4) QuickSort(k, o, lo, j);
    if (hi - (i + 1) > 4) QuickSort(k, o, i + 1, hi);
}

// ZeroBucket::InsertSort 0x42bf20
static void InsertSort(std::vector<uint32_t>& k, std::vector<int>& o, int lo, int hi) {
    for (int i = lo; i < hi; ++i) {
        const uint32_t key = k[size_t(i) + 1];
        const int val = o[size_t(i) + 1];
        int j = i;
        while (j >= lo && key < k[size_t(j)]) {
            k[size_t(j) + 1] = k[size_t(j)];
            o[size_t(j) + 1] = o[size_t(j)];
            --j;
        }
        k[size_t(j) + 1] = key;
        o[size_t(j) + 1] = val;
    }
}

void BucketSort(std::vector<uint32_t>& keys, std::vector<int>& order) {
    const int n = int(keys.size());
    if (n - 1 > 4) QuickSort(keys, order, 0, n - 1);
    InsertSort(keys, order, 0, n - 1);
}

SceneTexture::~SceneTexture() {
    if (id) render::Textures().destroy(id);
}

SceneTexture::SceneTexture(SceneTexture&& other) noexcept {
    *this = std::move(other);
}

SceneTexture& SceneTexture::operator=(SceneTexture&& other) noexcept {
    if (this == &other) return *this;
    if (id) render::Textures().destroy(id);
    id = other.id;
    other.id = 0;
    width = other.width;
    height = other.height;
    sampling = other.sampling;
    return *this;
}

template<size_t Count>
static bool SameBytes(const void* a, const void* b) {
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
    // Compare the last vector against the end of the record. It can
    // overlap the previous vector but never extends into the next row.
    static_assert(Count >= 16);
    const auto* x = reinterpret_cast<const uint8_t*>(a);
    const auto* y = reinterpret_cast<const uint8_t*>(b);
    auto diff = [&](size_t offset) { return veorq_u8(vld1q_u8(x + offset), vld1q_u8(y + offset)); };
    auto mask = diff(0);
    for (size_t i = 16; i <= Count - 16; i += 16) mask = vorrq_u8(mask, diff(i));
    if constexpr (Count % 16) mask = vorrq_u8(mask, diff(Count - 16));
    const auto words = vreinterpretq_u32_u8(mask);
    const auto either = vorr_u32(vget_low_u32(words), vget_high_u32(words));
    return (vget_lane_u32(either, 0) | vget_lane_u32(either, 1)) == 0;
#else
    return std::memcmp(a, b, Count) == 0;
#endif
}

// model -> view = world x view, composed as the programs' setup does (the view rotation applied to the
// world rows, then the view translation added)
static inline void ComposeModelView(const Mat4& world, const Mat4& v, float out[4][4]) {
    auto rot = [&](const float* a, float* row) {
        for (int k = 0; k < 3; ++k) row[k] = a[0] * v.m[0][k] + a[1] * v.m[1][k] + a[2] * v.m[2][k];
        row[3] = 0;
    };
    for (int r = 0; r < 4; ++r) rot(world.m[r], out[r]);
    for (int k = 0; k < 3; ++k) out[3][k] += v.m[3][k];
}

struct Scene::Prepared {
    // Inputs to LayerTexture and BlendTypeState. Check the live handles
    // and sampling as materials can change without replacing the mesh.
    struct Surface {
        render::TextureId id = 0;
        int levels = 0, filter = 0, l = 0, k = 0;
        uint32_t gradients = 0;
    };
    struct Key {
        Surface surfaces[3]{};
        uint32_t fogColour = 0;
        int alphaRef = 0;
        uint32_t write = 0;
        PS2Shader shader{};
        render::TextureCombine combine{};
        render::CullMode cull{};
        bool fog = false;
        bool operator==(const Key& b) const {
            static_assert(std::has_unique_object_representations_v<Key>);
            return SameBytes<sizeof(Key)>(this, &b);
        }
    };

    // An opaque, rigid item with no local lights only needs the camera
    // rows refreshed while its world, material and sun stay unchanged.
    struct StaticInput {
        Mat4 world;
        Vec3 sun, direction, ambient;
        float layer[4];
        uint32_t colour, tint;
        LightSetup lights;
        bool same(const StaticInput& b) const {
            // The 29 floats and two packed colours have no gaps.
            // Compare their bits, including signed zeros, without
            // comparing the padding after the light selection.
            static_assert(offsetof(StaticInput, lights) == 31 * sizeof(uint32_t));
            return lights == b.lights && SameBytes<offsetof(StaticInput, lights)>(this, &b);
        }
    };
    struct Pass {
        const SceneTexture* tex = nullptr;
        uint16_t flags = 6;
        int blend = 0;
    };
    float modelView[4][4];
    ShaderChoice choice;
    int draws = 0;
    size_t checked = size_t(-1);
    bool cacheable = false, match = false;
    Pass pass[3];
    const SceneTexture* envTex = nullptr;
    int meshProgram = 0;
    render::CullMode cullMode{};
    bool clouds = false, rgbLightmap = false;
    Key key;
    StaticInput fixed;
    std::vector<Mat4> skin;

    // InternalUpdate leaves the colour combine alone on an unlit item.
    uint32_t displayFlags(uint32_t flags) const {
        if (choice.lights == LightSetup::Ambient1x) return flags | 0x102;
        if (choice.lights != LightSetup::Unlit) return (flags & ~2u) | 0x100;
        return flags;
    }

    void updateView(render::MeshUniforms& u, const ViewportState& vp, int bias) const {
        std::memcpy(u.modelView, modelView, sizeof u.modelView);
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 4; ++k) u.proj[r][k] = vp.proj.m[r][k];
        // render state 9 (depth bias): SetPS2RenderState 0x402530 -> MMI::SetDepthBias 0x3da6a0 (bias x 0.15 + 1)
        // re-uploads the view-to-clip matrix's view-z row (gVSMatrix row 2, VU1 mem 4) with its z element scaled:
        // the GS Z of the draw grows (nearer) by that factor (the decals: bias 2, x 1.3)
        if (bias) u.proj[2][2] *= float(bias) * 0.15f + 1.0f;
        u.frame[0] = 2048.0f - render::kFrameWidth / 2.0f;
        u.frame[1] = 2048.0f - render::kFrameHeight / 2.0f;
        u.frame[2] = vp.fog.x;
        u.frame[3] = vp.fog.y;
    }
};

void MeshGeometry::measureBounds() const {
    if (bounds.ready || vertices.empty() || dynamic || skinned) return;
    const auto* start = vertices.front().pos;
    Vec3 lo{start[0], start[1], start[2]}, hi = lo;
    for (const auto& v : vertices) {
        lo.x = std::min(lo.x, v.pos[0]);
        lo.y = std::min(lo.y, v.pos[1]);
        lo.z = std::min(lo.z, v.pos[2]);
        hi.x = std::max(hi.x, v.pos[0]);
        hi.y = std::max(hi.y, v.pos[1]);
        hi.z = std::max(hi.z, v.pos[2]);
    }
    bounds.centre = (hi + lo) * .5f;
    bounds.half = (hi - lo) * .5f;
    bounds.ready = true;
}

void MeshGeometry::measureParts(unsigned bones) {
    parts.clear();
    if (!skinned || dynamic || indices.empty() || indices.size() % 3 || bones > 256) return;
    std::vector<Bounds> boxes(bones);
    unsigned part = 0;
    for (size_t i = 0; i < indices.size(); ++i) {
        if (indices[i] >= vertices.size()) return;
        const auto& v = vertices[indices[i]];
        if (((v.flags >> 8) & 3) != 1 || v.bones[0] >= bones) return;
        if (i % 3 == 0) part = v.bones[0];
        else if (v.bones[0] != part) return;
        auto& box = boxes[part];
        // Accumulate minimum and maximum in the two output vectors.
        auto& lo = box.centre;
        auto& hi = box.half;
        const Vec3 p{v.pos[0], v.pos[1], v.pos[2]};
        if (!box.ready) {
            lo = hi = p;
            box.ready = true;
        } else {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }
    }
    for (auto& b : boxes) {
        const auto lo = b.centre, hi = b.half;
        b.centre = (hi + lo) * .5f;
        b.half = (hi - lo) * .5f;
    }
    parts = std::move(boxes);
}

// IsBoxInside (0x424790) needs every corner inside every plane.
// Use the oriented box's support radius for draws, leaving 30 cm
// inside each boundary for edge details and numerical error. Most
// volumes miss the centre, so defer the three projections per plane.
bool DrawOccluder::hides(const Vec3& centre, const Vec3& half, const Mat4& world) const {
    constexpr float margin = .3f;
    if (count <= 0 || count > int(std::size(planes))) return false;
    float distances[std::size(planes)];
    for (int i = 0; i < count; ++i) {
        distances[i] = planes[i].distance - Dot(planes[i].normal, centre);
        if (!(distances[i] > margin)) return false;
    }
    for (int i = 0; i < count; ++i) {
        const auto& n = planes[i].normal;
        const float radius = half.x * std::fabs(Dot(world.Row(0), n)) +
                             half.y * std::fabs(Dot(world.Row(1), n)) +
                             half.z * std::fabs(Dot(world.Row(2), n));
        if (!(distances[i] > radius + margin)) return false;
    }
    return true;
}

// ZeroSphere::VisibilityTest (0x426ef8) admits whole trees. Test the
// individual rigid pieces against the actual draw viewport as well.
struct DrawPlanes {
    struct Plane { Vec3 normal; float offset; } planes[4];

    void set(const ViewportState& vp, float hExtend) {
        // XBVideo::SetProjMatrix 0x404198 includes overscan, zoom and
        // jitter. Keep a frame pixel for subpixel rounding at the edges.
        const auto& p = vp.proj.m;
        for (int i = 0; i < 4; ++i) {
            const int k = i / 2;
            const float side = i % 2 ? -1.f : 1.f;
            const float limit = (k ? render::kFrameHeight : render::kFrameWidth * hExtend) * .5f + 1.f;
            const Vec3 axis{side * p[0][k], side * p[1][k], limit + side * (p[2][k] - 2048.f)};
            planes[i] = {{Dot(vp.view.Row(0), axis), Dot(vp.view.Row(1), axis), Dot(vp.view.Row(2), axis)},
                         Dot(vp.view.Translation(), axis) + side * p[3][k]};
        }
    }
    bool outside(const MeshGeometry::Bounds& box, const Mat4& world,
                 std::span<const DrawOccluder> occluders) const {
        const auto c = TransformPoint(box.centre, world);
        for (const auto& plane : planes) {
            const auto& n = plane.normal;
            const float d = Dot(c, n) + plane.offset;
            if (d >= 0.f) continue;
            const auto& h = box.half;
            const float radius = h.x * std::fabs(Dot(world.Row(0), n)) + h.y * std::fabs(Dot(world.Row(1), n)) +
                                 h.z * std::fabs(Dot(world.Row(2), n));
            if (d < -radius) return true;
        }
        for (const auto& occluder : occluders)
            if (occluder.hides(c, box.half, world)) return true;
        return false;
    }
};

// Read the same product as World (0x428a00) without writing a lazy
// parent shared with another submission lane.
static Mat4 PartWorld(const std::vector<Node>& nodes, int index) {
    const auto& n = nodes[index];
    if (!n.dirty) return n.world;
    if (size_t(n.parent) >= nodes.size()) return n.local;
    return Mul(n.local, PartWorld(nodes, n.parent));
}

// RenderSetup (0x104023c0) collapses each hidden object to one point.
// For the remaining rigid pieces test the original palette transforms.
// Keep the whole draw whenever any piece could reach the image.
static bool OutsideParts(const Scene& sc, const Node& n, const Mesh& mesh, const MeshGeometry& g,
                         const DrawPlanes& planes) {
    if (g.parts.empty() || !n.skinMatrices.empty() || g.parts.size() > n.bones.size() ||
        g.parts.size() > mesh.bind.size()) return false;
    for (size_t i = 0; i < g.parts.size(); ++i) {
        if (!g.parts[i].ready) continue;
        const int bone = n.bones[i];
        if (size_t(bone) >= sc.nodes.size()) return false;
        bool hidden = false;
        for (int j = bone; size_t(j) < sc.nodes.size() && !hidden; j = sc.nodes[j].parent)
            hidden = sc.nodes[j].flags & 2;
        if (hidden) continue;
        auto world = Mul(mesh.bind[i], PartWorld(sc.nodes, bone));
        if (!planes.outside(g.parts[i], world, sc.drawOccluders)) return false;
    }
    return true;
}

// MESH::Draw kicks the layers of each small strip batch together. For
// depth-writing decals the first layer replaces the destination and
// subsequent layers test the same Z. Collect the visible ranges once,
// then emit one run per layer. A callback, a transparent base, a masked
// write or a bucket boundary ends the run.
class Scene::Batches {
    using State = render::DrawState;
    using Ref = render::MeshDrawRef;
    using Uniform = render::MeshUniforms;
    struct Material {
        State pass[3];
        int count = 0;
        bool skinned = false;
        uint64_t stateId = 0;
    };
    uint64_t nextState = 0;

    // After comparing every pass once, remember the equality while both
    // materials stay cached. Rebuilding either side gives it a fresh ID.
    static bool sameState(Material& m, const Material& head) {
        if (m.stateId == head.stateId) return true;
        if (m.count != head.count || !std::equal(m.pass, m.pass + m.count, head.pass)) return false;
        m.stateId = head.stateId;
        return true;
    }
public:
    // Shared meshes may occur on several lanes. Only the caller writes the descriptors after the join.
    std::array<std::vector<Primitive*>, render::maxThreads> lightResets;
    Buckets tail;
    DrawPlanes planes;
    struct BoundTest {
        const MeshGeometry::Bounds* box;
        const Mat4* world;
        int bucket;
        size_t index;
    };
    bool gatherBounds = false;
    std::vector<BoundTest> bounds;

private:
    using Key = Prepared::Key;
    using StaticInput = Prepared::StaticInput;
public:
    // What a full PrepareItem and prepareHit derived for this slot's
    // last confirmed hit. Every input of the key, the shading choice and
    // the rest of the static input is either named here or covered by
    // the view's state id (memoState). World and sun are compared live.
    struct Memo {
        uint32_t state = 0;  // 0: nothing remembered
        uint32_t colour = 0;
        int material = -1;
        uint16_t lighting = 0;
        LightSetup lights{};
        bool fog = false;
        int bias = 0, kicks = 0;
        uint32_t triangles = 0;
    };
private:
    // The fields a remembered hit reads come first.
    struct Object {
        const Primitive* source;
        render::PoseId pose;
        Memo memo;
        bool stable = false;
        const MeshGeometry* address = nullptr;
        std::weak_ptr<const MeshGeometry> cached;
        uint32_t first = 0, count = 0, flags = 0;
        render::CullMode face{};
        StaticInput fixed;
        uint64_t revision = 0;
        Key key;
    };
    struct Range {
        uint32_t object, first, count;
        render::CullMode cull;
        uint32_t ordinal;  // tie-break in submission order, independent of cache placement
    };
    // Sorting scans material keys without pulling 576-byte uniforms into cache.
    std::vector<Object> objects;
    using UniformBank = render::DisplayList::UniformBank;
    std::shared_ptr<UniformBank> uniforms = std::make_shared<UniformBank>();
    // A recorder can still be reading the last view. Keep its bank
    // for the next handoff and track changed rigid slots until then.
    std::shared_ptr<UniformBank> spare;
    std::vector<uint8_t> changed;
    std::vector<Material> materials;
    // Keep the expensive records in place when visibility shifts a bucket.
    // order[0..used) belongs to this view, [used..reserved) to the current
    // preparation jobs, and the rest can be recycled. position is its inverse.
    std::vector<uint32_t> order, position;
    std::vector<std::vector<uint32_t>> previous;
    uint32_t used = 0, reserved = 0;

    void place(uint32_t index, uint32_t slot) {
        if (position[index] == slot) return;
        const auto other = order[slot];
        std::swap(order[slot], order[position[index]]);
        std::swap(position[index], position[other]);
    }

    uint32_t lookup(const Item& it) const {
        if (size_t(it.node) >= previous.size()) return UINT32_MAX;
        const auto& prims = previous[it.node];
        return size_t(it.prim) < prims.size() ? prims[it.prim] : UINT32_MAX;
    }

    std::vector<Range> ranges, reordered;
    // One retained permutation per span between ordering barriers. Validate
    // against this view's keys before reusing it, even on a cache hit.
    std::vector<uint32_t> permutation;
    std::vector<size_t> spanSizes;
    size_t span = 0, offset = 0;

    // CPU-side sources may share geometry and have distinct colour streams.
    // Keep one device copy per visible group, shared across all its layers.
    // The transform selector goes into spare flag bits. Keeping the transform
    // in the shader preserves model-space lighting and pose interpolation.
    struct Source {
        std::shared_ptr<const MeshGeometry> geometry;
        std::shared_ptr<const MeshColours> colours;
        uint32_t first, count;
    };
    struct Packed {
        std::vector<Source> sources;
        Ref ref;
        mutable uint64_t used = 0;
        size_t extra = 0;  // regroup copy, 0 for first-sight packs
        // An evicted regroup copy has released its handles already (evictRegroups): touching the store here
        // would make the world builder wait out the whole recording (render::acquireStores) for nothing.
        ~Packed() {
            if (!ref.geometry && !ref.colours) return;
            auto& meshes = render::Meshes();
            meshes.destroy(ref.geometry);
            meshes.destroy(ref.colours);
        }
    };
    std::unordered_multimap<const MeshGeometry*, std::unique_ptr<Packed>> cache;

    std::vector<Packed*> groups;
    size_t group = 0;
    // For bounded transform windows keep each immutable range at its
    // original offset until level teardown. A visibility change can split
    // a draw into subranges but never has to repack the other objects.
    struct Slice {
        const Packed* owner;
        unsigned slot, index;
    };
    std::unordered_multimap<const MeshGeometry*, Slice> slices;

    // References survive unordered container growth. Clear the hints
    // with the backing slices when switching out of bounded mode.
    std::vector<const Slice*> hints;
    const Slice* findSlice(size_t i) {
        const auto& r = ranges[i];
        const auto& p = *objects[r.object].source;
        if (hints.size() <= r.object) hints.resize(r.object + 1);
        auto& hint = hints[r.object];
        if (hint) {
            const auto& src = hint->owner->sources[hint->slot];
            if (src.geometry == p.geometry && src.colours == p.colours &&
                src.first == r.first && src.count == r.count) return hint;
        }
        auto [it, last] = slices.equal_range(p.geometry.get());
        for (; it != last; ++it) {
            const auto& slice = it->second;
            const auto& src = slice.owner->sources[slice.slot];
            if (p.colours == src.colours && src.first == r.first && src.count == r.count) return hint = &slice;
        }
        return nullptr;
    }

    // A partial first view can split the same material into separate
    // allocations for the life of the level. Cache a contiguous copy of
    // a visible run without relocating slices used by earlier views.
    static constexpr size_t regroupBudget = 8u << 20;
    size_t regroupBytes = 0;
    uint64_t tick = 0;
    std::vector<std::pair<uint64_t, std::unique_ptr<Packed>>> evicted;

    // Regrouped copies follow the camera. Once the budget is used up,
    // release the copies no view has drawn for a while, oldest first.
    // Nothing recorded since then can name them, so drop the handles
    // without waiting for the recorder; keep the pinned sources a few
    // more views for lighting still queued on the device side.
    void evictRegroups(size_t budget) {
        for (auto it = evicted.begin(); it != evicted.end();)
            it = it->first + 4 <= tick ? evicted.erase(it) : it + 1;
        if (regroupBytes <= budget / 2) return;
        std::vector<std::pair<uint64_t, const Packed*>> old;
        for (const auto& [key, p] : cache)
            if (p->extra && p->used + 64 < tick) old.push_back({p->used, p.get()});
        if (old.empty()) return;
        std::sort(old.begin(), old.end());
        size_t drop = 0, freed = 0;
        while (drop < old.size() && regroupBytes - freed > budget / 2) freed += old[drop++].second->extra;
        old.resize(drop);
        auto gone = [&](const Packed* p) {
            return std::binary_search(old.begin(), old.end(), std::pair{p->used, p});
        };
        for (auto it = slices.begin(); it != slices.end();)
            it = gone(it->second.owner) ? slices.erase(it) : std::next(it);
        for (auto it = cache.begin(); it != cache.end();) {
            if (!gone(it->second.get())) { ++it; continue; }
            auto& ref = it->second->ref;
            render::MeshesForCreate().destroy(std::exchange(ref.geometry, 0));
            render::MeshesForCreate().destroy(std::exchange(ref.colours, 0));
            regroupBytes -= it->second->extra;
            evicted.emplace_back(tick, std::move(it->second));
            it = cache.erase(it);
        }
        hints.clear();
        groups.clear();
    }

    Ref resident(size_t first, size_t& end, unsigned& base) {
        if (materials[ranges[first].object].skinned) return {};
        if (const auto* slice = findSlice(first)) {
            Ref ref = slice->owner->ref;
            slice->owner->used = tick;
            base = slice->slot;
            ref.firstIndex = slice->index;
            ref.indexCount = 0;
            const auto& sources = slice->owner->sources;
            size_t i = first;
            while (i < end && base + i - first < sources.size()) {
                const auto& src = sources[base + i - first];
                const auto& r = ranges[i];
                const auto& p = *objects[r.object].source;
                if (p.geometry != src.geometry || p.colours != src.colours ||
                    r.first != src.first || r.count != src.count) break;
                ref.indexCount += r.count;
                ++i;
            }
#ifdef __vita__
            // The live scene draws only small views, on the producer. A regroup copy made or evicted there
            // (MeshesForCreate) waits out the whole recording in flight (render::acquireStores), and it would
            // duplicate the copies the recorder view keeps for the same objects.
            const bool regroup = recorderView;
#else
            constexpr bool regroup = true;
#endif
            if (i < end && render::streamRigidBatches && regroup) {
                auto joined = pack(first, end, true);
                if (joined.geometry) {
                    base = 0;
                    return joined;
                }
            }
            end = i;
            return ref;
        }
        // Stop at an existing allocation and keep new concatenations in
        // the device's short-index range. Oversized originals use U32.
        size_t vertices = 0;
        for (size_t i = first; i < end; ++i) {
            const auto& r = ranges[i];
            const auto& p = *objects[r.object].source;
            vertices += p.geometry->vertices.size();
            // A mesh first seen alone still has its immutable CPU data.
            // Let it join a later batch without invalidating the original
            // handle. Avoid copying the whole stream for each partial run.
            const bool partial = r.first || r.count != p.geometry->indices.size();
            if (p.geometry->dynamic || (p.geometry->gpu && partial) ||
                vertices > render::shortMeshLimit || (i != first && findSlice(i))) {
                end = std::max(first + 1, i);
                break;
            }
        }
        return end - first > 1 ? pack(first, end) : Ref{};
    }

    Ref pack(size_t first, size_t end, bool regroup = false) {
        const auto* key = objects[ranges[first].object].source->geometry.get();
        const auto frame = render::meshBatchLimit ? tick : render::GetDisplay().shownSerial();
        if (group == groups.size()) groups.push_back(nullptr);
        auto& previous = groups[group++];
        auto matches = [&](Packed& entry) {
            if (entry.sources.size() != end - first) return false;
            size_t i = first;
            for (const auto& s : entry.sources) {
                const auto& r = ranges[i];
                const auto& p = *objects[r.object].source;
                if (p.geometry != s.geometry || p.colours != s.colours || s.first != r.first || s.count != r.count) break;
                ++i;
            }
            if (i != end) return false;
            previous = &entry;
            entry.used = frame;
            return true;
        };
        if (previous && matches(*previous)) return previous->ref;
        auto [it, stop] = cache.equal_range(key);
        for (; it != stop; ++it)
            if (matches(*it->second)) return previous->ref;
        // Only duplicate small runs. Budget the full CPU vertex, colour
        // and 32-bit index sizes even when the device uses narrower data.
        constexpr size_t maxRun = 256u << 10;
        size_t extra = 0;
        size_t vertices = 0, indices = 0;
        for (size_t i = first; i < end; ++i) {
            const auto& r = ranges[i];
            const auto& p = *objects[r.object].source;
            if (p.geometry->vertices.size() != p.colours->rgba.size() ||
                size_t(r.first) + r.count > p.geometry->indices.size()) return {};
            vertices += p.geometry->vertices.size();
            indices += r.count;
            if (regroup) {
                if (p.geometry->dynamic || r.first || r.count != p.geometry->indices.size() ||
                    vertices > render::shortMeshLimit || indices > maxRun / sizeof(uint32_t)) return {};
                extra = vertices * (sizeof(render::MeshVertex) + 4) + indices * sizeof(uint32_t);
                if (extra > maxRun || extra > regroupBudget - regroupBytes) return {};
            }
        }
        auto packed = std::make_unique<Packed>();
        packed->used = frame;
        packed->sources.reserve(end - first);
        auto& ref = packed->ref;
        std::vector<uint8_t> colours(vertices * 4);
        std::vector<render::RigidMeshPart> parts;
        const bool direct = render::meshBatchLimit && render::streamRigidBatches;
        if (direct) parts.reserve(end - first);
        size_t base = 0;
        for (size_t i = first; i < end; ++i) {
            const auto& r = ranges[i];
            const auto& p = *objects[r.object].source;
            const auto& g = *p.geometry;
            packed->sources.push_back({p.geometry, p.colours, r.first, r.count});
            if (direct)
                parts.push_back({g.vertices, std::span(g.indices).subspan(r.first, r.count), p.colours->rgba});
            std::memcpy(colours.data() + base * 4, p.colours->rgba.data(), g.vertices.size() * 4);
            base += g.vertices.size();
        }
        // These sources stay pinned by Packed for the lifetime of the
        // handle. The device can patch slots and narrow indices as it
        // writes the final stream. Other backends need the full CPU copy.
        if (!parts.empty()) ref.geometry = render::MeshesForCreate().createRigidBatch(std::move(parts));
        if (!ref.geometry) ref.geometry = stage(packed->sources, vertices, indices);
        if (!ref.geometry) return {};
        ref.colours = render::MeshesForCreate().create(std::move(colours), 4);
        ref.indexCount = uint32_t(indices);
        regroupBytes += extra;
        packed->extra = extra;
        previous = packed.get();
        if (render::meshBatchLimit) {
            unsigned offset = 0, slot = 0;
            for (const auto& src : packed->sources) {
                if (!findSlice(first + slot)) slices.emplace(src.geometry.get(), Slice{packed.get(), slot, offset});
                ++slot;
                offset += src.count;
            }
        }
        cache.emplace(key, std::move(packed));
        return ref;
    }

    static render::MeshBufferId stage(const std::vector<Source>& sources, size_t vertices, size_t indices) {
        std::vector<uint8_t> data(vertices * sizeof(render::MeshVertex));
        std::vector<uint32_t> triangles;
        triangles.reserve(indices);
        size_t base = 0;
        for (size_t i = 0; i < sources.size(); ++i) {
            const auto& r = sources[i];
            const auto& g = *r.geometry;
            const uint32_t slot = uint32_t(i) << render::meshTransformShift;
            // Copy the stream once and patch only the transform bits.
            // The first object already has the right slot.
            auto* dst = data.data() + base * sizeof(render::MeshVertex);
            std::memcpy(dst, g.vertices.data(), g.vertices.size() * sizeof(render::MeshVertex));
            if (slot) for (size_t v = 0; v < g.vertices.size(); ++v) {
                const uint32_t flags = g.vertices[v].flags | slot;
                std::memcpy(dst + v * sizeof(render::MeshVertex) + offsetof(render::MeshVertex, flags),
                            &flags, sizeof flags);
            }
            for (size_t j = r.first; j < size_t(r.first) + r.count; ++j) {
                if (g.indices[j] >= g.vertices.size()) return {};
                triangles.push_back(uint32_t(base) + g.indices[j]);
            }
            base += g.vertices.size();
        }
        return render::MeshesForCreate().create(std::move(data), sizeof(render::MeshVertex), std::move(triangles));
    }
public:
    std::vector<render::Vertex> immediate;
    std::vector<uint16_t> fanIndices;
    Prepared serial;
    std::vector<Prepared> prepared;
    struct Hit {
        Range range;
        size_t fallback;
        int kicks;
        uint32_t triangles;
    };
    std::vector<Hit> hits;

    // A lit item sets every flag that can vary within this span. Its
    // camera rows can be refreshed independently in the predicted slot.
    // A wrong prediction is harmless: every other consumer of that slot
    // writes its own view before emitting the range.
    void prepareHit(Hit& hit, const Prepared& job, const Scene& scene, const Item& it, uint32_t state = 0) {
        hit.range.object = UINT32_MAX;
        if (!job.cacheable || !job.match) return;
        auto& o = objects[job.checked];
        const auto flags = job.key.fog ? scene.m_displayFlags | 0x10 : scene.m_displayFlags & ~0x10u;
        if (o.flags != job.displayFlags(flags)) return;
        const auto& p = scene.meshes[size_t(scene.nodes[size_t(it.node)].mesh)].prims[size_t(it.prim)];
        const auto& m = scene.materials[size_t(p.material)].m;
        const int bias = m.states[RS_DEPTHBIAS];
        job.updateView((*uniforms)[job.checked], scene.m_vp, bias);
        o.source = &p;
        hit.range = {uint32_t(job.checked), o.first, o.count, o.face, 0};
        hit.kicks = o.key.write ? int(p.geometry->runs.size()) * job.draws : 1;
        hit.triangles = uint32_t(p.geometry->indices.size() / 3) * uint32_t(job.draws);
        // Only one lane owns a predicted slot during preparation.
        if (state) o.memo = {state, it.colour, p.material, it.lighting, job.choice.lights, job.key.fog,
                             bias, hit.kicks, hit.triangles};
    }

    // The view inputs a memo depends on besides its own fields. Equal
    // inputs get the same id. Ids are never reused for other inputs.
    struct MemoInputs {
        uint64_t revision;
        float sun2x[3], direction[3], ambient[3];
        uint32_t fogColour;
        int fogLock, zWriteLock, gfxMode;
        bool dynamicLights, tweakZWrite, windowReflections, deferUniforms, plain;
        bool operator==(const MemoInputs& b) const {
            static_assert(offsetof(MemoInputs, ambient) == offsetof(MemoInputs, sun2x) + 6 * sizeof(float));
            return revision == b.revision && SameBytes<sizeof sun2x * 3>(sun2x, b.sun2x) &&
                   fogColour == b.fogColour && fogLock == b.fogLock && zWriteLock == b.zWriteLock &&
                   gfxMode == b.gfxMode &&
                   dynamicLights == b.dynamicLights && tweakZWrite == b.tweakZWrite &&
                   windowReflections == b.windowReflections && deferUniforms == b.deferUniforms && plain == b.plain;
        }
    };
    std::array<std::pair<MemoInputs, uint32_t>, 8> memoStates{};
    uint32_t nextMemoState = 0;

    // Only a recorder view tracks its material and texture changes.
    uint32_t memoState(const Scene& scene, int gfxMode) {
        if (!scene.m_recorder) return 0;
        MemoInputs in{};
        in.revision = scene.m_inputRevision;
        std::memcpy(in.sun2x, &scene.sun2xColour, sizeof in.sun2x);
        std::memcpy(in.direction, &scene.sunDirection, sizeof in.direction);
        std::memcpy(in.ambient, &scene.ambient, sizeof in.ambient);
        in.fogColour = scene.fog.colour;
        in.fogLock = scene.m_fogLock;
        in.zWriteLock = scene.m_zWriteLock;
        in.gfxMode = gfxMode;
        in.dynamicLights = scene.dynamicLights;
        in.tweakZWrite = scene.tweakZWrite;
        in.windowReflections = scene.windowReflections;
        in.deferUniforms = render::deferBatchUniforms;
        in.plain = !scene.m_texMatrix && scene.m_colourMask == 15;
        for (const auto& [known, id] : memoStates)
            if (id && known == in) return id;
        auto& slot = memoStates[nextMemoState++ % memoStates.size()];
        static std::atomic<uint32_t> serial{};
        slot = {in, serial.fetch_add(1, std::memory_order_relaxed) + 1};
        return slot.second;
    }

    // The hit path of PrepareItem + prepareHit for a slot whose last
    // hit had the same inputs. The results are the same: the key and
    // the static input equal the slot's, which only append replaces.
    bool memoHit(Hit& hit, Prepared& job, Scene& scene, const Item& it, size_t slot, uint32_t state) {
        if (slot == size_t(-1) || !state || it.world >= 0) return false;
        auto& o = objects[slot];
        const auto& memo = o.memo;
        if (memo.state != state || memo.colour != it.colour || memo.lighting != it.lighting || !o.stable ||
            o.pose.node != it.node || o.pose.primitive != it.prim) return false;
        const Node& node = scene.nodes[size_t(it.node)];
        const Primitive& p = scene.meshes[size_t(node.mesh)].prims[size_t(it.prim)];
        if (p.material != memo.material || p.kind != PrimitiveKind::Static || o.address != p.geometry.get() ||
            o.cached.expired()) return false;
        const bool lit = it.lighting < scene.lightingSets.size();
        const auto* set = lit ? &scene.lightingSets[it.lighting] : nullptr;
        if (scene.dynamicLights && set && std::min(set->count, 4)) return false;
        const Vec3 sun = set ? set->sun : Vec3{};
        static_assert(sizeof(Vec3) == 3 * sizeof(float));
        if (std::memcmp(&sun, &o.fixed.sun, sizeof sun)) return false;
        const Mat4& world = scene.ItemWorld(it);
        if (!SameBytes<sizeof(Mat4)>(&world, &o.fixed.world)) return false;
        job.choice.lights = memo.lights;
        const auto flags = memo.fog ? scene.m_displayFlags | 0x10 : scene.m_displayFlags & ~0x10u;
        if (o.flags != job.displayFlags(flags)) return false;
        ComposeModelView(world, scene.m_vp.view, job.modelView);
        job.updateView((*uniforms)[slot], scene.m_vp, memo.bias);
        o.source = &p;
        hit.range = {uint32_t(slot), o.first, o.count, o.face, 0};
        hit.kicks = memo.kicks;
        hit.triangles = memo.triangles;
        return true;
    }

    // A decal still separates the opaque runs on either side. Its
    // immutable inputs can share the slot cache, but never the sort,
    // resident transform slices or draw merging of a depth writer.
    // With bounded resident batches, decals wait in `ordered` until the
    // next draw of any other kind. Consecutive decals of one state then
    // share resident draws: one draw rasterizes its triangles in index
    // order, the same order as separate draws, so blending is unchanged.
    std::vector<Range> ordered;
    void emitOrdered(uint32_t index, render::DisplayList& list) {
        if (!ranges.empty()) flush(list);
        auto& o = objects[index];
        if (render::meshBatchLimit && render::streamRigidBatches) {
            ordered.push_back({index, o.first, o.count, o.face, 0});
            return;
        }
        Ref ref;
        ref.geometry = GpuGeometry(*o.source->geometry);
        ref.colours = GpuColours(*o.source->colours);
        ref.firstIndex = o.first;
        ref.indexCount = o.count;
        o.pose.geometry = ref.geometry;
        ref.uniform = list.addBatchUniforms(uniforms, index, 0, 0, o.pose, o.revision);
        list.addMeshDraw(materials[index].pass[0], ref);
    }

    bool accept(const Hit& hit, RenderStats* st, render::DisplayList& list) {
        const auto index = hit.range.object;
        if (index == UINT32_MAX || position[index] < used) return false;
        place(index, used);
        if (objects[index].key.write) {
            ranges.push_back(hit.range);
            ranges.back().ordinal = used;
        } else emitOrdered(index, list);
        ++used;
        if (st) {
            ++st->items;
            st->kicks += hit.kicks;
            st->triangles += hit.triangles;
        }
        return true;
    }

    // No callbacks, shadows or unlit meshes between these hits. Only
    // the final selection is observable by the next RenderItem.
    void finishHits(Scene& scene, uint32_t index) const {
        const auto& last = objects[index];
        scene.fog.enable = last.key.fog;
        scene.m_displayFlags = last.flags;
        scene.m_sun2x.SetDirectional(scene.sunDirection, last.fixed.sun * 2.0f);
        restoreLights(scene, (*uniforms)[index]);
    }

    // Upload leaves all rows in place for the next unlit item. A
    // cacheable lit mesh has at most the sun and no point lights.
    static void restoreLights(Scene& scene, const Uniform& u) {
        scene.m_lm.flags = (scene.m_lm.flags | LightManager::kManual) & ~LightManager::kUnlit;
        auto& rows = scene.m_lightRows;
        rows = {};
        rows.ambient = {u.ambient[0], u.ambient[1], u.ambient[2]};
        scene.m_lm.SetAmbient(rows.ambient);
        rows.dirCount = u.lights[0];
        std::copy_n(u.dirColour[0], 3, rows.dirColour[0]);
        rows.dirX[0] = u.dirAxis[0][0];
        rows.dirY[0] = u.dirAxis[1][0];
        rows.dirZ[0] = u.dirAxis[2][0];
    }

    static bool canPrepare(const Primitive& p) {
        return (p.kind == PrimitiveKind::Static || p.kind == PrimitiveKind::Skinned) && p.geometry && p.colours;
    }

    // copyPoses resolves every submitted transform. If every item is
    // also a drawable mesh the recorder can prepare the whole bucket,
    // even after a sort, without walking the nodes a second time.
    // Set for a Snapshot's view, which draws on the world builder.
    bool recorderView = false;

    // A node can be submitted more than once. Only one helper may
    // update a given slot, and no helper may touch an earlier draw.
    std::vector<size_t> slots;
    void finishSpan() { reserved = used; }
#if defined(__vita__)
    void prefetch(size_t slot) const {
        if (slot == size_t(-1)) return;
        const auto& o = objects[slot];
        __builtin_prefetch(&o);
        __builtin_prefetch(&o.key.surfaces[1]);
        __builtin_prefetch(&o.fixed.world);
        __builtin_prefetch(&o.fixed.sun);
        __builtin_prefetch(&o.cached);
    }
#endif
    void predict(const std::vector<Item>& items, size_t first, size_t end) {
        if (slots.size() < end - first) slots.resize(end - first);
        reserved = used;
        for (size_t i = first; i < end; ++i) {
            const auto index = lookup(items[i]);
            auto& slot = slots[i - first];
            slot = size_t(-1);
            if (index == UINT32_MAX || position[index] < reserved) continue;
            place(index, reserved++);
            slot = index;
        }
    }

    bool matches(size_t index, const Item& it, const Primitive& p, const Prepared& job) const {
        if (index >= objects.size()) return false;
        const auto& o = objects[index];
        // The submitted primitive already owns its geometry. The weak
        // reference guards against address reuse without acquiring
        // and dropping another strong reference on each helper.
        return o.stable && o.pose.node == it.node && o.pose.primitive == it.prim &&
               o.key == job.key && o.fixed.same(job.fixed) && !o.cached.expired() && o.address == p.geometry.get();
    }

    Uniform* reuse(const Item& it, const Primitive& p, render::PoseId pose, const Prepared& job, uint32_t flags,
                   render::DisplayList& list) {
        // A miss can recycle a predicted slot when the pool is full.
        // Never accept an earlier job's result after that point.
        const auto index = lookup(it);
        if (index == UINT32_MAX || position[index] < used) return nullptr;
        if (!(job.checked == index ? job.match : matches(index, it, p, job))) return nullptr;
        auto& o = objects[index];
        if (o.flags != flags) return nullptr;
        o.source = &p;
        o.pose = pose;
        place(index, used);
        if (o.key.write) ranges.push_back({index, o.first, o.count, o.face, used});
        else emitOrdered(index, list);
        ++used;
        return &(*uniforms)[index];
    }

    void retire() {
        // Usually the recorder has already consumed the previous view.
        // A second view or retained list still needs its original data.
        if (uniforms.use_count() != 1) {
#ifdef __vita__
            vita::perf::Span::Timer timer(vita::perf::uniformCopy);
#endif
            if (spare.use_count() != 1) {
                // First overlap, or more than two views still retained.
                spare = std::make_shared<UniformBank>(*uniforms);
            } else {
                // A hit always rewrites the camera rows. Only a new
                // stable object can change the rest of a cached row.
                // Non-cacheable objects write a complete row on append.
                for (size_t i = 0; i < changed.size(); ++i)
                    if (changed[i] && objects[i].stable) (*spare)[i] = (*uniforms)[i];
                spare->insert(spare->end(), uniforms->begin() + changed.size(), uniforms->end());
            }
            uniforms.swap(spare);
            changed.assign(uniforms->size(), 0);
        }
        used = reserved = 0;
        span = offset = group = 0;
        if (render::meshBatchLimit) {
            ++tick;
            evictRegroups(regroupBudget);
            return;
        }
        hints.clear();
        slices.clear();
        const auto frame = render::GetDisplay().shownSerial();
        for (auto i = cache.begin(); i != cache.end();)
            if (i->second->used + 1 < frame) {
                groups.clear();
                i = cache.erase(i);
            } else ++i;
    }

    bool queue(const Primitive& p, render::PoseId pose, const Uniform& u, const State* states,
               int count, render::CullMode cull, const Key* key, const StaticInput* input, uint32_t flags,
               render::DisplayList& list) {
        using namespace render;
        const auto& s = states[0];
        if (!s.depthWrite) {
            // Match the direct single-pass emitter's one contiguous run.
            if (!deferBatchUniforms || !key || count != 1) return false;
            const auto& runs = p.geometry->runs;
            if (runs.empty()) return false;
            uint32_t next = runs.front().first;
            for (const auto& r : runs) {
                if (r.first != next || !r.count || r.culled != runs.front().culled) return false;
                next += r.count;
            }
        } else if (p.geometry->dynamic || s.depthTest != CompareOp::GreaterOrEqual || s.colourMask != 15 ||
            s.stencil != StencilMode::Off || s.alphaFail != AlphaFail::Keep ||
            (s.blend.enable && !(s.blend.src == BlendFactor::Constant && s.blend.constant == 1 &&
                                s.blend.dst == BlendFactor::Zero && s.blend.op == BlendOp::Add))) return false;
        if (count > 1 && (s.alphaTest != CompareOp::GreaterOrEqual || s.alphaRef)) return false;
        for (int i = 1; i < count; ++i)
            if (!states[i].depthWrite || states[i].depthTest != s.depthTest || states[i].alphaFail != AlphaFail::Keep)
                return false;
        const auto start = ranges.size();
        append(p, pose, u, states, count, cull);
        if (key && ranges.size() == start + 1) {
            const auto index = order[used - 1];
            if (previous.size() <= size_t(pose.node)) previous.resize(size_t(pose.node) + 1);
            auto& prims = previous[pose.node];
            if (prims.size() <= size_t(pose.primitive)) prims.resize(size_t(pose.primitive) + 1, UINT32_MAX);
            prims[pose.primitive] = index;
            auto& o = objects[index];
            o.cached = p.geometry;
            o.address = p.geometry.get();
            o.first = ranges.back().first;
            o.count = ranges.back().count;
            o.face = ranges.back().cull;
            o.key = *key;
            o.fixed = *input;
            o.flags = flags;
            o.stable = true;
            if (index < changed.size()) changed[index] = 1;
            // Only updateView changes the uniform on subsequent hits.
            // A reused address, even in a new scene, must never match
            // an earlier object's lighting in either GPU ring slot.
            if (deferBatchUniforms) {
                static std::atomic<uint64_t> serial{};
                o.revision = serial.fetch_add(1, std::memory_order_relaxed) + 1;
            }
            if (!s.depthWrite) {
                ranges.pop_back();
                materials[index].pass[0].cull = o.face;
                emitOrdered(index, list);
            }
        }
        return true;
    }

    void append(const Primitive& p, render::PoseId pose, const Uniform& u, const State* states,
                int count, render::CullMode cull) {
        using namespace render;
        if (used == objects.size()) {
            objects.emplace_back();
            uniforms->emplace_back();
            materials.emplace_back();
            order.push_back(used);
            position.push_back(used);
        }
        // Prefer an unclaimed slot. If all remaining slots were predicted,
        // consume the next one and let accept() reject the displaced hit.
        if (used < reserved && reserved < order.size()) {
            place(order[reserved], used);
            ++reserved;
        }
        const auto index = order[used++];
        auto& o = objects[index];
        if (o.stable) {
            auto& hint = previous[o.pose.node][o.pose.primitive];
            if (hint == index) hint = UINT32_MAX;
        }
        o.stable = false;
        o.memo.state = 0;
        o.revision = 0;
        o.source = &p;
        o.pose = pose;
        (*uniforms)[index] = u;
        materials[index].count = count;
        materials[index].skinned = (u.mode[2] & kMeshSkinned) != 0;
        materials[index].stateId = ++nextState;
        std::copy_n(states, count, materials[index].pass);
        for (const auto& run : p.geometry->runs) {
            if (!run.count) continue;
            const auto face = run.culled ? cull : CullMode::None;
            if (!ranges.empty()) {
                auto& prev = ranges.back();
                if (prev.object == index && prev.cull == face && prev.first + prev.count == run.first) {
                    prev.count += run.count;
                    continue;
                }
            }
            ranges.push_back({index, run.first, run.count, face, used - 1});
        }
    }

    void flush(render::DisplayList& list) {
        // Waiting decals precede every range queued after them.
        if (!ordered.empty()) {
            ranges.swap(ordered);
            emitRuns(list);
            ranges.clear();
            ranges.swap(ordered);
        }
        if (ranges.empty()) return;
        auto key = [&](const Range& r) {
            const auto& m = materials[r.object];
            return std::tuple{m.pass[0].texture, m.pass[0].secondTexture, r.cull, m.count,
                              m.count > 1 ? m.pass[1].texture : 0, r.ordinal, r.first};
        };
        if (ranges.size() > 1) {
            if (span >= spanSizes.size() || spanSizes[span] != ranges.size()) {
                spanSizes.resize(span + 1);
                spanSizes[span] = ranges.size();
                permutation.resize(offset + ranges.size());
                std::iota(permutation.begin() + offset, permutation.end(), 0u);
            }
            const auto begin = permutation.begin() + offset, end = begin + ranges.size();
            auto less = [&](uint32_t a, uint32_t b) { return key(ranges[a]) < key(ranges[b]); };
            if (!std::is_sorted(begin, end, less)) std::sort(begin, end, less);
            ++span;
            offset += ranges.size();
            reordered.clear();
            for (auto it = begin; it != end; ++it) reordered.push_back(ranges[*it]);
            ranges.swap(reordered);
        }
        emitRuns(list);
        ranges.clear();
    }

    // Draw `ranges` in their order: consecutive ranges of one state and
    // culling in one resident draw where their sources allow it.
    void emitRuns(render::DisplayList& list) {
        for (size_t first = 0; first < ranges.size();) {
            const auto& head = ranges[first];
            const auto& material = materials[head.object];
            size_t end = first + 1;
            while (end < ranges.size()) {
                const auto& r = ranges[end];
                auto& m = materials[r.object];
                // A bounded transform window has one palette binding.
                // Give each skin its own draw, including mixed materials.
                if (render::meshBatchLimit && (end - first >= render::meshBatchLimit ||
                    material.skinned || m.skinned)) break;
                if (r.cull != head.cull || !sameState(m, material)) break;
                ++end;
            }
            Ref merged;
            unsigned base = 0;
            if (render::meshBatchLimit) merged = resident(first, end, base);
            else if (render::indexedMeshTransforms && end - first > 1) merged = pack(first, end);
            const bool share = render::shareLightmapUniforms && material.count == 3 &&
                               (merged.geometry || end == first + 1) &&
                               (*uniforms)[head.object].mode[0] == render::kMeshLightmap;
            Ref basePass;
            for (int pass = 0; pass < material.count; ++pass) {
                State state = material.pass[pass];
                state.cull = head.cull;
                if (state.stencil == render::StencilMode::Decrement && head.cull == render::CullMode::Back)
                    state.cull = render::CullMode::Front;
                if (share && pass) {
                    basePass.layer = uint32_t(pass);
                    list.addMeshDraw(state, basePass);
                    continue;
                }
                for (size_t i = first; i < end; ++i) {
                    const auto& r = ranges[i];
                    auto& o = objects[r.object];
                    Ref ref = merged;
                    if (!ref.geometry) {
                        ref.geometry = GpuGeometry(*o.source->geometry);
                        ref.colours = GpuColours(*o.source->colours);
                        ref.firstIndex = r.first;
                        ref.indexCount = r.count;
                    }
                    o.pose.geometry = ref.geometry;
                    if (render::deferBatchUniforms) {
                        ref.uniform = list.addBatchUniforms(uniforms, r.object, pass, base, o.pose, o.revision);
                    } else {
                        auto& uniform = (*uniforms)[r.object];
                        uniform.mode[1] = pass;
                        // Spare lane for the first transform of a resident slice.
                        uniform.lights[2] = base;
                        ref.uniform = list.addMeshUniforms(uniform, o.pose);
                    }
                    if (share && !merged.geometry) basePass = ref;
                    if (!merged.geometry) list.addMeshDraw(state, ref);
                    else if (i == first) merged.uniform = ref.uniform;
                }
                if (merged.geometry) {
                    merged.objects = uint32_t(end - first);
                    if (share) basePass = merged;
                    list.addMeshDraw(state, merged);
                }
            }
            first = end;
        }
    }
};

// Render_Xbox owns these inputs until the recorder returns the frame.
// The simulation keeps the live scene, including visibility, one-shot
// lighting overrides, LOD, effect lifetimes and the next animation pose.
// The material fields PrepareItem and prepareHit read for a rigid lit
// item without point lights: the states InternalUpdate and the pass
// setup use, the lighting mode, the texture group and every XBShader
// slot (the shaders themselves are immutable factory entries).
struct MaterialInputs {
    static constexpr int kStates[] = {RS_CULL, RS_ZWRITE, RS_DEPTHBIAS, RS_ALPHATEST, RS_ALPHABLEND, RS_SRCBLEND,
                                      RS_ALPHAREF, RS_FOG};
    uintptr_t v[std::size(kStates) + std::size(XbShaderGroup{}.slot) + 11] = {};
    MaterialInputs() = default;
    explicit MaterialInputs(const SceneMaterial& sm) {
        const Material& m = sm.m;
        size_t n = 0;
        for (int s : kStates) v[n++] = uintptr_t(uint32_t(m.states[s]));
        for (const auto* shader : m.shaders.slot) v[n++] = reinterpret_cast<uintptr_t>(shader);
        v[n++] = m.b5c;
        v[n++] = uintptr_t(uint32_t(m.setupSurfaces));
        v[n++] = m.desc.colour;
        for (int surface : sm.surfaces) v[n++] = uintptr_t(uint32_t(surface));
        v[n++] = uintptr_t(uint32_t(sm.surfaceCount));
        v[n++] = uintptr_t(sm.combine);
        v[n++] = sm.fixedPipeline;
        v[n++] = uintptr_t(uint32_t(sm.envSurface));
    }
    bool operator==(const MaterialInputs& b) const { return std::equal(std::begin(v), std::end(v), b.v); }
};

struct Scene::Snapshot {
    Scene view;
    // The material inputs last frozen and their revision, shared by the
    // snapshots that alternate (freeze_ahead) like their batch cache: a
    // revision names the same contents in either view.
    struct Inputs {
        std::vector<MaterialInputs> materials;
        uint64_t revision = 0;
    };
    std::shared_ptr<Inputs> shared = std::make_shared<Inputs>();
    std::vector<uint8_t> seenNodes, seenMeshes, seenMaterials;
    std::vector<ImmediateVertex> vertices;
    bool complete = false;
    // Device copies of replaced dynamic geometry (flags). Freezing runs on
    // the producer; the world builder releases them (Release below).
    std::vector<render::MeshBufferId> retired;
    ~Snapshot() { Release(); }
    // Nothing still recording reads these copies: the list that drew them
    // was cleared before this snapshot could be frozen again.
    void Release() {
        if (retired.empty()) return;
        auto& meshes = render::MeshesForCreate();
        for (auto id : retired) meshes.destroy(id);
        retired.clear();
    }

    struct Strip { uint8_t flags; std::vector<StatePair> states; };
    std::vector<Strip> strips;
    enum Kind { Quads, Triangles, Lines, Points, ColourStrip, Refraction };
    struct Command {
        Kind kind;
        size_t first, count;
        int material;
        uint32_t colour;
    };
    std::vector<Command> commands;

    void add(Kind kind, const ImmediateVertex* v, size_t n, int material, uint32_t colour) {
        commands.push_back({kind, vertices.size(), n, material, colour});
        vertices.insert(vertices.end(), v, v + n);
    }

    // The first HUD meshes and polygons follow the final world light
    // upload and colour combine. Keep their order, including a ring
    // between two markers. The same marker may move between calls.
    struct Marker { Item item; size_t preceding; };
    size_t hudStart = 0, firstPolygon = 0;
    std::vector<Marker> markers;
    std::vector<Node> hudNodes{1};
    std::vector<Mesh> hudMeshes{1};
    std::vector<SceneMaterial> hudMaterials;

    int captureMaterial(Scene& src, int index, const render::DisplayList& list) {
        if (list.draws().size() != hudStart || src.m_dirtyTransforms || src.m_texMatrix ||
            src.m_colourMask != 15 || src.m_fogLock >= 0) return -1;
        const auto& material = src.materials[index];
        auto same = [](const SceneTexture& a, const SceneTexture& b) {
            const auto& x = a.sampling;
            const auto& y = b.sampling;
            return a.id == b.id && x.levels == y.levels && x.filter == y.filter &&
                   x.l == y.l && x.k == y.k && x.gradients == y.gradients;
        };
        if (!same(src.lightmap, view.lightmap)) return -1;
        for (int surface : material.surfaces) {
            if (surface >= 0 && (size_t(surface) >= view.textures.size() ||
                size_t(surface) >= src.textures.size() || !same(view.textures[surface], src.textures[surface])))
                return -1;
        }
        src.fog.enable = material.m.states[RS_FOG] != 0;
        hudMaterials.push_back(material);
        return int(hudMaterials.size() - 1);
    }

    bool captureMarker(Scene& src, Item it, const Primitive& p, const render::DisplayList& list) {
        if (p.kind != PrimitiveKind::Static || !p.geometry || p.geometry->dynamic || !p.colours) return false;
        const int material = captureMaterial(src, p.material, list);
        if (material < 0) return false;
        it.world = int(view.m_dynWorld.size());
        view.m_dynWorld.push_back(src.World(it.node));
        it.node = 0;
        it.prim = int(hudMeshes[0].prims.size());
        hudMeshes[0].prims.emplace_back(p).material = material;
        markers.push_back({it, commands.size()});
        return true;
    }

    void renderHud(render::DisplayList& list) {
        if (hudMaterials.empty()) return;
        // Reuse the world's camera, lights and retained textures. Only
        // the marker tables are private to this final group of draws.
        hudNodes[0].mesh = 0;
        auto exchange = [&] {
            view.nodes.swap(hudNodes);
            view.meshes.swap(hudMeshes);
            view.materials.swap(hudMaterials);
            // A value no freeze reaches while the HUD tables are in
            // place. The world's revision returns with its materials.
            view.m_inputRevision ^= uint64_t(1) << 63;
        };
        exchange();
        size_t next = firstPolygon;
        auto polygons = [&](size_t end) {
            while (next < end) {
                const auto& c = commands[next++];
                view.RenderImmediatePolygons(c.material, vertices.data() + c.first, c.count,
                                             c.kind == Quads, list, nullptr, c.colour);
            }
        };
        for (const auto& marker : markers) {
            polygons(marker.preceding);
            view.RenderItem(marker.item, 0, list, nullptr);
        }
        polygons(commands.size());
        exchange();
    }

    void restore(Scene& src, bool restoreFlags = true) {
        if (!complete) return;
        src.m_lm.flags = view.m_lm.flags;
        src.m_sun2x = view.m_sun2x;
        src.m_lightRows = view.m_lightRows;
        if (restoreFlags) src.m_displayFlags = view.m_displayFlags;
        complete = false;
    }

    // Run game code on its owning thread. Replay only the resulting
    // geometry at the original point in the sorted bucket.
    DrawCallback capture(const DrawCallback& cb, render::DisplayList& list, RenderStats* stats) {
        if (!cb) return {};
        const auto first = commands.size();
        cb(list, stats);
        return [this, first, end = commands.size()](render::DisplayList& target, RenderStats* st) {
            for (size_t i = first; i < end; ++i) {
                const auto& c = commands[i];
                const auto* v = vertices.data() + c.first;
                if (c.kind == Lines) view.RenderLineList(v, c.count, c.material != 0, target, st);
                else if (c.kind == Refraction) view.RenderRefraction(v, c.count, target, st);
                else if (c.kind == Points) view.RenderPointList(v, c.count, target, st);
                else if (c.kind == ColourStrip) {
                    const auto& strip = strips[c.material];
                    view.RenderColourStrip(v, c.count, strip.flags, strip.states.data(), int(strip.states.size()), target, st);
                } else view.RenderImmediatePolygons(c.material, v, c.count, c.kind == Quads, target, st, c.colour);
            }
        };
    }

    // The frozen nodes and meshes of `buckets`' items into `nodes` / `meshes` (the view's own, or the staged pair
    // filled while the builder still reads the view: stage below).
    void copyPoses(Scene& src, const Buckets& buckets, std::vector<Node>& nodes) {
        nodes.resize(src.nodes.size());
        seenNodes.assign(src.nodes.size(), 0);
        // Assign new identities only to resolved worlds we actually
        // submit. One allocation covers the walk, including bones.
        // A node replacement at the same index must never match an
        // older snapshot, even if both were resolved just once.
        static std::atomic<uint64_t> next{};
        const uint64_t first = next.fetch_add(src.nodes.size(), std::memory_order_relaxed) + 1;
        constexpr uint8_t transform = 1, instance = 2;
        auto copyWorld = [&](int node) {
            if (seenNodes[node] & transform) return;
            seenNodes[node] |= transform;
            auto& live = src.nodes[node];
            auto& dst = nodes[node];
            if (!live.dirty && live.worldRevision && dst.worldRevision == live.worldRevision) return;
            const Mat4& world = src.World(node);
            if (!live.worldRevision) live.worldRevision = first + node;
            dst.world = world;
            dst.worldRevision = live.worldRevision;
            dst.dirty = false;
        };
        for (const auto& bucket : buckets) {
            for (const auto& it : bucket) {
                if (it.callback >= 0 || (seenNodes[it.node] & instance)) continue;
                seenNodes[it.node] |= instance;
                const Node& n = src.nodes[it.node];
                Node& dst = nodes[it.node];
                if (dst.mesh != n.mesh) dst.mesh = n.mesh;
                copyWorld(it.node);
                // The palette can change without moving the mesh.
                if (!n.bones.empty() || !dst.bones.empty()) dst.bones = n.bones;
                if (!n.skinMatrices.empty() || !dst.skinMatrices.empty()) dst.skinMatrices = n.skinMatrices;
                for (int bone : n.bones)
                    if (bone >= 0 && size_t(bone) < src.nodes.size()) copyWorld(bone);
            }
        }
    }

    void copyMeshes(const Scene& src, const Buckets& buckets, std::vector<Mesh>& meshes, bool (&frozen)[10]) {
        meshes.resize(src.meshes.size());
        seenMeshes.assign(src.meshes.size(), 0);
        seenMaterials.assign(src.materials.size(), 0);
        for (int b = 0; b < 10; ++b) {
            const auto& bucket = buckets[b];
            bool allMeshes = true;
            for (const auto& it : bucket) {
                if (it.callback >= 0) {
                    allMeshes = false;
                    continue;
                }
                const int index = src.nodes[it.node].mesh;
                if (allMeshes) allMeshes = Batches::canPrepare(src.meshes[index].prims[it.prim]);
                if (seenMeshes[index]) continue;
                seenMeshes[index] = 1;
                auto& mesh = meshes[index];
                mesh.bind = src.meshes[index].bind;
                mesh.palette = src.meshes[index].palette;
                for (auto& p : mesh.prims)
                    if (p.geometry && p.geometry->dynamic && p.geometry->gpu && p.geometry.use_count() == 1)
                        retired.push_back(std::exchange(p.geometry->gpu, 0));
                const auto& from = src.meshes[index].prims;
                mesh.prims.resize(from.size());
                for (size_t i = 0; i < from.size(); ++i) {
                    auto& p = mesh.prims[i];
                    const auto& live = from[i];
                    // Descriptor and lighting edits need no new buffer.
                    if (p.geometry != live.geometry) p.geometry = live.geometry;
                    if (p.colours != live.colours) p.colours = live.colours;
                    if (p.shadow != live.shadow) p.shadow = live.shadow;
                    if (p.xbox != live.xbox) p.xbox = live.xbox;
                    p.material = live.material;
                    p.kind = live.kind;
                    p.descFlags = live.descFlags;
                    p.lighting = live.lighting;
                    if (p.error != live.error) p.error = live.error;
                    if (size_t(p.material) < seenMaterials.size()) seenMaterials[p.material] = 1;
                    // Flags rewrite their vertices and drop the upload on
                    // the next simulation step. Never share that handle.
                    if (!p.geometry || !p.geometry->dynamic) continue;
                    auto copy = std::make_shared<MeshGeometry>();
                    copy->vertices = p.geometry->vertices;
                    copy->indices = p.geometry->indices;
                    copy->runs = p.geometry->runs;
                    copy->dynamic = true;
                    copy->skinned = p.geometry->skinned;
                    p.geometry = std::move(copy);
                }
            }
            frozen[b] = allMeshes;
        }
    }

    // Both copies on two lanes when there are helpers (the pose lane alone resolves lazy transforms).
    void copyAll(Scene& src, const Buckets& buckets, std::vector<Node>& nodes, std::vector<Mesh>& meshes,
                 bool (&frozen)[10]) {
        if (render::threadCount() > 1) {
            // The preceding list may still be recording on the first
            // helper. Borrow the second one under the same claim as
            // the recorder's uniform upload, or do both copies inline.
            const bool borrow = render::threadCount() >= 3 && render::helpers()[0].outstanding();
            render::parallel(2, [&](unsigned lane) {
                if (lane) copyPoses(src, buckets, nodes);
                else copyMeshes(src, buckets, meshes, frozen);
            }, borrow);
        } else {
            copyPoses(src, buckets, nodes);
            copyMeshes(src, buckets, meshes, frozen);
        }
    }

    // While the builder still draws this view's previous freeze, copy the submitted nodes and meshes into a second
    // pair; freeze swaps them in after the join (the same bytes as copying then: nothing between here and freeze
    // changes the live nodes, meshes or buckets, which freeze checks by the bucket sizes). Then only the light
    // rows, materials, textures and effect captures remain after the join.
    std::vector<Node> stagedNodes;
    std::vector<Mesh> stagedMeshes;
    bool stagedFrozen[10]{};
    size_t stagedSizes[10]{};
    bool staged = false;
    void stage(Scene& src) {
        copyAll(src, src.m_buckets, stagedNodes, stagedMeshes, stagedFrozen);
        for (int b = 0; b < 10; ++b) stagedSizes[b] = src.m_buckets[b].size();
        staged = true;
    }

    void freeze(Scene& src, render::DisplayList& list, RenderStats* stats) {
        view.m_recorder = true;
        if (!view.m_batches->recorderView) view.m_batches->recorderView = true;
        view.m_vp = src.m_vp;
        view.m_cam = src.m_cam;
        view.m_dirtyTransforms = src.m_dirtyTransforms;
        view.m_displayFlags = src.m_displayFlags;
        view.m_lightRows = src.m_lightRows;
        view.m_lm.flags = src.m_lm.flags;
        view.m_sun2x = src.m_sun2x;
        view.m_scaleX = src.m_scaleX;
        view.m_rowPixels = src.m_rowPixels;
        view.ambient = src.ambient;
        view.sunDirection = src.sunDirection;
        view.sun2xColour = src.sun2xColour;
        std::copy_n(src.pointAtten, 3, view.pointAtten);
        view.renderFlags = src.renderFlags;
        view.fog = src.fog;
        view.shadows = src.shadows;
        view.levelFog = src.levelFog;
        view.bloomEnabled = src.bloomEnabled;
        view.bloom = src.bloom;
        view.blur = src.blur;
        view.ps2Picture = src.ps2Picture;
        view.dynamicLights = src.dynamicLights;
        view.windowReflections = src.windowReflections;
        view.particleStorm = src.particleStorm;
        view.tweakZWrite = src.tweakZWrite;
        view.lightingSets = src.lightingSets;
        view.m_dynWorld.swap(src.m_dynWorld);
        for (int b = 0; b < 10; ++b) view.m_buckets[b].swap(src.m_buckets[b]);

        // Only the pose lane resolves lazy transforms, including parents
        // shared by several skins. The other lane reads just the mesh index
        // of each live node. Join before invoking live effect callbacks.
        bool same = staged;
        for (int b = 0; b < 10 && same; ++b) same = stagedSizes[b] == view.m_buckets[b].size();
        if (same) {
            view.nodes.swap(stagedNodes);
            view.meshes.swap(stagedMeshes);
            std::copy_n(stagedFrozen, 10, view.m_frozenMeshes);
        } else {
            copyAll(src, view.m_buckets, view.nodes, view.meshes, view.m_frozenMeshes);
        }
        staged = false;
        vertices.clear();
        strips.clear();
        commands.clear();
        {
            FSW_VITA_PART(Capture);
            src.m_capture = this;
            view.drawEffects = capture(src.drawEffects, list, stats);
            view.m_callbacks.clear();
            for (const auto& cb : src.m_callbacks) view.m_callbacks.push_back(capture(cb, list, stats));
            src.m_capture = nullptr;
        }
        // Keep the original indices but refresh only the materials
        // referenced by submitted meshes and immediate polygons. Effect
        // callbacks may add or edit a material during capture.
        seenMaterials.resize(src.materials.size());
        for (const auto& cmd : commands)
            if ((cmd.kind == Quads || cmd.kind == Triangles) && size_t(cmd.material) < seenMaterials.size())
                seenMaterials[cmd.material] = 1;
        bool changed = view.materials.size() != src.materials.size() || view.textures.size() != src.textures.size();
        view.materials.resize(src.materials.size());
        auto& inputs = shared->materials;
        if (inputs.size() != src.materials.size()) inputs.assign(src.materials.size(), {});
        for (size_t i = 0; i < seenMaterials.size(); ++i) {
            if (!seenMaterials[i]) continue;
            const auto& m = src.materials[i];
            view.materials[i] = m;
            const MaterialInputs in(m);
            if (!(inputs[i] == in)) {
                inputs[i] = in;
                changed = true;
            }
        }
        auto surface = [&](SceneTexture& to, const SceneTexture& from) {
            const auto& a = to.sampling;
            const auto& b = from.sampling;
            if (to.id != from.id || a.levels != b.levels || a.filter != b.filter || a.l != b.l || a.k != b.k ||
                a.gradients != b.gradients) changed = true;
            if (to.id != from.id) {
                if (to.id) render::Textures().destroy(to.id);
                to.id = from.id ? render::Textures().retain(from.id) : 0;
            }
            to.width = from.width;
            to.height = from.height;
            to.sampling = from.sampling;
        };
        view.textures.resize(src.textures.size());
        for (size_t i = 0; i < src.textures.size(); ++i) surface(view.textures[i], src.textures[i]);
        surface(view.lightmap, src.lightmap);
        // A new id for changed contents, never one another view used for others.
        if (changed) ++shared->revision;
        view.m_inputRevision = shared->revision;
        hudStart = list.draws().size();
        firstPolygon = commands.size();
        markers.clear();
        hudMeshes[0].prims.clear();
        hudMaterials.clear();
    }
};

Scene::Scene() : m_batches(std::make_shared<Batches>()) {
    m_lm.directional.push_back(&m_sun2x);
    for (int i = 0; i < 4; ++i) {
        m_lm.omni.push_back(&m_point[i]);
        m_lm.omni.push_back(&m_point2x[i]);
    }
}
Scene::~Scene() = default;

void Scene::TraceUse(int node) {
    if (node < 0 || size_t(node) >= nodes.size()) return;
    const Node& n = nodes[size_t(node)];
    if (n.mesh >= 0 && size_t(n.mesh) < meshes.size() && assettrace::FirstMeshUse(n.mesh)) {
        assettrace::Note("mesh", uint32_t(n.mesh), n.nameCrc);
        for (const Primitive& p : meshes[size_t(n.mesh)].prims) {
            if (p.material < 0 || size_t(p.material) >= materials.size()) continue;
            const SceneMaterial& m = materials[size_t(p.material)];
            for (int k = 0; k < m.surfaceCount && k < 4; ++k)
                if (m.surfaces[k] >= 0)
                    assettrace::Note("msurface", uint32_t(m.surfaces[k]),
                                     size_t(m.surfaces[k]) < surfaceNames.size() ? surfaceNames[size_t(m.surfaces[k])] : 0);
        }
    }
    for (int c = n.child; c >= 0 && size_t(c) < nodes.size(); c = nodes[size_t(c)].sibling) TraceUse(c);
    if (n.distantNode >= 0) TraceUse(n.distantNode);
}

int Scene::AddObject(int node, uint16_t lighting) {
    if (assettrace::Enabled() && node >= 0 && size_t(node) < nodes.size()) {
        assettrace::Note("instance", nodes[size_t(node)].nameCrc, uint32_t(node));
        TraceUse(node);
    }
    SceneObject o;
    o.node = node;
    o.lighting = lighting;
    objects.push_back(o);
    return int(objects.size()) - 1;
}

void Scene::MarkDirty(int node) {
    if (node < 0 || size_t(node) >= nodes.size()) return;
    // World() resolves ancestors first, so a dirty node already has
    // a dirty subtree. A pose writes each bone in turn.
    if (nodes[size_t(node)].dirty) return;
    nodes[size_t(node)].dirty = true;
    for (int c = nodes[size_t(node)].child; c >= 0 && size_t(c) < nodes.size(); c = nodes[size_t(c)].sibling) MarkDirty(c);
}

void Scene::SetLocal(int node, const Mat4& m) {
    if (node < 0 || size_t(node) >= nodes.size()) return;
    nodes[size_t(node)].local = m;
    if (size_t(node) < m_boneSlots.size()) m_boneSlots[node].valid = false;
    MarkDirty(node);
}

template<size_t Count>
static bool SamePose(const BonePose* a, const BonePose* b) {
    static_assert(sizeof(BonePose) == 28 && (Count == 1 || Count == 4));
    return SameBytes<Count * sizeof(BonePose)>(a, b);
}

// CAnimObject::Update (0x3055b0). The view often reapplies the simulation's
// pose. Cache the actual writer's inputs per node, so shared bones and the
// visual-to-simulation restore use the same rule. A parent change still
// dirties the world matrix even when this local can be left alone.
void Scene::ApplyPose(const std::vector<int>& bones, const std::vector<BonePose>& pose) {
    const size_t end = std::min(bones.size(), pose.size());
    if (end <= 1) return;
    if (m_boneSlots.size() < nodes.size()) m_boneSlots.resize(nodes.size());
    for (size_t i = 1; i < end; ++i) {
        const int node = bones[i];
        if (size_t(node) >= nodes.size()) continue;
        auto& slot = m_boneSlots[node];
        if (!slot.index && m_boneLocals.size() < UINT16_MAX) {
            m_boneLocals.emplace_back();
            slot.index = uint16_t(m_boneLocals.size());
        }
        if (slot.index) {
            auto& last = m_boneLocals[slot.index - 1];
            if (slot.valid) {
                // Slots are allocated in pose order on first use. Only
                // group distinct, still valid slots. Remaps, duplicate
                // bones and intervening SetLocal writes break the run.
                if (end - i >= 4) {
                    auto follows = [&](size_t offset) {
                        const size_t next = size_t(bones[i + offset]);
                        return next < nodes.size() && m_boneSlots[next].valid &&
                               m_boneSlots[next].index == slot.index + offset;
                    };
                    if (follows(1) && follows(2) && follows(3) && SamePose<4>(&last, &pose[i])) {
                        i += 3;
                        continue;
                    }
                }
                if (SamePose<1>(&last, &pose[i])) continue;
            }
            last = pose[i];
            slot.valid = true;
        }
        nodes[node].local = PoseMatrix(pose[i].rot, pose[i].pos);
        MarkDirty(node);
    }
}

// ZeroObject::UpdateWorldMatrix 0x428a00: world = local x the parent's world, recomputed when dirty
const Mat4& Scene::World(int node) {
    Node& n = nodes[size_t(node)];
    if (n.dirty) {
        if (n.parent >= 0 && size_t(n.parent) < nodes.size()) n.world = Mul(n.local, World(n.parent));
        else n.world = n.local;
        n.worldRevision = 0;
        n.dirty = false;
    }
    return n.world;
}

bool Scene::BindSkin(int node) {
    if (node < 0 || size_t(node) >= nodes.size()) return false;
    Node& n = nodes[size_t(node)];
    if (n.mesh < 0 || size_t(n.mesh) >= meshes.size() || !meshes[size_t(n.mesh)].skin) return false;
    int root = node;
    for (int guard = 0; nodes[size_t(root)].parent >= 0 && guard < 100000; ++guard) root = nodes[size_t(root)].parent;
    // EnumDepthFirst<CBCollect>: the node, then its children (child +0x10, sibling +0x14), recursively
    std::vector<int> order;
    std::vector<int> stack{root};
    while (!stack.empty()) {
        const int c = stack.back();
        stack.pop_back();
        order.push_back(c);
        std::vector<int> kids;
        for (int k = nodes[size_t(c)].child; k >= 0 && size_t(k) < nodes.size() && kids.size() < nodes.size();
             k = nodes[size_t(k)].sibling)
            kids.push_back(k);
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
    }
    const Mesh& m = meshes[size_t(n.mesh)];
    n.bones.clear();
    bool ok = true;
    for (int bi : m.boneIndex) {
        if (bi < 0 || size_t(bi) >= order.size()) {
            n.bones.push_back(-1);
            ok = false;
        } else {
            n.bones.push_back(order[size_t(bi)]);
        }
    }
    return ok;
}

int Scene::FindNode(int node, uint32_t crc) const {
    if (node < 0 || size_t(node) >= nodes.size()) return -1;
    auto first = [&](int c) {  // GetFirst: the deepest first child
        for (int guard = 0; nodes[size_t(c)].child >= 0 && guard < 100000; ++guard) c = nodes[size_t(c)].child;
        return c;
    };
    int c = first(node);
    for (size_t guard = 0; c >= 0 && guard <= nodes.size() * 2; ++guard) {
        if (nodes[size_t(c)].nameCrc == crc) return c;
        // GetNext: the sibling's deepest first child, else up through the parents
        if (nodes[size_t(c)].sibling >= 0) {
            c = first(nodes[size_t(c)].sibling);
        } else {
            int p = nodes[size_t(c)].parent;
            while (p >= 0 && nodes[size_t(p)].sibling == c) c = p, p = nodes[size_t(p)].parent;
            c = p;
        }
    }
    return -1;
}

bool Scene::MeshHasTexture(int mesh, uint32_t nameCrc) const {
    if (mesh < 0 || size_t(mesh) >= meshes.size()) return false;
    for (const Primitive& p : meshes[size_t(mesh)].prims) {
        if (p.material < 0 || size_t(p.material) >= materials.size()) continue;
        const SceneMaterial& sm = materials[size_t(p.material)];
        for (int i = 0; i < sm.surfaceCount; ++i) {
            const int s = sm.surfaces[i];
            if (s >= 0 && size_t(s) < surfaceNames.size() && surfaceNames[size_t(s)] == nameCrc) return true;
        }
    }
    return false;
}

void Scene::ReplaceTexture(int node, uint32_t nameCrc, int surface) {
    if (node < 0 || size_t(node) >= nodes.size()) return;
    auto named = [&](const SceneMaterial& sm) {
        for (int i = 0; i < sm.surfaceCount; ++i) {
            const int s = sm.surfaces[i];
            if (s >= 0 && size_t(s) < surfaceNames.size() && surfaceNames[size_t(s)] == nameCrc) return true;
        }
        return false;
    };
    int mesh = nodes[size_t(node)].mesh;
    if (MeshHasTexture(mesh, nameCrc)) {
        // the mesh's reference count (ZeroMesh +0 >> 1): the nodes drawing it
        int users = 0;
        for (const Node& n : nodes) users += n.mesh == mesh;
        if (users != 1) {
            meshes.push_back(meshes[size_t(mesh)]);
            mesh = int(meshes.size()) - 1;
            nodes[size_t(node)].mesh = mesh;
        }
        for (size_t pi = 0; pi < meshes[size_t(mesh)].prims.size(); ++pi) {
            const int mat = meshes[size_t(mesh)].prims[pi].material;
            if (mat < 0 || size_t(mat) >= materials.size() || !named(materials[size_t(mat)])) continue;
            int matUsers = 0;
            for (const Mesh& m : meshes)
                for (const Primitive& p : m.prims) matUsers += p.material == mat;
            int own = mat;
            if (matUsers != 1) {
                materials.push_back(materials[size_t(mat)]);
                own = int(materials.size()) - 1;
                // (ReplaceMaterial: every primitive of this mesh drawn with the material takes the copy)
                for (Primitive& p : meshes[size_t(mesh)].prims)
                    if (p.material == mat) p.material = own;
            }
            SceneMaterial& sm = materials[size_t(own)];
            for (int i = 0; i < sm.surfaceCount; ++i) {
                const int s = sm.surfaces[i];
                if (s >= 0 && size_t(s) < surfaceNames.size() && surfaceNames[size_t(s)] == nameCrc) sm.surfaces[i] = surface;
            }
        }
    }
    for (int c = nodes[size_t(node)].child; c >= 0; c = nodes[size_t(c)].sibling) ReplaceTexture(c, nameCrc, surface);
}

void Scene::SkinMatrices(int node, std::vector<Mat4>* out) {
    out->clear();
    const Node& n = nodes[size_t(node)];
    if (!n.skinMatrices.empty()) {
        *out = n.skinMatrices;
        return;
    }
    if (n.mesh < 0 || size_t(n.mesh) >= meshes.size()) return;
    const Mesh& m = meshes[size_t(n.mesh)];
    for (size_t i = 0; i < n.bones.size() && i < m.bind.size(); ++i) {
        const int b = n.bones[i];
        if (m.palette && b >= 0 && size_t(b) < nodes.size()) {
            // ZeroPaletteMesh::RenderSetup 0x104023c0: an object that ZeroObject::Render would skip (FSW.dll _Flags
            // 0x9b: hidden 2 and the hidden-parent bit 0x80 SetupHiddenParentFlags 0x103e99a0 sets below it; the
            // port's flags keep the PS2's meaning, where VisitSubmitted skips flag 2 and the subtree under it) gets
            // GetNullMatrix: every vertex of its part on one point
            bool hidden = false;
            for (int a = b; a >= 0 && size_t(a) < nodes.size() && !hidden; a = nodes[size_t(a)].parent)
                hidden = (nodes[size_t(a)].flags & 2) != 0;
            if (hidden) {
                Mat4 null;
                for (auto& row : null.m) std::fill(std::begin(row), std::end(row), 0.0f);
                out->push_back(null);
                continue;
            }
        }
        out->push_back(b >= 0 && size_t(b) < nodes.size() ? Mul(m.bind[i], World(b)) : m.bind[i]);
    }
}

void Scene::SetCamera(const ZeroCameraView& cam) {
    m_cam = cam;
    m_viewProj = Mul(cam.view, cam.proj);
    XbSetCamera(&m_vp, cam);
    m_dirtyTransforms = true;
}

// RenderViewport 0x403318 (from SetDirtyTransforms): with g_FogEnable set, SetFogLinear from the fog values and the
// viewport's far distance; then VIEWPORT::Render's fog row (the stored values with the far distance of now)
void Scene::RenderViewport() {
    if (fog.enable) {
        FogLinear(fog.start, fog.end, fog.density, fog.denser || particleStorm, m_vp.farZ, fog.linear);
        fog.viewportFog = true;
    }
    // QoL "Level fog" off (fsw.ini [graphics] level_fog = 0): the row without fog; the state above runs as before
    FogRow(fog.viewportFog && levelFog, fog.linear, m_vp.farZ, &m_vp.fog);
}

// CSceneManager::UpdateObjects 0x1a4c34 calls the world-matrix overload of ZeroSphere::VisibilityTest
// (0x426ef8). Its six plane tests use the oriented extents at +0x40, not the radius at +0x4c.
bool Scene::Visible(const SceneObject& o) {
    const auto& d = nodes[size_t(o.node)].dims;
    return BoxVisible(World(o.node), {d[0], d[1], d[2]});
}

bool Scene::SphereVisible(const Vec3& centre, float radius) const { return VisibleSphere(centre, radius, m_hExtend); }

bool Scene::AxisAlignedBoxVisible(const Vec3& centre, const Vec3& halfExtent) const {
    Mat4 bounds;
    bounds.m[3][0] = centre.x;
    bounds.m[3][1] = centre.y;
    bounds.m[3][2] = centre.z;
    return BoxVisible(bounds, halfExtent);
}

bool Scene::BoxVisible(const Mat4& world, const Vec3& halfExtent) const {
    // Zero cameras keep depth in x. Both depth planes use the same
    // support radius. Only form the other columns for surviving boxes.
    auto column = [&](int k) {
        const auto& m = m_cam.view.m;
        auto element = [&](int i) {
            const auto& r = world.m[i];
            return r[0] * m[0][k] + r[1] * m[1][k] + r[2] * m[2][k] + r[3] * m[3][k];
        };
        return Vec4{element(0), element(1), element(2), element(3)};
    };
    const Vec4 depth = column(0);
    auto radius = [&](float x, float y, float z) {
        return halfExtent.x * std::fabs(x) + halfExtent.y * std::fabs(y) + halfExtent.z * std::fabs(z);
    };
    const float r = radius(depth.x, depth.y, depth.z);
    if (depth.w - m_cam.nearZ + r < 0 || -depth.w + farPlane + r < 0) return false;
    auto outside = [&](const Vec4& axis, float scale) {
        const float extent = radius(depth.x + axis.x * scale, depth.y + axis.y * scale, depth.z + axis.z * scale);
        return depth.w + axis.w * scale + extent < 0;
    };
    const Vec4 horizontal = column(2);
    const float cotH = m_cam.proj.m[2][0] / m_hExtend;
    if (outside(horizontal, cotH) || outside(horizontal, -cotH)) return false;
    const Vec4 vertical = column(1);
    const float cotV = m_cam.proj.m[1][1];
    return !outside(vertical, cotV) && !outside(vertical, -cotV);
}

bool Scene::VisibleSphere(const Vec3& centre, float r, float hExtend) const {
    const Vec3 c = TransformPoint(centre, m_cam.view);
    if (c.x + r < m_cam.nearZ) return false;
    if (c.x - r > farPlane) return false;
    return InsideSidePlanes(c, r, hExtend);
}

// PrepareBoundList 0x1a6ee0 tests ordinary bounds against the eye plane
// and limits the distance to the centre, independent of sphere size.
bool Scene::BoundVisible(const Vec3& centre, float radius) const {
    if (radius == 0) return false;
    const Vec3 c = TransformPoint(centre, m_cam.view);
    return c.x >= -radius && Dot(c, c) <= farPlane * farPlane && InsideSidePlanes(c, radius, m_hExtend);
}

bool Scene::InsideSidePlanes(const Vec3& c, float r, float hExtend) const {
    const float cotH = m_cam.proj.m[2][0] / hExtend, cotV = m_cam.proj.m[1][1];
    if (cotH > 0.0f) {
        const float len = std::sqrt(1.0f + cotH * cotH);
        if ((std::fabs(c.z) * cotH - c.x) / len > r) return false;
    }
    if (cotV > 0.0f) {
        const float len = std::sqrt(1.0f + cotV * cotV);
        if ((std::fabs(c.y) * cotV - c.x) / len > r) return false;
    }
    return true;
}

// ZeroObject::Render 0x429d08 -> ZeroMesh::Render -> ZeroVideo::Submit 0x431810 per primitive, then the children
template<bool colour, class Visit>
static void VisitSubmitted(const Scene& scene, int node, uint32_t rgba, const Visit& visit) {
    const auto& nodes = scene.nodes;
    if (node < 0 || size_t(node) >= nodes.size()) return;
    const Node& n = nodes[size_t(node)];
    if (n.flags & 2) return;
    if (n.pcOnly && (n.pcOnly == 2 || !scene.pcProps)) return;
    if (n.distantNode >= 0 && n.detailAlpha < 1) VisitSubmitted<colour>(scene, n.distantNode, rgba, visit);
    if (n.detailAlpha <= 0) return;
    if constexpr (colour) {
        if (n.detailAlpha < 1)
            rgba = (rgba & 0xffffffu) | (uint32_t(float(rgba >> 24) * n.detailAlpha) << 24);
    }
    visit(node, rgba);
    for (int c = n.child; c >= 0 && size_t(c) < nodes.size(); c = nodes[size_t(c)].sibling)
        if (!nodes[size_t(c)].distantOnly) VisitSubmitted<colour>(scene, c, rgba, visit);
}

void Scene::SubmitDynamic(int node, const Mat4& world, uint32_t colour, uint16_t lighting) {
    if (node < 0 || size_t(node) >= nodes.size()) return;
    const Node& n = nodes[size_t(node)];
    if (n.flags & (2 | 9)) return;
    if (assettrace::Enabled()) TraceUse(node);
    SubmitPrims<false>(node, lighting, colour, &world, m_buckets);
    for (int c = n.child; c >= 0 && size_t(c) < nodes.size(); c = nodes[size_t(c)].sibling)
        SubmitDynamic(c, Mul(nodes[size_t(c)].local, world), colour, lighting);
}

// ZeroVideo::Submit (0x431810) and UpdateLights both treat descriptor
// sets 0 and 1 as inherited. Store the post-submit value for both in a
// live mission. Set 2, unlike 0 and 1, cannot receive a new light yet.
void Scene::IndexPrimitiveLights() {
    for (; m_indexedMeshes < meshes.size(); ++m_indexedMeshes) {
        auto& prims = meshes[m_indexedMeshes].prims;
        for (size_t i = 0; i < prims.size(); ++i) {
            // This serial walk precedes both submission lanes. Clones share
            // immutable vertex bounds, including across alternating views.
            if (render::clipRigidMeshes && prims[i].kind == PrimitiveKind::Static && prims[i].geometry)
                prims[i].geometry->measureBounds();
            if (prims[i].lighting <= 1) prims[i].lighting = 1;
            else m_pendingLights.push_back({m_indexedMeshes, i});
        }
    }
}

void Scene::TrackPrimitiveLights() {
    m_trackLights = true;
    m_indexedMeshes = 0;
    m_pendingLights.clear();
    IndexPrimitiveLights();
}

void Scene::SetPrimitiveLight(size_t mesh, size_t prim, uint16_t set) {
    auto& p = meshes[mesh].prims[prim];
    if (m_trackLights && mesh < m_indexedMeshes && p.lighting <= 1 && set > 1)
        m_pendingLights.push_back({mesh, prim});
    p.lighting = set;
}

template<bool inherited>
void Scene::SubmitPrims(int node, uint16_t lighting, uint32_t colour, const Mat4* dynWorld, Buckets& buckets) {
    const Node& n = nodes[size_t(node)];
    if (n.mesh < 0 || size_t(n.mesh) >= meshes.size()) return;
    Mesh& mesh = meshes[size_t(n.mesh)];
    int worldIndex = -1;
    for (size_t i = 0; i < mesh.prims.size(); ++i) {
        Primitive& p = mesh.prims[i];
        if (p.material < 0 || size_t(p.material) >= materials.size()) continue;
        const Material& m = materials[size_t(p.material)].m;
        // ZeroVideo::Submit 0x431810: the descriptor's set when it is 3 or more, else the object's; then set 1
        const uint16_t lit = !inherited && p.lighting >= 3 ? p.lighting : lighting;
        if constexpr (!inherited) p.lighting = 1;
        // A visible submission consumes the per-primitive light override even
        // on an unpresented tick. No depth key, pose copy or bucket is needed.
        if (!m_drawing) continue;
        // XBMaterial::GetRenderPriority 0x40c160 (PC 0x10458310): a decal (+0xb8 bit 1) keeps its bucket; else a
        // shadow volume mesh goes to 2, a bucket-6 material stays depth sorted, and an item drawn with colour alpha
        // below 255 (ZeroVideo+0x127, CHuman::Render's near-camera fade) goes to bucket 7, drawn after every opaque
        // bucket and the effects
        int bucket = m.bucket;
        if (!(m.b8 & 2)) {
            if (mesh.flags & 1) bucket = 2;  // shadow volume mesh
            else if (bucket != 6 && (colour >> 24) != 0xff) bucket = 7;
        }
        // Only prune the draw. Lighting above and the root's gameplay
        // visibility are unchanged. Never resolve lazy parents on parallel
        // lanes, or use the unextruded box for stencil volumes.
        if (render::clipRigidMeshes && cull && !dynWorld && bucket != 2 && !n.dirty &&
            p.kind == PrimitiveKind::Static && p.geometry && !p.geometry->dynamic && p.geometry->bounds.ready) {
            // ZeroBucket::Sort (0x42c038) can reorder equal keys when
            // even an invisible item disappears. Keep its input intact.
            std::span<const DrawOccluder> occluders;
            if (!(p.descFlags & 1) && (bucket == 9 || bucket == 0 || bucket == 1 || bucket == 5))
                occluders = drawOccluders;
            if (m_batches->gatherBounds && !occluders.empty())
                m_batches->bounds.push_back({&p.geometry->bounds, &n.world, bucket, buckets[bucket].size()});
            else if (m_batches->planes.outside(p.geometry->bounds, n.world, occluders)) continue;
        }
        if (mesh.palette && render::clipRigidMeshes && cull && !dynWorld && !(p.descFlags & 1) &&
            (bucket == 9 || bucket == 0 || bucket == 1 || bucket == 5) && p.geometry && !p.geometry->dynamic &&
            OutsideParts(*this, n, mesh, *p.geometry, m_batches->planes)) continue;
        auto& it = buckets[bucket].emplace_back();
        it.node = node;
        it.prim = int(i);
        it.lighting = lit;
        it.colour = colour;
        if (dynWorld) {
            if (worldIndex < 0) {
                worldIndex = int(m_dynWorld.size());
                m_dynWorld.push_back(*dynWorld);
            }
            it.world = worldIndex;
        }
        // Render_Xbox walks buckets 9, 0, 1 and 5 in submission order.
        // Only the sorted buckets need XBMaterial::GetRenderPriority.
        if (bucket == 6) {
            if constexpr (!inherited) it.key = DepthKey((dynWorld ? *dynWorld : World(node)).Translation());
        } else if (bucket == 2 || bucket == 4 || bucket == 7 || bucket == 8) {
            const int lights = lit < lightingSets.size() ? lightingSets[lit].count : 0;
            it.key = uint32_t(p.material & 0xffff) | uint32_t(lights & 0xff) << 16 |
                     uint32_t(m.lightingMode() & 0xff) << 24;
        }
    }
}

uint32_t Scene::DepthKey(const Vec3& p, bool particle) const {
    // ZeroVideo +0xb0/+0xc0 hold the z and w columns of view * projection. The GS viewport
    // reverses depth for the depth buffer, which would put near items first in the ascending sort.
    const auto clip = [&](int i) {
        const auto& m = m_viewProj.m;
        return p.x * m[0][i] + p.y * m[1][i] + p.z * m[2][i] + m[3][i];
    };
    const float z = clip(2), w = clip(3);
    // CParticleEffect::Render 0x2a5dc8 divides by signed w, XBMaterial::GetRenderPriority 0x40c160 by |w|.
    const float d = w == 0 ? (z < 0 ? 1.0f : 0.0f) : 1.0f - z / (particle ? w : std::fabs(w));
    return uint32_t(std::clamp(d, 0.0f, 0.9999f) * 2147483648.0f);
}

void Scene::SubmitCallback(int bucket, uint32_t key, DrawCallback cb) {
    if (bucket < 0 || bucket >= 10 || !cb) return;
    Item it{};
    it.key = key;
    it.node = -1, it.prim = -1;
    it.lighting = 0;
    it.callback = int(m_callbacks.size());
    m_callbacks.push_back(std::move(cb));
    m_buckets[bucket].push_back(it);
}

int Scene::AddMaterial(const SceneMaterial& m) {
    materials.push_back(m);
    return int(materials.size()) - 1;
}

unsigned Scene::bucketLanes() const {
    const unsigned n = render::threadCount();
    return m_recorder ? (n >= 3 ? 2 : 1) : n;
}

void Scene::RenderBucket(int bucket, bool sort, int gfxMode, render::DisplayList& list, RenderStats* st) {
    std::vector<Item>& b = m_buckets[bucket];
    if (sort && b.size() > 1) {
        m_keys.resize(b.size());
        m_order.resize(b.size());
        for (size_t i = 0; i < b.size(); ++i) m_keys[i] = b[i].key, m_order[i] = int(i);
        BucketSort(m_keys, m_order);
        m_sorted.resize(b.size());
        for (size_t i = 0; i < b.size(); ++i) m_sorted[i] = b[size_t(m_order[i])];
        b.swap(m_sorted);
    }
    if (st) st->perBucket[bucket] += int(b.size());
    const bool batch = bucket != 2 && bucket != 6 && bucket != 7;
    // Callbacks and immediate draws may change scene state. Resolve lazy
    // transforms on the caller, then prepare independent items between
    // these barriers. Keep light carry, pose indices and emission ordered.
    constexpr size_t minItems = 64;
    const unsigned lanes = batch ? bucketLanes() : 1;
    for (size_t first = 0; first < b.size();) {
        size_t end = first;
        if (m_frozenMeshes[bucket] || lanes == 1 || b.size() - first < minItems) end = b.size();
        else {
            while (end < b.size() && b[end].callback < 0) {
                const auto& it = b[end];
                const Node& node = nodes[size_t(it.node)];
                const auto& p = meshes[size_t(node.mesh)].prims[size_t(it.prim)];
                if (!Batches::canPrepare(p)) break;
                if (p.kind == PrimitiveKind::Static) ItemWorld(it);
                else if (node.skinMatrices.empty()) {
                    for (int bone : node.bones)
                        if (bone >= 0 && size_t(bone) < nodes.size()) World(bone);
                }
                ++end;
            }
        }
        if (lanes == 1 || end - first < minItems) {
            if (end == first) ++end;
            while (first < end) RenderItem(b[first++], gfxMode, list, st, batch);
            continue;
        }
#ifdef __vita__
        std::optional<vita::parts::Timer> phase(std::in_place, vita::parts::Prepare);
#endif
        m_batches->predict(b, first, end);
        if (m_dirtyTransforms) {
            RenderViewport();
            m_dirtyTransforms = false;
        }
        auto& jobs = m_batches->prepared;
        auto& hits = m_batches->hits;
        if (jobs.size() < end - first) jobs.resize(end - first);
        if (hits.size() < end - first) hits.resize(end - first);
        const uint32_t memo = m_batches->memoState(*this, gfxMode);
        auto prepare = [&](size_t lo, size_t hi) {
            // A hit has already refreshed its uniform. Reuse the same
            // scratch record until a miss needs it on the caller. Each
            // lane can keep at most hi - lo records in its own range.
            size_t next = lo - first;
            for (size_t i = lo; i < hi; ++i) {
#if defined(__vita__)
                // The slot permutation is independent of bucket order.
                // Bring the next object's key in while shading this one.
                if (i + 1 < hi) {
                    __builtin_prefetch(&nodes[b[i + 1].node].world);
                    m_batches->prefetch(m_batches->slots[i + 1 - first]);
                }
#endif
                auto& hit = hits[i - first];
                auto& job = jobs[next];
                const size_t slot = m_batches->slots[i - first];
                if (m_batches->memoHit(hit, job, *this, b[i], slot, memo)) continue;
                PrepareItem(b[i], gfxMode, job, slot);
                m_batches->prepareHit(hit, job, *this, b[i], memo);
                if (hit.range.object == UINT32_MAX) hit.fallback = next++;
            }
        };
        // The simulation may be borrowing the second helper for one
        // short pose or cull job. Prepare a prefix while it is busy,
        // then split the remainder. Never block on the claim. parallel
        // still checks ownership in case another job won the race.
        size_t from = first;
        while (m_recorder && end - from >= minItems && render::secondHelper.test(std::memory_order_relaxed)) {
            prepare(from, from + minItems / 2);
            from += minItems / 2;
        }
        if (end - from < minItems) prepare(from, end);
        else render::parallel(lanes, [&](unsigned lane) {
            prepare(from + (end - from) * lane / lanes, from + (end - from) * (lane + 1) / lanes);
        }, m_recorder);
#ifdef __vita__
        phase.emplace(vita::parts::Accept);
#endif
        for (size_t i = first; i < end;) {
            const size_t start = i;
            while (i < end && m_batches->accept(hits[i - first], st, list)) ++i;
            if (i > start) m_batches->finishHits(*this, hits[i - first - 1].range.object);
            if (i == end) break;
            // A preceding miss may have claimed a predicted slot.
            // Prepare that displaced item again against the live cache.
            const auto& hit = hits[i - first];
            auto* job = hit.range.object == UINT32_MAX ? &jobs[hit.fallback] : nullptr;
            RenderItem(b[i], gfxMode, list, st, batch, job);
            ++i;
        }
        m_batches->finishSpan();
        first = end;
    }
    { FSW_VITA_PART(Flush); m_batches->flush(list); }
    if (m_pending) { FSW_VITA_PART(ShadowFlush); FlushShadows(list, st); }
}

void Scene::SubmitObjects(int visible) {
    // ZeroObject::Render (0x429d08) traverses each visible root in order.
    // When all descriptors inherit, even repeated nodes and shared meshes
    // are read-only. Keep one-use overrides and asset traces serial.
    const bool trace = assettrace::Enabled();
    if (!m_trackLights || !m_pendingLights.empty() || trace || !m_drawing ||
        deferWorldFrom < 0 || visible < deferWorldFrom || render::threadCount() < 2) {
        // ZeroVideo::Submit (0x431810) consumes each override on the
        // first use, even if the draw is hidden. Keep that walk serial
        // and split only the rigid box tests once its buckets are stable.
        m_batches->gatherBounds = parallelDrawOcclusion && m_trackLights && !m_pendingLights.empty() &&
                                  !trace && m_drawing && !drawOccluders.empty() && render::threadCount() >= 2;
        for (const auto& o : objects) {
            if (!o.visible || !o.drawn) continue;
            VisitSubmitted<true>(*this, o.node, o.colour, [&](int i, uint32_t rgba) {
                if (trace) TraceUse(i);
                if (nodes[i].mesh >= 0) SubmitPrims<false>(i, o.lighting, rgba, nullptr, m_buckets);
            });
        }
        m_batches->gatherBounds = false;
        auto& tests = m_batches->bounds;
        if (tests.empty()) return;
        // A job owns one newly submitted item. Pre-submitted callbacks
        // (node -1), dynamic instances and sorted buckets stay in place.
        constexpr int hidden = -2;
        const bool borrow = render::threadCount() >= 3 && render::helpers()[0].outstanding();
        render::parallel(2, [&](unsigned lane) {
            const size_t end = tests.size() * (lane + 1) / 2;
            for (size_t k = tests.size() * lane / 2; k < end; ++k) {
                const auto& test = tests[k];
                if (m_batches->planes.outside(*test.box, *test.world, drawOccluders))
                    m_buckets[test.bucket][test.index].node = hidden;
            }
        }, borrow);
        for (int b : {9, 0, 1, 5})
            std::erase_if(m_buckets[b], [](const Item& it) { return it.node == hidden; });
        tests.clear();
        return;
    }

    // Split at a root boundary. The prefix follows preSubmit's particles
    // and callbacks. Append the suffix before the original bucket sort.
    size_t split = 0;
    for (int left = visible / 2; left && split < objects.size(); ++split)
        if (objects[split].visible) --left;
    auto& tail = m_batches->tail;
    for (auto& bucket : tail) bucket.clear();
    const size_t firstDepth = m_buckets[6].size();
    const bool borrow = render::threadCount() >= 3 && render::helpers()[0].outstanding();
    render::parallel(2, [&](unsigned lane) {
        auto& buckets = lane ? tail : m_buckets;
        const size_t end = lane ? objects.size() : split;
        for (size_t k = lane ? split : 0; k < end; ++k) {
            const auto& o = objects[k];
            if (!o.visible || !o.drawn) continue;
            VisitSubmitted<true>(*this, o.node, o.colour, [&](int i, uint32_t rgba) {
                if (nodes[i].mesh >= 0) SubmitPrims<true>(i, o.lighting, rgba, nullptr, buckets);
            });
        }
    }, borrow);
    for (size_t b = 0; b < std::size(tail); ++b)
        m_buckets[b].insert(m_buckets[b].end(), tail[b].begin(), tail[b].end());
    // World resolves lazy parents shared across roots. Only the new
    // depth-sorted items need it. Callback and dynamic keys stay intact.
    auto& depth = m_buckets[6];
    for (size_t i = firstDepth; i < depth.size(); ++i)
        depth[i].key = DepthKey(World(depth[i].node).Translation());
}

void Scene::ResetSubmittedLights() {
    // ZeroVideo::Submit (0x431810) only consumes the one-use light set on skipped ticks.
    // Walk the same visible trees, recording changes without touching shared primitives.
    const unsigned lanes = std::min(render::threadCount(), unsigned(objects.size()));
    // While the previous list is recording, parallel() executes
    // lane 1 inline. Split the trees over the remaining cores
    // instead of giving the caller two full partitions.
    const bool recording = lanes > 1 && render::helpers()[0].outstanding();
    const unsigned stride = recording ? lanes - 1 : lanes;
    auto& resets = m_batches->lightResets;
    if (lanes) render::parallel(lanes, [&](unsigned lane) {
        auto& pending = resets[lane];
        pending.clear();
        if (recording && lane == 1) return;
        const unsigned first = recording && lane > 1 ? lane - 1 : lane;
        for (size_t i = first; i < objects.size(); i += stride) {
            const auto& o = objects[i];
            if (!o.visible || !o.drawn) continue;
            VisitSubmitted<false>(*this, o.node, 0, [&](int index, uint32_t) {
                const int mesh = nodes[size_t(index)].mesh;
                if (mesh < 0 || size_t(mesh) >= meshes.size()) return;
                for (auto& p : meshes[size_t(mesh)].prims)
                    if (p.lighting != 1 && p.material >= 0 && size_t(p.material) < materials.size())
                        pending.push_back(&p);
            });
        }
    });
    for (unsigned i = 0; i < lanes; ++i)
        for (auto* p : resets[i]) p->lighting = 1;
}

void Scene::Render(render::DisplayList& list, const render::FrameLayout& layout, RenderStats* st, bool draw) {
    m_drawing = draw;
    // A staged copy belongs to this call's freeze only.
    if (m_snapshot) m_snapshot->staged = false;
    m_hExtend = layout.hExtend > 1.0f ? layout.hExtend : 1.0f;
    m_scaleX = layout.scaleX > 0.0f ? layout.scaleX : 1.0f;
    m_rowPixels = layout.scaleY > 0.0f ? layout.scaleY : 1.0f;
#ifdef __vita__
    // Ahead: the view freezes into the other snapshot while the builder
    // still draws the previous one (vita_submission.h queues it).
    const bool overlap = draw && !vita::aheadWorld && render::acquireStores &&
                         vita::finishingWorld(vita::worldStage.load(std::memory_order_acquire));
#else
    constexpr bool overlap = false;
#endif
    if (draw) {
        if (!overlap && m_snapshot && m_snapshot.use_count() == 1) m_snapshot->restore(*this);
        m_batches->retire();
    }
    for (auto& b : m_buckets) b.clear();
    m_callbacks.clear();
    m_dynWorld.clear();
    // UpdateHardwareSettings: the colour combine switches (InternalUpdate changes bit 1 per material: RenderItem)
    m_displayFlags = displayFlags;
    // the game's submissions before RenderAll (CParticleManager::Render, ...)
    if (preSubmit) { fsw::profile::Scope timer(fsw::profile::Particles); preSubmit(); }

    // CSceneManager::UpdateObjects (the culling; the game's lighting part and UpdateLights in updateLighting), then
    // SubmitObjects
    int visible = 0;
    {
        profile::Scope timer(profile::Cull);
        const auto active = [&](const SceneObject& o) {
            return o.active && o.node >= 0 && size_t(o.node) < nodes.size();
        };
        const unsigned lanes = cull && objects.size() >= 128 ? render::threadCount() : 1;
        const bool recording = lanes > 1 && render::helpers()[0].outstanding();
        const unsigned count = recording ? lanes - 1 : lanes;
        if (count > 1) {
            // Roots can share a node or a dirty ancestor. Resolve each
            // lazy transform on the caller before the read-only tests.
            for (const auto& o : objects)
                if (active(o) && !o.alwaysVisible && nodes[o.node].dirty) World(o.node);
        }
        unsigned totals[render::maxThreads]{};
        auto testBand = [&](unsigned lane) {
            if (recording && lane == 1) return;
            const unsigned band = recording && lane > 1 ? lane - 1 : lane;
            const size_t first = objects.size() * band / count;
            const size_t end = objects.size() * (band + 1) / count;
            unsigned hits = 0;
            for (size_t i = first; i < end; ++i) {
                auto& o = objects[i];
                o.visible = active(o) && (!cull || o.alwaysVisible || Visible(o));
                hits += o.visible;
            }
            totals[lane] = hits;
        };
        if (count == 1) testBand(0);
        else render::parallel(lanes, testBand);
        for (unsigned total : totals) visible += int(total);
        if (st) {
            st->objects += int(objects.size());
            st->visibleObjects += visible;
        }
    }
    if (m_trackLights) {
        // Discard only consumed overrides. A hidden mesh can retain a set
        // for many ticks. ReplaceTexture may also have cloned that mesh.
        if (meshes.size() < m_indexedMeshes) TrackPrimitiveLights();
        std::erase_if(m_pendingLights, [&](LightRef ref) {
            const auto& prims = meshes[ref.mesh].prims;
            return ref.prim >= prims.size() || prims[ref.prim].lighting <= 1;
        });
    }
    if (updateLighting) { profile::Scope timer(profile::Lighting); updateLighting(); }
    if (m_trackLights) IndexPrimitiveLights();
    {
        FSW_VITA_PART(Submit);
        if (!draw && !assettrace::Enabled()) {
            if (!m_trackLights || !m_pendingLights.empty()) ResetSubmittedLights();
        } else {
            if (render::clipRigidMeshes) m_batches->planes.set(m_vp, m_hExtend);
            SubmitObjects(visible);
        }
    }

    if (!draw) {
        FSW_VITA_PART(Effects);
        LockFog();
        if (drawEffects) drawEffects(list, st);
        m_fogLock = -1;
        m_drawing = true;
        return;
    }
#ifdef __vita__
    if (overlap) {
        // finishWorld releases the captured view and its final light
        // rows. Join just the builder where possible. Keep this
        // view's display flags.
        if (render::acquireStores && vita::finishingWorld(vita::worldStage.load(std::memory_order_acquire))) {
            // This view's world goes to the builder too: copy its nodes and meshes while the builder finishes.
            if (stageFreeze && m_snapshot && deferWorldFrom >= 0 && visible >= deferWorldFrom && !list.split &&
                !list.hasWorld()) {
                FSW_VITA_PART(Freeze);
                m_snapshot->stage(*this);
            }
            if (vita::joinWorld) vita::joinWorld();
            else render::acquireStores();
        }
        if (m_snapshot && m_snapshot.use_count() == 1) m_snapshot->restore(*this, false);
    }
#endif
    if (drawSky) {
        FSW_VITA_PART(Sky);
        // ProcessGame calls XBVideo::BlitFill with the sky's fog colour before RenderAll.
        const float excess = (m_hExtend - 1.0f) * render::kFrameWidth * 0.5f;
        render::Vertex fill[2];
        fill[0].x = -excess;
        fill[1].x = render::kFrameWidth + excess;
        fill[1].y = render::kFrameHeight;
        fill[1].r = uint8_t(fog.colour >> 16);
        fill[1].g = uint8_t(fog.colour >> 8);
        fill[1].b = uint8_t(fog.colour);
        render::DrawState state = render::Display::defaults();
        state.wide = true;
        list.add(state, render::PrimType::Sprites, fill, 2);
        // CSceneManager::Render_Xbox draws the sky before the world buckets.
        drawSky(list, st);
    }
    if (deferWorldFrom >= 0 && visible >= deferWorldFrom && !list.split && !list.hasWorld()) {
        if (!m_snapshot || m_snapshot.use_count() != 1) {
            // Two frozen views alternate while the builder holds one; each keeps its own batch memo.
            auto busy = std::move(m_snapshot);
            if (m_spare && m_spare.use_count() == 1) m_snapshot = std::move(m_spare);
            else {
                m_snapshot = std::make_shared<Snapshot>();
                // The builder draws the views one after another: one
                // batch cache and memo serve both.
                if (busy) {
                    m_snapshot->view.m_batches = busy->view.m_batches;
                    m_snapshot->shared = busy->shared;
                }
            }
            m_spare = std::move(busy);
        }
        { FSW_VITA_PART(Freeze); m_snapshot->freeze(*this, list, st); }
        list.deferWorld([snapshot = m_snapshot, layout](render::DisplayList& target) {
            RenderStats stats;
            auto& view = snapshot->view;
            snapshot->Release();
            view.m_batches->retire();
            view.RenderWorld(target, layout, &stats);
            snapshot->renderHud(target);
            snapshot->complete = true;
#ifdef __vita__
            if (vita::perf::detailed) vita::parts::triangles += stats.triangles;
#endif
        });
        LockFog();
        if (m_dirtyTransforms) {
            RenderViewport();
            m_dirtyTransforms = false;
        }
        m_fogLock = -1;
        return;
    }
    RenderWorld(list, layout, st);
}

void Scene::RenderWorld(render::DisplayList& list, const render::FrameLayout& layout, RenderStats* st) {
    LockFog();  // (fog locked on: buckets 9 and 0)
    if (renderFlags & 2) {
        FSW_VITA_PART(Opaque);
        RenderBucket(9, false, 3, list, st);
        RenderBucket(0, false, 3, list, st);
    }
    m_fogLock = -1;
    // the stencil shadows (XBVideo+0x141 set, IsDebuggingShadows false): the volumes of bucket 2 against the depth of
    // buckets 9 and 0 only (what is drawn later is not darkened)
    if (shadows) {
        FSW_VITA_PART(StencilShadows);
        fsw::profile::Scope timer(fsw::profile::Shadows);
        StencilShadows(list, st);
    }
    else if (st) st->perBucket[2] += int(m_buckets[2].size());
    LockFog();  // (locked on again: buckets 1, 8, 4, 5)
    {
        FSW_VITA_PART(Sorted);
#ifdef __vita__
        // Only the split pipeline can join this build separately.
        if (m_recorder && vita::worldStage.load(std::memory_order_relaxed) == vita::WorldStage::Opaque)
            vita::worldStage.store(vita::WorldStage::Sorted, std::memory_order_release);
#endif
        if (renderFlags & 4) { FSW_VITA_PART(Bucket1); RenderBucket(1, false, 4, list, st); }
        { FSW_VITA_PART(Bucket8); RenderBucket(8, true, 0, list, st); }
        if (renderFlags & 0x40) { FSW_VITA_PART(Bucket4); RenderBucket(4, true, 4, list, st); }
        if (renderFlags & 8) { FSW_VITA_PART(Bucket5); RenderBucket(5, false, 4, list, st); }
    }
    m_fogLock = -1;
    // Z write locked off (state 7) from here to the end of Render_Xbox: the effects and buckets 6 / 7
    m_zWriteLock = 0;
    // FSBLOOM::Draw / FSBLUR::Draw (the bloom's two FIX values patched from the sky first: render::BloomFix)
    const render::FxFrame fxFrame = render::FxFrameFor(layout);
    if (ps2Picture) {
        if (bloomEnabled) list.addEffect(render::BloomPasses(bloom, fxFrame));
        list.addEffect(render::BlurPasses(blur, fxFrame));
    }
    // locked on once more for CEffectsManager::Render and buckets 6 / 7 (state 0x36 locked to RGB around those),
    // unlocked at the end of Render_Xbox
    LockFog();
    {
        FSW_VITA_PART(Effects);
#ifdef __vita__
        if (m_recorder) vita::worldStage.store(vita::WorldStage::Effects, std::memory_order_release);
#endif
        if (drawEffects) drawEffects(list, st);
        if (renderFlags & 0x80) RenderBucket(6, true, 0, list, st);
        if (renderFlags & 0x100) RenderBucket(7, true, 0, list, st);
    }
    // PC Render_Xbox 0x10164748 runs bloom after bucket 7 and has no FSBLUR depth pass.
    if (!ps2Picture && bloomEnabled && (renderFlags & 0x200)) list.addEffect(render::PcBloomPasses(fxFrame));
    m_fogLock = -1;
    m_zWriteLock = -1;
}

// Render_Xbox's XBVideo+0x4bf5 bit 0 with Commit(0x14, 1) (XBVideo::Commit 0x4dbef0 -> SetPS2RenderState): the lock
// writes g_FogEnable (and DISPLAY+0x88 bit 4) at once, so the bucket's first XBVideo::Update -> SetDirtyTransforms
// -> RenderViewport already sees the fog on and computes the viewport's linear fog row (without this the row was
// never made after a camera change: no fog in the game, the near ground darker and greyer than the original's)
void Scene::LockFog() {
    m_fogLock = 1;
    fog.enable = true;
    m_displayFlags |= 0x10;
}

// Render_Xbox's shadow block: ZBufferInvert, STENCIL::Activate (the count cleared), bucket 2 in gfx mode 5 with
// state group 8 (sorted), STENCIL::Draw (the darkening), ZBufferInvert back. The GS keeps the count in a 16-bit
// render target the volumes add 8 / 248 to without clamping; the volumes test the inverted Z buffer with GEQUAL at
// 2^24 - z, which passes where the volume is behind (or at) what is drawn: LessOrEqual here (larger Z is nearer).
void Scene::StencilShadows(render::DisplayList& list, RenderStats* st) {
    // a sprite over the whole target (the original's 64 / 32 pixel strips cover the frame; wide outputs extend it)
    auto sprite = [&](const render::DrawState& s, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        render::Vertex v[2];
        v[0].x = -4096.0f, v[0].y = -4096.0f;
        v[1].x = 4096.0f + render::kFrameWidth, v[1].y = 4096.0f;
        for (render::Vertex& x : v) x.r = r, x.g = g, x.b = b, x.a = a;
        list.add(s, render::PrimType::Sprites, v, 2);
    };
    // STENCIL::Activate: the Setup packet's sprites write RGBAQ 0x787878 (5-bit 15) with Z always, Z masked
    render::DrawState clear = render::Display::defaults();
    clear.wide = true;
    clear.colourMask = 0;
    clear.stencil = render::StencilMode::Set;
    sprite(clear, 0, 0, 0, 0);
    RenderBucket(2, true, 5, list, st);
    // STENCIL::Draw: the count's bit 4 (FBMSK 0x808080 clears the rest of each channel; RGBAQ 0) read back as a
    // PSMCT16S texture (TEXA AEM: black has alpha 0, else TA0 0x80) modulating RGBAQ = the ambient colour x 128 with
    // alpha 0x3c (0x20 in a particle storm), ALPHA_1 0x44 (Cs - Cd) x As + Cd into the frame under FBMSK 0xff000000
    render::DrawState dark = render::Display::defaults();
    dark.wide = true;
    dark.colourMask = 7;
    dark.stencil = render::StencilMode::TestShadow;
    dark.blend.enable = true;
    dark.blend.src = render::BlendFactor::SrcAlpha;
    dark.blend.dst = render::BlendFactor::OneMinusSrcAlpha;
    dark.blend.op = render::BlendOp::Add;
    auto byte = [](float c) { return uint8_t(int(c * 128.0f) & 0xff); };
    sprite(dark, byte(ambient.x), byte(ambient.y), byte(ambient.z), particleStorm ? 0x20 : 0x3c);
}

void Scene::FogOfWarVolumes(const std::vector<Vec3>& corners, render::DisplayList& list, RenderStats* st) {
    auto sprite = [&](const render::DrawState& s, uint8_t a) {
        render::Vertex v[2];
        v[0].x = -4096.0f, v[0].y = -4096.0f;
        v[1].x = 4096.0f + render::kFrameWidth, v[1].y = 4096.0f;
        for (render::Vertex& x : v) x.r = x.g = x.b = 0, x.a = a;
        list.add(s, render::PrimType::Sprites, v, 2);
    };
    // STENCIL::Activate (as in StencilShadows)
    render::DrawState clear = render::Display::defaults();
    clear.wide = true;
    clear.colourMask = 0;
    clear.stencil = render::StencilMode::Set;
    sprite(clear, 0);
    // the volumes: world = identity, so model-view = the view; projected on the CPU like the skinned shadow volumes
    // (the triangles change every frame). StencilInc / StencilDec (BLENDTYPE 0x12 / 0x11: Cd + Cs / Cd - Cs of the
    // stencil program's colour) test the inverted Z with GEQUAL like the shadow programs: LessOrEqual here
    if (!corners.empty()) {
        const render::VertexCameraScope worldVertices(list, ListCamera(list));  // (projected with m_vp)
        const Mat4& v = m_vp.view;
        const float frameX = 2048.0f - render::kFrameWidth / 2.0f, frameY = 2048.0f - render::kFrameHeight / 2.0f;
        auto& verts = m_batches->immediate;
        verts.assign(corners.size(), {});
        for (size_t i = 0; i < corners.size(); ++i) {
            const Vec3& c = corners[i];
            float vv[3];
            for (int k = 0; k < 3; ++k) vv[k] = v.m[3][k] + v.m[0][k] * c.x + v.m[1][k] * c.y + v.m[2][k] * c.z;
            float clip[4];
            for (int k = 0; k < 4; ++k)
                clip[k] = m_vp.proj.m[3][k] + m_vp.proj.m[0][k] * vv[0] + m_vp.proj.m[1][k] * vv[1] + m_vp.proj.m[2][k] * vv[2];
            render::Vertex& o = verts[i];
            o.x = clip[0] - frameX * clip[3];
            o.y = clip[1] - frameY * clip[3];
            o.z = clip[2] * (1.0f / 16777216.0f);
            o.w = clip[3];
        }
        for (int d = 0; d < 2; ++d) {
            render::DrawState s = render::Display::defaults();
            s.wide = true;
            s.colourMask = 0;
            s.depthTest = render::CompareOp::LessOrEqual;
            s.depthWrite = false;
            s.stencil = d == 0 ? render::StencilMode::Increment : render::StencilMode::Decrement;
            s.cull = d == 0 ? render::CullMode::Back : render::CullMode::Front;
            list.add(s, render::PrimType::Triangles, verts.data(), verts.size());
        }
        if (st) st->triangles += uint32_t(corners.size() / 3) * 2;
    }
    // STENCIL::Draw(0xffffff, 0x80000000): alpha 0 where the count's bit 4 is clear, 0x80 where it is set
    render::DrawState none = render::Display::defaults();
    none.wide = true;
    none.colourMask = 8;
    sprite(none, 0);
    render::DrawState seen = none;
    seen.stencil = render::StencilMode::TestShadow;
    sprite(seen, 0x80);
}

void Scene::ShadowJob::build(const Mat4& projection) {
    indexed = indexedShadowVolumes &&
              ProjectShadowVolumeIndexed(*geometry, matrices.data(), matrices.size(), light, view, projection,
                                         vertices, corners);
    valid = indexed || ProjectShadowVolume(*geometry, matrices.data(), matrices.size(), light, view, projection,
                                           vertices);
}

// World() fills lazy parent transforms and the light manager carries state
// between items. Both stay on the caller. Only independent skinned volumes
// run on helpers, with both stencil passes appended in bucket order.
void Scene::FlushShadows(render::DisplayList& list, RenderStats* st) {
    const unsigned n = std::min(bucketLanes(), unsigned(m_pending));
    render::parallel(n, [&](unsigned lane) {
        for (size_t i = lane; i < m_pending; i += n) m_jobs[i].build(m_vp.proj);
    }, m_recorder);
    // Wrapping stencil counts commute until STENCIL::Draw reads bit 4.
    // Emit all front faces, then all back faces, into two contiguous runs.
    const render::VertexCameraScope worldVertices(list, ListCamera(list));  // (projected with m_vp)
    const size_t first = list.vertices().size();
    for (size_t i = 0; i < m_pending; ++i) {
        const auto& job = m_jobs[i];
        if (!job.valid) {
            if (st) ++st->skinnedSkipped;
            continue;
        }
        if (job.indexed) continue;
        list.add(job.pass[0], render::PrimType::Triangles, job.vertices.data(), job.vertices.size());
        if (st) ++st->shadowVolumes, st->triangles += uint32_t(job.vertices.size() / 3) * 2;
    }
    // DisplayList reuses the increment range for the matching decrement.
    if (list.vertices().size() > first)
        list.add(m_jobs.front().pass[1], render::PrimType::Triangles, list.vertices().data() + first,
                 list.vertices().size() - first);
    // Indexed volumes: each vertex's two endpoints once (a corner is
    // usually shared by several triangles) and 16-bit corner indices,
    // both passes on the same ranges; a new pair when 16 bits run out.
    auto emit = [&] {
        if (!m_shadowIndices.empty()) {
            list.addIndexed(m_jobs.front().pass[0], m_shadowVertices.data(), m_shadowVertices.size(),
                            m_shadowIndices.data(), m_shadowIndices.size());
            list.repeat(m_jobs.front().pass[1]);
        }
        m_shadowVertices.clear();
        m_shadowIndices.clear();
    };
    for (size_t i = 0; i < m_pending; ++i) {
        const auto& job = m_jobs[i];
        if (!job.valid || !job.indexed) continue;
        if (st) ++st->shadowVolumes, st->triangles += uint32_t(job.corners.size() / 3) * 2;
        if (job.corners.size() < 3) continue;
        if (m_shadowVertices.size() + job.vertices.size() > 65536) emit();
        const auto base = uint16_t(m_shadowVertices.size());
        m_shadowVertices.insert(m_shadowVertices.end(), job.vertices.begin(), job.vertices.end());
        const size_t firstIndex = m_shadowIndices.size();
        m_shadowIndices.resize(firstIndex + job.corners.size());
        auto* out = m_shadowIndices.data() + firstIndex;
        size_t k = 0;
#if defined(__ARM_NEON) && (defined(__vita__) || (defined(__APPLE__) && defined(__aarch64__)))
        const auto offset = vdupq_n_u16(base);
        for (; k + 8 <= job.corners.size(); k += 8)
            vst1q_u16(out + k, vaddq_u16(vld1q_u16(job.corners.data() + k), offset));
#endif
        for (; k < job.corners.size(); ++k) out[k] = uint16_t(base + job.corners[k]);
    }
    emit();
    m_pending = 0;
}

// XBVideo::RenderShadowItem 0x406308: the object's RenderSetup, the sun2x light alone selected, the material
// g_PS2material_NULL with g_PS2shader_ShadowVolume, RenderPrimitive -> SHADER::Render -> MESH::Draw: a skinned
// shadow volume (MESH+0x38) through DrawSkinnedShadowVol, any other mesh through vu1shadowvolume program 0. Both
// programs draw the volume twice: the faces they keep at the batch's facing adding 8 (count + 1), then with the
// facing flipped adding 248 (count - 1).
void Scene::RenderShadowItem(const Item& it, render::DisplayList& list, RenderStats* st) {
    const Node& node = nodes[size_t(it.node)];
    const Primitive& p = meshes[size_t(node.mesh)].prims[size_t(it.prim)];
    if (st) ++st->items;
    const bool skinned = p.kind == PrimitiveKind::ShadowVolume;
    if (skinned ? !p.shadow : (p.kind != PrimitiveKind::Static || !p.geometry || !p.colours)) {
        if (st && !p.error.empty()) {
            ++st->failures;
            if (st->firstError.empty()) st->firstError = p.error;
        }
        return;
    }
    // the light rows: LIGHTMANAGER DeselectAll / Select(g_PS2sun2xLight) / Choose, RenderPrimitive's flags | 0x22,
    // the upload (an unlit manager keeps the rows of the last lit upload); the world matrix: the identity for a
    // skinned mesh (g_OrthoView), the object's otherwise (g_BoneArray[0])
    static const Mat4 kIdentity;
    const Mat4& world = skinned ? kIdentity : ItemWorld(it);
    m_lm.DeselectAll();
    m_lm.Select(&m_sun2x);
    m_lm.Choose(world.Translation());
    m_lm.flags |= 0x22;
    m_lm.Upload(world, &m_lightRows);
    const LightRows& L = m_lightRows;
    const Vec3 toLight{L.dirX[0], L.dirY[0], L.dirZ[0]};

    // model -> view -> clip as the mesh programs compose it (render/mesh_uniforms.h)
    float mv[4][4];
    {
        const Mat4& v = m_vp.view;
        for (int r = 0; r < 4; ++r)
            for (int k = 0; k < 3; ++k)
                mv[r][k] = world.m[r][0] * v.m[0][k] + world.m[r][1] * v.m[1][k] + world.m[r][2] * v.m[2][k];
        for (int k = 0; k < 3; ++k) mv[3][k] += v.m[3][k];
        for (int r = 0; r < 4; ++r) mv[r][3] = 0.0f;
    }
    const float frameX = 2048.0f - render::kFrameWidth / 2.0f, frameY = 2048.0f - render::kFrameHeight / 2.0f;
    render::DrawState pass[2];
    for (int d = 0; d < 2; ++d) {
        render::DrawState& s = pass[d];
        s = render::Display::defaults();
        s.wide = true;
        s.colourMask = 0;
        s.depthTest = render::CompareOp::LessOrEqual;
        s.depthWrite = false;
        s.stencil = d == 0 ? render::StencilMode::Increment : render::StencilMode::Decrement;
    }

    if (skinned) {
        // ZeroSkinMesh::RenderSetup's matrices; DrawSkinnedShadowVol + vu1shadowvolume 0x01a0 on the CPU (the volume
        // changes with the pose every frame); the first pass keeps the triangles whose screen cross product is
        // negative (counter-clockwise on screen: Vulkan's front faces), the second the others
        if (m_pending == m_jobs.size()) m_jobs.emplace_back();
        auto& job = m_jobs[m_pending++];
        job.geometry = p.shadow.get();
        job.light = toLight;
        std::memcpy(job.view.m, mv, sizeof mv);
        SkinMatrices(it.node, &job.matrices);
        job.pass[0] = pass[0];
        job.pass[1] = pass[1];
        job.pass[0].cull = render::CullMode::Back;
        job.pass[1].cull = render::CullMode::Front;
        return;
    }

    // a static shadow volume mesh: vu1shadowvolume program 0 (render::kMeshShadow); its batches' facing as the mesh
    // programs' (the importer's winding: the faces the original culls are clockwise), flipped for the second pass
    render::MeshUniforms u{};
    for (int r = 0; r < 4; ++r)
        for (int k = 0; k < 4; ++k) u.modelView[r][k] = mv[r][k], u.proj[r][k] = m_vp.proj.m[r][k];
    u.frame[0] = frameX;
    u.frame[1] = frameY;
    std::memcpy(u.dirAxis[0], L.dirX, 16), std::memcpy(u.dirAxis[1], L.dirY, 16), std::memcpy(u.dirAxis[2], L.dirZ, 16);
    u.mode[0] = render::kMeshShadow;
    // This bucket has one directional light. Keep its two winding passes
    // together until the next callback or the end of the bucket.
    m_batches->append(p, {this, it.node, it.prim, 0, 0, ListCamera(list), it.world < 0}, u, pass, 2,
                      render::CullMode::Back);
    if (st) {
        ++st->shadowVolumes;
        st->kicks += int(p.geometry->runs.size()) * 2;
        st->triangles += uint32_t(p.geometry->indices.size() / 3) * 2;
    }
}

void Scene::SetCameraFar(float farZ) {
    m_cam.farZ = farZ;
    XbSetCamera(&m_vp, m_cam);
    m_dirtyTransforms = true;
}

void Scene::RenderNow(int node, render::DisplayList& list, RenderStats* st, uint8_t colourMask, const Mat4* texMatrix,
                      uint32_t colour) {
    m_colourMask = colourMask;
    m_texMatrix = texMatrix;
    const uint32_t tint = (colour & 0xff00ff00u) | ((colour & 0xffu) << 16) | ((colour >> 16) & 0xffu);
    RenderNowNode(node, list, st, tint);
    m_colourMask = 0xf;
    m_texMatrix = nullptr;
}

// ZeroObject::Render(4): hidden / culled objects are skipped (flags +0x18 bits 33 and 32 / 35 of the 64-bit read:
// +0x1c bits 1, 0 and 3), the mesh's primitives in order (RenderNow: XBVideo::Render -> Update -> InternalUpdate
// -> the material's Render), then the children
void Scene::RenderNowNode(int node, render::DisplayList& list, RenderStats* st, uint32_t colour) {
    if (node < 0 || size_t(node) >= nodes.size()) return;
    if (assettrace::Enabled()) TraceUse(node);
    const Node& n = nodes[size_t(node)];
    if (n.flags & 0xb) return;
    if (n.mesh >= 0 && size_t(n.mesh) < meshes.size()) {
        const Mesh& mesh = meshes[size_t(n.mesh)];
        for (size_t i = 0; i < mesh.prims.size(); ++i) {
            const Primitive& p = mesh.prims[i];
            if (p.material < 0 || size_t(p.material) >= materials.size()) continue;
            Item it;
            it.key = 0;
            it.node = node;
            it.prim = int(i);
            it.lighting = p.lighting >= 3 ? p.lighting : 0;
            it.colour = colour;
            if (list.hasWorld() && m_snapshot) {
                if (m_snapshot->captureMarker(*this, it, p, list)) continue;
                // Intervening draws or a different view require the
                // completed world and all earlier markers first (and the
                // builder idle: a queued view may still be drawing).
                if (render::acquireStores) render::acquireStores();
                list.finishWorld();
                m_snapshot->restore(*this);
            }
            RenderItem(it, 0, list, st);
        }
    }
    for (int c = n.child; c >= 0 && size_t(c) < nodes.size(); c = nodes[size_t(c)].sibling)
        RenderNowNode(c, list, st, colour);
}

void Scene::PrepareItem(const Item& it, int gfxMode, Prepared& out, size_t slot) {
    const Node& node = nodes[size_t(it.node)];
    const Primitive& p = meshes[size_t(node.mesh)].prims[size_t(it.prim)];
    const SceneMaterial& sm = materials[size_t(p.material)];
    const Material& m = sm.m;
    const int points = dynamicLights && it.lighting < lightingSets.size() ?
                       std::min(lightingSets[it.lighting].count, 4) : 0;
    // InternalUpdate: the shader, the layer colour and the light selection
    // the texture group's layers (TextureLayers: the group XBMaterial::Setup gave the material)
    const int texLayers = TextureLayers(m, sm.surfaceCount);
    const float layerSun2x[4] = {sun2xColour.x, sun2xColour.y, sun2xColour.z, 1.0f};
    // XBVideo::Update: the material's XBShader of the gfx mode and the item's point lights (XBMaterial::GetShader)
    // ZeroVideo::SetStateGroup 0x431f08 and UpdateTweakAlpha 0x432198.
    // Save the base blend state per material. An item with colour alpha below
    // 255 enables blending, Z writes and two-sided rendering on opaque materials.
    const bool tweakAlpha = (it.colour >> 24) != 255 && !m.states[RS_ALPHABLEND];
    const XbShader* xs = m.shaders.Get(gfxMode, points);
    out.choice = sm.fixedPipeline ? ChooseFixedShader(m, texLayers)
                                  : ChooseShader(m, texLayers, xs, layerSun2x, tweakAlpha);

    const bool skinned = p.kind == PrimitiveKind::Skinned;
    static const Mat4 identity;
    const Mat4& world = skinned ? identity : ItemWorld(it);
    ComposeModelView(world, m_vp.view, out.modelView);
    if (skinned) SkinMatrices(it.node, &out.skin);
    else out.skin.clear();

    // Resolve the immutable part of InternalUpdate on this lane. The
    // selected layers, live samplers and rigid cache inputs depend on
    // the item and the current view, independent of previous draws.
    const auto& ch = out.choice;
    const ShaderDef& sd = GetShaderDef(ch.shader);
    auto& pass = out.pass;
    for (auto& layer : pass) layer = {};
    const bool decalTL = ch.shader == PS2Shader::DecalTL;
    auto surface = [&](int i) -> const SceneTexture* {
        const int s = i >= 0 && i < sm.surfaceCount ? sm.surfaces[i] : -1;
        return s >= 0 && size_t(s) < textures.size() && textures[size_t(s)].id ? &textures[size_t(s)] : nullptr;
    };
    const int layers = sd.layers;
    if (decalTL) {
        pass[0] = {surface(0), 0x906, sd.blend[0]};
        pass[1] = {lightmap.id ? &lightmap : surface(sm.surfaceCount - 1), 0x8b16, sd.blend[1]};
        pass[2] = {surface(0), 0x306, sd.blend[2]};
    } else {
        for (int i = 0; i < layers && i < 3; ++i) pass[i] = {surface(i), uint16_t(0x106), sd.blend[i]};
    }
    const bool textured = pass[0].tex != nullptr;
    const ShadingProgram program = textured ? sd.textured : sd.untextured;
    auto& meshProgram = out.meshProgram;
    auto& draws = out.draws;
    draws = 0;
    out.cacheable = false;
    switch (program) {
    case ShadingProgram::Lit: meshProgram = render::kMeshLit, draws = 1; break;
    case ShadingProgram::Dual: meshProgram = render::kMeshDual, draws = layers >= 2 ? 2 : 1; break;
    case ShadingProgram::Lightmap: meshProgram = render::kMeshLightmap, draws = 3; break;
    default:
        return;
    }
    const bool clouds = sm.combine == render::TextureCombine::Clouds && pass[1].tex;
    const bool rgbLightmap = decalTL && sm.combine == render::TextureCombine::Lightmap && pass[1].tex;
    // PSH_T1_Diffuse_TL (0x1067ea58) doubles the sum of baked RGB and
    // dynamic lighting. The map already contains the sun colour.
    if (clouds) draws = 1;
    // QoL "PC art" (fsw/game/pc_options.h): the PC build's environment layer on an "evm_" material
    // (SceneMaterial::envSurface). FSW.dll's VSH_T1_TL_Env + PSH_T1_TL_Env (lightmapped: base, environment, lightmap)
    // and VSH_T1_VL_Env + PSH_T1_VL_Env (vertex lit: base, environment) add t0 x t1 to the lit base. Here one more
    // additive draw, the base texture times the environment map at the reflection (mesh.vert kMeshEnv, gs.frag tfx 7):
    // in DecalTL's pass 1 slot (unused by the RGB lightmap's single draw) or after the one-layer draw. Opaque
    // materials; not on the Vita (its GXM programs have no such combine).
    const SceneTexture* envTex = nullptr;
#ifndef __vita__
    if (windowReflections && sm.envSurface >= 0 && textured && !clouds && !m.states[RS_ALPHABLEND] && !tweakAlpha &&
        (rgbLightmap || (draws == 1 && meshProgram == render::kMeshDual)))
        envTex = surface(sm.envSurface);
#endif
    const bool env = envTex != nullptr;
    if (env && !rgbLightmap) draws = 2;
    out.envTex = envTex;
    out.clouds = clouds;
    out.rgbLightmap = rgbLightmap;
    const int cull = tweakAlpha ? 1 : m.states[RS_CULL];
    const render::CullMode cullMode = cull == 1 ? render::CullMode::None : cull == 2 ? render::CullMode::Front : render::CullMode::Back;
    out.cullMode = cullMode;
    out.cacheable = ch.lights != LightSetup::Unlit && !points && !m_texMatrix && !rgbLightmap && !env && !skinned &&
                    !p.geometry->dynamic && it.world < 0 && m_colourMask == 15;
    if (out.cacheable) {
        auto& key = out.key;
        key = {};
        auto& fixed = out.fixed;
        const bool fogOn = (m_fogLock >= 0 ? m_fogLock : m.states[RS_FOG]) != 0;
        const Vec3 sun = it.lighting < lightingSets.size() ? lightingSets[it.lighting].sun : Vec3{};
        key.shader = ch.shader;
        key.combine = sm.combine;
        key.fogColour = fog.colour;
        key.alphaRef = m.states[RS_ALPHATEST] ? m.states[RS_ALPHAREF] : 0;
        key.cull = cullMode;
        key.fog = fogOn;
        key.write = ItemZWrite(tweakAlpha, m);
        if (!key.write && !render::deferBatchUniforms) {
            out.cacheable = false;
            return;
        }
        for (int d = 0; d < layers && d < 3; ++d) {
            if (const auto* t = pass[d].tex) {
                const auto& a = t->sampling;
                key.surfaces[d] = {t->id, a.levels, a.filter, a.l, a.k, a.gradients};
            }
        }
        fixed = {world, sun, sunDirection, ambient,
                 {ch.layerColour[0], ch.layerColour[1], ch.layerColour[2], ch.layerColour[3]},
                 m.desc.colour, it.colour, ch.lights};
        out.checked = slot;
        out.match = slot != size_t(-1) && m_batches->matches(slot, it, p, out);
    }
}

// XBVideo::RenderItem -> Update -> InternalUpdate -> RenderPrimitive -> SHADER::Render -> MESH::Draw: the lights, the
// shader and its passes, one mesh draw per pass with the shading parameters
void Scene::RenderItem(const Item& it, int gfxMode, render::DisplayList& list, RenderStats* st, bool batch, Prepared* prepared) {
    // XBVideo::RenderItem in gfx mode 5 (the stencil shadows): RenderShadowItem
    if (it.callback >= 0) {  // a SubmitCallback object: its RenderSetup
        m_batches->flush(list);
        if (m_pending) FlushShadows(list, st);
        if (st) ++st->items;
        m_callbacks[size_t(it.callback)](list, st);
        return;
    }
    if (gfxMode == 5) {
        RenderShadowItem(it, list, st);
        return;
    }
    const Node& node = nodes[size_t(it.node)];
    const Primitive& p = meshes[size_t(node.mesh)].prims[size_t(it.prim)];
    const SceneMaterial& sm = materials[size_t(p.material)];
    const Material& m = sm.m;
    if (st) ++st->items;
    if (p.kind == PrimitiveKind::ShadowVolume) {  // drawn only into the stencil count (RenderShadowItem)
        if (st) ++st->skinnedSkipped;
        return;
    }
    if (p.kind == PrimitiveKind::Immediate) {
        // RenderPrimitive -> RenderXBoxMesh 0x4065a8 (case 5): the descriptor's vertices in index order, g_BoneArray[0]
        // (the object's world) as the transform, MMI::RenderUsingMaterialStart + MMI::RenderTriList with the material
        if (!p.xbox) return;
        m_batches->flush(list);
        if (m_pending) FlushShadows(list, st);
        const XBoxMesh& xb = *p.xbox;
        const Mat4& world = ItemWorld(it);
        m_xboxWorld.clear();
        const size_t n = xb.indices.empty() ? xb.vertices.size() : xb.indices.size();
        for (size_t i = 0; i < n; ++i) {
            const size_t vi = xb.indices.empty() ? i : xb.indices[i];
            if (vi >= xb.vertices.size()) continue;
            ImmediateVertex v = xb.vertices[vi];
            v.pos = TransformPoint(v.pos, world);
            m_xboxWorld.push_back(v);
        }
        RenderImmediatePolygons(p.material, m_xboxWorld.data(), m_xboxWorld.size(), false, list, st, it.colour);
        return;
    }
    if (p.kind == PrimitiveKind::None || !p.geometry || !p.colours) {  // nothing drawable (an import error?)
        if (st && !p.error.empty()) {
            ++st->failures;
            if (st->firstError.empty()) st->firstError = p.error;
        }
        return;
    }
    // +0xb8 bit 2 (XBDamageMaterial, XBCustomMaterial): XBVideo::RenderItem calls the material's own Render instead of
    // RenderPrimitive. XBDamageMaterial::Render 0x40b650 is RenderPrimitive; XBCustomMaterial::Render 0x40b4c8 takes
    // RenderPrimitiveFP only with XBVideo+0x66a4 set, which the running game has clear (read in the PCSX2 rig at
    // m1_500): RenderPrimitive for both, the path below.
    const bool skinned = p.kind == PrimitiveKind::Skinned;

    // CommitLights: the lighting set's sun x 2 into the sun2x light, its point lights at 1x and 2x
    const LightingSet* ls = it.lighting < lightingSets.size() ? &lightingSets[it.lighting] : nullptr;
    const Vec3 sun = ls ? ls->sun : Vec3{};
    m_sun2x.SetDirectional(sunDirection, sun * 2.0f);
    const int points = dynamicLights && ls ? std::min(ls->count, 4) : 0;
    // XBVideo::Update: SetDirtyTransforms (RenderViewport) when the camera changed, then InternalUpdate's
    // SetStateGroup: the material's fog state becomes g_FogEnable (SetPS2RenderState 0x14)
    if (m_dirtyTransforms) {
        RenderViewport();
        m_dirtyTransforms = false;
    }
    // (its case also sets DISPLAY+0x88 bit 4, the mesh programs' fog, or clears it)
    fog.enable = (m_fogLock >= 0 ? m_fogLock : m.states[RS_FOG]) != 0;
    m_displayFlags = fog.enable ? (m_displayFlags | 0x10) : (m_displayFlags & ~0x10u);

    const bool tweakAlpha = (it.colour >> 24) != 255 && !m.states[RS_ALPHABLEND];
    if (!prepared) {
        prepared = &m_batches->serial;
        PrepareItem(it, gfxMode, *prepared);
    }
    const auto& ch = prepared->choice;
    // InternalUpdate 0x4051a0: lighting mode 2 (ambient 1x) sets DISPLAY+0x88 bits 1 and 8 (the additive colour
    // combine), the sun / 2x setups (modes 1, 3) clear bit 1 and set bit 8 (after PurgeOpaqueMeshes); mode 0 leaves
    // them. The flags persist from item to item like the original's DISPLAY state; bit 0 clear = light only, bit 1 =
    // additive (UpdateHardwareSettings).
    m_displayFlags = prepared->displayFlags(m_displayFlags);
    // XBVideo::RenderPrimitive: a skinned mesh uses g_OrthoView (identity) as its world matrix, its vertices are
    // skinned into world space; a static mesh g_BoneArray[0] (ZeroMesh::RenderSetup)
    static const Mat4 kIdentity;
    const Mat4& world = skinned ? kIdentity : ItemWorld(it);
    const int draws = prepared->draws;
    if (!draws) {
        if (st) ++st->unportedProgram;
        return;
    }
    // the pass states
    const float alphaRef = m.states[RS_ALPHATEST] ? float(m.states[RS_ALPHAREF]) / 255.0f : 0.0f;
    render::MeshDrawRef ref;
    const MeshGeometry& geo = *p.geometry;
    // A batched skin uses the same palette as a direct draw. Without its
    // count the presentation pass treats the model-view as a rigid object
    // and leaves the entire skeleton at the newest tick.
    render::PoseId pose{this, it.node, it.prim, 0, skinned ? int(prepared->skin.size()) : 0, ListCamera(list), it.world < 0};
    auto account = [&](bool ordered) {
        if (!st) return;
        st->kicks += ordered ? 1 : int(geo.runs.size()) * draws;
        st->triangles += uint32_t(geo.indices.size() / 3) * uint32_t(draws);
    };
    const bool cacheable = batch && prepared->cacheable;
    if (cacheable) {
        if (auto* cached = m_batches->reuse(it, p, pose, *prepared, m_displayFlags, list)) {
            Batches::restoreLights(*this, *cached);
            prepared->updateView(*cached, m_vp, m.states[RS_DEPTHBIAS]);
            account(!prepared->key.write);
            return;
        }
    }
    const int meshProgram = prepared->meshProgram;
    const auto& pass = prepared->pass;
    const auto cullMode = prepared->cullMode;
    const bool clouds = prepared->clouds, rgbLightmap = prepared->rgbLightmap;
    const auto* envTex = prepared->envTex;
    const bool env = envTex != nullptr;
    const bool fogOn = (m_displayFlags & 0x10) != 0;
    // which layer's primitive switches (texture on, fog, alpha blend) each draw uses: the first layer's; the dual
    // shading's second draw the second layer's, the lightmap shading's second the first layer's, its third the third's
    const int primLayer[3] = {0, meshProgram == render::kMeshDual ? 1 : 0, 2};

    for (int i = 0; i < points; ++i) {
        m_point[i].SetOmni(ls->pointPos[i], ls->pointColour[i], pointAtten[0], pointAtten[1], pointAtten[2]);
        m_point2x[i].SetOmni(ls->pointPos[i], ls->pointColour[i] * 2.0f, pointAtten[0], pointAtten[1], pointAtten[2]);
    }

    m_lm.DeselectAll();
    m_lm.flags |= LightManager::kManual;
    switch (ch.lights) {
    case LightSetup::Unlit: m_lm.flags |= 0x31; break;
    case LightSetup::Sun2x:
        m_lm.flags &= ~LightManager::kUnlit;
        m_lm.SetAmbient(ambient * 2.0f);
        m_lm.Select(&m_sun2x);
        for (int i = 0; i < points; ++i) m_lm.Select(&m_point2x[i]);
        break;
    case LightSetup::Ambient2x:
        m_lm.flags &= ~LightManager::kUnlit;
        m_lm.SetAmbient(ambient * 2.0f);
        for (int i = 0; i < points; ++i) m_lm.Select(&m_point2x[i]);
        break;
    case LightSetup::Ambient1x:
        m_lm.flags &= ~LightManager::kUnlit;
        m_lm.SetAmbient(ambient);
        for (int i = 0; i < points; ++i) m_lm.Select(&m_point[i]);
        break;
    }
    m_lm.Choose(world.Translation());
    m_lm.flags |= 0x22;
    m_lm.Upload(world, &m_lightRows);

    // the shading parameters common to the passes
    render::MeshUniforms u{};
    prepared->updateView(u, m_vp, m.states[RS_DEPTHBIAS]);
    {
        const LightRows& L = m_lightRows;
        Row4(u.ambient, L.ambient.x, L.ambient.y, L.ambient.z, 0.0f);
        for (int i = 0; i < 4; ++i) {
            Row4(u.dirColour[i], L.dirColour[i][0], L.dirColour[i][1], L.dirColour[i][2], 0.0f);
            Row4(u.pointColour[i], L.pointColour[i][0], L.pointColour[i][1], L.pointColour[i][2], 0.0f);
        }
        std::memcpy(u.atten[0], L.c0, 16), std::memcpy(u.atten[1], L.c1, 16), std::memcpy(u.atten[2], L.c2, 16);
        std::memcpy(u.dirAxis[0], L.dirX, 16), std::memcpy(u.dirAxis[1], L.dirY, 16), std::memcpy(u.dirAxis[2], L.dirZ, 16);
        std::memcpy(u.pointAxis[0], L.pointX, 16), std::memcpy(u.pointAxis[1], L.pointY, 16), std::memcpy(u.pointAxis[2], L.pointZ, 16);
        u.lights[0] = L.dirCount;
        u.lights[1] = L.pointCount;
        // the material colour (the bytes of +0x54) x the item's colour (ZeroVideo +0x124 at the submission), byte
        // by byte (PMULTH), x 1/65025 (0x37810183) into MMI::gColorStack; then x the layer colour.
        const uint32_t mc = m.desc.colour, ic = it.colour;
        float k;
        {
            const uint32_t kb = 0x37810183u;
            std::memcpy(&k, &kb, 4);
        }
        auto byteProduct = [&](int sh) { return float(int((mc >> sh & 0xff) * (ic >> sh & 0xff))) * k; };
        const float stack[4] = {byteProduct(0), byteProduct(8), byteProduct(16), byteProduct(24)};
        Row4(u.material, ch.layerColour[0] * stack[0], ch.layerColour[1] * stack[1], ch.layerColour[2] * stack[2],
             ch.layerColour[3] * stack[3]);
        if (rgbLightmap) Row4(u.material, stack[0], stack[1], stack[2], stack[3]);
        // the texture matrices: identity, or RenderNow's (rows 0, 1 and the translation row 3 of each)
        Row4(u.texMatrix[0], 1, 0, 0, 0), Row4(u.texMatrix[1], 0, 1, 0, 0), Row4(u.texMatrix[2], 0, 0, 0, 1);
        Row4(u.texMatrix2[0], 1, 0, 0, 0), Row4(u.texMatrix2[1], 0, 1, 0, 0), Row4(u.texMatrix2[2], 0, 0, 0, 1);
        // Mark the default UV pair in the spare lights.w lane. The
        // recorder already has the binding header in cache. RenderNow
        // and the environment pass can supply other matrices.
        if (render::meshBatchLimit && !m_texMatrix && !env) u.lights[3] = 1;
        if (m_texMatrix) {
            float(*dst[2])[4] = {u.texMatrix, u.texMatrix2};
            for (int l = 0; l < 2; ++l) {
                const Mat4& t = m_texMatrix[l];
                Row4(dst[l][0], t.m[0][0], t.m[0][1], t.m[0][2], t.m[0][3]);
                Row4(dst[l][1], t.m[1][0], t.m[1][1], t.m[1][2], t.m[1][3]);
                Row4(dst[l][2], t.m[3][0], t.m[3][1], t.m[3][2], t.m[3][3]);
            }
        }
        int32_t fl = 0;
        if (L.unlit) fl |= render::kMeshUnlit;
        if (!(m_displayFlags & 1)) fl |= render::kMeshLightOnly;
        if (m_displayFlags & 2) fl |= render::kMeshAdditive;
        if (fogOn) fl |= render::kMeshFog;
        if (skinned) fl |= render::kMeshSkinned;
        u.mode[0] = meshProgram;
        u.mode[2] = fl;
    }

    // ZeroSkinMesh::RenderSetup -> ZeroVideo::SetMatrices: the skin matrices
    const auto& mats = prepared->skin;
    if (skinned) {
        int need = p.geometry->requiredBones;
        if (need < 0 || p.geometry->dynamic) {
            need = 0;
            for (const render::MeshVertex& v : p.geometry->vertices)
                for (uint32_t b = 0; b < (v.flags >> 8 & 3); ++b) need = std::max(need, int(v.bones[b]) + 1);
            if (!p.geometry->dynamic) p.geometry->requiredBones = need;
        }
        if (int(mats.size()) < need) {
            if (st) {
                ++st->failures;
                if (st->firstError.empty()) st->firstError = "skin: bone index past the skin matrices";
            }
            return;
        }
        if (st) ++st->skinned, st->skinnedVertices += int(p.geometry->vertices.size());
    }

    if (skinned && !mats.empty()) {
        const auto& bind = meshes[nodes[it.node].mesh].bind;
        u.mode[3] = list.addBones(reinterpret_cast<const float(*)[16]>(mats.data()), int(mats.size()),
                                 bind.size() == mats.size() ? reinterpret_cast<const float(*)[16]>(bind.data()) : nullptr);
    }
    render::DrawState passState[3];
    uint32_t passUniform[3] = {0, 0, 0};
    for (int d = 0; d < draws; ++d) {
        render::DrawState& s = passState[d];
        s = render::Display::defaults();
        s.wide = true;
        s.colourMask = m_colourMask;
        s.depthWrite = ItemZWrite(tweakAlpha, m);
        const PassBlend pb = BlendTypeState(pass[d].blend, alphaRef, 1.0f, true);
        const auto& pl = pass[primLayer[d]];
        const bool abe = (pl.flags & kLayerAlphaBlend) != 0;
        if (pb.known) {
            s.blend = pb.blend;
            s.alphaTest = pb.alphaTest;
            s.alphaRef = pb.alphaRef;
            s.alphaFail = pb.alphaFail;
            s.depthTest = pb.depthTest;
        } else {
            s.blend = pb.blend;
        }
        s.blend.enable = abe;
        if (pl.tex != nullptr && pass[d].tex) {
            s.texture = pass[d].tex->id;
            LayerTexture(pass[d].tex->sampling, pass[d].flags, &s);
        }
        if (d == 0 && (clouds || rgbLightmap)) {
            s.combine = sm.combine;
            s.secondTexture = pass[1].tex->id;
        } else if (sm.combine == render::TextureCombine::Dome) s.combine = sm.combine;
        s.fog = fogOn && !(pl.flags & kLayerNoFog);
        {  // VIEWPORT::Render: FOGCOL = (int)(g_FogColor x 255), g_FogColor = the state's bytes / 255
            const uint8_t b[3] = {uint8_t(fog.colour >> 16), uint8_t(fog.colour >> 8), uint8_t(fog.colour)};
            for (int k = 0; k < 3; ++k) s.fogColour[k] = uint8_t(int(float(b[k]) / 255.0f * 255.0f));
        }
    }
    if (env) {
        // the environment draw: the base layer's texture and tests, + environment x base, no Z or alpha written; the
        // fog scales the term (PSH_T1_*_Env multiply by the fog before the fog blend): a black fog colour
        render::DrawState& s = passState[1];
        s = passState[0];
        s.combine = render::TextureCombine::Env;
        s.secondTexture = envTex->id;
        s.texAlpha = false;
        s.blend = {};
        s.blend.enable = true;
        s.blend.src = render::BlendFactor::One;
        s.blend.dst = render::BlendFactor::One;
        s.alphaTest = render::CompareOp::Always;
        s.alphaRef = 0;
        s.alphaFail = render::AlphaFail::Keep;
        s.depthWrite = false;
        s.colourMask &= 7;
        for (auto& c : s.fogColour) c = 0;
    }
    if (batch) {
        if (!rgbLightmap && !env && m_batches->queue(p, pose, u, passState, draws, cullMode,
                                                    cacheable ? &prepared->key : nullptr, &prepared->fixed, m_displayFlags, list)) {
            account(!passState[0].depthWrite);
            return;
        }
        m_batches->flush(list);
    }
    ref.geometry = GpuGeometry(*p.geometry);
    ref.colours = GpuColours(*p.colours);
    pose.geometry = ref.geometry;
    for (int d = 0; d < draws; ++d) {
        render::MeshUniforms pu = u;
        pu.mode[1] = d;
        if (env && d == 1) {
            // render/mesh_uniforms.h kMeshEnv: texMatrix2 = the view rotation's rows (view -> world = its transpose)
            pu.mode[2] |= render::kMeshEnv;
            for (int r = 0; r < 3; ++r) Row4(pu.texMatrix2[r], m_vp.view.m[r][0], m_vp.view.m[r][1], m_vp.view.m[r][2], 0.0f);
        }
        passUniform[d] = list.addMeshUniforms(pu, pose);
    }
    auto emit = [&](int d, uint32_t first, uint32_t count, bool culled) {
        render::DrawState& s = passState[d];
        s.cull = culled ? cullMode : render::CullMode::None;
        ref.firstIndex = first;
        ref.indexCount = count;
        ref.uniform = passUniform[d];
        list.addMeshDraw(s, ref);
        if (st) ++st->kicks;
    };
    if (draws == 1 && render::repeatMeshes && render::meshBatchLimit >= 2 && !skinned && !geo.dynamic && !env && !rgbLightmap &&
        geo.vertices.size() <= 64 && geo.indices.size() <= 384 && p.colours->rgba.size() == geo.vertices.size() &&
        !geo.runs.empty() && geo.runs.front().first == 0) {
        // A small mesh drawn whole (scorch marks, shell cases): the same mesh for the next object in one draw
        uint32_t count = 0;
        bool whole = true;
        for (const IndexRun& r : geo.runs) {
            whole = whole && r.first == count && r.culled == geo.runs.front().culled;
            count += r.count;
        }
        if (whole && count == geo.indices.size()) {
            render::DrawState& s = passState[0];
            s.cull = geo.runs.front().culled ? cullMode : render::CullMode::None;
            ref.firstIndex = 0;
            ref.indexCount = count;
            ref.uniform = passUniform[0];
            if (list.extendMeshDraw(s, ref, RepeatGeometry(geo), RepeatColours(*p.colours), render::meshBatchLimit)) {
                if (st) st->triangles += uint32_t(geo.indices.size() / 3);
                return;
            }
        }
    }
    if (draws == 1) {
        // one pass: consecutive batches of the same culling in one draw
        for (size_t i = 0; i < geo.runs.size();) {
            const IndexRun& r = geo.runs[i];
            uint32_t count = r.count;
            size_t j = i + 1;
            while (j < geo.runs.size() && geo.runs[j].culled == r.culled && geo.runs[j].first == r.first + count)
                count += geo.runs[j++].count;
            if (count) emit(0, r.first, count, r.culled);
            i = j;
        }
    } else {
        // several passes: every pass of a batch before the next batch (the original kicks them per batch)
        for (const IndexRun& r : geo.runs)
            if (r.count)
                for (int d = 0; d < draws; ++d)
                    if (!rgbLightmap || d != 1 || env) emit(d, r.first, r.count, r.culled);
    }
    if (st) st->triangles += uint32_t(geo.indices.size() / 3) * uint32_t(draws - int(rgbLightmap && !env));
}


// PS2VertexRecord::Render 0x408ac8 for a quad list: XBVideo::Update(descriptor, material, 0), then (not orthographic)
// MMI::RenderUsingMaterialStart 0x3e60a8 + MMI::RenderQuadList 0x3e3c40 with the identity world matrix
// (CParticleEffect::RenderSetup's SetMatrices(identity)). The original transforms and clips on the EE and sends GS
// triangles; here the vertices go to the display list homogeneous (the backend clips) with the same colour / fog /
// texture values.
void Scene::RenderQuadList(int material, const ImmediateVertex* v, size_t count, render::DisplayList& list,
                           RenderStats* st, uint32_t colour) {
    RenderImmediatePolygons(material, v, count, true, list, st, colour);
}

void Scene::RenderTriList(int material, const ImmediateVertex* v, size_t count, render::DisplayList& list,
                          RenderStats* st, uint32_t colour) {
    RenderImmediatePolygons(material, v, count, false, list, st, colour);
}

static float ProjectImmediate(const ViewportState& vp, const ImmediateVertex& iv, render::Vertex& o) {
    const float frameX = 2048.0f - render::kFrameWidth / 2.0f, frameY = 2048.0f - render::kFrameHeight / 2.0f;
    const Mat4& vm = vp.view;
    float vv[3];
    for (int k = 0; k < 3; ++k) vv[k] = vm.m[3][k] + vm.m[0][k] * iv.pos.x + vm.m[1][k] * iv.pos.y + vm.m[2][k] * iv.pos.z;
    float clip[4];
    for (int k = 0; k < 4; ++k)
        clip[k] = vp.proj.m[3][k] + vp.proj.m[0][k] * vv[0] + vp.proj.m[1][k] * vv[1] + vp.proj.m[2][k] * vv[2];
    o.x = clip[0] - frameX * clip[3];
    o.y = clip[1] - frameY * clip[3];
    o.z = clip[2] * (1.0f / 16777216.0f);
    o.w = clip[3];
    return vv[2];
}

void Scene::RenderRefraction(const ImmediateVertex* v, size_t count, render::DisplayList& list, RenderStats* st) {
    if (!count || count % 5 || count > 65536) return;
    if (m_capture) return m_capture->add(Snapshot::Refraction, v, count, 0, 0);
    if (m_dirtyTransforms) {
        RenderViewport();
        m_dirtyTransforms = false;
    }
    auto& out = m_batches->immediate;
    auto& indices = m_batches->fanIndices;
    indices.clear();
    if (out.size() < count) out.resize(count);
    for (size_t i = 0; i < count; ++i) {
        auto& o = out[i];
        o = {};
        ProjectImmediate(m_vp, v[i], o);
        o.s = v[i].u;
        o.t = v[i].v;
    }
    for (size_t i = 0; i < count; i += 5) {
        for (unsigned j = 0; j < 4; ++j) {
            indices.push_back(uint16_t(i + j));
            indices.push_back(uint16_t(i + (j + 1) % 4));
            indices.push_back(uint16_t(i + 4));
        }
    }
    render::DrawState s;
    s.wide = true;
    s.texture = render::kSceneColour;
    s.texFunc = render::TexFunc::Decal;
    s.sampler.mag = s.sampler.min = render::Filter::Linear;
    s.sampler.wrapU = s.sampler.wrapV = render::Wrap::Clamp;
    s.depthTest = render::CompareOp::GreaterOrEqual;
    s.colourMask = m_colourMask & 7;  // leave visibility / bloom alpha intact
    const render::VertexCameraScope worldVertices(list, ListCamera(list));
    list.addIndexed(s, out.data(), count, indices.data(), indices.size());
    if (st) ++st->kicks, st->triangles += uint32_t(indices.size() / 3);
}

void Scene::RenderImmediatePolygons(int material, const ImmediateVertex* v, size_t count, bool quads,
                                    render::DisplayList& list, RenderStats* st, uint32_t colour) {
    const size_t polygonSize = quads ? 4 : 3;
    if (material < 0 || size_t(material) >= materials.size() || count < polygonSize) return;
    if (m_capture) {
        m_capture->add(quads ? Snapshot::Quads : Snapshot::Triangles, v, count, material, colour);
        return;
    }
    if (list.hasWorld() && m_snapshot) {
        const int captured = m_snapshot->captureMaterial(*this, material, list);
        if (captured >= 0)
            return m_snapshot->add(quads ? Snapshot::Quads : Snapshot::Triangles, v, count, captured, colour);
        list.finishWorld();
        m_snapshot->restore(*this);
    }
    const SceneMaterial& sm = materials[size_t(material)];
    const Material& m = sm.m;
    // XBVideo::Update: SetDirtyTransforms when the camera changed; SetStateGroup: the material's fog state
    if (m_dirtyTransforms) {
        RenderViewport();
        m_dirtyTransforms = false;
    }
    fog.enable = (m_fogLock >= 0 ? m_fogLock : m.states[RS_FOG]) != 0;
    m_displayFlags = fog.enable ? (m_displayFlags | 0x10) : (m_displayFlags & ~0x10u);
    // InternalUpdate: the shader of the material's XBShader at gfx mode 0 (bucket 6), no point lights
    const int texLayers = std::max(sm.surfaceCount, 1);
    const float layerSun2x[4] = {sun2xColour.x, sun2xColour.y, sun2xColour.z, 1.0f};
    const XbShader* xs = m.shaders.Get(0, 0);
    const ShaderChoice ch = sm.fixedPipeline ? ChooseFixedShader(m, texLayers) : ChooseShader(m, texLayers, xs, layerSun2x);
    const ShaderDef& sd = GetShaderDef(ch.shader);
    if (ch.lights == LightSetup::Ambient1x) m_displayFlags |= 0x102;
    else if (ch.lights != LightSetup::Unlit) m_displayFlags = (m_displayFlags & ~2u) | 0x100;
    // RenderUsingMaterialStart: the first layer's texture (LAYER::Render) and the shader's first blend type
    const int surf = sm.surfaceCount > 0 ? sm.surfaces[0] : -1;
    const SceneTexture* tex =
        surf >= 0 && size_t(surf) < textures.size() && textures[size_t(surf)].id ? &textures[size_t(surf)] : nullptr;
    const uint16_t layerFlags = 0x106;
    const float alphaRef = m.states[RS_ALPHATEST] ? float(m.states[RS_ALPHAREF]) / 255.0f : 0.0f;
    render::DrawState s = render::Display::defaults();
    s.wide = true;
    s.colourMask = m_colourMask;
    s.depthWrite = m.states[RS_ZWRITE] != 0;
    const PassBlend pb = BlendTypeState(sd.blend[0], alphaRef, 1.0f, true);
    s.blend = pb.blend;
    if (pb.known) {
        s.alphaTest = pb.alphaTest;
        s.alphaRef = pb.alphaRef;
        s.alphaFail = pb.alphaFail;
        s.depthTest = pb.depthTest;
    }
    s.blend.enable = (layerFlags & kLayerAlphaBlend) != 0;
    if (tex) {
        s.texture = tex->id;
        LayerTexture(tex->sampling, layerFlags, &s);
    }
    // RenderQuadList: fog only with DISPLAY+0x88 bit 4 and the viewport's fog flag (DAT_0070fcbc)
    const bool fogOn = (m_displayFlags & 0x10) != 0 && fog.viewportFog;
    s.fog = fogOn;
    {
        const uint8_t b[3] = {uint8_t(fog.colour >> 16), uint8_t(fog.colour >> 8), uint8_t(fog.colour)};
        for (int k = 0; k < 3; ++k) s.fogColour[k] = uint8_t(int(float(b[k]) / 255.0f * 255.0f));
    }
    // the colour factors: the layer colour x MMI::gColorStack (the material colour x ZeroVideo +0x124, byte by byte
    // / 65025) x 128 / 255 (0x3f008081); untextured: (1, 1, 1, 128 / 255)
    float kc;
    {
        const uint32_t kb = 0x37810183u;
        std::memcpy(&kc, &kb, 4);
    }
    float half;
    {
        const uint32_t hb = 0x3f008081u;
        std::memcpy(&half, &hb, 4);
    }
    const uint32_t mc = m.desc.colour;
    float f[4];
    for (int k = 0; k < 4; ++k) {
        const int sh = k == 0 ? 0 : k == 1 ? 8 : k == 2 ? 16 : 24;
        const float stack = float(int((mc >> sh & 0xff) * (colour >> sh & 0xff))) * kc;
        f[k] = ch.layerColour[k] * stack;
        f[k] = (tex || k == 3) ? f[k] * half : f[k];
    }
    auto& out = m_batches->immediate;
    const size_t polygons = count / polygonSize;
    const size_t stride = quads ? 6 : 3;
    const size_t vertices = polygons * stride;
    if (out.size() < vertices) out.resize(vertices);
    // RenderQuadList (0x3e3c40) expands each quad to 012, 123. Split
    // large particle lists at polygon boundaries, leaving material
    // selection and the single depth-ordered draw on the caller.
    auto project = [&](size_t begin, size_t end) {
        for (size_t polygon = begin; polygon < end; ++polygon) {
            const size_t i = polygon * polygonSize;
            auto* q = out.data() + polygon * stride;
            for (size_t j = 0; j < polygonSize; ++j) {
                const ImmediateVertex& iv = v[i + j];
                render::Vertex& o = q[j];
                const float depth = ProjectImmediate(m_vp, iv, o);
                // lane k of the factors times the colour word's bytes 2, 1, 0, 3 (R G B A), truncated to the GS byte
                const uint32_t c = iv.colour;
                o.r = uint8_t(int(f[0] * float(c >> 16 & 0xff)) & 0xff);
                o.g = uint8_t(int(f[1] * float(c >> 8 & 0xff)) & 0xff);
                o.b = uint8_t(int(f[2] * float(c & 0xff)) & 0xff);
                o.a = uint8_t(int(f[3] * float(c >> 24 & 0xff)) & 0xff);
                o.s = iv.u, o.t = iv.v, o.q = 1.0f;
                o.fog = 0xff;
                if (fogOn) {
                    const int fv = int(m_vp.fog.x * depth + m_vp.fog.y);
                    o.fog = uint8_t(fv < 0 ? 0 : (fv < 0x100 ? fv : 0xff));
                }
            }
            if (quads) {
                q[5] = q[3];
                q[4] = q[2];
                q[3] = q[1];
            }
        }
    };
    const unsigned lanes = std::min<size_t>(bucketLanes(), count / 128);
    if (lanes > 1) {
        render::parallel(lanes, [&](unsigned lane) {
            project(polygons * lane / lanes, polygons * (lane + 1) / lanes);
        }, m_recorder);
    } else project(0, polygons);
    const render::VertexCameraScope worldVertices(list, ListCamera(list));  // (projected with m_vp)
    list.add(s, render::PrimType::Triangles, out.data(), vertices);
    if (st) ++st->kicks, st->triangles += uint32_t(vertices / 3);
}

void Scene::RenderLineList(const ImmediateVertex* v, size_t count, bool noZ, render::DisplayList& list,
                           RenderStats* st) {
    if (count < 2) return;
    if (m_capture) return m_capture->add(Snapshot::Lines, v, count, int(noZ), 0);
    // FUN_0042e8e0 / FUN_0042e9f8: ZeroStateGroup::Create(0x70 / 0xf0, {13 = 1, 14 = 5, 15 = 6, 20 = 0, 36 = 0, 2 = 1})
    const StatePair base[] = {{RS_ALPHABLEND, 1}, {RS_SRCBLEND, 5}, {RS_DESTBLEND, 6}, {RS_FOG, 0}, {36, 0}, {RS_CULL, 1}};
    const RenderStates rs = EffectiveStates(noZ ? 0xf0 : 0x70, base, int(sizeof base / sizeof base[0]));
    if (m_dirtyTransforms) {
        RenderViewport();
        m_dirtyTransforms = false;
    }
    render::DrawState s = render::Display::defaults();
    s.wide = true;
    s.colourMask = m_colourMask;
    s.depthWrite = rs.v[RS_ZWRITE] != 0;
    // LineMtl keeps the Z test on (ZENABLE stays at its default): a world line such as a tracer is hidden by the
    // walls in front of it. The flag 0x80 only turns the Z write off.
    if (!noZ) s.depthTest = render::CompareOp::GreaterOrEqual;
    s.blend.enable = rs.v[RS_ALPHABLEND] != 0;
    s.blend.src = render::BlendFactor::SrcAlpha;
    s.blend.dst = render::BlendFactor::OneMinusSrcAlpha;
    const float frameX = 2048.0f - render::kFrameWidth / 2.0f, frameY = 2048.0f - render::kFrameHeight / 2.0f;
    auto& out = m_batches->immediate;
    out.clear();
    out.reserve(count * 3);
    // half the width in output pixels (one frame row, at least one pixel)
    const float half = (m_rowPixels < 1.0f ? 1.0f : m_rowPixels) * 0.5f;
    for (size_t i = 0; i + 1 < count; i += 2) {
        float clip[2][4];
        for (int j = 0; j < 2; ++j) {
            const ImmediateVertex& iv = v[i + size_t(j)];
            const Mat4& vm = m_vp.view;
            float vv[3];
            for (int k = 0; k < 3; ++k) vv[k] = vm.m[3][k] + vm.m[0][k] * iv.pos.x + vm.m[1][k] * iv.pos.y + vm.m[2][k] * iv.pos.z;
            for (int k = 0; k < 4; ++k)
                clip[j][k] = m_vp.proj.m[3][k] + m_vp.proj.m[0][k] * vv[0] + m_vp.proj.m[1][k] * vv[1] + m_vp.proj.m[2][k] * vv[2];
        }
        // the part in front of the camera (w > a small epsilon), colours interpolated with it
        uint32_t col[2] = {v[i].colour, v[i + 1].colour};
        const float eps = 1e-3f;
        if (clip[0][3] <= eps && clip[1][3] <= eps) continue;
        for (int j = 0; j < 2; ++j) {
            if (clip[j][3] > eps) continue;
            const float t = (eps - clip[j][3]) / (clip[1 - j][3] - clip[j][3]);
            for (int k = 0; k < 4; ++k) clip[j][k] += (clip[1 - j][k] - clip[j][k]) * t;
            uint32_t c = 0;
            for (int b = 0; b < 32; b += 8) {
                const float a = float(col[j] >> b & 0xff), o = float(col[1 - j] >> b & 0xff);
                c |= uint32_t(int(a + (o - a) * t) & 0xff) << b;
            }
            col[j] = c;
        }
        // the segment's direction in output pixels, its normal back in frame units per w
        const float dx = (clip[1][0] / clip[1][3] - clip[0][0] / clip[0][3]) * m_scaleX;
        const float dy = (clip[1][1] / clip[1][3] - clip[0][1] / clip[0][3]) * m_rowPixels;
        const float len = std::sqrt(dx * dx + dy * dy);
        const float nx = len > 0.0f ? -dy / len * half / m_scaleX : half / m_scaleX;
        const float ny = len > 0.0f ? dx / len * half / m_rowPixels : 0.0f;
        render::Vertex q[4];
        for (int c = 0; c < 4; ++c) {
            const int j = c >> 1;
            const float side = (c & 1) ? -1.0f : 1.0f;
            const float* cl = clip[j];
            render::Vertex& o = q[c];
            o.x = cl[0] + nx * side * cl[3] - frameX * cl[3];
            o.y = cl[1] + ny * side * cl[3] - frameY * cl[3];
            o.z = cl[2] * (1.0f / 16777216.0f);
            o.w = cl[3];
            o.r = uint8_t(col[j] >> 16), o.g = uint8_t(col[j] >> 8), o.b = uint8_t(col[j]);
            o.a = uint8_t(int(float(col[j] >> 24 & 0xff) * 0.5019608f) & 0xff);
        }
        const int tri[6] = {0, 1, 2, 1, 3, 2};
        for (int t : tri) out.push_back(q[t]);
    }
    if (out.empty()) return;
    const render::VertexCameraScope worldVertices(list, ListCamera(list));  // (projected with m_vp)
    list.add(s, render::PrimType::Triangles, out.data(), out.size());
    if (st) ++st->kicks;
}

void Scene::RenderPointList(const ImmediateVertex* v, size_t count, render::DisplayList& list, RenderStats* st) {
    if (count == 0) return;
    if (m_capture) return m_capture->add(Snapshot::Points, v, count, 0, 0);
    // the line list's state group without the Z write (0xf0): alpha blended, Z tested, no fog
    const StatePair base[] = {{RS_ALPHABLEND, 1}, {RS_SRCBLEND, 5}, {RS_DESTBLEND, 6}, {RS_FOG, 0}, {36, 0}, {RS_CULL, 1}};
    const RenderStates rs = EffectiveStates(0xf0, base, int(sizeof base / sizeof base[0]));
    if (m_dirtyTransforms) {
        RenderViewport();
        m_dirtyTransforms = false;
    }
    render::DrawState s = render::Display::defaults();
    s.wide = true;
    s.colourMask = m_colourMask;
    s.depthWrite = rs.v[RS_ZWRITE] != 0;
    s.depthTest = render::CompareOp::GreaterOrEqual;
    s.blend.enable = rs.v[RS_ALPHABLEND] != 0;
    s.blend.src = render::BlendFactor::SrcAlpha;
    s.blend.dst = render::BlendFactor::OneMinusSrcAlpha;
    const float frameX = 2048.0f - render::kFrameWidth / 2.0f, frameY = 2048.0f - render::kFrameHeight / 2.0f;
    auto& out = m_batches->immediate;
    out.clear();
    out.reserve(count * 6);
    // a square one frame row on each side (at least one output pixel), like RenderLineList's width
    const float side = m_rowPixels < 1.0f ? 1.0f : m_rowPixels;
    const float hx = side * 0.5f / m_scaleX, hy = side * 0.5f / m_rowPixels;
    const Mat4& vm = m_vp.view;
    for (size_t i = 0; i < count; ++i) {
        const ImmediateVertex& iv = v[i];
        float vv[3], cl[4];
        for (int k = 0; k < 3; ++k) vv[k] = vm.m[3][k] + vm.m[0][k] * iv.pos.x + vm.m[1][k] * iv.pos.y + vm.m[2][k] * iv.pos.z;
        for (int k = 0; k < 4; ++k)
            cl[k] = m_vp.proj.m[3][k] + m_vp.proj.m[0][k] * vv[0] + m_vp.proj.m[1][k] * vv[1] + m_vp.proj.m[2][k] * vv[2];
        if (cl[3] <= 1e-3f) continue;
        render::Vertex q[4];
        for (int c = 0; c < 4; ++c) {
            render::Vertex& o = q[c];
            const float sx = (c & 1) ? -1.0f : 1.0f, sy = (c & 2) ? -1.0f : 1.0f;
            o.x = cl[0] + hx * sx * cl[3] - frameX * cl[3];
            o.y = cl[1] + hy * sy * cl[3] - frameY * cl[3];
            o.z = cl[2] * (1.0f / 16777216.0f);
            o.w = cl[3];
            o.r = uint8_t(iv.colour >> 16), o.g = uint8_t(iv.colour >> 8), o.b = uint8_t(iv.colour);
            o.a = uint8_t(int(float(iv.colour >> 24 & 0xff) * 0.5019608f) & 0xff);
        }
        const int tri[6] = {0, 1, 2, 1, 3, 2};
        for (int t : tri) out.push_back(q[t]);
    }
    if (out.empty()) return;
    const render::VertexCameraScope worldVertices(list, ListCamera(list));  // (projected with m_vp)
    list.add(s, render::PrimType::Triangles, out.data(), out.size());
    if (st) ++st->kicks;
}

void Scene::RenderColourStrip(const ImmediateVertex* v, size_t count, uint8_t b5c, const StatePair* base,
                              int baseCount, render::DisplayList& list, RenderStats* st) {
    if (count < 3) return;
    if (m_capture) {
        const int index = int(m_capture->strips.size());
        auto& strip = m_capture->strips.emplace_back();
        strip.flags = b5c;
        if (baseCount > 0) strip.states.assign(base, base + baseCount);
        return m_capture->add(Snapshot::ColourStrip, v, count, index, 0);
    }
    const RenderStates rs = EffectiveStates(b5c, base, baseCount);
    if (m_dirtyTransforms) {
        RenderViewport();
        m_dirtyTransforms = false;
    }
    render::DrawState s = render::Display::defaults();
    s.wide = true;
    s.colourMask = m_colourMask;
    s.depthWrite = rs.v[RS_ZWRITE] != 0;
    if (rs.v[RS_ZENABLE]) s.depthTest = render::CompareOp::GreaterOrEqual;
    s.blend.enable = rs.v[RS_ALPHABLEND] != 0;
    s.blend.src = render::BlendFactor::SrcAlpha;
    s.blend.dst = render::BlendFactor::OneMinusSrcAlpha;
    // SetStateGroup: the group's fog state becomes g_FogEnable; RenderTriStrip fogs with it and the viewport's flag
    fog.enable = (m_fogLock >= 0 ? m_fogLock : rs.v[RS_FOG]) != 0;
    m_displayFlags = fog.enable ? (m_displayFlags | 0x10) : (m_displayFlags & ~0x10u);
    const bool fogOn = (m_displayFlags & 0x10) != 0 && fog.viewportFog;
    s.fog = fogOn;
    for (int k = 0; k < 3; ++k) s.fogColour[k] = uint8_t(fog.colour >> (16 - 8 * k));
    const float frameX = 2048.0f - render::kFrameWidth / 2.0f, frameY = 2048.0f - render::kFrameHeight / 2.0f;
    std::vector<render::Vertex> q(count);
    for (size_t i = 0; i < count; ++i) {
        const ImmediateVertex& iv = v[i];
        const Mat4& vm = m_vp.view;
        float vv[3];
        for (int k = 0; k < 3; ++k) vv[k] = vm.m[3][k] + vm.m[0][k] * iv.pos.x + vm.m[1][k] * iv.pos.y + vm.m[2][k] * iv.pos.z;
        float clip[4];
        for (int k = 0; k < 4; ++k)
            clip[k] = m_vp.proj.m[3][k] + m_vp.proj.m[0][k] * vv[0] + m_vp.proj.m[1][k] * vv[1] + m_vp.proj.m[2][k] * vv[2];
        render::Vertex& o = q[i];
        o.x = clip[0] - frameX * clip[3];
        o.y = clip[1] - frameY * clip[3];
        o.z = clip[2] * (1.0f / 16777216.0f);
        o.w = clip[3];
        const uint32_t c = iv.colour;
        o.r = uint8_t(c >> 16), o.g = uint8_t(c >> 8), o.b = uint8_t(c);
        o.a = uint8_t(int(float(c >> 24 & 0xff) * 0.5019608f) & 0xff);
        o.s = o.t = 0.0f, o.q = 1.0f;
        if (fogOn) {
            const int fv = int(m_vp.fog.x * vv[2] + m_vp.fog.y);
            o.fog = uint8_t(fv < 0 ? 0 : (fv < 0x100 ? fv : 0xff));
        }
    }
    // the strip as a triangle list (every triangle of the strip; the cull state is off for this material)
    auto& out = m_batches->immediate;
    out.clear();
    out.reserve((count - 2) * 3);
    for (size_t i = 0; i + 2 < count; ++i) {
        out.push_back(q[i]);
        out.push_back(q[i + 1]);
        out.push_back(q[i + 2]);
    }
    const render::VertexCameraScope worldVertices(list, ListCamera(list));  // (projected with m_vp)
    list.add(s, render::PrimType::Triangles, out.data(), out.size());
    if (st) ++st->kicks, st->triangles += uint32_t(out.size() / 3);
}

}  // namespace fsw::scene

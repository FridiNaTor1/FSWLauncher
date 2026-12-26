#include "platform/frame_profile.h"
#include "platform/prefetch.h"
#include "scene/scene.h"
#include "scene/rigid_layout.h"
#include "render/stereo.h"
#include "render/workers.h"
#include "render/mesh_batch.h"
#include "render/lightmap_merge.h"
#include "render/mesh_indices.h"

#include <algorithm>
#include <iterator>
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

void Scene::JoinVertices() {
    // A geometry with the colours of all its instances
    struct Shared {
        std::vector<std::shared_ptr<const MeshColours>> colours;
        std::shared_ptr<const MeshGeometry> geometry;  // the joined one, with its colours in the same order
        std::vector<std::shared_ptr<const MeshColours>> joined;
    };
    std::unordered_map<const MeshGeometry*, Shared> all;
    const auto each = [&](auto&& f) {
        for (Mesh& mesh : meshes)
            for (Primitive& p : mesh.prims)
                if (p.geometry && p.colours && !p.geometry->dynamic) f(p);
    };
    each([&](Primitive& p) {
        auto& of = all[p.geometry.get()].colours;
        if (std::find(of.begin(), of.end(), p.colours) == of.end()) of.push_back(p.colours);
    });
    each([&](Primitive& p) {
        const auto at = all.find(p.geometry.get());
        if (at == all.end()) return;  // (a joined one)
        Shared& s = at->second;
        if (!s.geometry) {
            auto g = std::make_shared<MeshGeometry>();
            g->skinned = p.geometry->skinned;
            g->vertices = p.geometry->vertices;
            g->indices = p.geometry->indices;
            std::vector<std::vector<uint32_t>*> streams;
            for (const auto& c : s.colours) {
                auto joined = std::make_shared<MeshColours>();
                joined->rgba = c->rgba;
                streams.push_back(&joined->rgba);
                s.joined.push_back(std::move(joined));
            }
            if (render::CompactMeshVertices(g->vertices, streams, g->indices) && g->vertices.size() < p.geometry->vertices.size()) {
                g->vertices.shrink_to_fit();
                for (auto* c : streams) c->shrink_to_fit();
                g->runs = p.geometry->runs;
                g->bounds = p.geometry->bounds;
                g->parts = p.geometry->parts;
                g->reach = p.geometry->reach;
                s.geometry = std::move(g);
            } else {
                s.geometry = p.geometry, s.joined = s.colours;
            }
        }
        const size_t k = size_t(std::find(s.colours.begin(), s.colours.end(), p.colours) - s.colours.begin());
        p.geometry = s.geometry, p.colours = s.joined[k];
    });
    TablesChanged();
}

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

void MeshGeometry::measureReach(const Mat4* bind, size_t bones) const {
    reach.clear();
    if (!skinned || dynamic || vertices.empty()) return;
    std::vector<float> far(bones, 0.f);
    for (const auto& v : vertices) {
        const unsigned shares = (v.flags >> 8) & 3;
        if (!shares) return;
        for (unsigned k = 0; k < shares; ++k) {
            const size_t bone = v.bones[k];
            if (bone >= bones) return;
            const Vec3 p = TransformPoint({v.pos[0], v.pos[1], v.pos[2]}, bind[bone]);
            far[bone] = std::max(far[bone], std::sqrt(Dot(p, p)));
        }
    }
    reach = std::move(far);
}

bool SkinBox(const std::vector<Node>& nodes, const Node& n, const Mesh& mesh, const MeshGeometry& g, OcclusionBuffer::Box* box) {
    return SkinBox(nodes, n, g.reach, mesh.palette && g.parts.empty(), box);
}

bool SkinBox(const std::vector<Node>& nodes, const Node& n, const std::vector<float>& reach, bool shared, OcclusionBuffer::Box* box) {
    if (reach.empty() || !n.skinMatrices.empty() || reach.size() > n.bones.size()) return false;
    Vec3 low{1e9f, 1e9f, 1e9f}, high{-1e9f, -1e9f, -1e9f};
    for (size_t i = 0; i < reach.size(); ++i) {
        if (reach[i] <= 0) continue;
        const int bone = n.bones[i];
        if (size_t(bone) >= nodes.size() || nodes[size_t(bone)].dirty) return false;
        // (SkinMatrices puts a hidden part on one point, which stretches a triangle it shares with another part)
        if (shared && (nodes[size_t(bone)].flags & 2)) return false;
        const Mat4& world = nodes[size_t(bone)].world;
        const Vec3 x = world.Row(0), y = world.Row(1), z = world.Row(2), at = world.Translation();
        const float r = reach[i] * std::sqrt(std::max({Dot(x, x), Dot(y, y), Dot(z, z)})) + .01f;
        low = {std::min(low.x, at.x - r), std::min(low.y, at.y - r), std::min(low.z, at.z - r)};
        high = {std::max(high.x, at.x + r), std::max(high.y, at.y + r), std::max(high.z, at.z + r)};
    }
    if (!(low.x <= high.x)) return false;
    const Vec3 half = (high - low) * .5f;
    *box = {};
    box->centre = (high + low) * .5f;
    box->axis[0].x = half.x, box->axis[1].y = half.y, box->axis[2].z = half.z;
    return true;
}

// ZeroSphere::VisibilityTest (0x426ef8) admits whole trees. Test the
// individual rigid pieces against the actual draw viewport as well.
struct DrawPlanes {
    struct Plane { Vec3 normal; float offset; } planes[4];

    void set(const ViewportState& vp, float hExtend, float vExtend) {
        // XBVideo::SetProjMatrix 0x404198 includes overscan, zoom and
        // jitter. Keep a frame pixel for subpixel rounding at the edges.
        const auto& p = vp.proj.m;
        for (int i = 0; i < 4; ++i) {
            const int k = i / 2;
            const float side = i % 2 ? -1.f : 1.f;
            const float limit = (k ? render::kFrameHeight * vExtend : render::kFrameWidth * hExtend) * .5f + 1.f;
            const Vec3 axis{side * p[0][k], side * p[1][k], limit + side * (p[2][k] - 2048.f)};
            planes[i] = {{Dot(vp.view.Row(0), axis), Dot(vp.view.Row(1), axis), Dot(vp.view.Row(2), axis)},
                         Dot(vp.view.Translation(), axis) + side * p[3][k]};
        }
    }
    bool outside(const MeshGeometry::Bounds& box, const Mat4& world) const {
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
        if (!planes.outside(g.parts[i], world)) return false;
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
        bool skinned = false, bones = false;  // drawn with its bones; vertices that have any (a format of their own)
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
    std::vector<uint8_t> lit;  // per mesh while visiting: a primitive may hold its own set
    DrawPlanes planes;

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
    // A record stays where it is. A mesh that can look the same in the next view keeps its own (previous), so what
    // the camera has seen once needs no second preparation. Skins and other things that change with every view share
    // the records in `passing`, the same ones each time: among the kept ones they would push out a wall per soldier.
    static constexpr size_t keptLimit = 4096;
    struct Turn {
        uint32_t view = 0, span = 0;  // the last view that drew the record, the last span that expects it
    };
    std::vector<Turn> turns;
    std::vector<uint32_t> passing;
    std::vector<std::vector<uint32_t>> previous;
    size_t passed = 0, kept = 0;
    uint32_t view = 1, expecting = 0, ordinal = 0;

    uint32_t lookup(int node, int prim) const {
        if (size_t(node) >= previous.size()) return UINT32_MAX;
        const auto& prims = previous[size_t(node)];
        return size_t(prim) < prims.size() ? prims[size_t(prim)] : UINT32_MAX;
    }

    uint32_t add() {
        objects.emplace_back();
        uniforms->emplace_back();
        materials.emplace_back();
        turns.emplace_back();
        return uint32_t(objects.size() - 1);
    }
    // The record for a new draw. `keep`: it may be kept, and on return whether it is.
    uint32_t claim(render::PoseId pose, bool& keep) {
        uint32_t index = keep ? lookup(pose.node, pose.primitive) : UINT32_MAX;
        if (index != UINT32_MAX) keep = turns[index].view != view;  // not when this view has the same mesh twice
        else if (keep && (keep = kept < keptLimit)) {
            ++kept;
            index = add();
            if (previous.size() <= size_t(pose.node)) previous.resize(size_t(pose.node) + 1);
            auto& prims = previous[size_t(pose.node)];
            if (prims.size() <= size_t(pose.primitive)) prims.resize(size_t(pose.primitive) + 1, UINT32_MAX);
            prims[size_t(pose.primitive)] = index;
        }
        if (!keep) {
            if (passed == passing.size()) passing.push_back(add());
            index = passing[passed++];
        }
        turns[index].view = view;
        return index;
    }

    std::vector<Range> ranges, reordered;
    // One retained permutation per span between ordering barriers. Validate
    // against this view's keys before reusing it, even on a cache hit.
    std::vector<uint32_t> permutation;
    std::vector<size_t> spanSizes;
    size_t span = 0, offset = 0;

    // For a bounded transform window (meshBatchLimit). CPU-side sources may
    // share geometry and have distinct colour streams. Keep one device copy
    // per visible group, shared across all its layers. The transform selector
    // goes into spare flag bits. Keeping the transform in the shader preserves
    // model-space lighting and pose interpolation.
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
    // Each immutable range keeps its original offset until level teardown.
    // A visibility change can split a draw into subranges but never has to
    // repack the other objects.
    struct Slice {
        const Packed* owner;
        unsigned slot, index;
    };
    std::unordered_multimap<const MeshGeometry*, Slice> slices;

    // References survive unordered container growth. evictRegroups clears
    // the hints with the slices it drops.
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
            entry.used = tick;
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
        packed->used = tick;
        packed->sources.reserve(end - first);
        auto& ref = packed->ref;
        std::vector<uint8_t> colours(vertices * 4);
        std::vector<render::RigidMeshPart> parts;
        const bool direct = render::streamRigidBatches;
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
        unsigned offset = 0, slot = 0;
        for (const auto& src : packed->sources) {
            if (!findSlice(first + slot)) slices.emplace(src.geometry.get(), Slice{packed.get(), slot, offset});
            ++slot;
            offset += src.count;
        }
        cache.emplace(key, std::move(packed));
        return ref;
    }

    // The objects of one state for one draw, each by its own mesh: nothing is copied when one appears, goes or changes
    // its level of detail.
    std::vector<render::MeshPart> parts;
    std::vector<uint32_t> numbers;  // boxOf the ranges of a run that is drawn one by one
    Ref together(size_t first, size_t end, render::DisplayList& list) {
        Ref ref;
        for (size_t i = first; i < end; ++i) {
            const auto& r = ranges[i];
            const auto& p = *objects[r.object].source;
            const auto& part = parts.emplace_back(GpuGeometry(*p.geometry), GpuColours(*p.colours), r.first, r.count);
            if (!part.geometry || !part.colours) return parts.clear(), Ref{};
            ref.indexCount += r.count;
        }
        for (size_t i = first; i < end; ++i) parts[i - first].boxed = boxOf(ranges[i].object, list);
        ref.geometry = parts.front().geometry;
        ref.colours = parts.front().colours;
        ref.parts = list.addMeshParts(parts);
        return ref;
    }

    // Its number among the list's objects with a box (DisplayList::boxed), 0: none is known or nobody asks
    uint32_t boxOf(uint32_t object, render::DisplayList& list);
    // Where the objects that move stood in the last list and in the one before, by node and primitive
    struct Stood {
        struct Place { uint64_t tick = ~0ull; render::WorldBox box; Mat4 world; render::LightColumn column; } now, before;
    };
    std::unordered_map<uint64_t, Stood> stood;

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
    // The level's meshes that never move, while a list is made that asks for boxes
    Scene* scene = nullptr;
    Occluders* fixed = nullptr;

    // The box of a skinned shadow volume for BoxedObject (`number`: DisplayList::addVolume)
    uint32_t boxOf(const ShadowJob& volume, uint32_t number, render::DisplayList& list);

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
        const auto& p = scene.meshes[size_t(it.mesh)].prims[size_t(it.prim)];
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
        const Primitive& p = scene.meshes[size_t(it.mesh)].prims[size_t(it.prim)];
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
        ref.boxed = boxOf(index, list);
        o.pose.geometry = ref.geometry;
        ref.uniform = list.addBatchUniforms(uniforms, index, 0, 0, o.pose, o.revision);
        list.addMeshDraw(materials[index].pass[0], ref);
    }

    bool accept(const Hit& hit, RenderStats* st, render::DisplayList& list) {
        const auto index = hit.range.object;
        if (index == UINT32_MAX || turns[index].view == view) return false;
        turns[index].view = view;
        if (objects[index].key.write) {
            ranges.push_back(hit.range);
            ranges.back().ordinal = ordinal;
        } else emitOrdered(index, list);
        ++ordinal;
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

    // Set for a Snapshot's view, which draws on the world builder. Its
    // transforms are resolved, and Snapshot::copyItems has noted which
    // buckets hold only drawable meshes: those can be prepared whole,
    // even after a sort, without walking the nodes a second time.
    bool recorderView = false;

    // A node can be submitted more than once. Only one helper may
    // update a given slot, and no helper may touch an earlier draw.
    std::vector<size_t> slots;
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
        ++expecting;
        for (size_t i = first; i < end; ++i) {
            const auto index = lookup(items[i].node, items[i].prim);
            auto& slot = slots[i - first];
            slot = size_t(-1);
            if (index == UINT32_MAX || turns[index].view == view || turns[index].span == expecting) continue;
            turns[index].span = expecting;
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
        // (not a second time in one view: the first draw still needs its row)
        const auto index = lookup(it.node, it.prim);
        if (index == UINT32_MAX || turns[index].view == view) return nullptr;
        if (!(job.checked == index ? job.match : matches(index, it, p, job))) return nullptr;
        auto& o = objects[index];
        if (o.flags != flags) return nullptr;
        o.source = &p;
        o.pose = pose;
        turns[index].view = view;
        if (o.key.write) ranges.push_back({index, o.first, o.count, o.face, ordinal});
        else emitOrdered(index, list);
        ++ordinal;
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
        ++view;
        passed = ordinal = 0;
        span = offset = group = 0;
        ++tick;
        evictRegroups(regroupBudget);
        if (tick % 256 == 0) std::erase_if(stood, [&](const auto& s) { return s.second.now.tick + 1 < tick; });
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
        // (A submission with a matrix of its own is one of many of the same node: marks, shell cases.)
        bool keep = key && pose.stable && oneRange(p, cull);
        const auto index = append(p, pose, u, states, count, cull, keep);
        if (key && ranges.size() == start + 1) {
            auto& o = objects[index];
            o.first = ranges.back().first;
            o.count = ranges.back().count;
            o.face = ranges.back().cull;
            o.key = *key;
            if (keep) {
                o.cached = p.geometry;
                o.address = p.geometry.get();
                o.fixed = *input;
                o.flags = flags;
                o.stable = true;
                if (index < changed.size()) changed[index] = 1;
            }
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

    // Do its runs make one range (append)?
    static bool oneRange(const Primitive& p, render::CullMode cull) {
        const IndexRun* last = nullptr;
        for (const auto& run : p.geometry->runs) {
            if (!run.count) continue;
            if (last && (last->first + last->count != run.first ||
                         (last->culled != run.culled && cull != render::CullMode::None))) return false;
            last = &run;
        }
        return last;
    }

    // Returns the record; `keep` as for claim.
    uint32_t append(const Primitive& p, render::PoseId pose, const Uniform& u, const State* states,
                    int count, render::CullMode cull, bool& keep) {
        using namespace render;
        const auto index = claim(pose, keep);
        auto& o = objects[index];
        o.stable = false;
        o.memo.state = 0;
        o.revision = 0;
        o.source = &p;
        o.pose = pose;
        (*uniforms)[index] = u;
        materials[index].count = count;
        materials[index].skinned = (u.mode[2] & kMeshSkinned) != 0;
        materials[index].bones = p.geometry->skinned;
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
            ranges.push_back({index, run.first, run.count, face, ordinal});
        }
        ++ordinal;
        return index;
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
                if (render::meshBatchLimit ? end - first >= render::meshBatchLimit || material.skinned || m.skinned
                                           : m.bones != material.bones) break;
                if (r.cull != head.cull || !sameState(m, material)) break;
                ++end;
            }
            Ref merged;
            unsigned base = 0;
            parts.clear();
            if (render::meshBatchLimit) merged = resident(first, end, base);
            else if (render::indexedMeshTransforms && end - first > 1) merged = together(first, end, list);
            const bool share = render::shareLightmapUniforms && material.count == 3 &&
                               (merged.geometry || end == first + 1) &&
                               (*uniforms)[head.object].mode[0] == render::kMeshLightmap;
            Ref basePass;
            numbers.clear();
            if (!merged.geometry)
                for (size_t i = first; i < end; ++i) numbers.push_back(boxOf(ranges[i].object, list));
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
                        ref.boxed = numbers[i - first];
                    }
                    o.pose.geometry = parts.empty() ? ref.geometry : parts[i - first].geometry;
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
    // What a set of copied nodes and meshes has of the live scene. Most of a view is what it was: only a world
    // resolved again and a mesh not copied since the tables changed are copied.
    struct Held {
        std::vector<uint32_t> worlds;  // Scene::m_worldVersions of the copies
        enum : uint8_t { Copied = 1, Posed = 2 };  // Posed: a primitive of it needs the node's skeleton
        std::vector<uint8_t> meshes;
        std::vector<int> dynamic;      // meshes to copy each time: their geometry changes in place
        uint64_t tables = 0;           // Scene::m_tables at the copies
    } held;
    std::vector<int> posed;            // the nodes with a skeleton
    std::vector<uint8_t> seenNodes, seenMaterials, seenLights;
    std::vector<uint16_t> lights;      // the lighting sets the items name
    uint64_t tables = 0;               // as Held::tables, for the materials and textures
    std::vector<uint8_t> heldMaterials;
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
        view.m_dynWorld.push_back({src.World(it.node)});
        if (it.lighting < view.lightingSets.size() && it.lighting < src.lightingSets.size())
            view.lightingSets[it.lighting] = src.lightingSets[it.lighting];
        it.node = it.mesh = 0;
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

    // The nodes and meshes that `from` has submitted or visited (null: none) into `nodes` / `meshes` (the view's own, or
    // the staged pair filled while the builder still reads the view: stage below).
    void copyItems(Scene& src, const Scene* from, std::vector<Node>& nodes, std::vector<Mesh>& meshes, Held& held) {
        const size_t had = nodes.size();
        if (nodes.capacity() < src.nodes.size()) nodes.reserve(src.nodes.capacity());  // (ReserveNodes)
        nodes.resize(src.nodes.size());
        for (size_t i = had; i < nodes.size(); ++i) nodes[i].dirty = false;
        held.worlds.resize(src.nodes.size());
        src.m_worldVersions.resize(src.nodes.size());
        meshes.resize(src.meshes.size());
        if (held.tables != src.m_tables) held.meshes.clear();
        held.tables = src.m_tables;
        held.meshes.resize(src.meshes.size());
        for (int mesh : held.dynamic)
            if (size_t(mesh) < held.meshes.size()) held.meshes[size_t(mesh)] = 0;
        held.dynamic.clear();
        seenMaterials.assign(src.materials.size(), 0);
        lights.clear();
        seenLights.assign(src.lightingSets.size(), 0);
        posed.clear();
        const uint32_t* const versions = src.m_worldVersions.data();
        // `live`'s world is resolved
        auto copyWorld = [&](int node) {
            if (held.worlds[size_t(node)] == versions[node]) return;
            held.worlds[size_t(node)] = versions[node];
            nodes[size_t(node)].world = src.nodes[size_t(node)].world;
        };
        auto useLights = [&](uint16_t set) {
            if (set < seenLights.size() && !std::exchange(seenLights[set], uint8_t(1))) lights.push_back(set);
        };
        useLights(0);
        // True when the node's skeleton is needed too
        auto useMesh = [&](int mesh) {
            auto& state = held.meshes[size_t(mesh)];
            if (!state) {
                state = Held::Copied;
                auto& copy = meshes[size_t(mesh)];
                if (copyMesh(src.meshes[size_t(mesh)], copy)) held.dynamic.push_back(mesh);
                for (const auto& p : copy.prims)
                    if (p.kind != PrimitiveKind::Static) state |= Held::Posed;
            }
            return (state & Held::Posed) != 0;
        };
        if (from) {
            for (const auto& bucket : from->m_buckets) {
                for (const auto& it : bucket) {
                    if (it.callback >= 0) continue;
                    useLights(it.lighting);
                    useMesh(it.mesh);
                    // A dynamic instance has its own world matrix.
                    if (it.posed) {
                        if (posed.empty() || posed.back() != it.node) posed.push_back(it.node);
                    } else if (it.world < 0) copyWorld(it.node);
                }
            }
            for (const auto& own : from->m_ownLights) useLights(own.set);
            for (const auto& v : from->m_visited) {
                useLights(v.lighting);
                if (useMesh(v.mesh)) posed.push_back(v.node);
                else copyWorld(v.node);
            }
        }
        // The skeletons. The parts of a body share most bones.
        seenNodes.assign(src.nodes.size(), 0);
        for (int node : posed) {
            if (seenNodes[size_t(node)]) continue;
            seenNodes[size_t(node)] = 1;
            const Node& n = src.nodes[size_t(node)];
            Node& dst = nodes[size_t(node)];
            if (n.dirty) src.World(node);
            copyWorld(node);
            dst.mesh = n.mesh;
            if (!dst.bones.same(n.bones)) dst.bones = n.bones;
            if (!n.skinMatrices.empty() || !dst.skinMatrices.empty()) dst.skinMatrices = n.skinMatrices;
            const bool palette = size_t(n.mesh) < src.meshes.size() && src.meshes[size_t(n.mesh)].palette;
            for (size_t b = 0; b < n.bones.size(); ++b) {
                if (b + 4 < n.bones.size() && size_t(n.bones[b + 4]) < src.nodes.size()) {
                    const Node& ahead = src.nodes[size_t(n.bones[b + 4])];
                    Prefetch(&ahead);
                    Prefetch(&ahead.local);
                    Prefetch(&ahead.local.m[2]);
                    Prefetch(&ahead.world.m[2]);
                }
                const int bone = n.bones[b];
                if (size_t(bone) >= src.nodes.size()) continue;
                if (src.nodes[size_t(bone)].dirty) src.World(bone);
                copyWorld(bone);
                if (!palette) continue;
                // SkinMatrices asks for a hidden object at or above the bone. The view has no tree.
                uint32_t hidden = 0;
                for (int a = bone; size_t(a) < src.nodes.size() && !hidden; a = src.nodes[size_t(a)].parent)
                    hidden = src.nodes[size_t(a)].flags & 2;
                nodes[size_t(bone)].flags = hidden;
            }
        }
    }

    // True when the copy is good for this freeze only.
    bool copyMesh(const Mesh& live, Mesh& mesh) {
        mesh.palette = live.palette;
        mesh.flags = live.flags;
        if (!mesh.bind.same(live.bind)) mesh.bind = live.bind;
        for (auto& p : mesh.prims)
            if (p.geometry && p.geometry->dynamic && p.geometry->gpu && p.geometry.use_count() == 1)
                retired.push_back(std::exchange(p.geometry->gpu, 0));
        mesh.prims.resize(live.prims.size());
        bool dynamic = false;
        for (size_t i = 0; i < live.prims.size(); ++i) {
            auto& p = mesh.prims[i];
            const auto& from = live.prims[i];
            if (size_t(from.material) < seenMaterials.size()) seenMaterials[size_t(from.material)] = 1;
            // Descriptor edits need no new buffer.
            if (p.geometry != from.geometry) p.geometry = from.geometry;
            if (p.colours != from.colours) p.colours = from.colours;
            if (p.shadow != from.shadow) p.shadow = from.shadow;
            if (p.xbox != from.xbox) p.xbox = from.xbox;
            p.material = from.material;
            p.kind = from.kind;
            p.descFlags = from.descFlags;
            if (p.error != from.error) p.error = from.error;
            // Flags rewrite their vertices and drop the upload on
            // the next simulation step. Never share that handle.
            if (!p.geometry || !p.geometry->dynamic) continue;
            dynamic = true;
            auto copy = std::make_shared<MeshGeometry>();
            copy->vertices = p.geometry->vertices;
            copy->indices = p.geometry->indices;
            copy->runs = p.geometry->runs;
            copy->dynamic = true;
            copy->skinned = p.geometry->skinned;
            p.geometry = std::move(copy);
        }
        return dynamic;
    }

    // The view's own reference to a texture. True when it was another one, or sampled otherwise.
    static bool hold(SceneTexture& to, const SceneTexture& from) {
        const auto& a = to.sampling;
        const auto& b = from.sampling;
        const bool changed = to.id != from.id || a.levels != b.levels || a.filter != b.filter || a.l != b.l ||
                             a.k != b.k || a.gradients != b.gradients;
        if (to.id != from.id) {
            if (to.id) render::Textures().destroy(to.id);
            to.id = from.id ? render::Textures().retain(from.id) : 0;
        }
        to.width = from.width;
        to.height = from.height;
        to.sampling = from.sampling;
        return changed;
    }

    // Holds the whole scene before the first freeze (Scene::PrepareViews).
    void fill(Scene& src) {
        auto copyAll = [&](std::vector<Node>& nodes, std::vector<Mesh>& meshes, Held& held) {
            copyItems(src, nullptr, nodes, meshes, held);
            for (size_t i = 0; i < src.nodes.size(); ++i) {
                if (src.nodes[i].mesh < 0) continue;
                nodes[i].world = src.World(int(i));
                held.worlds[i] = src.m_worldVersions[i];
            }
            for (size_t i = 0; i < src.meshes.size(); ++i) {
                held.meshes[i] = Held::Copied;
                if (copyMesh(src.meshes[i], meshes[i])) held.dynamic.push_back(int(i));
                for (const auto& p : meshes[i].prims)
                    if (p.kind != PrimitiveKind::Static) held.meshes[i] |= Held::Posed;
            }
        };
        copyAll(view.nodes, view.meshes, held);
        copyAll(stagedNodes, stagedMeshes, stagedHeld);
        view.materials = src.materials;
        view.textures.resize(src.textures.size());
        for (size_t i = 0; i < src.textures.size(); ++i) hold(view.textures[i], src.textures[i]);
        hold(view.lightmap, src.lightmap);
        heldMaterials.assign(src.materials.size(), 1);
        tables = src.m_tables;
        shared->materials.clear();
        for (const auto& m : src.materials) shared->materials.emplace_back(m);
        if (!shared->revision) shared->revision = 1;
    }

    // While the builder still draws this view's previous freeze, copy the submitted and visited nodes and meshes into
    // a second pair; freeze swaps them in after the join (the same bytes as copying then: nothing between here and
    // freeze changes the live nodes, meshes or lists, which freeze checks by their sizes). Then only the light
    // rows, materials, textures and effect captures remain after the join.
    std::vector<Node> stagedNodes;
    std::vector<Mesh> stagedMeshes;
    Held stagedHeld;
    size_t stagedSizes[11]{};
    bool staged = false;
    static void sizes(const Scene& from, size_t (&out)[11]) {
        for (int b = 0; b < 10; ++b) out[b] = from.m_buckets[b].size();
        out[10] = from.m_visited.size();
    }
    void stage(Scene& src) {
        copyItems(src, &src, stagedNodes, stagedMeshes, stagedHeld);
        sizes(src, stagedSizes);
        staged = true;
    }

    void freeze(Scene& src, render::DisplayList& list, RenderStats* stats) {
        view.m_recorder = true;
        view.m_copiedWorlds = &held.worlds;
        if (!view.m_batches->recorderView) view.m_batches->recorderView = true;
        view.m_tables = src.m_tables;
        view.m_vp = src.m_vp;
        view.m_cam = src.m_cam;
        view.m_viewProj = src.m_viewProj;
        view.m_dirtyTransforms = src.m_dirtyTransforms;
        view.m_displayFlags = src.m_displayFlags;
        view.m_lightRows = src.m_lightRows;
        view.m_lm.flags = src.m_lm.flags;
        view.m_sun2x = src.m_sun2x;
        view.cull = src.cull;
        view.m_hExtend = src.m_hExtend;
        view.turnMargin = src.turnMargin, view.tiltMargin = src.tiltMargin;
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
        view.m_dynWorld.swap(src.m_dynWorld);
        for (int b = 0; b < 10; ++b) view.m_buckets[b].swap(src.m_buckets[b]);
        view.m_visited.swap(src.m_visited);
        view.m_ownLights.swap(src.m_ownLights);
        view.drawOccluders.swap(src.drawOccluders);

        size_t now[11];
        sizes(view, now);
        if (staged && std::equal(now, now + 11, stagedSizes)) {
            view.nodes.swap(stagedNodes);
            view.meshes.swap(stagedMeshes);
            std::swap(held, stagedHeld);
        } else {
            copyItems(src, &view, view.nodes, view.meshes, held);
        }
        staged = false;
        view.lightingSets.resize(src.lightingSets.size());
        for (uint16_t set : lights)
            if (set < src.lightingSets.size()) view.lightingSets[set] = src.lightingSets[set];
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
        auto& inputs = shared->materials;
        if (inputs.size() != src.materials.size()) inputs.assign(src.materials.size(), {});
        if (changed || tables != src.m_tables) {
            tables = src.m_tables;
            heldMaterials.assign(src.materials.size(), 0);
            view.materials.resize(src.materials.size());
            view.textures.resize(src.textures.size());
            for (size_t i = 0; i < src.textures.size(); ++i) changed |= hold(view.textures[i], src.textures[i]);
            // A mesh held from before has not named its materials.
            auto name = [&](int mesh) {
                for (const auto& p : view.meshes[size_t(mesh)].prims)
                    if (size_t(p.material) < seenMaterials.size()) seenMaterials[size_t(p.material)] = 1;
            };
            for (const auto& bucket : view.m_buckets)
                for (const auto& it : bucket)
                    if (it.callback < 0) name(it.mesh);
            for (const auto& v : view.m_visited) name(v.mesh);
        }
        for (size_t i = 0; i < seenMaterials.size(); ++i) {
            if (!seenMaterials[i] || heldMaterials[i]) continue;
            heldMaterials[i] = 1;
            const auto& m = src.materials[i];
            view.materials[i] = m;
            const MaterialInputs in(m);
            if (!(inputs[i] == in)) {
                inputs[i] = in;
                changed = true;
            }
        }
        changed |= hold(view.lightmap, src.lightmap);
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

// The level for the depth buffer (scene/occlusion.h): the primitives of the nodes that only carry static meshes, in the
// order of the trees. A record holds all that a picture asks about a mesh behind a house, so that neither its node nor its
// mesh, material or geometry are read; consecutive records are what consecutive nodes need.
struct Scene::Occluders {
    enum Flag : uint8_t {
        Drawn = 1,      // it has a material
        Tested = 2,     // its box says whether it is seen
        Solid = 4,      // its faces hide what is behind them
        Lit = 8,        // Item::lit
        Drawable = 16,  // Item::drawable
        Boxed = 32,     // geometry: the box is known
        Faces = 64,     // geometry: the buffer has faces of it
    };
    struct alignas(32) Part {
        OcclusionBuffer::Box box;
        int16_t bias = 0;        // the depth bias of its material
        uint16_t material = 0;   // for Item::key
        uint8_t bucket = 0, mode = 0, flags = 0;
    };
    static_assert(sizeof(Part) == 64);
    // Per node: its mesh and world matrix when the parts were made, and the tables (Scene::m_tables) they were read from.
    // A node that has moved or taken another mesh since has none.
    struct Owner {
        int mesh = -1;
        uint32_t version = 0, first = 0;
        uint16_t count = 0, tables = 0;
    };
    // The same index in all: a part, its bucket and Drawn and Lit in the upper bits, does this picture see it, and its piece
    std::vector<Part> parts;
    std::vector<uint8_t> kinds, seen;
    OcclusionBuffer buffer;
    std::vector<Owner> owners;
    bool ready = false;  // this picture's meshes are tested against the buffer

    struct Near { float distance; uint32_t part; };
    std::vector<Near> near;             // this picture's parts in the view
    std::vector<uint32_t> order;        // `near` from front to back
    std::vector<std::pair<uint32_t, uint32_t>> ranges;  // per visited node its parts, count 0: none

    const Owner* owner(int node, int mesh, const std::vector<uint32_t>& versions) const {
        if (size_t(node) >= owners.size()) return nullptr;
        const auto& o = owners[size_t(node)];
        const uint32_t version = size_t(node) < versions.size() ? versions[size_t(node)] : 0;
        return o.mesh == mesh && o.version == version ? &o : nullptr;
    }

    // The part that a primitive is, while its node stands where it stood when the parts were made
    const Part* part(const Scene& scene, int node, int prim, const Primitive* source, uint32_t* index) {
        if (size_t(node) >= owners.size()) return nullptr;
        const int mesh = scene.nodes[size_t(node)].mesh;
        if (mesh < 0 || !owner(node, mesh, scene.m_worldVersions)) return nullptr;
        auto& o = owners[size_t(node)];
        if (size_t(prim) >= o.count || source != scene.meshes[size_t(mesh)].prims.data() + prim) return nullptr;
        if (o.tables != uint16_t(scene.m_tables) && !read(scene, o)) return nullptr;
        *index = o.first + uint32_t(prim);
        return &parts[*index];
    }

    // Drawn over all of its triangles, into the depth buffer too, and nothing behind it shines through
    static bool solid(const Mesh& mesh, const Primitive& p, const SceneMaterial& sm) {
        const Material& m = sm.m;
        return p.kind == PrimitiveKind::Static && p.geometry && p.colours && !p.geometry->dynamic && !p.geometry->skinned &&
               !(p.descFlags & 1) && !(mesh.flags & 1) && !sm.fixedPipeline && !(m.b8 & 2) && !m.states[RS_ALPHABLEND] &&
               m.states[RS_ZENABLE] && m.states[RS_ZWRITE] && m.states[RS_ZFUNC] == 4 && !m.states[RS_DEPTHBIAS] &&
               !(m.states[RS_ALPHATEST] && m.states[RS_ALPHAREF]);
    }

    // What the parts of a node take from its mesh and the materials. False: it no longer is the mesh they were made of.
    bool read(const Scene& scene, Owner& o) {
        o.tables = uint16_t(scene.m_tables);
        if (size_t(o.mesh) >= scene.meshes.size() || scene.meshes[size_t(o.mesh)].prims.size() != o.count) {
            o.mesh = -1;
            return false;
        }
        const Mesh& mesh = scene.meshes[size_t(o.mesh)];
        for (size_t i = 0; i < o.count; ++i) {
            const Primitive& p = mesh.prims[i];
            Part& part = parts[o.first + i];
            part.flags &= Boxed | Faces;
            kinds[o.first + i] = 0;
            if (size_t(p.material) >= scene.materials.size()) continue;
            const auto& sm = scene.materials[size_t(p.material)];
            const Material& m = sm.m;
            part.material = uint16_t(p.material);
            part.mode = uint8_t(m.lightingMode());
            part.bias = int16_t(m.states[RS_DEPTHBIAS]);
            part.bucket = uint8_t(mesh.flags & 1 && !(m.b8 & 2) ? 2 : m.bucket);
            part.flags |= Drawn;
            if (SetsLights(sm, part.bucket)) part.flags |= Lit;
            if (Batches::canPrepare(p)) part.flags |= Drawable;
            // Never the unextruded box of a stencil volume
            if (part.flags & Boxed && part.bucket != 2 && m.states[RS_ZENABLE] && m.states[RS_ZFUNC] == 4) part.flags |= Tested;
            if (part.flags & Faces && part.flags & Tested && InOrder(part.bucket) && solid(mesh, p, sm)) part.flags |= Solid;
            kinds[o.first + i] = uint8_t(part.bucket | (part.flags & (Drawn | Lit)) << 4);
        }
        return true;
    }

    explicit Occluders(Scene& scene) {
        owners.resize(scene.nodes.size());
        std::vector<OcclusionBuffer::Triangle> triangles;
        std::vector<int> open;
        // First objects and children first: the order in which ZeroObject::Render comes by
        for (size_t k = scene.objects.size(); k-- > 0;) open.push_back(scene.objects[k].node);
        std::vector<int> children;
        while (!open.empty()) {
            const int node = open.back();
            open.pop_back();
            if (size_t(node) >= scene.nodes.size()) continue;
            const Node& n = scene.nodes[size_t(node)];
            children.clear();
            for (int c = n.child; size_t(c) < scene.nodes.size(); c = scene.nodes[size_t(c)].sibling) children.push_back(c);
            open.insert(open.end(), children.rbegin(), children.rend());
            if (n.distantNode >= 0 && !n.distantOnly) open.push_back(n.distantNode);
            auto& owner = owners[size_t(node)];
            if (size_t(n.mesh) >= scene.meshes.size() || owner.mesh >= 0) continue;
            const Mesh& mesh = scene.meshes[size_t(n.mesh)];
            // The box of a skin follows its bones.
            if (mesh.prims.size() > UINT16_MAX || !std::ranges::all_of(mesh.prims, [](const Primitive& p) { return p.kind == PrimitiveKind::Static; }))
                continue;
            const Mat4& world = scene.World(node);
            owner = {n.mesh, scene.WorldVersion(node), uint32_t(parts.size()), uint16_t(mesh.prims.size()), 0};
            for (const auto& p : mesh.prims) {
                triangles.clear();
                auto& part = parts.emplace_back();
                if (p.geometry && !p.geometry->dynamic) {
                    const auto& g = *p.geometry;
                    g.measureBounds();
                    if (g.bounds.ready) {
                        part.box = {g.bounds.centre, g.bounds.half, world};
                        part.flags = Boxed;
                    }
                    if (g.bounds.ready && size_t(p.material) < scene.materials.size() &&
                        solid(mesh, p, scene.materials[size_t(p.material)])) {
                        const int cull = scene.materials[size_t(p.material)].m.states[RS_CULL];
                        const uint8_t side = cull == 1 ? 3 : cull == 2 ? OcclusionBuffer::Back : OcclusionBuffer::Front;
                        for (const auto& run : g.runs)
                            for (size_t i = run.first; i + 2 < size_t(run.first) + run.count && i + 2 < g.indices.size(); i += 3) {
                                auto& t = triangles.emplace_back();
                                t.sides = run.culled ? side : 3;
                                for (int k = 0; k < 3; ++k) {
                                    const float* v = g.vertices[g.indices[i + size_t(k)]].pos;
                                    t.p[k] = TransformPoint({v[0], v[1], v[2]}, world);
                                }
                            }
                    }
                }
                buffer.add(triangles);
            }
        }
        // (a headset's processor has the time for the smaller faces, too)
        buffer.finish(stereo::enabled ? 65000 : 16000);
        if (stereo::enabled)
            for (const auto& part : parts) buffer.level()->boxes.push_back(part.box);
        for (size_t i = 0; i < parts.size(); ++i)
            if (buffer.pieces()[i].faces) parts[i].flags |= Faces;
        kinds.resize(parts.size());
        seen.resize(parts.size());
        for (auto& o : owners)
            if (o.mesh >= 0) read(scene, o);
        for (const auto& mesh : scene.meshes)
            for (const auto& p : mesh.prims)
                if (p.kind == PrimitiveKind::Skinned && p.geometry && p.geometry->reach.empty())
                    p.geometry->measureReach(mesh.bind.data(), mesh.bind.size());
    }

    // Sorts `near` into `order`, by eighths of a doubling of the distance.
    void frontToBack() {
        constexpr int buckets = 128;
        auto key = [](float d) { return d > .125f ? std::min(int(std::bit_cast<uint32_t>(d) >> 20) - 0x3df, buckets - 1) : 0; };
        std::array<uint32_t, buckets + 1> at{};
        for (const auto& n : near) ++at[size_t(key(n.distance)) + 1];
        for (size_t i = 1; i <= buckets; ++i) at[i] += at[i - 1];
        order.resize(near.size());
        for (size_t i = 0; i < near.size(); ++i) order[at[size_t(key(near[i].distance))]++] = uint32_t(i);
    }

    // How much nearer a depth bias draws, as if 1 / distance grew: its share of the projection's constant depth term
    // (Prepared::updateView)
    static float nearer(const ViewportState& vp, int bias) {
        return std::max(float(bias) * .15f * vp.proj.m[2][2] / vp.proj.m[3][2], 0.f);
    }
};

uint32_t Scene::Batches::boxOf(uint32_t object, render::DisplayList& list) {
    using namespace render;
    const auto& o = objects[object];
    const State& s = materials[object].pass[0];
    const auto& u = (*uniforms)[object];
    const bool shadow = u.mode[0] == kMeshShadow && s.stencil != StencilMode::Off;
    if ((!fixed && !(shadow && volumesApart)) || !o.pose.stable ||
        (!shadow && (s.depthTest != CompareOp::GreaterOrEqual || s.stencil != StencilMode::Off))) return 0;
    const int node = o.pose.node, prim = o.pose.primitive;
    uint32_t piece = 0;
    if (const auto* part = shadow ? nullptr : fixed->part(*scene, node, prim, o.source, &piece)) {
        if (!(part->flags & Occluders::Tested)) return 0;
        const bool solid = part->flags & Occluders::Solid && s.depthWrite && !AlphaTestCanFail(s.alphaTest, s.alphaRef, 0) &&
                           (!s.blend.enable || LightmapReplaceBlend(s.blend));
        return list.addBoxed({piece, o.pose.camera, part->bias, false, solid});
    }
    // Something that moves: between this list and the one before it is between its two boxes.
    if (size_t(node) >= scene->nodes.size() || size_t(scene->nodes[size_t(node)].mesh) >= scene->meshes.size()) return 0;
    const Node& n = scene->nodes[size_t(node)];
    const Mesh& mesh = scene->meshes[size_t(n.mesh)];
    if (size_t(prim) >= mesh.prims.size() || o.source != &mesh.prims[size_t(prim)]) return 0;
    const Primitive& p = *o.source;
    if (!p.geometry || size_t(p.material) >= scene->materials.size()) return 0;
    OcclusionLevel::Box box;
    if (p.kind == PrimitiveKind::Skinned) {
        if (!SkinBox(scene->nodes, n, mesh, *p.geometry, &box)) return 0;
    } else {
        if (p.kind != PrimitiveKind::Static || n.dirty || p.geometry->dynamic || p.geometry->skinned || !p.geometry->bounds.ready) return 0;
        box = {p.geometry->bounds.centre, p.geometry->bounds.half, n.world};
    }
    const Vec3 half{std::fabs(box.axis[0].x) + std::fabs(box.axis[1].x) + std::fabs(box.axis[2].x),
                    std::fabs(box.axis[0].y) + std::fabs(box.axis[1].y) + std::fabs(box.axis[2].y),
                    std::fabs(box.axis[0].z) + std::fabs(box.axis[1].z) + std::fabs(box.axis[2].z)};
    const Vec3 low = box.centre - half, high = box.centre + half;
    WorldBox way{{low.x, low.y, low.z}, {high.x, high.y, high.z}};
    Vec3 toLight;
    LightColumn column;
    bool sided = false;  // `column` is known for the whole way
    if (shadow) {
        toLight = TransformVector({u.dirAxis[0][0], u.dirAxis[1][0], u.dirAxis[2][0]}, n.world);
        sided = p.geometry->closed && column.from(toLight.x, toLight.y, toLight.z);
        column.add(way);
    }
    Stood& stands = stood[uint64_t(uint32_t(node)) << 32 | uint32_t(prim)];
    if (stands.now.tick != tick) stands.before = stands.now;  // (else in this list already: another view, another pass)
    stands.now = {tick, way, n.world, column};
    if (const auto& last = stands.before; last.tick + 1 == tick) {
        // A rigid object turns about its node's place meanwhile: a corner's way bulges out of the line between its ends.
        // (A skin's box has room for its bones in every direction.)
        float bulge = 0;
        if (p.kind == PrimitiveKind::Static) {
            float trace = 0;
            for (int r = 0; r < 3; ++r) {
                const Vec3 a = last.world.Row(r), b = n.world.Row(r);
                const float lengths = Dot(a, a) * Dot(b, b);
                trace += lengths > 0 ? Dot(a, b) / std::sqrt(lengths) : 1;
            }
            const Vec3 arm = box.centre - n.world.Translation();
            const float reach = std::sqrt(Dot(arm, arm)) + std::sqrt(Dot(box.axis[0], box.axis[0]) + Dot(box.axis[1], box.axis[1]) + Dot(box.axis[2], box.axis[2]));
            bulge = reach * (1 - std::sqrt(std::clamp((trace + 1) * .25f, 0.f, 1.f)));
        }
        for (int k = 0; k < 3; ++k) {
            way.low[k] = std::min(way.low[k], last.box.low[k]) - bulge;
            way.high[k] = std::max(way.high[k], last.box.high[k]) + bulge;
        }
        if (shadow) for (int k = 0; k < 2; ++k) {
            const float room = column.room(k, bulge);
            column.low[k] = std::min(column.low[k], last.column.low[k]) - room;
            column.high[k] = std::max(column.high[k], last.column.high[k]) + room;
            // (the same light by way of an object that turns: but for the rounding)
            sided = sided && std::fabs(last.column.way[k] - column.way[k]) < 1e-4f && std::fabs(last.column.slope - column.slope) < 1e-4f * (1 + column.slope);
        }
    }
    // A volume: from there as far away from the light as its lit side is moved (mesh.vert PROG_SHADOW)
    if (shadow) for (int k = 0; k < 3; ++k) {
        const float far = -(k == 0 ? toLight.x : k == 1 ? toLight.y : toLight.z) * u.material[0];
        way.low[k] += std::min(far, 0.f), way.high[k] += std::max(far, 0.f);
    }
    return list.addBoxed({0, o.pose.camera, int16_t(scene->materials[size_t(p.material)].m.states[RS_DEPTHBIAS])}, way,
                         sided ? &column : nullptr);
}

// A skinned volume is worked out for each picture between the last list and this one: its box has room for all of them.
uint32_t Scene::Batches::boxOf(const ShadowJob& volume, uint32_t number, render::DisplayList& list) {
    OcclusionLevel::Box box;
    const Node& node = scene->nodes[size_t(volume.node)];
    if (!SkinBox(scene->nodes, node, volume.geometry->reach, scene->meshes[size_t(node.mesh)].palette, &box)) return 0;
    const Vec3 half{box.axis[0].x, box.axis[1].y, box.axis[2].z};
    Vec3 low = box.centre - half, high = box.centre + half;
    Stood& stands = stood[uint64_t(uint32_t(volume.node)) << 32 | uint32_t(volume.prim)];
    if (stands.now.tick != tick) stands.before = stands.now;
    stands.now = {tick, {{low.x, low.y, low.z}, {high.x, high.y, high.z}}, {}, {}};
    if (const auto& last = stands.before; last.tick + 1 == tick) {
        low = {std::min(low.x, last.box.low[0]), std::min(low.y, last.box.low[1]), std::min(low.z, last.box.low[2])};
        high = {std::max(high.x, last.box.high[0]), std::max(high.y, last.box.high[1]), std::max(high.z, last.box.high[2])};
    }
    const Vec3 push = volume.light * -(volume.floor ? volume.floor->reach(low, high, volume.light, 50.f) : 50.f);
    render::BoxedObject o{0, scene->ListCamera(list)};
    o.volume = number;
    return list.addBoxed(o, {{low.x + std::min(push.x, 0.f), low.y + std::min(push.y, 0.f), low.z + std::min(push.z, 0.f)},
                             {high.x + std::max(push.x, 0.f), high.y + std::max(push.y, 0.f), high.z + std::max(push.z, 0.f)}});
}

// Before the submission: is this a picture for the depth buffer? The game's camera only: not for a headset, nor for
// pictures made with a later camera.
void Scene::CullByDepth() {
    if (m_occluders) m_occluders->ready = cull && turnMargin == 0 && tiltMargin == 0 && !stereo::enabled;
}

// The items of the visited nodes that have a pixel in this picture, as far as the depth buffer knows. The level's meshes
// are gone through from front to back: one that is hidden need not hide others. What moves is tested later (DropHidden).
void Scene::SubmitSeen() {
    auto& oc = *m_occluders;
    auto& buffer = oc.buffer;
    using Part = Occluders::Part;
    const auto& versions = m_copiedWorlds ? *m_copiedWorlds : m_worldVersions;
    const auto* const visited = m_visited.data();
    const size_t count = m_visited.size();
    buffer.begin(m_vp, m_hExtend, false);
    for (const auto& box : drawOccluders) buffer.block(box);

    oc.near.clear();
    oc.ranges.assign(count, {});
    for (size_t i = 0; i < count; ++i) {
        if (i + 8 < count && size_t(visited[i + 8].node) < oc.owners.size()) Prefetch(&oc.owners[size_t(visited[i + 8].node)]);
        const auto& v = visited[i];
        // (one that fades is blended)
        const auto* const known = v.colour >> 24 == 0xff ? oc.owner(v.node, v.mesh, versions) : nullptr;
        if (!known) continue;
        if (known->tables != uint16_t(m_tables) && !oc.read(*this, oc.owners[size_t(v.node)])) continue;
        oc.ranges[i] = {known->first, known->count};
        for (uint32_t k = known->first, end = k + known->count; k < end; ++k) {
            const Part& part = oc.parts[k];
            Prefetch(&part + 4);
            Prefetch(&(&part + 4)->box.axis[2]);
            oc.seen[k] = 1;
            if (!(part.flags & Occluders::Tested)) continue;
            float distance;
            if (!buffer.inView(part.box, &distance)) {
                oc.seen[k] = 0;
                continue;
            }
            if (part.flags & Occluders::Solid) buffer.present(k);
            oc.near.push_back({distance, k});
        }
    }
    oc.frontToBack();
    for (size_t i = 0; i < oc.order.size(); ++i) {
        if (i + 3 < oc.order.size()) {
            const Part& next = oc.parts[oc.near[oc.order[i + 3]].part];
            Prefetch(&next);
            Prefetch(&next.box.axis[2]);
        }
        const auto [distance, k] = oc.near[oc.order[i]];
        const Part& part = oc.parts[k];
        if (buffer.covered(part.box, part.bias ? Occluders::nearer(m_vp, part.bias) : 0.f)) oc.seen[k] = 0;
        else if (part.flags & Occluders::Solid) buffer.draw(k, distance);
    }

    // The items in the order of the trees. An unlit one is drawn with the light rows and flags of the last lit one before
    // it (RenderItem), which therefore comes along, seen or not. The sorted buckets get all of their items, as the
    // game's sort puts equal keys in another order when one is missing; DropHidden goes through them afterwards.
    LastLit last[10];
    auto push = [&](uint32_t index, uint32_t prim, uint16_t set, uint8_t seen) {
        const auto& v = visited[index];
        const Part& part = oc.parts[oc.ranges[index].first + prim];
        auto& it = m_buckets[part.bucket].emplace_back();
        it.node = v.node;
        it.mesh = v.mesh;
        it.prim = int(prim);
        it.lighting = set;
        it.drawable = part.flags & Occluders::Drawable;
        it.lit = part.flags & Occluders::Lit;
        it.colour = v.colour;
        it.seen = seen;
        SetKey(it, part.bucket, part.material, part.mode, nodes[size_t(v.node)].world);
    };
    for (size_t i = 0; i < count; ++i) {
        const auto& v = visited[i];
        const auto [first, parts] = oc.ranges[i];
        if (!parts) {
            SubmitPrims(v, uint32_t(i), m_ownLights, nullptr, [&](int bucket, bool lit) {
                auto& l = last[bucket];
                if (l.open && !lit) push(l.visited, l.prim, l.set, Item::Covered);
                l.open = false;
            });
            continue;
        }
        const auto* own = v.own >= 0 ? &m_ownLights[size_t(v.own)] : nullptr;
        const auto* const ownEnd = m_ownLights.data() + m_ownLights.size();
        for (uint32_t k = 0; k < parts; ++k) {
            const uint8_t kind = oc.kinds[first + k];
            if (!(kind & Occluders::Drawn << 4)) continue;
            uint16_t set = v.lighting;
            if (own && own < ownEnd && own->visited == i && own->prim == k) set = own++->set;
            const bool seen = oc.seen[first + k], lit = kind & Occluders::Lit << 4;
            const int bucket = kind & 15;
            auto& l = last[bucket];
            if (!seen && InOrder(bucket)) {
                if (lit) l = {uint32_t(i), k, set, true};
                continue;
            }
            if (l.open && !lit) push(l.visited, l.prim, l.set, Item::Covered);
            l.open = false;
            push(uint32_t(i), k, set, seen ? Item::Seen : Item::Covered);
        }
    }
    // The next bucket may start with an unlit one.
    for (const auto& l : last)
        if (l.open) push(l.visited, l.prim, l.set, Item::Covered);
}

// Does the item have no pixel in this picture?
bool Scene::Hidden(const Item& it) {
    if (it.seen != Item::Untested) return it.seen == Item::Covered;
    auto& oc = *m_occluders;
    const auto& p = meshes[size_t(it.mesh)].prims[size_t(it.prim)];
    if (!p.geometry || p.geometry->dynamic) return false;
    OcclusionBuffer::Box box;
    if (p.kind == PrimitiveKind::Skinned) {
        if (!SkinBox(nodes, nodes[size_t(it.node)], meshes[size_t(it.mesh)], *p.geometry, &box)) return false;
    } else {
        if (p.kind != PrimitiveKind::Static || !p.geometry->bounds.ready) return false;
        box = OcclusionBuffer::Box(p.geometry->bounds.centre, p.geometry->bounds.half, ItemWorld(it));
    }
    if (oc.buffer.test(box) == OcclusionBuffer::Result::Visible) return false;
    const auto& states = materials[size_t(p.material)].m.states;
    if (!states[RS_ZENABLE] || states[RS_ZFUNC] != 4) return false;
    const float nearer = Occluders::nearer(m_vp, states[RS_DEPTHBIAS]);
    return !(nearer > 0) || oc.buffer.test(box, nearer) != OcclusionBuffer::Result::Visible;
}

// Takes the items without a pixel out of a bucket in its final order. The last lit item before an unlit one stays, hidden
// or not (SubmitSeen). The next bucket may start with one.
void Scene::DropHidden(std::vector<Item>& items) {
    bool needed = true;
    size_t kept = items.size();
    for (size_t i = items.size(); i-- > 0;) {
        const Item& it = items[i];
        if (it.callback >= 0) needed = true;
        else if (!(needed && it.lit) && Hidden(it)) continue;
        else needed = !it.lit;
        if (--kept != i) items[kept] = it;
    }
    items.erase(items.begin(), items.begin() + std::ptrdiff_t(kept));
}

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
        n.dirty = false;
        if (size_t(node) >= m_worldVersions.size()) m_worldVersions.resize(nodes.size());
        ++m_worldVersions[size_t(node)];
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
        TablesChanged();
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

// tan(half angle + margin) / tan(half angle)
static float Widened(float cotHalf, float margin) {
    if (margin <= 0.0f || cotHalf <= 0.0f) return 1.0f;
    const float half = std::min(std::atan(1.0f / cotHalf) + margin, 1.5f);
    return std::max(std::tan(half) * cotHalf, 1.0f);
}
float Scene::CullWide() const { return Widened(m_cam.proj.m[2][0] / m_hExtend, turnMargin); }
float Scene::CullHigh() const { return Widened(m_cam.proj.m[1][1], tiltMargin); }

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
    const float cotH = m_cam.proj.m[2][0] / (m_hExtend * CullWide());
    if (outside(horizontal, cotH) || outside(horizontal, -cotH)) return false;
    const Vec4 vertical = column(1);
    const float cotV = m_cam.proj.m[1][1] / CullHigh();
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
    const float cotH = m_cam.proj.m[2][0] / (hExtend * CullWide()), cotV = m_cam.proj.m[1][1] / CullHigh();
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

// ZeroObject::Render 0x429d08: the node, then its children. `visit(node, colour)` for each node that is drawn.
template<class Visit>
static void VisitTree(const Scene& scene, int node, uint32_t rgba, const Visit& visit) {
    const Node* const nodes = scene.nodes.data();
    const size_t count = scene.nodes.size();
    if (size_t(node) >= count) return;
    const Node& n = nodes[node];
    // Four of five visits go on to the next record of the array.
    Prefetch(&n + 4);
    if (n.flags & 2) return;
    if (n.pcOnly && (n.pcOnly == 2 || !scene.pcProps)) return;
    if (n.detailAlpha < 1) {
        if (n.distantNode >= 0) VisitTree(scene, n.distantNode, rgba, visit);
        if (n.detailAlpha <= 0) return;
        rgba = (rgba & 0xffffffu) | (uint32_t(float(rgba >> 24) * n.detailAlpha) << 24);
    }
    visit(node, rgba);
    for (int c = n.child; size_t(c) < count; c = nodes[c].sibling)
        if (!nodes[c].distantOnly) VisitTree(scene, c, rgba, visit);
}

void Scene::Forget(int node) {
#ifndef __vita__  // (no pictures between two ticks there)
    if (node < 0 || size_t(node) >= nodes.size()) return;
    render::GetDisplay().forget(m_number, node);
    std::erase_if(m_panes, [&](const auto& pane) { return int(pane.first >> 32) == node; });
    for (int c = nodes[size_t(node)].child; c >= 0 && size_t(c) < nodes.size(); c = nodes[size_t(c)].sibling) Forget(c);
#else
    (void)node;
#endif
}

void Scene::SubmitDynamic(int node, const Mat4& world, uint32_t colour, uint16_t lighting, uint32_t which) {
    if (node < 0 || size_t(node) >= nodes.size()) return;
    const Node& n = nodes[size_t(node)];
    if (n.flags & (2 | 9)) return;
    if (assettrace::Enabled()) TraceUse(node);
    if (size_t(n.mesh) < meshes.size()) {
        m_dynamicLights.clear();
        Visited v{node, n.mesh, colour, lighting, false, -1};
        TakeOwnLights(v, 0, m_dynamicLights);
        // A tick that is not shown takes the lights only.
        const Placed at{world, which};
        if (m_drawing) SubmitPrims(v, 0, m_dynamicLights, &at, [](int, bool) {});
    }
    for (int c = n.child; c >= 0 && size_t(c) < nodes.size(); c = nodes[size_t(c)].sibling)
        SubmitDynamic(c, Mul(nodes[size_t(c)].local, world), colour, lighting, which);
}

// ZeroVideo::Submit (0x431810) and UpdateLights both treat descriptor
// sets 0 and 1 as inherited. Store the post-submit value for both in a
// live mission. Set 2, unlike 0 and 1, cannot receive a new light yet.
void Scene::IndexPrimitiveLights() {
    std::unordered_map<const ShadowVolumeGeometry*, std::shared_ptr<ShadowVolumeGeometry>> joined;
    std::vector<std::shared_ptr<const ShadowVolumeGeometry>> sources;  // (their addresses stay theirs until the end)
    for (; m_indexedMeshes < meshes.size(); ++m_indexedMeshes) {
        auto& prims = meshes[m_indexedMeshes].prims;
        for (size_t i = 0; i < prims.size(); ++i) {
            // Clones share immutable vertex bounds, including across alternating views.
            if (render::clipRigidMeshes && prims[i].kind == PrimitiveKind::Static && prims[i].geometry)
                prims[i].geometry->measureBounds();
            if (render::volumesApart && meshes[m_indexedMeshes].flags & 1) {
                if (auto& shadow = prims[i].shadow; shadow && !shadow->joined) {
                    auto& once = joined[shadow.get()];
                    if (!once) {
                        once = std::make_shared<ShadowVolumeGeometry>(*shadow);
                        once->join();
                    }
                    once->measureReach(meshes[m_indexedMeshes].bind.data(), meshes[m_indexedMeshes].bind.size());
                    sources.push_back(std::exchange(shadow, once));
                } else if (prims[i].kind == PrimitiveKind::Static && prims[i].geometry) checkClosed(*prims[i].geometry);
            }
            if (prims[i].lighting <= 1) prims[i].lighting = 1;
            else m_pendingLights.push_back({m_indexedMeshes, i});
        }
    }
}

void Scene::ReserveNodes(size_t more) {
    const size_t room = nodes.size() + more;
    std::vector<Node> table;
    table.reserve(room);
    std::move(nodes.begin(), nodes.end(), std::back_inserter(table));
    nodes.swap(table);
    m_worldVersions.reserve(room);
    m_boneSlots.reserve(room);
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

// ZeroVideo::Submit 0x431810 uses a descriptor's own lighting set (3 and above) for one submission, drawn or not, and
// sets it back to 1. Nodes can share a mesh: the first one visited gets it.
void Scene::TakeOwnLights(Visited& v, uint32_t index, std::vector<OwnLight>& own) {
    auto& prims = meshes[size_t(v.mesh)].prims;
    for (size_t i = 0; i < prims.size(); ++i) {
        auto& p = prims[i];
        if (p.lighting == 1 || size_t(p.material) >= materials.size()) continue;
        if (p.lighting >= 3) {
            if (v.own < 0) v.own = int(own.size());
            own.push_back({index, uint32_t(i), p.lighting});
        }
        p.lighting = 1;
    }
}

// The nodes with a mesh of the visible trees, in order, each with its world matrix resolved and its primitives' own
// lights taken. What follows only reads the scene.
void Scene::VisitObjects() {
    auto& lit = m_batches->lit;
    m_visited.clear();
    m_ownLights.clear();
    const bool trace = assettrace::Enabled();
    if (m_trackLights && !m_pendingLights.empty()) {
        lit.resize(meshes.size());
        for (const auto& ref : m_pendingLights) lit[ref.mesh] = 1;
    }
    const bool own = !m_trackLights || !m_pendingLights.empty();
    for (size_t k = 0; k < objects.size(); ++k) {
        if (k + 6 < objects.size() && objects[k + 6].visible && objects[k + 6].drawn)
            Prefetch(nodes.data() + objects[k + 6].node);
        const auto& o = objects[k];
        if (!o.visible || !o.drawn) continue;
        VisitTree(*this, o.node, o.colour, [&](int node, uint32_t rgba) {
            if (trace) TraceUse(node);
            const Node& n = nodes[size_t(node)];
            if (size_t(n.mesh) >= meshes.size()) return;
            const bool moved = n.dirty && m_drawing;
            if (moved) World(node);
            auto& v = m_visited.emplace_back(Visited{node, n.mesh, rgba, o.lighting, moved, -1});
            if (own && (!m_trackLights || lit[size_t(n.mesh)])) TakeOwnLights(v, uint32_t(m_visited.size() - 1), m_ownLights);
        });
    }
    if (m_trackLights)
        for (const auto& ref : m_pendingLights) lit[ref.mesh] = 0;
}

// ZeroMesh::Render -> ZeroVideo::Submit 0x431810 per primitive of one visited node
template<class Before>
void Scene::SubmitPrims(const Visited& v, uint32_t index, const std::vector<OwnLight>& owns, const Placed* dynWorld, Before&& before) {
    const Node& n = nodes[size_t(v.node)];
    const Mesh& mesh = meshes[size_t(v.mesh)];
    const uint32_t colour = v.colour;
    // With a depth buffer the buckets lose what has no pixel once they are sorted (DropHidden).
    const bool clip = render::clipRigidMeshes && cull && !dynWorld && !(m_occluders && m_occluders->ready);
    const auto* own = v.own >= 0 ? &owns[size_t(v.own)] : nullptr;
    const auto* const ownEnd = owns.data() + owns.size();
    int worldIndex = -1;
    for (size_t i = 0; i < mesh.prims.size(); ++i) {
        const Primitive& p = mesh.prims[i];
        if (size_t(p.material) >= materials.size()) continue;
        const SceneMaterial& sm = materials[size_t(p.material)];
        const Material& m = sm.m;
        // the descriptor's set when it is 3 or more, else the object's
        uint16_t lights = v.lighting;
        if (own && own < ownEnd && own->visited == index && own->prim == i) lights = own++->set;
        // XBMaterial::GetRenderPriority 0x40c160 (PC 0x10458310): a decal (+0xb8 bit 1) keeps its bucket; else a
        // shadow volume mesh goes to 2, a bucket-6 material stays depth sorted, and an item drawn with colour alpha
        // below 255 (ZeroVideo+0x127, CHuman::Render's near-camera fade) goes to bucket 7, drawn after every opaque
        // bucket and the effects
        int bucket = m.bucket;
        if (!(m.b8 & 2)) {
            if (mesh.flags & 1) bucket = 2;  // shadow volume mesh
            else if (bucket != 6 && (colour >> 24) != 0xff) bucket = 7;
        }
        // Only prune the draw. The lights taken and the root's gameplay visibility are unchanged. Never use the
        // unextruded box for stencil volumes. What moves is always drawn: it would come and go in the sorts below.
        if (clip && bucket != 2 && !v.moved &&
            p.kind == PrimitiveKind::Static && p.geometry && !p.geometry->dynamic && p.geometry->bounds.ready) {
            if (m_batches->planes.outside(p.geometry->bounds, n.world)) continue;
        }
        if (mesh.palette && clip && !(p.descFlags & 1) &&
            (bucket == 9 || bucket == 0 || bucket == 1 || bucket == 5) && p.geometry && !p.geometry->dynamic &&
            OutsideParts(*this, n, mesh, *p.geometry, m_batches->planes)) continue;
        const bool lit = SetsLights(sm, bucket);
        before(bucket, lit);
        auto& it = m_buckets[bucket].emplace_back();
        it.node = v.node;
        it.mesh = v.mesh;
        it.prim = int(i);
        it.lighting = lights;
        it.drawable = Batches::canPrepare(p);
        it.posed = p.kind != PrimitiveKind::Static;
        it.lit = lit;
        it.colour = colour;
        if (dynWorld) {
            if (worldIndex < 0) {
                worldIndex = int(m_dynWorld.size());
                m_dynWorld.push_back(*dynWorld);
            }
            it.world = worldIndex;
        }
        SetKey(it, bucket, p.material, m.lightingMode(), dynWorld ? dynWorld->world : n.world);
    }
}

// The graphics mode in which Render_Xbox draws a bucket
int Scene::GfxMode(int bucket) {
    switch (bucket) {
    case 0: case 9: return 3;
    case 1: case 4: case 5: return 4;
    case 2: return 5;
    default: return 0;
    }
}

// Does an item with this material set the light rows and flags, which stay for the unlit ones after it? The fixed
// pipeline, which also takes a material without a shader, leaves them alone.
bool Scene::SetsLights(const SceneMaterial& sm, int bucket) {
    return sm.m.lightingMode() && !sm.fixedPipeline && sm.m.shaders.Get(GfxMode(bucket), 0);
}

// Render_Xbox walks buckets 9, 0, 1 and 5 in submission order (InOrder). Only the sorted buckets need
// XBMaterial::GetRenderPriority.
void Scene::SetKey(Item& it, int bucket, int material, int mode, const Mat4& world) const {
    if (bucket == 6) {
        it.key = DepthKey(world.Translation());
    } else if (bucket == 2 || bucket == 4 || bucket == 7 || bucket == 8) {
        const int lights = it.lighting < lightingSets.size() ? lightingSets[it.lighting].count : 0;
        it.key = uint32_t(material & 0xffff) | uint32_t(lights & 0xff) << 16 | uint32_t(mode & 0xff) << 24;
    }
}

void Scene::SubmitVisited() {
    if (m_occluders && m_occluders->ready) return SubmitSeen();
    if (render::clipRigidMeshes) m_batches->planes.set(m_vp, m_hExtend * CullWide(), CullHigh());
    const auto* const visited = m_visited.data();
    const size_t last = m_visited.size();
    for (size_t i = 0; i < last; ++i) {
        // The records of the next nodes, one dereference further at each distance
        if (i + 9 < last) {
            const auto& v = visited[i + 9];
            Prefetch(meshes.data() + v.mesh);
            Prefetch(&nodes[size_t(v.node)].world);
            Prefetch(&nodes[size_t(v.node)].world.m[2]);
        }
        if (i + 6 < last) {
            const auto& v = visited[i + 6];
            const auto& prims = meshes[size_t(v.mesh)].prims;
            Prefetch(prims.data());
            if (prims.size() > 1) Prefetch(prims.data() + 1);
        }
        if (i + 3 < last) {
            const auto& prims = meshes[size_t(visited[i + 3].mesh)].prims;
            for (size_t k = 0; k < prims.size() && k < 2; ++k) {
                if (size_t(prims[k].material) < materials.size()) Prefetch(&materials[size_t(prims[k].material)].m.bucket);
                if (prims[k].geometry) Prefetch(&prims[k].geometry->bounds);
            }
        }
        SubmitPrims(visited[i], uint32_t(i), m_ownLights, nullptr, [](int, bool) {});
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
    it.node = it.mesh = it.prim = -1;
    it.lighting = 0;
    it.callback = int(m_callbacks.size());
    m_callbacks.push_back(std::move(cb));
    m_buckets[bucket].push_back(it);
}

int Scene::AddMaterial(const SceneMaterial& m) {
    materials.push_back(m);
    TablesChanged();
    return int(materials.size()) - 1;
}

unsigned Scene::bucketLanes() const {
    const unsigned n = render::threadCount();
    return m_recorder ? (n >= 3 ? 2 : 1) : n;
}

void Scene::RenderBucket(int bucket, bool sort, render::DisplayList& list, RenderStats* st) {
    const int gfxMode = GfxMode(bucket);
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
    // RenderDynamic submits scorch marks and shell cases one by one.
    // Sort first, including invisible ties. Keep the last instance in
    // each run. Even an invisible draw leaves light rows and flags for
    // the next material. Its identical successor replaces that state.
    if (render::clipRigidMeshes && cull && (bucket == 1 || bucket == 4) &&
        b.size() > 1 && !m_dynWorld.empty()) {
        DrawPlanes clip;
        clip.set(m_vp, m_hExtend * CullWide(), CullHigh());
        // A callback could change the camera for the following items.
        bool stable = true;
        size_t kept = 0;
        for (size_t i = 0; i < b.size(); ++i) {
            const auto& it = b[i];
            if (it.callback >= 0) stable = false;
            if (stable && it.world >= 0 && i + 1 < b.size()) {
                const auto& next = b[i + 1];
                if (next.node == it.node && next.prim == it.prim && next.world >= 0 &&
                    next.lighting == it.lighting && next.colour == it.colour) {
                    const auto& p = meshes[size_t(it.mesh)].prims[size_t(it.prim)];
                    if (p.kind == PrimitiveKind::Static && p.geometry && !p.geometry->dynamic &&
                        p.geometry->bounds.ready && clip.outside(p.geometry->bounds, ItemWorld(it)))
                        continue;
                }
            }
            if (kept != i) b[kept] = it;
            ++kept;
        }
        b.resize(kept);
    }
    // (the box of a stencil volume does not say where its shadow falls)
    if (bucket != 2 && m_occluders && m_occluders->ready) DropHidden(b);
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
                const auto& p = meshes[size_t(it.mesh)].prims[size_t(it.prim)];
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
            // (no job: the record was drawn in this view already, so the item is prepared again)
            const auto& hit = hits[i - first];
            auto* job = hit.range.object == UINT32_MAX ? &jobs[hit.fallback] : nullptr;
            RenderItem(b[i], gfxMode, list, st, batch, job);
            ++i;
        }
        first = end;
    }
    { FSW_VITA_PART(Flush); m_batches->flush(list); }
    if (m_pending) { FSW_VITA_PART(ShadowFlush); FlushShadows(list, st); }
}

// The builder draws the frozen views one after another: one batch cache and memo serve both.
std::shared_ptr<Scene::Snapshot> Scene::NewView(const Snapshot* other) {
    auto snapshot = std::make_shared<Snapshot>();
    if (other) {
        snapshot->view.m_batches = other->view.m_batches;
        snapshot->view.m_occluders = other->view.m_occluders;
        snapshot->shared = other->shared;
    }
    return snapshot;
}

// Both frozen views with all they can show, at the mission's first picture. The second one was made when the builder was
// first late, so in the middle of a fight: every node, mesh and texture copied at once, and every draw prepared again
// because the view's materials were new. That took 75 ms on the Vita and the pictures behind it as long again.
void Scene::PrepareViews() {
    m_snapshot = NewView(nullptr);
    if (occlusionBuffer) m_snapshot->view.m_occluders = std::make_shared<Occluders>(*this);
    m_spare = NewView(m_snapshot.get());
    m_snapshot->fill(*this);
    m_spare->fill(*this);
}

void Scene::Render(render::DisplayList& list, const render::FrameLayout& layout, RenderStats* st, bool draw) {
    m_drawing = draw;
    if (draw && deferWorldFrom >= 0 && !m_snapshot) PrepareViews();
#ifndef __vita__
    if (draw && deferWorldFrom < 0 && (occlusionBuffer || stereo::enabled) && !m_occluders) m_occluders = std::make_shared<Occluders>(*this);
#endif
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
    CullByDepth();
    // the game's submissions before RenderAll (CParticleManager::Render, ...)
    if (preSubmit) { fsw::profile::Scope timer(fsw::profile::Particles); preSubmit(); }
    if (!draw && undrawnUpkeep && !assettrace::Enabled()) {
        if (updateLighting) { profile::Scope timer(profile::Lighting); updateLighting(); }
        FSW_VITA_PART(Effects);
        LockFog();
        if (drawEffects) drawEffects(list, st);
        m_fogLock = -1;
        m_drawing = true;
        return;
    }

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
                o.visible = ObjectVisible(o);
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
    // The world builder makes the items of the visible trees from the frozen list of their nodes.
    const bool later = draw && deferWorldFrom >= 0 && visible >= deferWorldFrom && !list.split && !list.hasWorld() &&
                       !stereo::enabled;
    {
        FSW_VITA_PART(Submit);
        if (!draw) {
            // Only the one-use light sets are taken on a tick that is not shown.
            if (!m_trackLights || !m_pendingLights.empty() || assettrace::Enabled()) VisitObjects();
        } else {
            if (stereo::enabled && stereo::anchor.scene == m_number) {
                // Late head turns can expose objects outside the game camera. Keep its visibility bits
                // for lighting and game queries, widening only the submission to the headset.
                std::vector<uint8_t> saved;
                saved.reserve(objects.size());
                for (auto& o : objects) {
                    saved.push_back(o.visible);
                    o.visible = o.active && o.node >= 0 && size_t(o.node) < nodes.size() &&
                                (stereo::chase || o.node != stereo::anchor.observer);
                }
                const bool wasCulled = cull;
                cull = false;
                VisitObjects();
                SubmitVisited();
                cull = wasCulled;
                for (size_t i = 0; i < objects.size(); ++i) objects[i].visible = saved[i];
            } else {
                VisitObjects();
                if (!later) SubmitVisited();
            }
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
            if (stageFreeze && m_snapshot && later) {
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
    if (later) {
        if (!m_snapshot || m_snapshot.use_count() != 1) {
            // Two frozen views alternate while the builder holds one; each keeps its own batch memo.
            auto busy = std::move(m_snapshot);
            if (m_spare && m_spare.use_count() == 1) m_snapshot = std::move(m_spare);
            else m_snapshot = NewView(busy.get());
            m_spare = std::move(busy);
        }
        { FSW_VITA_PART(Freeze); m_snapshot->freeze(*this, list, st); }
        list.deferWorld([snapshot = m_snapshot, layout](render::DisplayList& target) {
            RenderStats stats;
            auto& view = snapshot->view;
            snapshot->Release();
            view.m_batches->retire();
            {
                FSW_VITA_PART(Submit);
                view.CullByDepth();
                view.SubmitVisited();
                view.m_visited.clear();
                for (int b = 0; b < 10; ++b)
                    view.m_frozenMeshes[b] = std::ranges::all_of(view.m_buckets[b], &Item::drawable);
            }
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
    m_batches->scene = this;
    // A headset's pictures find out for themselves which of the level's meshes walls hide (render/behind_walls.h).
    if (stereo::enabled && stereo::anchor.scene == m_number && m_occluders) {
        m_batches->fixed = m_occluders.get();
        list.level = m_occluders->buffer.level();
    }
    RenderWorld(list, layout, st);
    m_batches->fixed = nullptr;
}

void Scene::RenderWorld(render::DisplayList& list, const render::FrameLayout& layout, RenderStats* st) {
    LockFog();  // (fog locked on: buckets 9 and 0)
    if (renderFlags & 2) {
        FSW_VITA_PART(Opaque);
        RenderBucket(9, false, list, st);
        RenderBucket(0, false, list, st);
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
        if (renderFlags & 4) { FSW_VITA_PART(Bucket1); RenderBucket(1, false, list, st); }
        { FSW_VITA_PART(Bucket8); RenderBucket(8, true, list, st); }
        if (renderFlags & 0x40) { FSW_VITA_PART(Bucket4); RenderBucket(4, true, list, st); }
        if (renderFlags & 8) { FSW_VITA_PART(Bucket5); RenderBucket(5, false, list, st); }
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
    const size_t effectsFrom = list.draws().size();
    {
        FSW_VITA_PART(Effects);
#ifdef __vita__
        if (m_recorder) vita::worldStage.store(vita::WorldStage::Effects, std::memory_order_release);
#endif
        if (drawEffects) drawEffects(list, st);
        if (renderFlags & 0x80) RenderBucket(6, true, list, st);
        if (renderFlags & 0x100) RenderBucket(7, true, list, st);
    }
    // PC Render_Xbox 0x10164748 runs bloom after bucket 7 and has no FSBLUR depth pass. Its bloom knows the sky by the
    // picture's alpha, and the lock (D3DRS_COLORWRITEENABLE 7) keeps that as it is behind smoke. Without it the sky stopped
    // glowing wherever a trace of smoke passed, with a hard edge. The PS2 blooms before the effects and knows no such
    // mask (SetPS2RenderState leaves state 0x36 out).
    if (!ps2Picture) list.keepAlpha(effectsFrom);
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

// The shadows fall on what buckets 9 and 0 draw (RenderWorld). Each of these meshes is noted when it is first in the
// picture, and again where it has moved to.
void Scene::FindFloor() {
    m_floorKnown = render::shortVolumes;
    if (!m_floorKnown) return;
    m_floored.resize(nodes.size());
    std::vector<Vec3> at;
    for (int bucket : {9, 0})
        for (const Item& it : m_buckets[bucket]) {
            const Primitive* p = it.callback < 0 ? &meshes[size_t(it.mesh)].prims[size_t(it.prim)] : nullptr;
            if (!p || p->kind != PrimitiveKind::Static || !p->geometry || p->geometry->dynamic || it.world >= 0) {
                m_floorKnown = false;
                return;
            }
            const Mat4& world = World(it.node);
            auto& known = m_floored[size_t(it.node)];
            if (known.mesh == it.mesh && known.version == WorldVersion(it.node)) continue;
            known = {it.mesh, WorldVersion(it.node)};
            for (const auto& part : meshes[size_t(it.mesh)].prims) {
                if (part.kind != PrimitiveKind::Static || !part.geometry) continue;
                const auto& g = *part.geometry;
                at.resize(g.vertices.size());
                for (size_t i = 0; i < at.size(); ++i) {
                    const float* v = g.vertices[i].pos;
                    at[i] = TransformPoint({v[0], v[1], v[2]}, world);
                }
                for (size_t i = 0; i + 3 <= g.indices.size(); i += 3) {
                    const Vec3 &a = at[g.indices[i]], &b = at[g.indices[i + 1]], &c = at[g.indices[i + 2]];
                    m_floor->add({std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z})},
                                 {std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z})});
                }
            }
        }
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
    FindFloor();
    RenderBucket(2, true, list, st);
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
    rows.clear();
    if (indexedShadowVolumes && !geometry->stream.indices.empty()) {
        indexed = false;
        valid = ShadowVolumeRows(*geometry, matrices.data(), matrices.size(), light, view, projection, rows);
        return;
    }
    indexed = indexedShadowVolumes &&
              ProjectShadowVolumeIndexed(*geometry, matrices.data(), matrices.size(), light, view, projection,
                                         vertices, corners, floor.get(), box, render::volumesApart ? &column : nullptr);
    sided = indexed && render::volumesApart && geometry->closed && column.slope >= 0;
    valid = indexed || ProjectShadowVolume(*geometry, matrices.data(), matrices.size(), light, view, projection,
                                           vertices, floor.get());
}

// World() fills lazy parent transforms and the light manager carries state
// between items. Both stay on the caller. Only independent skinned volumes
// run on helpers, with both stencil passes appended in bucket order.
void Scene::FlushShadows(render::DisplayList& list, RenderStats* st) {
    if (render::posedVolumes) {
        // (worked out once the picture's moment between two ticks is known: DisplayList::poseVolumes)
        for (size_t i = 0; i < m_pending; ++i) {
            const auto& job = m_jobs[i];
            const auto& bind = meshes[size_t(nodes[size_t(job.node)].mesh)].bind;
            if (size_t(job.geometry->boneCount) > job.matrices.size() || job.geometry->vertices.size() > 32768) {
                if (st) ++st->skinnedSkipped;
                continue;
            }
            const uint32_t number = list.addVolume({job.geometry, job.floor, m_number, job.node, job.prim, ListCamera(list), job.light}, job.matrices,
                                                   bind.size() == job.matrices.size() ? std::span(bind) : std::span<const Mat4>());
            list.drawVolume(job.pass, number, render::volumesApart ? m_batches->boxOf(job, number, list) : 0);
            if (st) ++st->shadowVolumes, st->triangles += uint32_t(job.geometry->triangles.size()) * 2;
        }
        m_pending = 0;
        return;
    }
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
        if (!job.rows.empty()) {
            list.addVolume(job.pass, job.geometry->stream, job.rows);
            if (st) ++st->shadowVolumes, st->triangles += uint32_t(job.geometry->stream.indices.size() / 3) * 2;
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
    bool indexed = false;
    for (size_t i = 0; i < m_pending; ++i) {
        const auto& job = m_jobs[i];
        if (!job.valid || !job.indexed) continue;
        if (st) ++st->shadowVolumes, st->triangles += uint32_t(job.corners.size() / 3) * 2;
        if (job.corners.size() < 3) continue;
        if (list.level || render::volumesApart) {
            // A headset's pictures leave out what neither eye can see any of, and what the eyes are outside of is counted in
            // a cheaper way (DisplayList::outside): each volume is a draw of its own
            const Vec3 &a = job.box[0], &b = job.box[1];
            const auto boxed = list.addBoxed({0, ListCamera(list)}, {{a.x, a.y, a.z}, {b.x, b.y, b.z}}, job.sided ? &job.column : nullptr);
            list.addIndexed(job.pass[0], job.vertices.data(), job.vertices.size(), job.corners.data(), job.corners.size(), boxed);
            list.repeat(job.pass[1]);
            continue;
        }
        if (indexed) {
            if (list.extendIndexed(job.vertices, job.corners)) continue;
            list.repeat(m_jobs.front().pass[1]);
        }
        list.addIndexed(m_jobs.front().pass[0], job.vertices.data(), job.vertices.size(),
                        job.corners.data(), job.corners.size());
        indexed = true;
    }
    if (indexed) list.repeat(m_jobs.front().pass[1]);
    m_pending = 0;
}

// XBVideo::RenderShadowItem 0x406308: the object's RenderSetup, the sun2x light alone selected, the material
// g_PS2material_NULL with g_PS2shader_ShadowVolume, RenderPrimitive -> SHADER::Render -> MESH::Draw: a skinned
// shadow volume (MESH+0x38) through DrawSkinnedShadowVol, any other mesh through vu1shadowvolume program 0. Both
// programs draw the volume twice: the faces they keep at the batch's facing adding 8 (count + 1), then with the
// facing flipped adding 248 (count - 1).
void Scene::RenderShadowItem(const Item& it, render::DisplayList& list, RenderStats* st) {
    const Primitive& p = meshes[size_t(it.mesh)].prims[size_t(it.prim)];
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
        // ZeroSkinMesh::RenderSetup's matrices; DrawSkinnedShadowVol + vu1shadowvolume 0x01a0 (the volume
        // changes with the pose every frame); the first pass keeps the triangles whose screen cross product is
        // negative (counter-clockwise on screen: Vulkan's front faces), the second the others
        if (m_pending == m_jobs.size()) m_jobs.emplace_back();
        auto& job = m_jobs[m_pending++];
        job.node = it.node, job.prim = it.prim;
        job.geometry = p.shadow;
        job.floor = m_floorKnown ? m_floor : nullptr;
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
    u.material[0] = 50;
    if (m_floorKnown && !p.geometry->dynamic) {
        p.geometry->measureBounds();
        const auto& b = p.geometry->bounds;
        const auto half = [&](int k) {
            return std::fabs(b.half.x * world.m[0][k]) + std::fabs(b.half.y * world.m[1][k]) + std::fabs(b.half.z * world.m[2][k]);
        };
        const Vec3 at = TransformPoint(b.centre, world), reach{half(0), half(1), half(2)};
        // (the light is in the object's space, as its vertices)
        if (b.ready) u.material[0] = m_floor->reach(at - reach, at + reach, TransformVector(toLight, world), 50);
    }
    // This bucket has one directional light. Keep its two winding passes
    // together until the next callback or the end of the bucket.
    bool keep = false;
    m_batches->append(p, {m_number, it.node, it.prim, 0, 0, ListCamera(list), it.world < 0, ItemWhich(it)}, u, pass, 2,
                      render::CullMode::Back, keep);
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

uint16_t Scene::LightingOf(int node) const {
    for (const auto& o : objects)
        if (o.node == node && o.lighting < lightingSets.size()) return o.lighting;
    return 0;
}

void Scene::RenderNow(int node, render::DisplayList& list, RenderStats* st, uint8_t colourMask, const Mat4* texMatrix,
                      uint32_t colour, uint32_t which, uint16_t lighting) {
    m_colourMask = colourMask;
    m_texMatrix = texMatrix;
    m_which = which;
    m_lighting = lighting;
    const uint32_t tint = (colour & 0xff00ff00u) | ((colour & 0xffu) << 16) | ((colour >> 16) & 0xffu);
    RenderNowNode(node, list, st, tint);
    m_colourMask = 0xf;
    m_texMatrix = nullptr;
    m_which = 0;
    m_lighting = 0;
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
        // (what only casts a shadow is a plain hull round the thing itself)
        for (size_t i = 0; i < mesh.prims.size() && !(mesh.flags & 1); ++i) {
            const Primitive& p = mesh.prims[i];
            if (p.material < 0 || size_t(p.material) >= materials.size()) continue;
            Item it;
            it.key = 0;
            it.node = node;
            it.mesh = n.mesh;
            it.prim = int(i);
            it.lighting = p.lighting >= 3 ? p.lighting : m_lighting;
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
    const Primitive& p = meshes[size_t(it.mesh)].prims[size_t(it.prim)];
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
    const Primitive& p = meshes[size_t(it.mesh)].prims[size_t(it.prim)];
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
#ifndef __vita__
        // (a pane goes with its car in the pictures between two ticks, the splinters of a broken one fall)
        uint32_t which = ItemWhich(it);
        if (it.world < 0)
            if (uint32_t& own = m_panes[uint64_t(uint32_t(it.node)) << 32 | uint32_t(it.prim)]; !(which = own)) which = own = render::newThing();
        const render::MovingScope moving(list, which, world.Translation());
#endif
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
    render::PoseId pose{m_number, it.node, it.prim, 0, skinned ? int(prepared->skin.size()) : 0, ListCamera(list), it.world < 0, ItemWhich(it)};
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
        const auto& bind = meshes[size_t(it.mesh)].bind;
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
    pose.geometry = p.geometry->dynamic ? 0 : ref.geometry;
    if (p.geometry->dynamic) list.recordCloth(pose, ref.geometry, p.geometry->vertices);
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
            if (list.joinsLast(s, ref, geo.repeat, p.colours->repeat, render::meshBatchLimit) &&
                list.extendMeshDraw(s, ref, RepeatGeometry(geo), RepeatColours(*p.colours), render::meshBatchLimit)) {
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
    // The PC's particles have their own programs (VSH_Particles 0x106186b0, PSH_Particles 0x10618890): three tenths of
    // the level's fog, on the curve 2^-(density x depth), and it thins the alpha too. They have no alpha test: whatever
    // is not 0 shows.
    const bool pcParticle = sm.particle && !ps2Picture;
    if (pcParticle) s.alphaRef = 0;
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
        float clearAt = -1, clear = 1;  // pcParticle: a quad that faces the camera has one depth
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
                if (pcParticle) {
                    if (std::abs(depth - clearAt) > .01f) {
                        clearAt = depth;
                        clear = fogOn && levelFog ? std::exp2(std::min(-.3f * fog.density * depth, 0.f)) : 1.f;
                    }
                    o.fog = uint8_t(clear * 255.f);
                    o.a = uint8_t(std::min(f[3] * float(c >> 24 & 0xff) * (clear + .1f), 128.f));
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

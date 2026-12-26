#include "scene/rigid_layout.h"

#include "render/mesh_batch.h"
#include "scene/scene.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fsw::scene {
namespace {
using Bounds = MeshGeometry::Bounds;

// Enclose the actual child boxes used by DrawPlanes, including rounding
// in their centres and half extents. Round outwards again after choosing
// the parent's binary32 centre. An overflow disables the parent test.
struct GroupBounds {
    struct Axis {
        double lo = INFINITY, hi = -INFINITY;
        void include(float c, float h) {
            lo = std::min(lo, double(c) - h);
            hi = std::max(hi, double(c) + h);
        }
        bool finish(float& c, float& h) const {
            c = float((lo + hi) * .5);
            const double radius = std::max(double(c) - lo, hi - double(c));
            if (radius > std::numeric_limits<float>::max()) return false;
            h = float(radius);
            if (h < radius) h = std::nextafter(h, INFINITY);
            return std::isfinite(c) && std::isfinite(h);
        }
    } x, y, z;
    void include(const Bounds& b) {
        x.include(b.centre.x, b.half.x);
        y.include(b.centre.y, b.half.y);
        z.include(b.centre.z, b.half.z);
    }
    Bounds finish() const {
        Bounds b;
        b.ready = x.finish(b.centre.x, b.half.x) && y.finish(b.centre.y, b.half.y) &&
                  z.finish(b.centre.z, b.half.z);
        return b;
    }
};

// Match the contiguous ranges of Batches::append. A material with
// culling disabled can join both kinds of strip. Never split or reorder
// an individual descriptor to manufacture a match.
bool opaque(const Primitive& p, const Scene& scene, render::CullMode& face) {
    if (p.kind != PrimitiveKind::Static || !p.geometry || p.geometry->dynamic || p.geometry->skinned ||
        (p.descFlags & 1) || size_t(p.material) >= scene.materials.size()) return false;
    const auto& sm = scene.materials[p.material];
    const auto& m = sm.m;
    const auto& g = *p.geometry;
    // The remaining buckets are sorted or use a different pass.
    if (m.bucket != 9 && m.bucket != 0 && m.bucket != 1 && m.bucket != 5) return false;
    if (sm.fixedPipeline || sm.envSurface >= 0 || m.b8 || m.states[RS_ALPHABLEND] || !m.states[RS_ZWRITE] ||
        !m.states[RS_ZENABLE] || m.states[RS_ZFUNC] != 4 || !p.colours || g.vertices.empty() ||
        g.vertices.size() != p.colours->rgba.size() || g.vertices.size() > render::shortMeshLimit ||
        g.indices.empty() || g.indices.size() > UINT32_MAX) return false;
    const int cull = m.states[RS_CULL];
    const auto mode = cull == 1 ? render::CullMode::None : cull == 2 ? render::CullMode::Front : render::CullMode::Back;
    size_t next = 0;
    for (const auto& run : g.runs) {
        if (!run.count) continue;
        const auto actual = run.culled ? mode : render::CullMode::None;
        if ((next && face != actual) || run.first != next || run.count % 3 || run.count > g.indices.size() - next)
            return false;
        face = actual;
        next += run.count;
    }
    return next == g.indices.size();
}
}  // namespace

void RigidLayout::prepare(const Scene& scene, unsigned transformLimit) {
    m_offsets.clear();
    m_groups.clear();
    m_pieces.clear();
    m_offsets.reserve(scene.meshes.size() + 1);
    for (const auto& mesh : scene.meshes) {
        m_offsets.push_back(uint32_t(m_groups.size()));
        if (mesh.skin || mesh.palette || (mesh.flags & 1) || mesh.prims.size() < 2 || transformLimit < 2) continue;
        GroupBounds group;
        Group pending{};
        unsigned vertices = 0;
        uint32_t indices = 0;
        auto flush = [&] {
            if (pending.count > 1) {
                pending.bounds = group.finish();
                m_groups.push_back(pending);
            } else if (pending.count) m_pieces.pop_back();
            pending.count = vertices = indices = 0;
            group = {};
        };
        for (size_t i = 0; i < mesh.prims.size(); ++i) {
            const auto& p = mesh.prims[i];
            // PC exports often have only one descriptor per material.
            // Avoid measuring or retaining those singletons here.
            if (pending.count && pending.material != p.material) flush();
            if (!pending.count && (i + 1 == mesh.prims.size() || mesh.prims[i + 1].material != p.material))
                continue;
            render::CullMode face{};
            if (!opaque(p, scene, face)) {
                flush();
                continue;
            }
            const auto& g = *p.geometry;
            g.measureBounds();
            const auto& b = g.bounds;
            if (!b.ready || !std::isfinite(b.centre.x) || !std::isfinite(b.centre.y) || !std::isfinite(b.centre.z) ||
                !std::isfinite(b.half.x) || !std::isfinite(b.half.y) || !std::isfinite(b.half.z)) {
                flush();
                continue;
            }
            if (pending.count && (pending.cull != face || pending.count == transformLimit ||
                                  vertices + g.vertices.size() > render::shortMeshLimit ||
                                  g.indices.size() > UINT32_MAX - indices)) flush();
            if (!pending.count)
                pending = {{}, uint32_t(i), uint32_t(m_pieces.size()), 0, p.material, face,
                           uint8_t(scene.materials[p.material].m.bucket)};
            group.include(g.bounds);
            m_pieces.push_back({p.geometry, p.colours, indices});
            ++pending.count;
            vertices += unsigned(g.vertices.size());
            indices += uint32_t(g.indices.size());
        }
        flush();
    }
    m_offsets.push_back(uint32_t(m_groups.size()));
}

std::span<const RigidLayout::Group> RigidLayout::groups(size_t mesh) const {
    if (m_offsets.empty() || mesh >= m_offsets.size() - 1) return {};
    return std::span(m_groups).subspan(m_offsets[mesh], m_offsets[mesh + 1] - m_offsets[mesh]);
}

std::vector<render::RigidMeshPart> RigidLayout::parts(const Group& group) const {
    std::vector<render::RigidMeshPart> result;
    result.reserve(group.count);
    for (const auto& p : pieces(group))
        result.push_back({p.geometry->vertices, p.geometry->indices, p.colours->rgba});
    return result;
}

bool RigidLayout::matches(const Scene& scene, const Mesh& mesh, const Group& group) const {
    if (mesh.skin || mesh.palette || (mesh.flags & 1) || group.firstPrim > mesh.prims.size() ||
        group.count > mesh.prims.size() - group.firstPrim) return false;
    size_t i = group.firstPrim;
    for (const auto& piece : pieces(group)) {
        const auto& p = mesh.prims[i++];
        render::CullMode face{};
        if (p.geometry != piece.geometry || p.colours != piece.colours || p.material != group.material ||
            !opaque(p, scene, face) || face != group.cull || scene.materials[p.material].m.bucket != group.bucket)
            return false;
    }
    return true;
}
}  // namespace fsw::scene

#pragma once
// A box for a compacted rigid vertex stream, addressed in that stream's
// final order. Storing six indices keeps both source precision and the
// exact rounding of MeshGeometry::measureBounds without another vertex walk.
#include "scene/mesh_data.h"
#include <span>

namespace fsw::scene {
struct MeshExtrema {
    uint16_t low[3]{}, high[3]{};

    bool select(std::span<const render::MeshVertex> vertices) {
        if (vertices.empty() || vertices.size() > UINT16_MAX) return false;
        *this = {};
        for (size_t i = 0; i < vertices.size(); ++i) {
            for (unsigned k = 0; k < 3; ++k) {
                const float x = vertices[i].pos[k];
                if (!std::isfinite(x)) return false;
                if (x < vertices[low[k]].pos[k]) low[k] = uint16_t(i);
                if (x > vertices[high[k]].pos[k]) high[k] = uint16_t(i);
            }
        }
        return true;
    }

    bool apply(MeshGeometry& g) const {
        if (g.dynamic || g.skinned) return false;
        float a[3], b[3];
        for (unsigned k = 0; k < 3; ++k) {
            if (low[k] >= g.vertices.size() || high[k] >= g.vertices.size()) return false;
            a[k] = g.vertices[low[k]].pos[k];
            b[k] = g.vertices[high[k]].pos[k];
            if (!(a[k] <= b[k]) || !std::isfinite(b[k] + a[k]) || !std::isfinite(b[k] - a[k])) return false;
        }
        const Vec3 lo{a[0], a[1], a[2]}, hi{b[0], b[1], b[2]};
        g.bounds = {(hi + lo) * .5f, (hi - lo) * .5f, true};
        return true;
    }
};
static_assert(sizeof(MeshExtrema) == 12);
}  // namespace fsw::scene

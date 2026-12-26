#pragma once

#include "render/draw_state.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace fsw::scene {

// Batches::flush keeps the last permutation of each uninterrupted
// depth-writing span. Prepare compact sort keys only when the old
// permutation no longer works. Never reuse texture handles across loads.
class OpaqueOrder {
public:
    // On failure leave the permutation intact for the full comparator.
    // This is separate from ZeroBucket::Sort and its equal-key ordering.
    template<class Range, class Material>
    bool prepare(const std::vector<Range>& ranges, const std::vector<Material>& materials,
                 std::span<uint32_t> permutation) {
        constexpr uint32_t indexMask = 511;
        if (ranges.size() > indexMask + 1 || ranges.size() != permutation.size()) return false;
        m_keys.clear();
        for (size_t i = 0; i < ranges.size(); ++i) {
            const auto& r = ranges[i];
            // Position breaks ties exactly when ordinals and the runs
            // of each descriptor are in submission order.
            if (r.object >= materials.size() || r.cull > render::CullMode::Front ||
                (i && (r.ordinal < ranges[i - 1].ordinal ||
                       (r.ordinal == ranges[i - 1].ordinal && r.first <= ranges[i - 1].first)))) return false;
            const auto& m = materials[r.object];
            if (m.count < 1 || m.count > 3 || m.pass[0].secondTexture) return false;
            const uint32_t texture = m.pass[0].texture;
            const uint32_t layer = m.count > 1 ? m.pass[1].texture : 0;
            if (texture >= 1024 || layer >= 512) return false;
            // In comparison order, 10 bits of texture, 2 of culling,
            // 2 of pass count, 9 of layer and 9 of position.
            m_keys.push_back((texture << 22) | (uint32_t(r.cull) << 20) | (uint32_t(m.count) << 18) |
                             (layer << 9) | uint32_t(i));
        }
        std::sort(m_keys.begin(), m_keys.end());
        for (size_t i = 0; i < m_keys.size(); ++i) permutation[i] = m_keys[i] & indexMask;
        return true;
    }

private:
    std::vector<uint32_t> m_keys;
};

}  // namespace fsw::scene

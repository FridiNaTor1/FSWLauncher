#include "scene/shadow_floor.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fsw::scene {
int ShadowFloor::cell(float x) {
    const float at = std::floor(x * (1 / kCell)) + kSide / 2;
    return at >= 0 && at < kSide ? int(at) : -1;
}

void ShadowFloor::add(const Vec3& lo, const Vec3& hi) {
    if (m_low.empty()) m_low.assign(size_t(kSide) * kSide, std::numeric_limits<float>::max());
    const auto inside = [](float x) { return std::clamp(x, -kSide / 2 * kCell, kSide / 2 * kCell - .001f); };
    const int x0 = cell(inside(lo.x)), x1 = cell(inside(hi.x)), z0 = cell(inside(lo.z)), z1 = cell(inside(hi.z));
    for (int z = z0; z <= z1; ++z)
        for (int x = x0; x <= x1; ++x) {
            float& low = m_low[size_t(z * kSide + x)];
            low = std::min(low, lo.y);
        }
}

float ShadowFloor::reach(const Vec3& lo, const Vec3& hi, const Vec3& toLight, float most) const {
    if (m_low.empty() || !(toLight.y > 0)) return most;
    // From the far end back to the first place where the box is not under the ground
    const float side = std::max(std::fabs(toLight.x), std::fabs(toLight.z)) * most;
    const int steps = std::clamp(int(side * (2 / kCell)) + 1, 1, 256);
    const float step = most / float(steps);
    for (int i = steps; i-- > 0;) {
        // Between two steps: the ground under both, the height at the nearer one
        const float a = float(i) * step, b = a + step;
        const float x0 = lo.x - std::max(toLight.x * a, toLight.x * b), x1 = hi.x - std::min(toLight.x * a, toLight.x * b);
        const float z0 = lo.z - std::max(toLight.z * a, toLight.z * b), z1 = hi.z - std::min(toLight.z * a, toLight.z * b);
        const int cx0 = cell(x0), cx1 = cell(x1), cz0 = cell(z0), cz1 = cell(z1);
        if (cx0 < 0 || cx1 < 0 || cz0 < 0 || cz1 < 0) return b;
        float low = std::numeric_limits<float>::max();
        for (int z = cz0; z <= cz1; ++z)
            for (int x = cx0; x <= cx1; ++x) low = std::min(low, m_low[size_t(z * kSide + x)]);
        // (5 cm: the rounding, and faces that would lie in the ground)
        const float needed = (hi.y - low + .05f) / toLight.y;
        if (needed > a) return std::min(std::max(needed, 0.f), b);
    }
    return 0;
}
}  // namespace fsw::scene

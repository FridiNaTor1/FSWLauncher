#include "effects/projector.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "game/physics.h"

namespace fsw::effects {

using scene::Mat4;
using scene::Vec3;

namespace {

constexpr size_t kVertexLimit = 0x300;
// Clipping a convex triangle against six planes adds at most six corners.
using Polygon = std::array<Vec3, 9>;

float Component(const Vec3& v, int axis) {
    return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
}

size_t Clip(Polygon& polygon, size_t count, int axis, float sign, float limit) {
    Polygon clipped;
    size_t n = 0;
    Vec3 previous = polygon[count - 1];
    float previousDistance = limit - sign * Component(previous, axis);
    for (size_t i = 0; i < count; ++i) {
        const Vec3 point = polygon[i];
        const float distance = limit - sign * Component(point, axis);
        if ((previousDistance < 0.0f && distance > 0.0f) || (previousDistance > 0.0f && distance < 0.0f)) {
            const float t = previousDistance / (previousDistance - distance);
            clipped[n++] = previous + (point - previous) * t;
        }
        if (distance >= 0.0f) clipped[n++] = point;
        previous = point;
        previousDistance = distance;
    }
    std::copy_n(clipped.begin(), n, polygon.begin());
    return n;
}

}  // namespace

std::vector<scene::ImmediateVertex> BuildProjection(const Mat4& matrix, const Vec3& halfSize, float bias) {
    std::vector<scene::ImmediateVertex> vertices;
    if (!(halfSize.x > 0.0f && halfSize.y > 0.0f && halfSize.z > 0.0f)) return vertices;
    const Vec3 x = matrix.Row(0), y = matrix.Row(1), z = matrix.Row(2), centre = matrix.Translation();
    Vec3 extent;
    for (int i = 0; i < 3; ++i) {
        const float radius = std::fabs(Component(x, i)) * halfSize.x +
                             std::fabs(Component(y, i)) * halfSize.y +
                             std::fabs(Component(z, i)) * halfSize.z;
        if (i == 0) extent.x = radius;
        else if (i == 1) extent.y = radius;
        else extent.z = radius;
    }
    const auto local = [&](const Vec3& world) {
        const Vec3 d = world - centre;
        return Vec3{scene::Dot(d, x), scene::Dot(d, y), scene::Dot(d, z)};
    };
    const auto emit = [&](const Vec3& p) {
        scene::ImmediateVertex vertex;
        vertex.pos = centre + x * (p.x - bias) + y * p.y + z * p.z;
        vertex.u = std::clamp(p.z * (0.5f / halfSize.z) + 0.5f, 0.0f, 1.0f);
        vertex.v = std::clamp(p.y * (0.5f / halfSize.y) + 0.5f, 0.0f, 1.0f);
        const float depth = p.x * (0.5f / halfSize.x) + 0.5f;
        const float opacity = std::clamp(std::min(depth * 20.0f, (1.0f - depth) * 2.5000002f), 0.0f, 1.0f);
        vertex.colour = (uint32_t(opacity * 255.0f) << 24) | 0x00808080u;
        vertices.push_back(vertex);
    };
    game::CHavokManager::Get()->VisitStaticTriangles(centre - extent, centre + extent,
        [&](const Vec3& a, const Vec3& b, const Vec3& c) {
            if (scene::Dot(scene::Cross(b - a, c - a), x) > 0.0f) return true;
            Polygon polygon{local(a), local(b), local(c)};
            size_t count = 3;
            for (int axis = 0; axis < 3 && count >= 3; ++axis) {
                const float limit = Component(halfSize, axis);
                count = Clip(polygon, count, axis, 1.0f, limit);
                if (count >= 3) count = Clip(polygon, count, axis, -1.0f, limit);
            }
            for (size_t i = 1; i + 1 < count; ++i) {
                emit(polygon[0]);
                emit(polygon[i]);
                emit(polygon[i + 1]);
                if (vertices.size() == kVertexLimit) return false;
            }
            return true;
        });
    return vertices;
}

}  // namespace fsw::effects

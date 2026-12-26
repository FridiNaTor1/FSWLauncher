#pragma once
// Which label belongs to which button on a picture of a controller, and the line between the two: straight ones first,
// then with one bend round another button, and no two crossing. As in SafeHouse's controls page (MIT).
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace fsw::prompts {

struct Point {
    float x, y;
};
inline float distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

struct LabelRoutes {
    std::vector<size_t> order;  // the button (an index of `target`) of each label's place
    std::vector<Point> bend;    // of each place's line; the button itself: none
    std::vector<float> side;    // how large each button can be drawn without touching another one
};

// `anchor`: the labels' places, the first one top left, the last one bottom right. `width`: of the whole screen
inline LabelRoutes routeLabels(const std::vector<Point>& anchor, const std::vector<Point>& target, float width) {
    const size_t count = anchor.size();
    LabelRoutes routes{std::vector<size_t>(count), std::vector<Point>(count), std::vector<float>(count)};
    auto& [order, bend, side] = routes;
    for (size_t i = 0; i < count; ++i) {
        order[i] = i;
        side[i] = 24;
        // A custom stick click shares the stick's centre with its axis. Both leaders reach that stick.
        for (Point other : target)
            if (const float gap = distance(target[i], other); gap > 0) side[i] = std::min(side[i], gap);
    }

    auto hits = [&](Point a, Point b, size_t self) {
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float length2 = dx * dx + dy * dy;
        if (!length2) return false;
        for (size_t j = 0; j < count; ++j) {
            if (target[j].x == target[self].x && target[j].y == target[self].y) continue;
            const float x = target[j].x - a.x, y = target[j].y - a.y;
            const float t = std::clamp((dx * x + dy * y) / length2, 0.f, 1.f);
            const float u = x - t * dx, v = y - t * dy;
            const float radius = side[j] * .5f + 1;
            if (u * u + v * v < radius * radius) return true;
        }
        return false;
    };
    struct Path { float length; Point elbow; };
    std::vector<Path> paths(count * count);
    for (size_t i = 0; i < count; ++i) {
        const Point a = anchor[i];
        for (size_t j = 0; j < count; ++j) {
            const Point b = target[j];
            Path& path = paths[i * count + j];
            path = {distance(a, b), b};
            if (!hits(a, b, j)) continue;
            path.length += width;  // worse than any clear path across the picture
            for (int x = -4; x <= 4; ++x)
                for (int y = -4; y <= 4; ++y) {
                    const Point m{b.x + 12 * float(x), b.y + 12 * float(y)};
                    if (m.x <= anchor.front().x || m.x >= anchor.back().x ||
                        m.y < anchor.front().y || m.y > anchor.back().y) continue;
                    const float length = distance(a, m) + distance(m, b);
                    if (length < path.length && !hits(a, m, j) && !hits(m, b, j)) path = {length, m};
                }
        }
    }
    // Exchanging the labels of crossing straight leaders shortens their total length.
    bool changed;
    do {
        changed = false;
        for (size_t i = 0; i < count; ++i)
            for (size_t j = i + 1; j < count; ++j) {
                const size_t a = order[i], b = order[j];
                if (paths[i * count + b].length + paths[j * count + a].length + .01f <
                    paths[i * count + a].length + paths[j * count + b].length) {
                    std::swap(order[i], order[j]);
                    changed = true;
                }
            }
    } while (changed);
    for (size_t i = 0; i < count; ++i) bend[i] = paths[i * count + order[i]].elbow;
    return routes;
}

}  // namespace fsw::prompts

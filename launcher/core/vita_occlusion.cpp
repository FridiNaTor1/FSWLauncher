// Xbox packages have an OCC1 triangle soup instead of the OCC_ box
// triggers used by GameSimWorld::LoadAll (0x1698b0). Recover interior
// boxes for the existing draw test. Never add triggers to the world.
#include "vita_scene.h"
#include <ostream>
#include "import/pc/handheld.h"
#include "scene/scene_math.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <tuple>

namespace fsw::vita {
namespace {
using scene::Vec3;
using Triangle = std::array<Vec3, 3>;
using pc::handheld::DrawBox;

// Sample every half metre. The grid and triangle limits bound the
// scratch space even when a mod has bad coordinates or counts.
struct Grid {
    int left, top, width, depth;
    std::vector<uint8_t> layers;
    std::vector<uint8_t> covered;
    size_t index(int x, int z) const { return size_t(z * width + x); }
};

// Intersect the slice with the walls. Preserve the direction of each
// segment to distinguish an interior from the alley between two walls.
// A sample needs an entry followed by an exit on BOTH horizontal axes.
bool slice(Grid& grid, std::span<const Triangle> triangles, float y, bool alongX) {
    const int offset = alongX ? grid.left : grid.top;
    const int first = alongX ? grid.top : grid.left;
    std::vector<std::vector<std::pair<float, bool>>> rows(alongX ? grid.depth : grid.width);
    const auto column = [=](Vec3 p) { return alongX ? p.x : p.z; };
    const auto row = [=](Vec3 p) { return alongX ? p.z : p.x; };
    size_t crossings = 0;
    for (const auto& face : triangles) {
        Vec3 ends[2];
        int count = 0;
        for (int i = 0; i < 3; ++i) {
            auto a = face[i], b = face[(i + 1) % 3];
            if ((a.y <= y) == (b.y <= y)) continue;
            ends[a.y > y] = a + (b - a) * ((y - a.y) / (b.y - a.y));
            ++count;
        }
        if (count != 2) continue;
        float a = row(ends[0]), b = row(ends[1]);
        const bool entering = alongX ? b < a : b > a;
        for (int r = int(std::ceil(std::min(a, b))); r < std::max(a, b); ++r) {
            if (++crossings > 250000) return false;
            const float x = std::lerp(column(ends[0]), column(ends[1]), (r - a) / (b - a));
            rows[r - first].emplace_back(x - offset, entering);
        }
    }
    for (int r = 0; r < int(rows.size()); ++r) {
        auto& rowHits = rows[r];
        std::sort(rowHits.begin(), rowHits.end());
        for (size_t i = 1; i < rowHits.size(); ++i) {
            const auto [enter, inside] = rowHits[i - 1];
            if (!inside || rowHits[i].second) continue;
            for (int x = int(std::ceil(enter)); x < rowHits[i].first; ++x)
                grid.covered[alongX ? grid.index(x, r) : grid.index(r, x)] |= alongX ? 1 : 2;
        }
    }
    return true;
}

struct Region {
    int x, z, w, d, h;
    int volume() const { return w * d * h; }
};

// At each height, find maximal solid rectangles ending on this row.
// The stack holds the first column of each increasing run of depths.
bool rectangles(const Grid& grid, int height, std::vector<Region>& regions) {
    std::vector<int> depths(grid.width);
    std::vector<std::pair<int, int>> stack;
    for (int z = 0; z < grid.depth; ++z) {
        stack.clear();
        for (int x = 0; x < grid.width; ++x) {
            auto& d = depths[x];
            d = grid.layers[grid.index(x, z)] >= height ? d + 1 : 0;
            int first = x;
            while (!stack.empty() && stack.back().second > d) {
                const auto [left, run] = stack.back();
                stack.pop_back();
                first = left;
                // Leave out thin walls and small furnishings.
                if (x - left < 5 || run < 5 || (x - left) * run < 80) continue;
                if (regions.size() >= 500000) return false;
                regions.push_back({left, z + 1 - run, x - left, run, height});
            }
            if (d && (stack.empty() || stack.back().second < d)) stack.emplace_back(first, d);
        }
    }
    return true;
}

std::vector<DrawBox> interiors(std::span<const uint8_t> bytes) {
    static_assert(sizeof(Triangle) == 36);
    if (bytes.size() < 8 || std::memcmp(bytes.data(), "OCC1", 4)) return {};
    uint32_t count;
    std::memcpy(&count, bytes.data() + 4, sizeof count);
    if (!count || count > 12000 || count * sizeof(Triangle) != bytes.size() - 8) return {};
    std::vector<Triangle> triangles(count);
    std::memcpy(triangles.data(), bytes.data() + 8, bytes.size() - 8);
    int x0 = 10000, z0 = 10000, x1 = -10000, z1 = -10000, height = 0;
    for (auto& triangle : triangles) {
        for (auto& p : triangle) {
            if (!(std::abs(p.x) <= 4096 && std::abs(p.y) <= 4096 && std::abs(p.z) <= 4096)) return {};
            p = p * 2;
            x0 = std::min(x0, int(std::floor(p.x)) - 1);
            z0 = std::min(z0, int(std::floor(p.z)) - 1);
            x1 = std::max(x1, int(std::ceil(p.x)) + 1);
            z1 = std::max(z1, int(std::ceil(p.z)) + 1);
            height = std::max(height, std::min(48, int(p.y)));
        }
    }
    Grid grid{x0, z0, x1 - x0 + 1, z1 - z0 + 1, {}, {}};
    if (grid.width > 2048 || grid.depth > 2048) return {};
    grid.layers.resize(grid.width * grid.depth);
    grid.covered.resize(grid.layers.size());
    std::vector<Region> regions;
    for (int h = 1; h <= height; ++h) {
        std::fill(grid.covered.begin(), grid.covered.end(), 0);
        // Offset from integral heights to avoid coplanar floors.
        const float y = h + 1.f / 32;
        if (!slice(grid, triangles, y, true) || !slice(grid, triangles, y, false)) return {};
        for (size_t i = 0; i < grid.layers.size(); ++i)
            if (grid.covered[i] == 3 && grid.layers[i] == h - 1) ++grid.layers[i];
        if (h >= 6 && !rectangles(grid, h, regions)) return {};
    }
    // Prefer large interiors. Do not fill the view with overlapping
    // projections of the same building. Keep ties in scan order.
    std::stable_sort(regions.begin(), regions.end(), [](auto a, auto b) { return a.volume() > b.volume(); });
    std::vector<Region> chosen;
    std::vector<DrawBox> boxes;
    for (const auto& r : regions) {
        int overlap = 0;
        for (const auto& other : chosen) {
            int w = std::min(r.x + r.w, other.x + other.w) - std::max(r.x, other.x);
            int d = std::min(r.z + r.d, other.z + other.d) - std::max(r.z, other.z);
            if (w > 0 && d > 0) overlap += w * d;
            if (overlap > r.w * r.d / 5) break;
        }
        if (overlap > r.w * r.d / 5) continue;
        chosen.push_back(r);
        const float halfX = (r.w - 1) * .25f, halfZ = (r.d - 1) * .25f;
        boxes.push_back({(x0 + r.x) * .5f + halfX, (z0 + r.z) * .5f + halfZ,
                         r.h * .5f - .25f, halfX, halfZ});
        if (boxes.size() == pc::handheld::maxDrawBoxes) break;
    }
    return boxes;
}
}  // namespace

void writeDrawBoxes(std::ostream& out, std::span<const uint8_t> bytes) {
    const auto boxes = interiors(bytes);
    const uint32_t count = uint32_t(boxes.size());
    out.write(reinterpret_cast<const char*>(&count), sizeof count);
    if (count) out.write(reinterpret_cast<const char*>(boxes.data()), count * sizeof(DrawBox));
}
}  // namespace fsw::vita

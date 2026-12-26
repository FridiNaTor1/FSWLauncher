// The light on the props that the common game adds to a level (level_corrections.cpp). They have the picture of another prop
// of their model, and on the PS2 that has the light of its place in the colours of its vertices. So it is taken from the one
// that stands on ground of the most similar colour.
#include <array>
#include <cmath>
#include <limits>
#include <optional>

#include "import/canonical.h"
#include "import/level.h"
#include "import/mesh.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
using Colour = std::array<float, 3>;
Vec3 To(const Matrix& a, Vec3 p) {
    const auto& m = a.m;
    return {p.x * m[0][0] + p.y * m[1][0] + p.z * m[2][0] + m[3][0], p.x * m[0][1] + p.y * m[1][1] + p.z * m[2][1] + m[3][1],
            p.x * m[0][2] + p.y * m[1][2] + p.z * m[2][2] + m[3][2]};
}
Vec3 World(const ObjectTree& tree, int object, Vec3 p) {
    for (; object >= 0; object = tree.objects[size_t(object)].parent) p = To(tree.objects[size_t(object)].local, p);
    return p;
}
struct Probe { Vec3 at; float height = -std::numeric_limits<float>::max(); Colour colour{}; };

// Where the level's own triangles are below the probes, and how light
void Ground(const WldPak& pak, const ObjectTree& tree, std::vector<Probe>& probes) {
    for (size_t o = 0; o < tree.objects.size(); ++o) {
        int root = int(o);
        while (tree.objects[size_t(root)].parent >= 0) root = tree.objects[size_t(root)].parent;
        Mesh mesh;
        const int own = tree.objects[o].mesh;
        if (!(tree.objects[size_t(root)].flags & Object::kLevelTile) || own < 0 || uint32_t(own) >= pak.count(ZERO_MESH) || !ReadMesh(pak, ZERO_MESH, uint32_t(own), mesh)) continue;
        for (const auto& part : mesh.primitives) {
            Geometry g;
            if (!ReadGeometry(pak, uint32_t(part.descriptor), false, g)) continue;
            const auto& colours = g.light.empty() ? g.diffuse : g.light;
            if (colours.empty()) continue;
            std::vector<Vec3> at;
            for (const auto& p : g.position) at.push_back(World(tree, int(o), {p[0], p[1], p[2]}));
            for (size_t t = 0; t + 2 < g.triangles.size(); t += 3) {
                const uint32_t v[3] = {g.triangles[t], g.triangles[t + 1], g.triangles[t + 2]};
                const Vec3 &a = at[v[0]], &b = at[v[1]], &c = at[v[2]];
                const float area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
                if (std::fabs(area) < 1e-6f) continue;
                for (Probe& p : probes) {
                    const float second = ((p.at.x - a.x) * (c.z - a.z) - (c.x - a.x) * (p.at.z - a.z)) / area;
                    const float third = ((b.x - a.x) * (p.at.z - a.z) - (p.at.x - a.x) * (b.z - a.z)) / area;
                    if (second < 0 || third < 0 || second + third > 1) continue;
                    const float height = a.y + (b.y - a.y) * second + (c.y - a.y) * third;
                    if (height > p.at.y + 0.5f || height < p.height) continue;
                    p.height = height;
                    for (unsigned k = 0; k < 3; ++k) {
                        const auto part = [&](uint32_t i) { return float(colours[i] >> 8 * k & 255); };
                        p.colour[k] = part(v[0]) * (1 - second - third) + part(v[1]) * second + part(v[2]) * third;
                    }
                }
            }
        }
    }
}
}  // namespace

int LitAlike(const WldPak& pak, const ObjectTree& tree, Vec3 place, const std::vector<int>& objects) {
    if (objects.empty()) return -1;
    if (!pak.ps2() || objects.size() == 1) return objects[0];
    std::vector<Vec3> places{place};
    for (const int o : objects) places.push_back(World(tree, o, {}));
    constexpr float kAround[][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    std::vector<Probe> probes;
    for (const Vec3& p : places)
        for (const auto& [x, z] : kAround) probes.push_back({{p.x + x, p.y, p.z + z}});
    Ground(pak, tree, probes);
    // The middle of those with ground not far below them
    const auto colour = [&](size_t i) -> std::optional<Colour> {
        Colour sum{};
        int n = 0;
        for (size_t k = i * std::size(kAround); k < (i + 1) * std::size(kAround); ++k)
            if (probes[k].at.y - probes[k].height < 2) {
                ++n;
                for (size_t c = 0; c < 3; ++c) sum[c] += probes[k].colour[c];
            }
        for (float& c : sum) c /= float(std::max(n, 1));
        return n ? std::optional(sum) : std::nullopt;
    };
    const auto here = colour(0);
    int best = objects[0];
    float least = std::numeric_limits<float>::max();
    for (size_t i = 0; here && i < objects.size(); ++i)
        if (const auto there = colour(i + 1)) {
            float away = 0;
            for (size_t c = 0; c < 3; ++c) away += std::fabs(std::log2(((*there)[c] + 4) / ((*here)[c] + 4)));
            if (away < least) least = away, best = objects[i];
        }
    return best;
}
}  // namespace fswth::import

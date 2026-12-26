#pragma once
// The shadow volumes of a level's meshes: has one a hole, a headset's pictures have to count its faces behind what is seen
// (render::DisplayList::outside), which costs far more.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "scene/mesh_data.h"
#include "scene/scene.h"
#include "scene/shadow_volume.h"

struct ShadowHoles {
    int volumes = 0, open = 0;
    size_t points = 0, faces = 0, pointsOnce = 0, facesOnce = 0;
    size_t corners = 0, elsewhere = 0;  // of the volumes for random poses and lights: how many the joined volume has at another place

    void add(const fsw::scene::Scene& level, const char* name) {
        using namespace fsw;
        int here = 0, holes = 0;
        for (const scene::Mesh& m : level.meshes) {
            if (!(m.flags & 1)) continue;
            for (const scene::Primitive& p : m.prims) {
                if (!p.shadow && !p.geometry) continue;
                ++here;
                if (p.shadow) holes += !joined(*p.shadow);
                else scene::checkClosed(*p.geometry), holes += !p.geometry->closed;
            }
        }
        if (holes) std::printf("  %s: %d of %d shadow volumes have a hole\n", name, holes, here);
        volumes += here, open += holes;
    }
    // No hole anywhere, and joined they are what they were
    bool good() const { return volumes > 0 && !open && elsewhere * 10000 <= corners; }
    void print(const char* what) const {
        std::printf("%s: %d shadow volumes in the levels, %d with a hole; the skinned ones once: %zu of %zu points, %zu of %zu faces, "
                    "%zu of %zu corners elsewhere\n", what, volumes, open, pointsOnce, points, facesOnce, faces, elsewhere, corners);
    }

private:
    std::mt19937 m_random{1};
    float real(float a, float b) { return a + (b - a) * float(m_random() % 100001) * 1e-5f; }

    bool joined(const fsw::scene::ShadowVolumeGeometry& was) {
        using namespace fsw::scene;
        auto once = was;
        once.join();
        points += was.vertices.size(), pointsOnce += once.vertices.size();
        faces += was.faces.size(), facesOnce += once.faces.size();
        for (int pose = 0; pose < 8; ++pose) {
            const Vec3 axis = Normalize({real(-1, 1), real(-1, 1), real(-1, 1)}), at{real(-200, 200), real(0, 9), real(-200, 200)};
            const float half = real(0, 3.1416f), sine = std::sin(half);
            const std::vector<Mat4> bones(size_t(was.boneCount), PoseMatrix({axis.x * sine, axis.y * sine, axis.z * sine, std::cos(half)}, at));
            const Vec3 light = Normalize({real(-1, 1), real(.1f, 1), real(-1, 1)});
            std::vector<Vec3> a, b;
            if (!BuildShadowVolume(was, bones.data(), bones.size(), light, &a) || !BuildShadowVolume(once, bones.data(), bones.size(), light, &b) ||
                a.size() != b.size()) return false;
            corners += a.size();
            for (size_t i = 0; i < a.size(); ++i) elsewhere += std::memcmp(&a[i], &b[i], sizeof a[i]) != 0;
        }
        return once.closed;
    }
};

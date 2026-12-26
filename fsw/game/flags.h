#pragma once

#include <cstddef>
#include <memory>
#include <vector>
#include "scene/scene_math.h"

namespace fsw::scene { struct MeshGeometry; class Scene; }

namespace fsw::game {

class ZeroWorld;
struct LevelFlag;

// CFlagManager 0x153ef0. The cloth grids belong to one level.
class CFlagManager {
public:
    void CreateFlag(ZeroWorld& world, const LevelFlag& record);
    void Update(ZeroWorld& world, float dt);
    // `test`: the view was not culled (an undrawn tick), so test the flags' objects here
    void UpdateVisibility(scene::Scene& sc, bool test = false);
    std::size_t Count() const { return flags.size(); }
    int Node(std::size_t i) const { return flags.at(i).node; }

private:
    struct Point {
        scene::Vec3 position, velocity, force;
        bool anchored = false;
    };
    struct Flag {
        int node = -1, columns = 0, rows = 0;
        float spacing = 0;
        bool visible = true;
        scene::Vec3 origin;
        std::vector<Point> points;
        std::shared_ptr<scene::MeshGeometry> geometry;
        void Step(ZeroWorld& world, scene::Vec3 wind, float dt);
        void UpdateMesh(ZeroWorld& world, scene::Vec3 centre);
        scene::Vec3 UpdateBounds(ZeroWorld& world);
    };
    std::vector<Flag> flags;
    float angle = 0, angleStep = .01f, gust = 0, gustStep = .5f;
};

}  // namespace fsw::game

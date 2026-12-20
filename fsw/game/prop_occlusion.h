#pragma once

#include <optional>
#include <vector>

namespace fsw::scene {
class Scene;
struct Vec3;
}

namespace fsw::game {
class GameSimWorld;
class ZeroWorld;
struct LevelData;

// One view's occluder boxes. Build uses the camera and level data
// only. Apply tests the live prop transforms after pose restoration.
class PropOcclusion {
    struct Hull;
    std::vector<std::optional<Hull>> volumes;
    std::vector<const Hull*> hulls;
public:
    PropOcclusion();
    ~PropOcclusion();
    PropOcclusion(const PropOcclusion&) = delete;
    PropOcclusion& operator=(const PropOcclusion&) = delete;

    static bool Needed(const GameSimWorld& sim);
    void Build(const scene::Scene& sc, const LevelData& data, const scene::Vec3& eye, bool parallel);
    void Apply(GameSimWorld& sim, ZeroWorld& world) const;
    void CollectDrawOccluders(scene::Scene& sc, const scene::Vec3& eye) const;
};
}  // namespace fsw::game

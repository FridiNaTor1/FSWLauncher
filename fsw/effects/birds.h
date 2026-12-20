#pragma once

#include <cstdio>
#include <cstdint>
#include <memory>

#include "scene/scene.h"

namespace fsw::game {
class ZeroWorld;
struct LevelEmitter;
}

namespace fsw::effects {

enum class BirdDisturbance { Explosion, Impact, Gunfire };

// The mission's CBirdEmitter list, CBird pool and CSimpleShadow submissions.
class Birds {
public:
    Birds();
    ~Birds();
    static bool CanVocalize();
    void Reset();
    void AddEmitter(game::ZeroWorld& world, const game::LevelEmitter& record);
    void Notify(BirdDisturbance event, const scene::Vec3& pos);
    void Update(float dt, const scene::Mat4& camera);
    void SetVideoCamera(const scene::Mat4& camera);
    void Trace(std::FILE* out, int tick) const;
    void DrawShadows(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* stats) const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};

}  // namespace fsw::effects

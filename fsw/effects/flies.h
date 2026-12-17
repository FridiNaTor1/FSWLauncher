#pragma once

#include <cstdio>
#include <memory>
#include <vector>

#include "scene/scene.h"
#include "scene/scene_math.h"

class CSoundController;
struct CSoundSource;

namespace fsw::effects {

class EffectsManager;

// CFly::Render is empty on PS2. The flock positions drive a single 3D sound. The PC build also draws the flies
// (Render, the PC extra "Visible flies").
class Flies {
public:
    void Reset();
    void AddEmitter(const scene::Vec3& pos, int count, float delay = 0);
    void AddTarget(const scene::Vec3& pos, float life, float delay);
    void SetCamera(const scene::Vec3& pos) { m_camera = pos; }
    void Update(float dt, EffectsManager& manager);
    void Trace(std::FILE* out, int tick) const;
    void UpdateSound(const scene::Vec3& camera);
    // FSW.dll CFly::RenderAll's drawing: every fly as a dark point
    void Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st);
    // a fly's colour word there: black, alpha (age < 5 ? age x 0.2 : 1) x 127 (__ftol2)
    static uint32_t PcColour(float age);

private:
    class Fly;
    struct Emitter {
        scene::Vec3 pos;
        int remaining;
        float delay;
        float age = 0;
    };
    struct Target {
        scene::Vec3 pos;
        float life;
        float delay;
        float age = 0;
    };
    scene::Vec3 m_camera;
    std::vector<Emitter> m_pendingEmitters, m_emitters;
    std::vector<Target> m_pendingTargets, m_targets;
    std::vector<Fly*> m_flock;
    std::vector<scene::ImmediateVertex> m_points;
    // CFly::UpdateSound 0x2ba608: one held 3D source for the swarm (gp-0x69b8), at the fly nearest the camera
    std::shared_ptr<CSoundSource> m_source;
    std::shared_ptr<CSoundController> m_sound;
};

}  // namespace fsw::effects

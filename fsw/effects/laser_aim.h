#pragma once
// CLaserAim (C:/FSW/FSW/Effects/CLaserAim.cpp, 0x28 bytes): the laser sight of a weapon with a "laser" object (PAL:
// US_SNIPER). CWeapon::InitInstance 0x136ef8 makes one for the object (its mesh detached) and puts it into
// CEffectsManager's effect list; FireBulletFX 0x138338 aims it at the round's target (SetTarget). Render 0x2bc238
// draws two crossed ribbons (a vertical and a horizontal triangle strip) from the laser object along its aim, up to
// the first thing the ray meets, with a noisy alpha and the material "LaserMat".
#include <cstdint>
#include <memory>
#include <vector>

#include "effects/effects_manager.h"

namespace fsw::game {
class CWeapon;
class CAISoldier;
class ZeroWorld;
}  // namespace fsw::game

namespace fsw::effects {

// Noise2DFast 0x15c960: three octaves (128, 64, 32 units) of hashed lattice values, each blended by the squared
// distances to the cell's corners, summed (0..0xd9) and masked to a byte
uint32_t Noise2DFast(int x, int y);

// the state CWeapon (+0x1a0) and its effect share: the weapon clears `weapon` when it goes away
struct LaserAimLink {
    game::CWeapon* weapon = nullptr;
    game::ZeroWorld* world = nullptr;
    int laser = -1;                         // +0x08 the "laser" object
    scene::Vec3 targetDir{};                // +0x0c (smoothed towards the target's bone)
    float intensity = 0;                    // +0x18
    float time = 0;                         // +0x1c (the noise phase)
    const game::CAISoldier* target = nullptr;  // +0x20
    float sinceTarget = 0;                  // +0x24
    void SetTarget(const game::CAISoldier* actor);  // 0x2bbe48
};

class LaserAim : public Effect {
public:
    explicit LaserAim(std::shared_ptr<LaserAimLink> link);  // 0x2bbdc8
    static std::shared_ptr<LaserAimLink> Create(game::CWeapon* weapon, game::ZeroWorld* world, int laser);
    bool Update(float dt) override;  // 0x2bbe88
    void PrepareRender() override;   // Render 0x2bc238's casts and vertices
    bool PreparesPicture() const override { return true; }
    void Render(scene::Scene& scene, render::DisplayList& list, scene::RenderStats* st) const override;
    const std::vector<scene::ImmediateVertex>& Strip() const { return m_strip; }
    LaserAimLink& Link() const { return *m_link; }

private:
    std::shared_ptr<LaserAimLink> m_link;
    std::vector<scene::ImmediateVertex> m_strip;  // the descriptor's 4 x N vertices (type 5)
    render::Thing m_which;                        // (the port: DisplayList::recordMoving)
};

}  // namespace fsw::effects

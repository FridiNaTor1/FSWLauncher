#pragma once
// The fog of war (C:/FSW/FSW/Effects/PS2/CFogOfWar.cpp, SLES_531.14): while the HUD is in its soldier states the
// parts of the picture no soldier of the UI team sees are greyed and blurred.
//
//   CFogOfWar::Get 0x2ba910 (0x5f0 bytes, gp-0x4c4c), ctor 0x2ba948 (+0xc 0.33, +0x5ec UI team 1; initAll; enable(false))
//   initAll 0x2baab0 -> initDescriptors 0x2bab28 (a triangle-list ZeroRenderDescriptor), initMaterials 0x2baba0
//   ("FOWVolumeMtl" class 0x88, state groups 8 from 0x72c290 / 0x72c2f8: FUN_002bb9b8), buildPlayerView 0x2bacc8,
//   buildPlayerBounds 0x2bae40; +5 "initialised"
//   enable 0x2bab10 (+4, only once initialised): CHUDSoldierState::EnterSuperstate (true) / ExitSuperstate (false)
//   updateVolumes 0x2bb070 (the UI team's soldiers: a view cone and a bounds cylinder each), Render 0x2bb6f8
//   (ProcessGame after GameFeature::SubmitAll, before the HUD; not in a replay), renderVolumes 0x2bb838
//   (STENCIL + MMI::FSFOW::Draw: engine/render/fs_effects.h FowPasses)
#include <cstdint>
#include <vector>

#include "scene/scene_math.h"

namespace fsw::render {
class DisplayList;
struct FrameLayout;
}
namespace fsw::scene {
class Scene;
struct RenderStats;
}

namespace fsw::game {
class ZeroWorld;
class CAITeam;
}

namespace fsw::effects {

class CFogOfWar {
public:
    static CFogOfWar* Get();
    void Reset();  // a new level: the constructor's state (team 1, disabled)

    void enable(bool on) {
        if (m_initialised) m_enabled = on;
    }
    bool Enabled() const { return m_enabled && m_initialised; }
    void SetTeam(int uiTeam) { m_team = uiTeam; }  // +0x5ec (CHUDCmd::SetupFinalize / SwitchTeams)
    int Team() const { return m_team; }

    // One soldier as updateVolumes reads him
    struct Viewer {
        scene::Vec3 eye;     // vtable +0x5c CAISoldier::GetEyePos
        scene::Vec3 feet;    // vtable +100 CAISoldier::GetFeetPos
        scene::Mat4 look;    // the world matrix of CSoldier +0x23c ("sld1_ct_cervB"): rows 0 / 1 span the cone's
                             // rim, row 2 its axis
        float fovDot = 0;    // CAIActor +0x5c (CAITuning SCANNING_FOVDOT, CHumanScript::SetFOVDot)
    };
    // updateVolumes's geometry for the given soldiers (at most 5): per soldier 54 vertices (12 of the cone, 42 of the
    // cylinder) and 300 indices, as a triangle list of world-space corners
    std::vector<scene::Vec3> BuildVolumes(const std::vector<Viewer>& viewers) const;
    // The soldiers of the UI team (team +0x140: five members, skipped while IsDead)
    std::vector<Viewer> Viewers(game::ZeroWorld& world) const;

    // Render 0x2bb6f8 / renderVolumes: the camera's far plane at 1500 for the pass, the volumes, STENCIL::Draw and
    // FSFOW into `list` (after the scene, before the HUD)
    void Render(game::ZeroWorld& world, scene::Scene& sc, render::DisplayList& list, const render::FrameLayout& layout,
                scene::RenderStats* st);

    // the unit shapes buildPlayerView / buildPlayerBounds make (tests)
    const std::vector<scene::Vec3>& ViewPoints() const { return m_view; }
    const std::vector<uint16_t>& ViewIndices() const { return m_viewIdx; }
    const std::vector<scene::Vec3>& BoundPoints() const { return m_bounds; }
    const std::vector<uint16_t>& BoundIndices() const { return m_boundsIdx; }

private:
    CFogOfWar();
    void buildPlayerView();
    void buildPlayerBounds();
    bool m_enabled = false, m_initialised = false;
    int m_team = 1;
    std::vector<scene::Vec3> m_view, m_bounds;        // +0xfc (12 points), +0x204 (42 points)
    std::vector<uint16_t> m_viewIdx, m_boundsIdx;     // +0x18c (60), +0x3fc (240)
};

}  // namespace fsw::effects

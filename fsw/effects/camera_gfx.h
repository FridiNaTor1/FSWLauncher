#pragma once
// CCameraGFX (C:/FSW/FSW/Effects/CCameraGFX.cpp, SLES_531.14 0x2b5038..0x2b6098): stains on the camera's lens, blood
// from a round that hits a soldier close to the camera and dirt the helicopter's downwash throws at it.
//
//   ctor 0x2b5038        the "CameraGFX" material (state group 0xf0: alpha blend, no culling, no fog, no Z write;
//                        Z test off), the texture groups "CameraBlood" (+4, STAIN 0) and "CameraDirt" (+8, STAIN 1),
//                        +0xc ten CBloodDesc (0x3c bytes), +0x10 the count; Get 0x2b51e0 (gp-0x4c80), never reset
//   AddBlood 0x2b52f0    (camera matrix, position, STAIN): with fewer than ten stains, a position within
//                        g_CameraGFXDist (gp-0x6a28, 4.0) of the camera whose direction has front . d >= 0.7 adds one:
//                        four effects-stream draws (the angle 2 pi r, the centre x, the centre y, the size
//                        0.4 + 0.8 r), the size g_BloodWidth (gp-0x6a24, 192) x (size + |right . d| 1.5) by
//                        g_BloodHeight (gp-0x6a20, 144) x (size + |up . d| 1.5), rotated then scaled, about a centre
//                        on the side of the screen the position is on; start ZeroTime, g_CameraBloodDuration
//                        (gp-0x6a30, 2.0 s)
//   Render 0x2b5a00      (ProcessGame after CFogOfWar and CParticleStorm, before the HUD) RenderBlood for each stain,
//                        dropping those it returns 0 for
//   RenderBlood 0x2b5b20 0 without the material or the stain's texture, 1 (kept, not drawn) before its start, 0 after
//                        its duration; else a triangle fan in 2D space, colour 0x00ffffff with alpha 220 (gp-0x6a2c)
//                        until 0.12 (gp-0x6a34) of the duration, then 220 (1 - f^2) over the rest; the corners below
//                        the centre run down by 4.9 t^2 pixels
//   callers              CWeapon::FireBulletFX 0x138338 (STAIN 0 at the hit bone), CHelicopter::Update 0x133638
//                        (STAIN 1)
// The port's split-screen co-op (no counterpart in the original) has one lens per view: Get() is the current
// player's (coop::Index(), as CCameraManager::Get), each view's Render draws its own, and AddBloodToViews tries the
// hit against every view's camera (player One's first, so solo play draws the randoms it always did).
#include <cstdint>
#include <vector>

#include "scene/scene_math.h"

namespace fsw::render {
class DisplayList;
}

namespace fsw::effects {

class CCameraGFX {
public:
    enum Stain { Blood = 0, Dirt = 1 };
    struct BloodDesc {           // CBloodDesc, 0x3c bytes
        float start = 0;         // +0 ZeroTime seconds
        float duration = 0;      // +4
        scene::Vec3 corner[4];   // +8 / +0x14 / +0x20 / +0x2c (2D x, y; z 0)
        int stain = Blood;       // +0x38
    };
    static constexpr int kMaxStains = 10;

    static CCameraGFX* Get();
    void Reset() { m_stains.clear(); }  // (tests: the original never resets it)
    void AddBlood(const scene::Mat4& camera, const scene::Vec3& pos, Stain stain);
    // AddBlood on each view's lens with that view's current camera (outside split screen: the current one only)
    static void AddBloodToViews(const scene::Vec3& pos, Stain stain);
    // Render: drops the stains RenderBlood returns 0 for; draws the others into `list` (null: no picture this frame)
    void Render(render::DisplayList* list);
    const std::vector<BloodDesc>& Stains() const { return m_stains; }

private:
    std::vector<BloodDesc> m_stains;
};

}  // namespace fsw::effects

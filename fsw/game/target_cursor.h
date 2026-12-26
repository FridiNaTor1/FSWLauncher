#pragma once
// The target cursor (fsw/hud/cursors/targetcursor.cpp; SLES_531.14), its logic: the aim the team / soldier
// targeting states, the grenade cursor and the fire sector triggers read. The drawing (CHUDLaserTrail +0xfc: the
// trail through the level) samples at HUD table [0xfc] seconds and submits at 0x20bcc8.
//
//   CTargetCursor::Get 0x20ba50        the singleton (gp-0x4f10, 0x2140 bytes), Clear 0x20b850 on creation
//   SetActiveState 0x20bc60            on: kind 0, state 1, DetermineSideOffset + UpdateMat + UpdateTargetBoxInfo;
//                                      off: state 0
//   HandleAxes 0x20ca98                the left stick (DeadzoneHelper) turns the yaw / pitch (HUD table speeds x
//                                      the zoom factor x dt; pitch clamped); state 3 (the camera turned it away)
//                                      first snaps the aim back to the camera's forward when they differ by more
//                                      than the table's cosine; then the side offset, the matrix, the box
//   DetermineSideOffset 0x20c7f8       two rays 2 m ahead and 1.5 m to each side from the eye: exactly one blocked
//                                      -> the aim is offset to the other side (+0x70 = -1 / 1)
//   UpdateMat 0x20c278                 rows: forward (yaw, pitch), up = side x forward, side = forward x (0, 1, 0)
//                                      (normalised); the origin = the eye moved by the side offset x table [0x104]
//   UpdateTargetBoxInfo 0x20bce8       CTargetBoxInfo: origin, forward, the four corner rays of the cone (forward +-
//                                      side x w +- up x w, w = GetConeWidth), the viewed soldier's world position,
//                                      the camera's position, the cone's cosine 1 / sqrt(w^2 + 1)
//   GetConeWidth 0x20cd10              by kind (0 normal, 2 the bounding move's, 7) and zoom
//   GetTargetPos 0x20bb40              origin + forward x s_TargetDist (50)
//   Update 0x20cdb8                    state 1: MNudgeCamera (the main camera pulled towards the aim); the fade
//                                      +0x4c (HUDLinearUpdate) towards 1 (state 1) / table [0xc8] (other states) /
//                                      0 (off)
// The state +0x48 (0 off, 1 aiming, 2 the camera stick held, 3 the camera turned it) is shared with
// CMainCamera::HandleAxes (CameraInput().targetCursorState).
#include "render/thing.h"
#include "scene/scene_math.h"

#include <array>
#include <optional>
#include <cstdint>
namespace fsw::render { class DisplayList; }
namespace fsw::scene { struct RenderStats; }
namespace fsw::game {
class ZeroWorld;

class CAISoldier;

// CTargetBoxInfo (0x64): what a fire order carries
struct CTargetBoxInfo {
    scene::Vec3 pos;         // +0 the aim's origin
    scene::Vec3 dir;         // +0xc its forward
    scene::Vec3 corners[4];  // +0x18 .. +0x3c (forward -side +up, +side +up, -side -up, +side -up; normalised)
    scene::Vec3 viewerPos;   // +0x48 the viewed soldier's GetWorldPos
    scene::Vec3 cameraPos;   // +0x54 the main camera's position
    float cosine = -1.5f;    // +0x60 (the constructor's -1.5 = no cone)
};

// CHUDCmd::SendBoundOrder captures these together before leaving targeting.
struct BoundTarget {
    CTargetBoxInfo box;
    bool suppress = false;
};

class CGrenadeCursor {
public:
    void Open(const CAISoldier& soldier, int selection = 1);
    int item = 1, tossSlot = 4;
    bool highToss = true;  // +0x374 (GetRelativeOffset's bool out: false for the low toss, trigger 5)
    void HandleAxes(float x, float y, float dt);
    void HandleMouse(int dx, int dy);
    void PointAt(const CAISoldier& soldier, const scene::Vec3& place);
    scene::Vec3 Lands(float height) const;  // where it comes down to that with nothing in its way
    std::optional<scene::Vec3> meant;  // PointAt's place: the arc is then the flight itself, tick by tick, for the mark stands where the grenade comes down
    void Update(const CAISoldier& soldier, float dt);
    void Submit(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats);
    std::array<scene::Vec3, 64> points{};
    size_t count = 0;
    scene::Vec3 offset, velocity;
    float power = 0.7f, yaw = 0, time = 0;
    int material = -1;
    render::Thing which;  // (the port: DisplayList::recordMoving)
};

class CTargetCursor {
public:
    static CTargetCursor* Get();
    void Clear();                        // 0x20b850
    void SetActiveState(bool on);        // 0x20bc60
    void SetZoom(bool z) { if (zoom != z) ResetTrail(); zoom = z; }   // 0x20bb10 (and the laser trail's break)
    void HandleAxes(float x, float y, float dt);  // 0x20ca98
    void Update(float dt);               // 0x20cdb8
    void DetermineSideOffset();          // 0x20c7f8
    void UpdateMat();                    // 0x20c278
    void UpdateTargetBoxInfo();          // 0x20bce8
    float GetConeWidth() const;          // 0x20cd10
    scene::Vec3 GetTargetPos() const;    // 0x20bb40
    const CTargetBoxInfo& GetTargetBoxInfo() const { return box; }  // 0x20bbc0
    int State() const;                   // +0x48
    void SetState(int s);

    scene::Vec3 rows[3];      // +0 forward, +0x10 up, +0x20 side
    scene::Vec3 origin;       // +0x30
    int kind = 0;             // +0x40 (0 the targeting states, 2 a bounding move's target, 7)
    bool active = false;      // +0x44
    float alpha = 0;          // +0x4c
    float yaw = 0, pitch = 0;  // +0x50, +0x54
    scene::Vec3 eye;          // +0x58 (the viewed soldier's GetEyePos, set by the states)
    bool zoom = false;        // +0x6c
    int sideOffset = 0;       // +0x70
    void Submit(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const;
    CTargetBoxInfo box;       // +0x74
private:
    void PointAt(const scene::Vec3& place);
    void ResetTrail() { trailCount = 0, which.renew(); }
    std::array<scene::Vec3, 256> trail{};
    unsigned trailHead = 0, trailCount = 0;
    scene::Vec3 trailDir;     // the aim that the trail was drawn with last, if a hand has it
    bool atOnce = false;      // the trail is another one than in the tick before
    render::Thing which;      // (the port: this trail and its lines, DisplayList::recordMoving)
    uint32_t trailLines = 0;
    float trailTime = 0, trailAngle = 0;
};

// CAISoldier::GetEyePos 0x24ba08 (without the shoot tweak): the head's ("sld1_ct_cervB") x / z, the feet's y + 1.9
// CAISoldier::GetEyePos(false) 0x24ba08: the head position (CHuman::GetHeadPos) at the feet + 1.9
scene::Vec3 SoldierEyePos(const CAISoldier* s);

}  // namespace fsw::game

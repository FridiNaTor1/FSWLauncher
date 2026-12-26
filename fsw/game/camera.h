#pragma once
// The mission cameras (C:/FSW/FSW/Camera; SLES_531.14), as far as they are ported.
//
//   CCameraManagerImp (0x130, CCameraManager::Get 0x2316a0)
//     +0x74 the 11 camera slots (TCameraID; the constructor fills them with its CDummyCamera +0x110, each camera's
//     constructor registers itself: RegisterCamera 0x232b38: 1 CMainCamera, 2 CEventCamera, 3 / 6 CDebugCamera, 5
//     CReplayXAICamera, 7 CBreachCamera, 8 / 9 CIndoorCamera, 10 CBlendCam), +0xa0 active, +0xa4 viewed, +0xa8 input
//     Setup 0x2316c0            ReadINI ("camera.ini": every slot's Read in turn on the one file), SetActiveCamera(1,
//                               -1), the video camera's SetZoom(1.3962634 (80 degrees), 0.1, far, 1.0)
//     SimUpdate 0x232120        every slot's PreUpdate(dt); then Update in steps of at most 0.01 s (dt *
//                               CFCamMisc::s_Timescale + the carried rest; a rest below 0.001 waits for the next
//                               tick); every slot's PostUpdate
//     VisUpdate 0x232298        (no menu up) the viewed slot's GetWorldMatrix -> the video camera's local matrix
//                               (rotated by a random yaw and roll of up to the slot's vibration level, two camera
//                               randoms per game frame while the level is above 1e-6: the event camera's impacts and
//                               continuous vibe, the blend camera's impacts), SetZoom(GetZoom()),
//                               ZeroCamera::UpdatePosition, CSoundEngine::SetListener
//     SwitchActiveCamera 0x2329b0  the old slot's flags lose bit 1, the new one's gain it; input capture + viewed
//                               camera follow unless the manager's +0x70 bit 1 is set
//   CCamera (0x30 base)         +0 flags (bit 0 enabled, bit 1 active), virtuals PreUpdate / Update / PostUpdate /
//                               GetWorldMatrix / SetWorldMatrix / Read / GetZoom (CCamera: 1.0) / GetVibrationLevel
//     CutTo 0x231290            CFCamMisc::CalcMat(position, lookat) -> SetWorldMatrix
//   CEventCamera 0x236308       a fixed matrix (+0x30) the scripts set (CCameraManagerImp::SetEventCam -> CutTo);
//                               Update 0x2364e8: CImpactCamFX + the continuous vibration ramp (+0x24 -> +0x28)
//   CMainCamera 0x2373a0        the squad camera: CCameraPhysics +0x30, CSteadyCamFX +0x130, CRunningCamFX +0x16c,
//                               CImpactCamFX +0x190; GetWorldMatrix = the physics matrix (+0xf0)
//     Read 0x239468             camera.ini [MAIN_CAMERA] (pairs: [0] outdoor / [1] the second view, index +0x1cc)
//     CutTo 0x23a590            azimuth from the camera to the object, the CCamInfo of the object's "sld1_ct_thorA"
//                               (CalcTargetInfo: collision + autolook), the simple offset, SetViewedObject /
//                               SetReferenceObject, SetState(1), CCameraPhysics::CutTo
//   CCameraPhysics 0x233f88     position / lookat targets (+0, +0xc), the angle controllers (+0x5c azimuth, +0x7c
//                               inclination: CCamAngControl), the velocity (+0xa8), the matrix (+0xc0)
//   ZeroCamera (XBCamera)       SetZoom 0x42c520 / 0x42c620, SetFrustum 0x42c910 (the projection: depth in x;
//                               [2][0] = cot(fov / 2) * zoom, [1][1] = that * 4 / 3 (GetAspectRatio 0x4df910),
//                               [0][2] = far / (far - near) with far = g_PS2farPlane, [0][3] = 1, [3][2] = -near *
//                               [0][2]), UpdatePosition 0x42dd28 (the view = the inverse of the world matrix;
//                               identity when the determinant is below 1.1920929e-07)
//
//     SwitchViewTo 0x239fd8     the flyby to another soldier: within _CutDist a fly (3), slide (6), pan (2) or
//                               fly reverse (4) by PickFlyby's table; the states end in the team state (1)
//
// Not ported: the indoor, breach, replay and debug cameras.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>

#include "game/zero_world.h"
#include "scene/scene_math.h"
#include "scene/anim.h"
#include "scene/viewport.h"

class ZeroFile;

namespace fsw::game {

// Port (high refresh presentation, render/pose_blend.h): counts the cameras' cuts (CCameraPhysics::Cut,
// CCamera::CutTo, a switch of the viewed camera). DrawMission hands it to the scene's camera record, so the frames
// between two ticks show a cut at once instead of blending across it. Read by nothing in the simulation.
inline uint32_t cameraCuts = 0;

// ---- CFCamMisc (C:/FSW/FSW/Camera/CamMisc.cpp) and the math helpers the cameras use
float Zero_atan2(float y, float x);  // MMI::Trig_Atan2 0x3ca8f8 (the 0.28 rational approximation)
float SubtractAngles(float a, float b);  // 0x15ce38: a - b in [-pi, pi]
namespace CFCamMisc {
void RenormAng(float* a);                                    // 0x233908
scene::Vec3 CalcFrontVec(float azimuth, float inclination);  // 0x233080
scene::Vec3 SideVec(const scene::Vec3& front);               // FUN_002371b8: front x (0, 1, 0), normalised
void CalcAnglesFromLookat(const scene::Vec3& from, const scene::Vec3& to, float* azimuth, float* inclination);
void CalcOrient(float azimuth, float inclination, scene::Mat4* m);  // 0x233140: rows 0..2 (forward, up, side)
void CalcOrientFromLookat(const scene::Vec3& from, const scene::Vec3& to, scene::Mat4* m);  // 0x233490
void CalcMat(const scene::Vec3& pos, const scene::Vec3& lookat, scene::Mat4* m);             // 0x2338b0
}  // namespace CFCamMisc

// ---- CCamAngControl 0x233c68 (0x20)
struct CCamAngControl {
    float target = 0;                                            // +0
    float factor = 4, maxAccel = 50, maxDecel = 200, maxVel = 10;  // +4 .. +0x10
    float value = 0, vel = 0, lastTarget = 0;                    // +0x14, +0x18, +0x1c
    void Update(float dt);  // 0x233cb0
    void Hold();            // at the target, at rest (the PC version's camera behind the team, 0x101fb800)
    void Read(ZeroFile& f);
};

// ---- CCameraPhysics 0x233f88 (0x100)
struct CCameraPhysics {
    scene::Vec3 target{};                      // +0 position target
    scene::Vec3 lookat{1, 0, 0};               // +0xc
    float azimuthOffset = 0, lookatDist = 3;   // +0x18, +0x1c
    float inclinOffset = 0, lookatDist2 = 3;   // +0x20, +0x24
    float shake = 0, unknown2c = 1;            // +0x28, +0x2c
    float factor = 6, maxAccel = 50, maxDecel = 200, maxVel = 50;  // +0x30 .. +0x3c
    float exclWidth = 0.1f, exclFactor = 100;  // +0x40, +0x44
    float wallAngle = 0.1f, wallLen = 0.8f, wallFactor = 0.3f;     // +0x48 .. +0x50
    float lookatDistFactor = 5, lookatMinVel = 0.2f;               // +0x54, +0x58
    CCamAngControl azimuth, inclination;       // +0x5c, +0x7c
    scene::Vec3 prevTarget{}, velocity{};      // +0x9c, +0xa8
    scene::Mat4 matrix;                        // +0xc0 (row 3: the position)
    float shaken[2]{};                         // the last update's shake (azimuth, inclination)
    // `direct`: the PC version's camera behind the team (FSW.dll 0x101fc520 / 0x101fb800): the position is the target
    // and the angles are the look-at's, without the spring, the walls' push and the angle controllers
    void Update(float dt, bool still, bool direct = false);         // 0x2344d8
    void Follow(float dt, bool still);                              // (its first half: the position)
    void ProcessExclusionZone(scene::Vec3& v) const;                // 0x234b80
    void ProcessWallAvoidance(scene::Vec3& v) const;                // 0x2350e0
    void LimitVelocity(scene::Vec3& v, const scene::Vec3& targetVel) const;  // 0x235500
    void Cut();                                                     // 0x2340f0
    void CutTo(const scene::Vec3& pos, float azimuth, float incl);  // 0x234170
    void SetWorldMatrix(const scene::Mat4& m);                      // 0x234b20
    void Read(ZeroFile& f);                                         // 0x2341c8
};

// ---- the main camera's effects (C:/FSW/FSW/Camera: ReplayCamera.cpp / EventCamera.cpp groups)
struct CSteadyCamFX {  // +0x130 in CMainCamera (0x3c)
    float amount = 1, mag = 0.05f, resist = 0.5f, minT = 0.5f, maxT = 2;  // +0 .. +0x10
    scene::Vec3 offset{}, vel{}, target{};                                // +0x14, +0x20, +0x2c
    float timer = 0;                                                      // +0x38
    void Update(float dt);  // 0x23d538
    void Read(ZeroFile& f);  // 0x23d7d0
};
struct CRunningCamFX {  // +0x16c (0x24)
    float threshold = 3.9f, amplitude = 0.1f, frequency = 2, shake = 0.003f;  // +0 .. +0xc
    int state = 0;                                                          // +0x10 (0 off, 1 rising, 2 falling)
    float unknown14 = 0, speed = 0, offsetY = 0, level = 0;                 // +0x14 .. +0x20
    void Update(float speedIn, const scene::Vec3& raw, const scene::Vec3& filtered, float dt);  // 0x23d258
    scene::Vec3 GetOffsetVec() const { return {0, state ? offsetY : 0.0f, 0}; }               // 0x23d3b0
    bool IsOff() const { return state == 0; }
    void Read(ZeroFile& f);  // 0x23d3e0
};
struct CImpactCamFX {  // +0x190 (0xc)
    float magnitude = 0.1f, duration = 1, level = 0;  // +0, +4, +8
    void Update(float dt);         // 0x236650
    void Begin(float scale);       // 0x2366b0
    void Read(ZeroFile& f);        // 0x2366d8
};

// The values the camera behind the team is a function of while it stands at its target (CMainCamera::Direct)
struct OrbitPose {
    scene::Vec3 reference{}, viewed{}, offset{};  // the filtered soldiers, the steadycam + running offsets
    float radius = 0, vertical = 0, lookHeight = 0, side = 0, lookSide = 0;
    float azimuth = 0, inclination = 0, minInclination = 0, maxInclination = 0;
    float azimuthOffset = 0, inclOffset = 0, lookatDist = 0, lookatDist2 = 0;
    float shake[2]{};
    scene::Mat4 Matrix() const;  // as UpdateMotion and CCameraPhysics::Update make it
};

// What the main camera reads from the HUD's cursors and options (CMovementCursor +0xd8 state / +0xa0 position,
// CTargetCursor +0x44 / +0x48, CGrenadeCursor, IsUIOpt(1), s_CamFlags 0x70ec64 bit 1 invert look up / down, bit 3
// invert left / right). The cursors' own code fills these when it runs; until then they stay off.
struct CameraInputState {
    int movementCursorState = 0;  // 0 off, 2 moving (stick held), 3 resting
    scene::Vec3 movementCursorPos{};
    bool targetCursorActive = false, grenadeCursorActive = false;
    int targetCursorState = 0, grenadeCursorState = 0;
    bool uiOpt1 = false;
    uint32_t camFlags = 0;  // s_CamFlags
    // CMovementCursor::SetActiveState(2 / 3) and the target / grenade cursors' SetState, as HandleAxes asks for them
    void SetMovementCursorState(int s) { movementCursorState = s; }
};
CameraInputState& CameraInput();

// UIMisc.cpp
bool DeadzoneHelper(float* v);                     // 0x1d39a8
void SquareUpInput(float x, float y, float* out);  // 0x1d3a10

// ---- the cameras
class CCamera {
public:
    virtual ~CCamera() = default;
    virtual void PreUpdate(float) {}
    virtual void Update(float) {}
    virtual void PostUpdate() {}
    virtual const scene::Mat4& GetWorldMatrix() const = 0;
    virtual void SetWorldMatrix(const scene::Mat4&) {}
    virtual void Read(ZeroFile&) {}
    virtual float GetZoom() const { return 1.0f; }
    virtual float GetVibrationLevel() const { return 0.0f; }
    // HandleMsg(MExplosionEffect): the cameras with a CImpactCamFX start it at the message's scale (CMainCamera
    // 0x239f30, CEventCamera 0x236590, CBlendCam 0x230f80; CIndoorCamera 0x236ec8: not ported)
    virtual void ExplosionEffect(float) {}
    void CutTo(const scene::Vec3& pos, const scene::Vec3& lookat);  // 0x231290
    uint32_t flags = 0;  // +0: bit 0 enabled, bit 1 active
};

class CDummyCamera : public CCamera {
public:
    const scene::Mat4& GetWorldMatrix() const override { return m_matrix; }

private:
    scene::Mat4 m_matrix;
};

class CEventCamera : public CCamera {
public:
    CEventCamera();
    void Update(float dt) override;
    const scene::Mat4& GetWorldMatrix() const override { return m_matrix; }
    void SetWorldMatrix(const scene::Mat4& m) override { m_matrix = m; }
    float GetVibrationLevel() const override { return m_impact.level + m_vibe; }  // 0x498770
    void ExplosionEffect(float scale) override { m_impact.Begin(scale); }
    void SetContinuousVibe(float level, float time);  // 0x2365b8

private:
    CImpactCamFX m_impact;                                                // +0x18
    float m_vibe = 0, m_vibeTarget = 0, m_vibeRate = 0;                    // +0x24 .. +0x2c
    scene::Mat4 m_matrix;                                                 // +0x30
};

// CBlendCam (C:/FSW/FSW/Camera/BlendCam.cpp; 0x154, a static object registered as camera 10 from boot): a blend from
// a start matrix toward an object's world matrix (the GPS fly-in onto the leader's Right_Grab_Bone) and a zoom ramp.
//   BeginBlend 0x230ec8   SetWorldMatrix(start), +0xfc the axis swap, +0xe0 the object, +0xe4 the rate, +0xe8 the cap,
//                         +0xec = 0
//   BeginZoom 0x230f40    +0xf0 from, +0xf4 to, +0xf8 = (to - from) / time (time <= 1e-6: at once)
//   Update 0x230908       CSteadyCamFX (+0x10c, amount 0: it only draws the camera randoms) and CImpactCamFX (+0x148)
//                         every step; active with an object: +0xec += rate x dt, capped (then the object's matrix
//                         taken as it is), else the current matrix slerped toward it by +0xec x dt (below 0.999999);
//                         the zoom toward +0xf4 at +0xf8; GetWorldMatrix = the matrix + the steady offset
//   SwapAxes 0x230fa8     with the swap: row 0 = -row 2, row 2 = row 0 (the bone's axes as a camera's)
//   SetWorldMatrix 0x230ce0  all three matrices, CSteadyCamFX::Reset
class CBlendCam : public CCamera {
public:
    void Update(float dt) override;
    const scene::Mat4& GetWorldMatrix() const override { return m_out; }  // +0x60
    void SetWorldMatrix(const scene::Mat4& m) override;
    float GetZoom() const override { return m_zoom; }                     // +0xf0
    float GetVibrationLevel() const override { return m_impact.level + m_lin; }  // 0x497480 (+0x150 + +0x100)
    void ExplosionEffect(float scale) override { m_impact.Begin(scale); }
    void BeginBlend(const scene::Mat4& from, ZeroWorld* w, int object, float rate, float cap, bool swap);
    void BeginBlend(const scene::Mat4& from, const scene::Mat4& target, float rate, float cap);
    void BeginZoom(float from, float to, float time);
    // a cinematic SHAKE row with a time: HUDLinearSetup(+0x100, level, +0x104, +0x108, time)
    void LinearVibe(float level, float time);
    static void SwapAxes(const scene::Mat4& in, bool swap, scene::Mat4* out);

private:
    scene::Mat4 m_cur, m_out;
    std::optional<scene::Mat4> m_fixedTarget;
    ZeroWorld* m_world = nullptr;
    int m_object = -1;                     // +0xe0
    float m_rate = 0, m_cap = 0, m_t = 0;  // +0xe4, +0xe8, +0xec
    float m_zoom = 1, m_zoomTo = 1, m_zoomRate = 1;  // +0xf0, +0xf4, +0xf8
    bool m_swap = true;                    // +0xfc
    float m_lin = 0, m_linTo = 0, m_linRate = 0;     // +0x100 (HUDLinearUpdate; part of the vibration level)
    CSteadyCamFX m_steady{0.0f};           // +0x10c (the constructor ends with amount 0)
    CImpactCamFX m_impact;                 // +0x148
};

class CMainCamera : public CCamera {
public:
    CMainCamera();
    void PreUpdate(float dt) override;   // 0x2379c8
    void Update(float dt) override;      // 0x237f68
    void PostUpdate() override { stick = 0; }  // 0x2382f8
    const scene::Mat4& GetWorldMatrix() const override { return physics.matrix; }
    void SetWorldMatrix(const scene::Mat4& m) override { physics.SetWorldMatrix(m); }
    void Read(ZeroFile& f) override;
    float GetZoom() const override { return zoom; }
    void ExplosionEffect(float scale) override { impact.Begin(scale); }

    // The camera's view of the target: CCamInfo (0x24)
    struct CamInfo {
        scene::Vec3 pos{};               // +0
        float radius = 0;                // +0xc
        float azimuth = 0, incl = 0;     // +0x10, +0x14
        float vert = 0, autolook = 0;    // +0x18, +0x1c
        float side = 0;                  // +0x20
    };
    void CutTo(ZeroWorld& w, int object);                      // 0x23a590
    // TFlyby: 0 fly, 1 slide, 2 pan, 3 fly reverse, 4 pick (PickFlyby); beyond _CutDist (except 2) a cut
    void SwitchViewTo(ZeroWorld& w, int object, int flyby);    // 0x239fd8
    void SetViewedObject(ZeroWorld& w, int object, bool findTarget);     // 0x23a7a0
    void SetReferenceObject(ZeroWorld& w, int object, bool findTarget);  // 0x23a890
    void SetFollowObject(int node, float factor);                         // 0x23a980
    void SetCinematicZoom(float target, float duration);                 // 0x23aa00
    void SetLookatOffsets(float height, float tilt);                     // 0x23aa60
    void RestoreLookatOffsets();
    void SetVerticalOffset(float target, float duration);                // 0x23aa90
    void SetState(int state);                                  // 0x237948
    void HandleAxes(float x, float y, float dt);               // 0x2389a0 (the right stick, -1..1)
    // QoL (keyboard / mouse): the PC version's CMainCamera::HandleAxes (FSW.dll 0x101ffe50), which the PC's mouse
    // and arrow-key camera axes reach (game/kbm_input.cpp CameraTick): x the turn, y an inclination step
    void HandlePcAxes(float x, float y);
    // What x and y change the azimuth and the inclination by (before its limits)
    void PcTurn(float x, float y, float* turn, float* tilt) const;
    OrbitPose Orbit() const;
    // The PC's zoom switch (FSW.dll 0x101fff40): with the movement cursor out the camera faces it
    void SetPcZoom(bool on);
    // The keyboard and mouse have this camera and it stands behind the team outside a cinematic
    bool Direct() const;
    void HandleNudge(float azimuth, float incl, float dt);     // HandleMsg(MNudgeCamera) 0x239f58
    void UpdateMotion(float dt, bool still);                   // 0x238300
    void UpdateAngularMotion(float dt);                        // 0x23aad0
    void UpdateSteadycam(float dt);                            // 0x239360
    void CalcTargetInfo(CamInfo& info);                        // 0x23b1b0
    void CalcCollision(CamInfo& info) const;                   // 0x23b378
    bool CalcAutolook(CamInfo& info) const;                    // 0x23bc38
    // the flyby: the states 2..7 (UpdateTeamState 0x238d10 is UpdateMotion) and their helpers
    void UpdatePanTowards(float dt);                           // 0x238dd8
    void UpdateFlyState(float dt);                             // 0x238ee8
    void UpdateFlyReverse(float dt);                           // 0x238fe8
    void UpdateRealign(float dt);                              // 0x239100
    void UpdateSlide(float dt);                                // 0x239170
    void UpdateFlyStraightAt(float dt);                        // 0x238d30
    // the sector of `dest` seen from `pos` looking along `fwd` (0 front, 1 / 2 left side, 3 rear, 4 / 5 right)
    int CalcSector(const scene::Vec3& pos, const scene::Vec3& fwd, const scene::Vec3& dest) const;  // 0x23acd8
    // 0 straight on, 1 / 3 a quarter turn, 2 a U-turn
    int CalcTurn(const scene::Vec3& from, const scene::Vec3& to) const;  // 0x23aeb0
    int PickFlyby(const scene::Vec3& pos, const scene::Vec3& fwd, const scene::Vec3& dest,
                  const scene::Vec3& facing) const;  // 0x23b018 (the TFlyby of the table 0x4fe8f0)
    float GetAzimuthFrom(int object) const;                    // 0x23c4e0
    bool IsTargetObscured(float dist) const;                   // 0x23c540
    bool CutPastObstruction();                                 // 0x23c720
    scene::Vec3 CalcSimpleOffset(const CamInfo& info) const;   // 0x23b270
    int ViewedObject() const { return viewed; }

    CCameraPhysics physics;  // +0x30
    CSteadyCamFX steady;     // +0x130
    CRunningCamFX running;   // +0x16c
    CImpactCamFX impact;     // +0x190
    int state = 0;           // +0x19c (1 team follow, 2 pan, 3 fly, 4 fly reverse, 5 realign, 6 slide, 7 fly at)
    int viewed = -1, viewedTarget = -1, reference = -1, referenceTarget = -1;  // +0x1a0 .. +0x1ac (node indices)
    int follow = -1;                     // +0x1b0 (SetFollowObject)
    float followFactor = 0;              // +0x1b4
    float azimuth = 0, azimuthVel = 0;   // +0x1b8, +0x1bc
    float inclination = 0, inclVel = 0;  // +0x1c0, +0x1c4
    float radius = 3;                    // +0x1c8 the collision radius, filtered
    int view = 0;                        // +0x1cc: the pairs' index
    float vertExtra = 0, vertTarget = 0, vertRate = 0;  // +0x1e0 .. +0x1e8 (SetVerticalOffset)
    int nudgeSide = 0;                   // +0x204
    float time = 0;                      // +0x2a8 since PreUpdate
    scene::Vec3 refPoint{}, refPrev{}, refVel{};      // +0x2ac, +0x2b8, +0x2c4 (the reference object's target node)
    scene::Vec3 viewPoint{}, viewPrev{}, viewVel{};   // +0x2d0, +0x2dc, +0x2e8 (the viewed object's)
    scene::Vec3 refFiltered{}, viewFiltered{};        // +0x2f4, +0x300
    CamInfo info;                        // +0x30c (PreUpdate's CalcTargetInfo)
    bool mouse = false;                  // this update follows the PC version's keyboard / mouse camera
    float stick = 0;                     // +0x330 HandleAxes' x, cleared by PostUpdate
    float zoom = 1, cineZoom = 0, cineZoomRate = 0;   // +0x33c, +0x340, +0x344
    float hudShake = 0, hudShakeTarget = 0, hudShakeRate = 0;  // +0x354 .. +0x35c (HUDLinearUpdate)
    // camera.ini [MAIN_CAMERA] (the constructor's values until Read)
    std::array<float, 2> refVertOffset{0.37f, 0.37f}, defaultRadius{2, 2}, lookatVertOffset{0.37f, 0.37f};  // +0x1d0..
    std::array<float, 2> tiltOffset{0.1f, 0.1f}, sideOffset{0, 0};                                          // +0x1f4..
    int collRaysPerSide = 4;                                                        // +0x208
    float collRayAngle = 0.2f, collRayFactor = 0.82f, collBuffer = 0.1f, collMinRadius = 0.2f, collReturnFactor = 4;
    float alFrontDist = 4, alRayAngle = 0.06f;                                      // +0x220, +0x224
    int alRaysPerSide = 4;                                                          // +0x228
    float alLimit = 6, alFactor = 0.07f, alInnerAngle = 0.33f, alCutoffDist = 3.5f;  // +0x22c .. +0x238
    float frontSector = 0.8f, sideSector = -0.1f, rearSector = -0.8f, straight = 0.8f, uTurn = -0.7f;
    float targInclinSpeed = 1.7f, nudgeAzimuthSpeed = 1, nudgeInclinSpeed = 1, nudgeSteadycamRatio = 0.3f;
    float nudgeGrenOffset = 0.6f;                                                   // +0x260
    std::array<float, 2> azimuthAccel{20, 20}, azimuthResist{7, 7};                 // +0x264, +0x26c
    float maxSlideDist = 10, veryCloseDist = 1, minInclination = -0.8f, maxInclination = 0.54f;  // +0x274..
    std::array<float, 2> defaultInclination{-0.2f, -0.2f};                          // +0x284
    float followCursorFactor = 150, followCursorResist = 15, followCursorPanMult = 2.5f, flybyCutDist = 2;
    float cutDist = 30, filterFactor1 = 5, filterFactor2 = 10;                      // +0x29c .. +0x2a4

private:
    scene::Vec3 NodePos(int node) const;
    float LiveAutolook() const;
    ZeroWorld* m_world = nullptr;
    bool m_lookatOverride = false;
    float m_savedLookatHeight = 0.0f, m_savedTilt = 0.0f;
};

// ---- ZeroCamera: the video camera (ZeroVideo::s_pVideo + 0xd0)
struct ZeroCamera {
    float fov = 1.3962634f, nearZ = 0.1f, farZ = 1500.0f, zoom = 1.0f;  // +0xa0, +0xb4, +0xb8, +0xbc
    float halfW = 319.99f, halfH = 239.99f;                              // +0x90, +0x94
    // XBVideo::SetProjMatrix's 1.1 / 1.07 (scene::ZeroCameraView zoomX / zoomY): the Field of view option's
    // (CCameraManager::VisUpdate)
    float viewZoomX = 1.1f, viewZoomY = 1.07f;
    scene::Mat4 local;                                                   // +0x20
    void SetZoom(float fovIn, float nearIn, float farIn, float zoomIn);  // 0x42c520
    void SetZoom(float zoomIn);                                          // 0x42c620
    // SetFrustum's projection and UpdatePosition's view as the engine's camera (`farPlane` = g_PS2farPlane)
    scene::ZeroCameraView View(float farPlane) const;
};

enum TCameraID { kCamDummy = 0, kCamMain = 1, kCamEvent = 2, kCamBlend = 10, kCamCount = 11 };

class CCameraManager {
public:
    static CCameraManager* Get();
    void Reset();
    bool Setup(ZeroFile* ini);  // (the file: camera.ini, null when the level has none)
    void SimUpdate(float dt);
    // VisUpdate: the viewed camera's matrix into the video camera
    void VisUpdate(ZeroCamera* cam);
    scene::Mat4 VisualMatrix() const;  // 0x232298, shared with the listener at 0x2327c0
    void SetActiveCamera(int id);  // SetActiveCamera 0x2327e8 -> SwitchActiveCamera
    // PushActiveCamera 0x232868 (the active camera onto a 7-deep stack; the count still grows past it) /
    // PopActiveCamera 0x232898 (TCameraID -1: the popped camera made active again; -1 for an empty stack)
    void PushActiveCamera();
    int PopActiveCamera();
    CCamera* GetCamera(int id) const { return id >= 0 && id < kCamCount ? m_slots[size_t(id)] : nullptr; }
    CMainCamera* Main() { return &m_main; }
    CEventCamera* Event() { return &m_event; }
    CBlendCam* Blend() { return &m_blend; }
    // BeginGPSFlyin 0x2319c0 (the soldier's animation event 0x3720e3e8): for the HUD's GPS soldier, without the HUD's
    // flag 0x1000, camera 10 blends from the active camera's matrix onto his Right_Grab_Bone (rate gp-0x6eb4 12, cap
    // gp-0x6ec0 25, swapped axes) and zooms 1 -> 2 in 2 s (gp-0x6ebc / -0x6eb8), then becomes the active camera
    void BeginGPSFlyin(ZeroWorld* w, int humanNode, bool isGpsSoldier, bool hudFlag1000);
    void SetEventCam(const scene::Vec3& pos, const scene::Vec3& lookat) { m_event.CutTo(pos, lookat); }
    void BlendCamMoveTo(const scene::Vec3& position, const scene::Vec3& lookAt, float rate,
                        float zoom, float zoomTime, bool checkObstruction);
    void BlendCamBackToMain();
    int Active() const { return m_active; }
    bool GPSFlyin() const { return m_active == kCamBlend && m_flyin; }  // (a headset's picture doesn't follow it)
    int Viewed() const { return m_viewed; }
    // SendMsg<MExplosionEffect> to the manager: HandleMsg 0x232e90 passes it to the active camera (+0xa0)
    void ExplosionEffect(float scale) {
        if (CCamera* c = GetCamera(m_active)) c->ExplosionEffect(scale);
    }
    // The viewed camera's matrix at the end of the previous and the current logic tick (for rendering between ticks)
    const scene::Mat4& PreviousMatrix() const { return m_prev; }
    const scene::Mat4& CurrentMatrix() const { return m_curr; }

private:
    CDummyCamera m_dummy;
    CMainCamera m_main;
    CEventCamera m_event;
    CBlendCam m_blend;
    std::array<CCamera*, kCamCount> m_slots{};
    int m_active = -1, m_viewed = -1, m_input = -1;
    bool m_flyin = false;
    std::array<int, 7> m_stack{};  // +0xac
    int m_stackCount = 0;          // +0xcc
    float m_rest = 0;  // gp-0x6ea4: the time SimUpdate carries to the next tick
    scene::Mat4 m_prev, m_curr;
    // VisUpdate's vibration (yaw then roll) of this game frame: drawn once per logic tick (SimUpdate), as the
    // original's once-per-frame VisUpdate, so the camera random stream does not depend on how often a picture is drawn
    scene::Quat m_shake;
    bool m_shaking = false;
};

}  // namespace fsw::game

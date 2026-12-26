#pragma once
// The movement cursor (C:/FSW/FSW/HUD/Cursors/MovementCursor.cpp, SLES_531.14): the marker the left stick moves over
// the ground to give the fire team its next position.
//
//   MovementCursor 0x20a670        the singleton
//   GameFeature 0x1092             FUN_00205ac0 = CMovementCursor::Update(dt) in GameFeature::SimulateAll (ProcessGame,
//                                  after CHUDCmd::Update and the input)
//   SetActiveState 0x205fe0        0 off, 1 moving (the stick), 2 the camera stick held, 3 resting. From 0:
//                                  ChooseInitialPosition (a failed one leaves the state 0). The fades / frame of
//                                  each state (the drawing part)
//   SetMode 0x206398               0 move, 1 target (the bounding move's target: other radius, no cursor types)
//   HandleAxes 0x206558            resting: a stick past 0.5 makes it active (with IsUIOpt(0x20) and the cursor
//                                  off screen it is first switched off and its form orient cleared); active: the
//                                  stick is kept for Update (or HandleFormOrient with the form orient on)
//   Update 0x20a1e0                UpdateCameraInfo; with a state: CalcVel x dt from the cursor, AttemptMoveTo,
//                                  PushCamera, DetermineCursorType (the icon mesh changes with the type); the stick
//                                  is cleared
//   UpdateCameraInfo 0x206ac8      the camera (the active one; ids other than 2, 8, 9 read as the main camera): its
//                                  world matrix (+0), projection (+0x40), zoom (+0x9c); +0x84 / +0x90 its rows 0 and 2
//                                  flattened and normalised (FUN_002059c8; false when one is shorter than 1e-6)
//   CalcVel 0x2084f0               dir = the cursor minus the camera, flattened and normalised (if longer than
//                                  1e-4), dist = |cursor - camera|; each stick axis loses a 0.5 dead zone and is
//                                  doubled; above type 1 x s_StickyCursorScale; h x (HorizSpeedFactor x dist +
//                                  MinHorizSpeed), v x (VertSpeedFactor x dist + MinVertSpeed); vel = +0x90 x h + dir
//                                  x v (y 0)
//   AttemptMoveTo 0x208b68         ApplyLimits, MoveTo, then IsAcceptable(the result) -> the cursor's position,
//                                  normal and cell
//   ApplyLimits 0x209388           xz within s_MaxCursorDist (target mode: gp-0x7224) of the selected soldier
//                                  (FUN_00205748, y kept); the main camera active: at least s_MinCamDist from the
//                                  camera (y 0; FUN_00205888, 3D); not visible from any soldier: within
//                                  s_OutOfSightDist of the last visible point (+0xcc), else that point = the target;
//                                  y = 0
//   MoveTo 0x208ca0                from the cursor in steps of 0.245 (at most 50 m): each step's point (at the last
//                                  height) FreeCircleFromClosedEdges(0.5, the cursor's cell, any, active), then
//                                  TraceLineNoDyn from 1.5 above to 1.5 below and GetCell; a step without ground or
//                                  cell fails the move
//   IsAcceptable 0x209770          IsWithinConstraints, within s_MaxCursorDist + 0.049 of the soldier (y 0), and
//                                  visible from a soldier or within s_OutOfSightDist + 0.049 of +0xcc
//   IsVisibleFromAnySoldier 0x2098d8  the point 1.5 above the cursor's height: no hit from the camera, or from one of
//                                  the team's soldiers' eyes (IsVisbleFrom 0x209a58: CAISoldier::GetEyePos)
//   PushCamera 0x209498            the cursor's direction from the camera against the camera's rows: off screen
//                                  state +0x1bd8 (1 / 2 by side) past s_OffscreenBoundary; IsUIOpt(8) and active:
//                                  MNudgeCamera(+-s_CursorFactor x the overshoot past s_CursorBoundary x zoom,
//                                  clamped to s_CursorMaxPush, 0, dt) to the camera manager
//   ChooseInitialPosition 0x206c68 the trace down from 0.5 above to 3 below the soldier, GetCell; then
//                                  AttemptMoveTo(the cursor + the selected soldier's facing x gp-0x7218)
//   DetermineCursorType 0x206e58   target mode: type 0; else DetermineEnviron, DetermineDeadOrInjured,
//                                  DetermineInteraction; then the validity (+0x1bb9): outdoors any cell; indoors
//                                  only the door (3), stairs (6) and 8..12 types
//   DetermineEnviron 0x209f60      CASEVAC 0xd, save point 0xf, temporary no-go 0x10, permanent no-go 0x11, else
//                                  GetEdgeDataNearPoint's TPosCode through the table 0x4fe640 (wall 0 -> 1, corner
//                                  1 -> 2, open 2 -> 0, 3 -> 1, door 4 -> 3, stairs 5 -> 6); a wall type is 5 on a
//                                  low wall edge, else 0
//   IsAtValidPos 0x206458          +0x1bb9 and CScriptManager::GetMovementIsValid 0x2ef458
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "game/hud_mesh.h"
#include "game/hud_widgets.h"
#include "game/inven.h"
#include "scene/scene_math.h"

namespace fsw::render { class DisplayList; }
namespace fsw::scene { struct RenderStats; }

namespace fsw::game {

class CAICell;
class CAICellEdge;
class CAISoldier;
class ZeroWorld;
struct ZeroCamera;

class CMovementCursor {
public:
    enum TActiveState { kStateOff = 0, kStateActive = 1, kStateCamera = 2, kStateResting = 3 };
    enum TCursorMode { kModeMove = 0, kModeTarget = 1 };
    // TCursorType (the icon meshes 0x725958 table index)
    enum TCursorType { kTypeNormal = 0, kTypeWall = 1, kTypeCorner = 2, kTypeDoor = 3, kTypeLowWall = 5,
                       kTypeStairs = 6, kTypeDeadOrInjured = 0xc, kTypeCasevac = 0xd, kTypeInteract = 0xe,
                       kTypeSavePoint = 0xf, kTypeTempNoGo = 0x10, kTypePermNoGo = 0x11 };

    // Scripts register mission areas once per machine (AddNoGo, AddCinemaTrigger, AddExitTrigger, the CASEVAC
    // stations). Both input contexts, and orders dispatched for either player, consult them.
    static CMovementCursor* MissionAreas();
    static CMovementCursor* Get();  // MovementCursor 0x20a670
    void Reset();                   // a new mission (the constructor's state)
    void SetWorld(ZeroWorld* w) { m_world = w; }
    void LoadVisuals();
    void Submit(render::DisplayList& list, scene::RenderStats* stats) const;
    void SubmitCameraRelative(render::DisplayList& list, bool frame = true) const;

    void SetActiveState(int state, const scene::Vec3& soldierPos);  // 0x205fe0
    void SetMode(int mode);                                          // 0x206398
    void HandleAxes(float x, float y, float dt);                     // 0x206558
    void Update(float dt, const ZeroCamera& camera, int outputWidth, int outputHeight);  // 0x20a1e0
    void Step(float dt, bool usingPointer = false);  // Replay tests set the camera themselves.
    // Where the team's men will stand (UpdatePreview)
    int Places(scene::Vec3 (&at)[5]) const {
        int n = 0;
        for (const auto& slot : m_slots)
            if (slot.visible) at[n++] = slot.pos;
        return n;
    }
    bool IsAtValidPos() const;                                       // 0x206458
    bool IsSpecialOrder() const { return (7 < type && type < 10) || (10 < type && type < 0xd); }  // 0x2064b0
    scene::Vec3 GetSoldierPos() const;                               // 0x20ab28 (CHUDCmd's viewed soldier)

    bool UpdateCameraInfo();                                         // 0x206ac8
    scene::Vec3 CalcVel() const;                                     // 0x2084f0
    void AttemptMoveTo(scene::Vec3 target);                          // 0x208b68
    struct LocationData {  // CMovementCursor::CLocationData (+0xa0)
        scene::Vec3 pos, normal;
        CAICell* cell = nullptr;
    };
    bool MoveTo(const scene::Vec3& target, LocationData* out) const;  // 0x208ca0
    void ApplyLimits(scene::Vec3& target, float y);                    // 0x209388
    bool IsAcceptable(const scene::Vec3& p, float y) const;            // 0x209770
    bool IsVisibleFromAnySoldier(const scene::Vec3& p, float y) const;  // 0x2098d8
    bool IsVisibleFrom(const CAISoldier* s, const scene::Vec3& p) const;  // 0x209a58
    void PushCamera(float dt);                                         // 0x209498
    bool ChooseInitialPosition(const scene::Vec3& soldierPos);         // 0x206c68
    void DetermineCursorType();                                        // 0x206e58
    void DetermineEnviron();                                           // 0x209f60
    bool IsWithinConstraints(const scene::Vec3&) const { return true; }  // 0x20b558 (no constraint boxes yet)
    // Mission exits: AddExitTrigger 0x20ae18 (a box's PointInside), LevelComplete 0x20b118, IsLevelExit 0x20b128,
    // IsCurrentlyOverExitBox 0x206f50 (the cursor's position in an exit box once the level is complete)
    // AddCinemaTrigger 0x20aeb8, RemoveCinemaTrigger 0x20b0a0 and IsCinematic 0x20b440.
    // A move order into a registered box is handed to its script with the ordering team.
    struct NoGo {
        uint32_t area, cinematic;
        bool permanent, eventCinematic;
        bool charlieOnly = false;  // AddTempNoGoTrigger's last flag (+0x2618): the box stops only Charlie's orders
    };
    void AddNoGo(NoGo zone);
    void RemoveNoGo(uint32_t area, bool permanent);
    const NoGo* NoGoAt(const scene::Vec3& position, bool charlie = false) const;
    using CinemaCallback = std::function<void(int)>;
    void AddCinemaTrigger(uint32_t box, CinemaCallback callback);
    void RemoveCinemaTrigger(uint32_t box);
    bool StartCinemaAt(const scene::Vec3& pos, int team);
    void AddExitTrigger(std::function<bool(const scene::Vec3&)> pointInside, uint32_t name = 0);
    void RemoveExitTrigger(uint32_t name);
    void LevelComplete(bool) { levelComplete = true; }
    bool IsLevelExit(const scene::Vec3& p) const;
    bool IsCurrentlyOverExitBox() const { return levelComplete && IsLevelExit(loc.pos); }
    struct Exit {
        uint32_t name;
        std::function<bool(const scene::Vec3&)> inside;
    };
    std::vector<Exit> exits;  // +0x2100 (count +0x2290)
    bool levelComplete = false;                                   // +0x1bf8

    // the camera (UpdateCameraInfo)
    scene::Mat4 camWorld;                // +0
    scene::Vec3 camRow0, camRow2;        // +0x84, +0x90 (flattened, normalised)
    float zoom = 1.0f;                   // +0x9c
    // the cursor
    LocationData loc;                    // +0xa0 position, +0xac normal, +0xb8 cell
    bool formOrient = false;             // +0xbc (the formation orientation being set)
    bool formOrientSet = false;          // +0xbd
    scene::Vec3 facing{};                // +0xc0 (the formation's facing)
    scene::Vec3 lastVisible{};           // +0xcc
    int state = kStateOff;               // +0xd8
    int mode = kModeMove;                // +0xdc
    int type = kTypeNormal;              // +0x1bb0
    bool edgeBit7 = false;               // +0x1bb8 (the nearest edge's typeBits bit 7)
    bool valid = false;                  // +0x1bb9
    float stickX = 0, stickY = 0;        // +0x1bc8, +0x1bcc
    int team = 1;                        // +0x1bd0 (TUICommandTeam)
    int offscreen = 0;                   // +0x1bd8 (0 on screen, 1 / 2 off to one side)
    CAICellEdge* edge = nullptr;         // +0x1bdc
    // CHUDCASEVACManager (gp-0x4f08, 0x240 bytes): up to 8 CHUDCASEVACInfo (0x24 each, +0x10), count +0x130.
    // Register 0x20f8d0 (CActivateCasevac::RegisterCasevac 0x2d2948 / CMissionScript::RegisterCasevac 0x2e4298),
    // Unregister 0x20fb10 (the last one moves into the freed place), Find 0x20fc50 (the first box holding the point),
    // FindNearest 0x20fcd8, GetCasevac 0x20fe08 (by id). Player one's cursor keeps the list (MissionAreas).
    struct Station {
        uint32_t box = 0;               // +4 the CBoxTrigger
        CAISoldier* medic = nullptr;    // +0x10
        bool autoHeal = false;          // +0x14
        float age = 0;                  // the icon's clock (Submit 0x20f658 reads the manager's one clock)
        int id = -1;                    // +0 (Register: a running count, gp-0x71cc)
        CInven inven;                   // +0xc (the stock: AmmoCount rounds, the other items 0)
        CProp* prop = nullptr;          // +0x18 (the ammo box or truck: Restocking_locator, door_back)
        bool autoRefill = false;        // +0x20
        uint32_t ring = render::newThing();  // (the port: its ring in the pictures between two ticks)
        // CHUDCASEVACInfo::CanRefillTeam 0x20edb8, GetRefillQuantity 0x20eec0, RefillTeam 0x20ef50 / 0x20f058
        // against the template (UI team 3: only its rounds)
        bool CanRefillTeam(int uiTeam) const;
        int GetRefillQuantity(int uiTeam, int item) const;
        void RefillTeam(int uiTeam);
        void RefillTeam(int uiTeam, int item, int most);
    };
    static constexpr size_t kMaxStations = 8;
    std::vector<Station> stations;
    static int NextCasevacId();
    static void RestoreCasevacs(int next, const std::vector<Station>& saved);
    const Station* FindStation(const scene::Vec3& point) const;
    static void RegisterCasevac(uint32_t box, CAISoldier* medic, CProp* prop, bool autoHeal = false,
                                bool autoRefill = false, int ammo = 1000000);
    static void UnregisterCasevac(uint32_t box);
    static Station* GetCasevac(int id);
    static Station* FindCasevac(const scene::Vec3& point);
    static const Station* FindNearestCasevac(const scene::Vec3& point);
    bool supportAvailable = false, supportRequested = false;
    uint32_t supportArea = 0;
    std::vector<uint32_t> targetTriggers;  // CMovementCursor::AddTargetTrigger
    uint32_t supportCaller = 0;  // team CRC captured when the order is confirmed
    bool IsTargetPos() const { return IsTargetPos(loc.pos); }
    static bool IsTargetPos(scene::Vec3 pos);
    void SetSavePoint(uint32_t box);
    uint32_t SavePointBox() const { return m_saveBox; }
    bool AtSavePoint(const scene::Vec3& pos) const;
    int reportingTeam = 0;
    float saveExpansion = 0;
    CAISoldier* scriptedCasualty = nullptr;  // +0x2ee8, eligible even outside the player teams
    CAISoldier* deadOrInjured = nullptr;  // +0x1bec
    const CAISoldier* interaction = nullptr;    // +0x1bf0
    float targetRadius = 15.0f;          // g_HACK_MAX_TARGET_DIST gp-0x7224 (target mode's limit; .data 15, the
                                         // scripts change it; Reset keeps it)
    float initialOffset = 0.5f;          // gp-0x7218 (ChooseInitialPosition: along the soldier's facing)

    // It stands where the hand of a headset's player points
    bool FollowsHand() const { return m_pointed && At(m_dragTarget, 0.3f); }

private:
    void SyncCamera();  // what the main camera reads of the cursor (CameraInputState)
    void UpdatePreview();
    void UpdateTypeIcons(float dt);
    void SetFrameTarget(float time);
    void UpdatePointer(float dt, const ZeroCamera& camera, int outputWidth, int outputHeight);
    void UpdatePlace(const scene::Vec3& place);
    void DragTo(const scene::Vec3& target);
    bool DragRound();
    bool DragAlong(const scene::Vec3& place);
    void TryRound(const scene::Vec3& place);
    void DevJumps();  // dev_cursor.cpp
    bool At(const scene::Vec3& place, float near) const;
    bool Reaches(const scene::Vec3& place) const;

    struct SlotMarker {
        scene::Vec3 pos;
        bool visible = false;
    };
    struct TypeIcon : private CUIMesh {
        using CUIMesh::Load;
        using CUIMesh::Loaded;
        using CUIMesh::Submit;
        float opacity = 0.0f;
        float scale = 0.0f;
    };
    struct TrailSample {
        scene::Vec3 pos;
        float angle = 0.0f;
        float alpha = 0.0f;
    };
    std::vector<std::pair<uint32_t, CinemaCallback>> m_cinemas;
    ZeroWorld* m_world = nullptr;
    std::vector<NoGo> m_noGo[2];
    int m_tempMesh = -1, m_permMesh = -1;
    int m_moveMesh = -1;
    uint32_t m_saveBox = 0;
    scene::Vec3 m_saveCenter;
    float m_saveRadius = 0, m_saveTime = 0, m_saveAngle = 0;
    int m_saveMaterial = -1;
    int m_saveMesh = -1, m_casevacMesh = -1;
    float m_casevacClock = 0;  // CHUDCASEVACManager +0x238
    void SubmitSavePoint(render::DisplayList& list, scene::RenderStats* stats) const;
    void SetupCylinder();
    void RenderCylinder(const scene::Vec3& centre, uint32_t baseColour, float radius, uint32_t topColour, float rim,
                        float height, uint32_t which, render::DisplayList& list, scene::RenderStats* stats) const;
    int m_targetMesh = -1;
    int m_slotMesh = -1;
    int m_leaderMesh = -1;
    float m_angle = 0.0f;
    float m_alpha = 0.0f;
    int m_lastPointerX = -1, m_lastPointerY = -1;
    int m_lastPointerWidth = 0, m_lastPointerHeight = 0;
    LocationData m_dragFrom;      // DragTo: the last place under the finger that the cursor got to
    scene::Vec3 m_dragEnd{};      // where DragTo left the cursor
    scene::Vec3 m_dragTarget{};   // the place under the finger
    float m_dragRest = -1.0f;     // the finger rests on a place the cursor did not get to: for so long
    scene::Vec3 m_dragOver{};     // the place that the last way round went over
    bool m_dragWent = false;      // ... which got there
    int m_dragPause = 0;          // ticks until the next search for one
    // A hand points at the cursor's place: it is drawn there at once, not on its way from the tick before, and with no trail
    bool m_pointed = false;
    uint32_t m_drawn = 0;  // ticks
    std::array<SlotMarker, 5> m_slots;
    render::Thing m_rings, m_saveRing;   // (the port: their rings are one thing for DisplayList::recordMoving, that of the save
    render::Thing m_marks;               // point is another. Whose the flat marks are: 0 the frame's, 1 + i a type's icon,
                                         // 32 + i a slot's.)
    std::array<TrailSample, 9> m_trail;  // current sample and eight earlier ticks
    std::array<TypeIcon, 18> m_typeIcons;
    scene::Mat4 m_iconTransform;
    CHUDFrame m_frame;
};

}  // namespace fsw::game

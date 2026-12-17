#pragma once
// The team and soldier designators (C:/FSW/FSW/HUD/Designators, SLES_531.14): a name ("Bravo", "TL", "R") with an
// arrow over a soldier or a team's leader; off screen the arrow sits at the view's edge and points out.
//   CHUDDesignatorManager (Get 0x212070: 20 designators of 0x4c, Clear 0x492ee8; Setup 0x212140 from
//   CHUDCmd::RuntimeInitialize: one per US soldier of CAIManager::GetHumanTargetList 0x29d7c0 and one per UI team
//   1..3 (+0x3c set; team 3 also +0x600), each with s_RINameColor; Update 0x2122a8: every designator's
//   CHUDDesignatorAnim::Update; Submit 0x212318 (CHUDCmd::Submit, the video camera, hidden on Authentic difficulty):
//   PerFrameUpdate with the current UI team (+0x5f4: SetupFinalize / SwitchTeams), the selected soldier (+0x5f8:
//   SetSelectedAISoldier), soldier mode (+0x5fc: CHUDSoldierState::Enter/ExitSuperstate) and zoom (+0x5fd:
//   CHUDCmdStateBase's L1 axis, CHUDGPSState), then CHUDDesignatorVis::Submit; DynamicCreateDesignator 0x2123d0,
//   SetupThirdAssetDesignator 0x212420, ClearThirdAssetDesignator 0x2124a0, IncomingFire 0x212548, CreateDesignator
//   0x212618).
//   CHUDDesignator: FUN_00211310 (the point projected with the camera's world matrix and projection, kept within
//   +-0.8, the side it left by), PerFrameUpdate 0x211628, UpdateText 0x2116b8, UpdatePos 0x211818, UpdateStatus
//   0x211940, UpdateStatusIndividual 0x2119b8, UpdateStatusTeam 0x211c18.
//   CHUDDesignatorAnim: SetFlag 0x211d38, ClearFlag 0x211da0, Update 0x211dc0, EndFlash 0x212030.
//   CHUDDesignatorVis: Submit 0x212648, SubmitArrow 0x212688 (GraphicTriangleFilled), SubmitText 0x2127e0
//   (Font::DrawShadow, "CONSOLE").
// The port runs PerFrameUpdate (the original's drawing-time logic) after the tick's HUD update, with the camera of
// that tick (one frame per tick: the original's order), and Submit only draws. On a wide output the horizontal
// projection widens by hExtend (render/frame_layout.h) and the +-0.8 edge is the output's: the off-screen arrows sit
// at the wide picture's edges; on 4:3 the numbers are the original's. Values: HUDConfig().designators.
#include <cstdint>
#include <vector>

#include "game/hud_widgets.h"
#include "scene/scene_math.h"

namespace fsw::game {

extern bool g_HACKGPSNoBravo;

class CAISoldier;
class CVehicle;
class CAITeam;
struct CTargetBoxInfo;

// The video camera as the designators read it: its world matrix (rows forward, up, side, position), the projection's
// vertical (m[1][1]) and horizontal (m[2][0]) scales, the viewport (ZeroCamera +0x80..+0x8c) and the port's widening.
struct DesignatorView {
    scene::Mat4 world;
    float projUp = 1.589f, projSide = 1.19175f;
    int vpX0 = 0, vpY0 = 0, vpX1 = 639, vpY1 = 479;
    float hExtend = 1.0f;
};

// FUN_00211310: `p` projected into the viewport (*x, *y); 4 on screen, else the side it is kept at: 0 top, 1 right,
// 2 bottom, 3 left (the vertical tested first, the horizontal on the result)
int DesignatorProject(const DesignatorView& v, const scene::Vec3& p, float* x, float* y);

struct CHUDDesignator {  // CHUDDesignatorVis / CHUDDesignatorAnim / CHUDDesignator: one 0x4c object
    enum : uint32_t { kBlink = 1, kBlinkOn = 2, kFlash = 4, kHidden = 8, kShown = 0x10 };  // TFlags (+0x38)
    enum : uint32_t { kActive = 1, kOnScreen = 2 };                                       // +0x40

    int x = 0, y = 0;                // +0 / +4 (viewport pixels)
    uint32_t colour = 0xffffffffu;   // +8 the name's colour; its alpha (+0xb) the animation's
    uint32_t arrowColour = 0;        // +0xc (the arrow is drawn when its alpha is not 0)
    bool incoming = false;           // +0x10 under fire: the name in +0x14
    uint32_t incomingColour = 0;     // +0x14
    int dir = 2;                     // +0x18 the arrow (0 up, 1 right, 2 down, 3 left)
    uint32_t text = 0;               // +0x1c the name's string id
    float blinkTime = 0, flashTime = 0, fadeTime = 0;  // +0x20 / +0x24 / +0x28
    float blinkAlpha = 0, fadeAlpha = 0;               // +0x2c / +0x30
    float incomingTime = 0;          // +0x34
    uint32_t anim = 0;               // +0x38 TFlags
    bool team = false;               // +0x3c a team's designator
    uint32_t status = 0;             // +0x40
    CAISoldier* soldier = nullptr;   // +0x44 (a team's: its leader)
    CAITeam* teamPtr = nullptr;      // +0x48

    // CHUDDesignatorAnim
    void SetFlag(uint32_t f, bool on);
    void ClearFlag(uint32_t f) { SetFlag(f, false); }
    bool IsFlag(uint32_t f) const { return (anim & f) != 0; }
    void Update(float dt);
    void EndFlash();
    uint8_t Alpha() const { return uint8_t(colour >> 24); }
    // CHUDDesignator
    void PerFrameUpdate(const DesignatorView& v, CAITeam* curTeam, CAISoldier* selected, bool soldierMode, bool zoom);
    void UpdateText(CAISoldier* selected, bool soldierMode);
    void UpdatePos(const DesignatorView& v);
    void UpdateStatus(const DesignatorView& v, CAITeam* curTeam, CAISoldier* selected, bool zoom, bool soldierMode);
    void UpdateStatusIndividual(const DesignatorView& v, CAITeam* curTeam, CAISoldier* selected, bool zoom,
                                bool soldierMode);
    void UpdateStatusTeam(CAITeam* curTeam, bool zoom, bool soldierMode);
    // CHUDDesignatorVis
    void Submit(const HUDCanvas& c) const;
};

// CHUDEnemyDesignator::Render 0x212a08 and RenderBracket 0x2137a0.
void SubmitEnemyBracket(const HUDCanvas& canvas, const DesignatorView& view, const CTargetBoxInfo& box,
                        scene::Vec3 position, bool zoom);
// 0x213f80 uses remaining time for a visible death marker and sighting age otherwise.
float EnemyIconAlpha(float age, float deathRemaining, float distance);
// RenderCoverCursor2D 0x212dc0 clips with a full icon margin.
bool ProjectEnemyIcon(const DesignatorView& v, scene::Vec3 position, float size, float& x, float& y);
// ProjectToScreen 0x1fd3f0, discarding the clipped points for world icons.
bool ProjectHUDIcon(const DesignatorView& v, scene::Vec3 p, float& x, float& y);

class CHUDDesignatorManager {
public:
    static constexpr int kMax = 20;
    static CHUDDesignatorManager* Get();
    void Reset();  // a new manager (Get's constructor + Clear): the original's object comes with the level's heap
    void Clear();
    void Setup();
    void Update(float dt);
    // Submit's logic half (PerFrameUpdate of each)
    void PerFrameUpdate(const DesignatorView& v);
    void Submit(const HUDCanvas& c) const;  // CHUDDesignatorVis::Submit of each
    void DynamicCreateDesignator(CAISoldier* s);
    void SetupThirdAssetDesignator(CAITeam* t);
    void ClearThirdAssetDesignator();
    void IncomingFire(int uiTeam);
    CHUDDesignator* CreateDesignator();
    int Count() const { return m_count; }
    CHUDDesignator& At(int i) { return m_d[i]; }
    const DesignatorView& View() const { return view; }

    int uiTeam = 0;                 // +0x5f4
    CAISoldier* selected = nullptr;  // +0x5f8
    bool soldierMode = false;       // +0x5fc
    bool zoom = false;              // +0x5fd
    CHUDDesignator* third = nullptr;  // +0x600

    void ReconArea(const scene::Vec3& position);
    struct ReconInfo {
        const CAISoldier* soldier;  // null for a vehicle
        scene::Vec3 position;
        const CVehicle* vehicle = nullptr;
    };
    const std::vector<ReconInfo>& ReconContacts() const { return recon; }
    // CHUDEnemyDataManager::LoadSave 0x20e530: the recon list (+0x1114 count, +0xf14 position, +0xf20 the actor)
    void RestoreRecon(std::vector<ReconInfo> list) { recon = std::move(list); }

    struct Enemy {
        const CAISoldier* actor;
        struct Contact {
            scene::Vec3 position{};
            float age = 1000000;  // CHUDEnemyData::Clear 0x4929a0
            bool visible = false;
            int coverage = 0;
        } team[4]{};
        float deathRemaining = 0;
        const CVehicle* vehicle = nullptr;
        int fireStatus = 0;  // +0x00, shared by all sightings of this actor
        int WorldIcon(int current, bool showStatus) const;
        const Contact& GPSContact() const;
        int GPSIcon() const { return vehicle ? 9 : 6; }
    };
    const std::vector<Enemy>& Enemies() const { return enemies; }

private:
    float blinkTime = 0;
    bool blink = false;
    std::vector<Enemy> enemies;
    std::vector<ReconInfo> recon;  // +0xf14, independent of team contact ages
    void RemoveReconInfo(const Enemy& enemy);
    DesignatorView view{};
    void UpdateEnemies(float dt);
    void SubmitEnemies(const HUDCanvas& c) const;
    void SubmitCover(const HUDCanvas& c) const;
    CHUDDesignator m_d[kMax];
    int m_count = 0;  // +0x5f0
};

// The incoming-fire side markers (C:/FSW/FSW/HUD/HUD/Indicators: CHUDIncomingFireIndMgr Get 0x200f20, two
// CHUDIncomingFireIndicator of one float each, [0] left, [1] right). CHUDCmd::HandleMsg(MBulletDetected) 0x1f4e38
// calls IncomingFire 0x200f88 when the soldier who detected the bullet is in the viewed team: a shooter behind the
// camera (depth along the world matrix' row 0 under 0.1) or outside the projection's horizontal +-1 lights the
// marker of its side (row 2 positive: right) at 1. CHUDCmd::Update fades both by dt / THUDConfigFloat 33
// (CHUDIncomingFireIndicator::Update 0x200bc8); CHUDCmd::Submit draws them last (Submit 0x200c30: a
// GraphicTriVertexColor triangle in the video camera's 2D space, its outer point at the viewport's centre +-float 36,
// y float 37, with THUDConfigColor 9 at the marker's alpha, its inner edge float 35 further in, float 34 high, clear).
// On a wide output the horizontal test is against the widened view (DesignatorView::hExtend) and each marker keeps
// its distance from its own screen edge.
class CHUDIncomingFireIndMgr {
public:
    static CHUDIncomingFireIndMgr* Get();
    void Reset() { alpha[0] = alpha[1] = 0; }
    void IncomingFire(const DesignatorView& v, const scene::Vec3& source);
    void Update(float dt);
    void Submit(const HUDCanvas& c) const;
    float alpha[2] = {};
};

// g_bHACKShowRangerKills 0x70e903 (.data 0): Chapter6_1 / Chapter6_2 Setup set it, nothing clears it
inline bool g_bHACKShowRangerKills = false;

// CHUDCmd::GetUIRole 0x1f3e40: 3 the SAW gunner (weapon 0's IsSAW), 2 the grenadier (a weapon in slot 1), 4 with a
// radio (the team leader), 1 the rifleman (role not 4), else 4
int HUDGetUIRole(const CAISoldier* s);
// CWeapon::IsSAW 0x137d30 (vtable +0x158): the weapon type CRCs 0xab99537c, 0x3d5c0e39, 0xe1ff9411
bool HUDWeaponIsSAW(uint32_t typeCrc);

}  // namespace fsw::game

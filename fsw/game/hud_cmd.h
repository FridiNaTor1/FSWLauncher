#pragma once
#include "game/players.h"
// The squad command HUD's input side (fsw/hud/hud command/chudcmd.cpp and the state files; SLES_531.14), ported:
//   CHUDCmd::HandleMsg(MButtonDown) 0x1f40a8 / (MButtonUp) 0x1f4168 / (MButtonRepeat) 0x1f4288 / (MAxisMove) 0x1f4368,
//   ChangeState 0x1f1cf8, GetDefaultTeam 0x1f1e28, SwitchTeams 0x1f1eb0, ChangeToInitialState 0x1f2070,
//   SetViewedAISoldier 0x1f3468, SetSelectedAISoldier 0x1f3548, SetupFinalize 0x1f5120, EarlySetup 0x1f1600,
//   GetCurrTeam 0x4919b0; CHUDControlsRemap (the default maps 0x4fe430 / 0x4fe468: buttons 0x138 + i -> i + 1, axes
//   0, 1 -> 1 (the movement cursor), 2, 3 -> 2 (the camera), 4 (L1) -> 4 (zoom), 5 (R1) -> 3 (soldier mode));
//   CHUDCmdStateBase::BaseHandleButton 0x1f69d0, BaseHandleAxes 0x1f6aa8, ProcessSwitchButton 0x1f6c78,
//   ProcessSwitchTeam 0x1f6e38; CHUDTeamState::GetInitialState 0x1f9af8 (CHUDInactiveState), DefaultHandleButton
//   0x1f9b08, DefaultHandleAxes 0x1f9ce8; CHUDInactiveState::Enter / HandleButton / HandleAxes 0x1f8498 / 0x1f84f0 /
//   0x1f8788; CHUDMoveCursorState::Enter / Exit / HandleButton / HandleAxes 0x1f8a38 / 0x1f8ab8 / 0x1f8b38 / 0x1f8e40.
// In a mission CHUDCmd captures device 5 (CUIMenuManagerImplement::LaunchMenu(0) 0x1e45a0: the menus closed -> the
// primary captor = CHUDCmd's ZeroID), so the pads' axes and buttons reach the current HUD state: the right stick
// turns the main camera (BaseHandleAxes -> CCameraManagerImp::HandleAxes -> CMainCamera::HandleAxes), the left stick
// opens the movement cursor, Triangle switches teams.
// Button ids after the remap (THUDButton): 1 Up, 2 Down, 3 Left, 4 Right, 5 Start, 7 L3, 9 Cross, 10 Circle, 11 Square,
// 12 Triangle, 13 R2, 14 L2. Events (THUDButtonEvent): 0 down, 1 up, 2 repeat (the first only), 3 up after repeats.
#include <cstdint>

#include "game/hud_mesh.h"
#include "game/target_cursor.h"
#include "game/input_map.h"

namespace fsw::game {

class CAISoldier;
class CAITeam;
class CSoldier;
class CHUDCmd;
class ZeroWorld;

class CHUDCmdStateBase {
public:
    virtual ~CHUDCmdStateBase() = default;
    virtual const char* Name() const = 0;
    virtual int GetSuperstate() const { return 0; }  // vtable +0xc
    virtual void EnterSuperstate(CHUDCmd&) {}        // +0x14
    virtual void ExitSuperstate(CHUDCmd&) {}         // +0x1c
    virtual void Enter(CHUDCmd&) {}                  // +0x24
    virtual void Update(CHUDCmd&, float) {}          // +0x2c
    virtual void Exit(CHUDCmd&) {}                   // +0x34
    virtual void HandleButton(CHUDCmd& h, int event, int button) { BaseHandleButton(h, event, button); }  // +0x3c
    virtual void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) { BaseHandleAxes(h, axes, x, y, dt); }
    void BaseHandleButton(CHUDCmd& h, int event, int button);
    void BaseHandleAxes(CHUDCmd& h, int axes, float x, float y, float dt);
    void ProcessSwitchButton(CHUDCmd& h, int event);
    void ProcessSwitchTeam(CHUDCmd& h, int team);
};

class CHUDTeamState : public CHUDCmdStateBase {
public:
    int GetSuperstate() const override { return 1; }
    static CHUDCmdStateBase* GetInitialState();
    void DefaultHandleButton(CHUDCmd& h, int event, int button);
    void DefaultHandleAxes(CHUDCmd& h, int axes, float x, float y, float dt);

private:
    void SetRole(CHUDCmd& h, int role, uint32_t text);
};

class CHUDInactiveState : public CHUDTeamState {
public:
    static CHUDInactiveState s_Instance;
    const char* Name() const override { return "CHUDInactiveState"; }
    void Enter(CHUDCmd& h) override;
    void HandleButton(CHUDCmd& h, int event, int button) override;
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) override;
};

class CHUDMoveCursorState : public CHUDTeamState {
public:
    static CHUDMoveCursorState s_Instance;
    const char* Name() const override { return "CHUDMoveCursorState"; }
    void Enter(CHUDCmd& h) override;
    void Exit(CHUDCmd& h) override;
    void HandleButton(CHUDCmd& h, int event, int button) override;
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) override;
};

// The soldier states (R1 held: one soldier of the team is selected; superstate 2)
class CHUDSoldierState : public CHUDCmdStateBase {
public:
    int GetSuperstate() const override { return 2; }  // 0x492410
    static CHUDCmdStateBase* GetInitialState();        // 0x1f9190
    void EnterSuperstate(CHUDCmd& h) override;          // 0x1f91a0
    void ExitSuperstate(CHUDCmd& h) override;           // 0x1f9238
    void DefaultHandleButton(CHUDCmd& h, int event, int button);             // 0x1f92d8
    void DefaultHandleAxes(CHUDCmd& h, int axes, float x, float y, float dt);  // 0x1f9478
    void SetRole(CHUDCmd& h, int role);                                       // 0x1f9510
};

class CHUDSoldierInactiveState : public CHUDSoldierState {
public:
    static CHUDSoldierInactiveState s_Instance;
    const char* Name() const override { return "CHUDSoldierInactiveState"; }
    void Enter(CHUDCmd& h) override;                                              // 0x1f8f10
    void HandleButton(CHUDCmd& h, int event, int button) override;                // 0x1f8f70
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) override {  // 0x1f9128
        DefaultHandleAxes(h, axes, x, y, dt);
    }
};

class CHUDSoldierTargetingState : public CHUDSoldierState {
public:
    static CHUDSoldierTargetingState s_Instance;
    const char* Name() const override { return "CHUDSoldierTargetingState"; }
    void Enter(CHUDCmd& h) override;
    void Update(CHUDCmd& h, float dt) override;
    void HandleButton(CHUDCmd& h, int event, int button) override;
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) override;
};

// The team's target cursor (Square up in the team states): the cursor aims, Cross fires at the point (up) or
// suppresses (repeat), Square / Circle / Cross down-up cancel
class CHUDTeamTargetingState : public CHUDTeamState {
public:
    static CHUDTeamTargetingState s_Instance;
    const char* Name() const override { return "CHUDTeamTargetingState"; }
    void Enter(CHUDCmd& h) override;                                               // 0x1fa018
    void Update(CHUDCmd& h, float dt) override;                                    // 0x1fa1a8
    void Exit(CHUDCmd& h) override;                                                // 0x1fa238
    void HandleButton(CHUDCmd& h, int event, int button) override;                 // 0x1fa278
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) override;    // 0x1fa2b8
    void HandleButton_Normal(CHUDCmd& h, int event, int button);                   // 0x1fa470
    void DisplayCornerFire(CHUDCmd& h, bool force);                                // 0x1fa5a0
};

class CHUDGrenadeState : public CHUDCmdStateBase {
public:
    static CHUDGrenadeState s_Instance;
    void Update(CHUDCmd& h, float dt) override;
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) override;
    const char* Name() const override { return "CHUDGrenadeState"; }
    int GetSuperstate() const override { return 3; }
    void Enter(CHUDCmd& h) override;
    void Exit(CHUDCmd& h) override;
    void HandleButton(CHUDCmd& h, int event, int button) override;
};

// The GPS (R2: CHUDCmd::RequestGPSMode; superstate 4): Enter 0x1f72e0, Update 0x1f7410, Exit 0x1f7418, HandleButton
// 0x1f74e0, HandleAxes 0x1f7610, GetSuperstate 0x4923a8 (Enter/ExitSuperstate 0x4923b0 / 0x4923b8: nothing)
class CHUDGPSState : public CHUDCmdStateBase {
public:
    static CHUDGPSState s_Instance;
    const char* Name() const override { return "CHUDGPSState"; }
    int GetSuperstate() const override { return 4; }
    void Enter(CHUDCmd& h) override;
    void Exit(CHUDCmd& h) override;
    void HandleButton(CHUDCmd& h, int event, int button) override;
    void HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) override;
};

// HUDSoldierDisplayName 0x1fd760: the text of "display.<the soldier's name>" (HUDSoldierDisplayNameKey 0x1fd708; the
// name is CHuman +0xdc, the level record's name)
const char16_t* HUDSoldierDisplayName(const CAISoldier* s);

class CHUDCmd : public CInputCaptor {
public:
    static CHUDCmd* Get();
    CGrenadeCursor grenade;
    void Reset();
    void EarlySetup();                    // the initial state (CHUDTeamState::GetInitialState)
    void InitHandlerSetup();  // 0x1f1650 (the HUD table, the widgets' fonts; the cursors: their tasks)
    void SetupFinalize(ZeroWorld& w);
    void Update(float dt);  // 0x1f17d0 (the state's Update; the HUD widgets: HUD task)
    void ChangeState(CHUDCmdStateBase* s);
    void ChangeToInitialState();
    void DisplayIncapacitated(CAISoldier* casualty);
    // HandleMsg(MBulletDetected) 0x1f4e38 (per view): `observer` detected a round from a shooter at `source`
    void HandleBulletDetected(const CAISoldier& observer, const scene::Vec3& source);
    void CorrectForIncapacitation(CAISoldier* casualty);
    // HandleMsg(MAICASEVAC) 0x1f4660 (once, not per view): a dead soldier delivered to a CASEVAC who still has a team
    // is replaced by a new soldier at his place (FindTeam 0x1f5f10, CreateSoldierDescriptor 0x1f6108), his body
    // leaves the scene (CSoldier::Cleanup 0x11fdf8)
    static void HandleCasevac(CAITeam* team, CAISoldier* soldier);
    void SetCineractiveMode(bool on);  // 0x1f3628
    int GetDefaultTeam() const { return coop::DefaultTeam(); }
    int GetCurrTeam() const { return currTeam ? currTeam : GetDefaultTeam(); }
    bool SwitchTeams(int team, bool quiet);
    void SetViewedAISoldier(CAISoldier* s, bool, bool flyby);
    void SetSelectedAISoldier(CAISoldier* s);
    void SoldierSelectVO(CAISoldier* s);
    bool IsSoldierIncapacitated(const CAISoldier* s) const;
    bool IsCurrTeamIncapacitated() const { return IsSoldierIncapacitated(viewed); }
    // the current team can take an order: not busy (+0x118 bit 2), its viewed soldier able, no order pending (bit 0)
    bool CurrTeamCanOrder() const;
    CHUDCmdStateBase* State() const { return state; }
    void SendCommandOrder(bool bound = false, bool suppress = false);          // 0x1f20d0 (the move order at the cursor)
    void SendTeamTakeCover();         // 0x1f2ef8
    void SendCancelOrder();           // 0x1f2cc0 (halt the current team's orders)
    void SendTeamReorientOrder();     // 0x1f2d80 (the team faces the camera's heading)
    void SendFireOrder(int type);     // 0x1f2998 (MFireOrder::TFireType: 0 the fire point, 1 suppress)
    bool IsSoldierModeTrigger() const { return (flags >> 5) & 1; }  // 0x1f15a0 (R1 held)
    // GetUIRole 0x1f3e40: 3 a SAW in hand, 2 a grenade launcher, 4 the radio or the team leader, 1 the rifleman
    int GetUIRole(const CAISoldier* s) const;
    CAISoldier* GetAISoldier(int uiRole) const;  // 0x1f5910 / 0x1f5970 (the current team's soldier of that UI role)
    void SetTimeStamp(int i, float t) {  // 0x1f3df8
        if (unsigned(i) >= 5u) return;
        // Recon availability and denial cooldown are shared. GPS and D-pad locks are local.
        if (coop::Split() && (i == 1 || i == 2))
            coop::ForEachView([&] { Get()->timeStamps[i] = t; });
        else timeStamps[i] = t;
    }
    float GetTimeStamp(int i) const { return unsigned(i) < 5u ? timeStamps[i] : 0.0f; }  // 0x1f3e18
    void UpdateTeamsInfo(float dt);   // 0x1f5be0 (the teams' busy bit 2 / order bits 0 and 5)
    bool RequestReport();
    void ReportReady(bool on);
    bool radioLit = false;
    float radioDuration = 0, radioPhase = 0;
    bool RequestGPSMode();             // 0x1f3878 (R2)
    bool RequestRecon();               // 0x1f3830 (Square in the GPS)
    bool IgnoresButton(int button) const;
    void PcCommand(int event, int id);  // QoL: the PC's HUD commands 18..22 (keyboard / mouse)
    void HandleRequestReconPass(CAISoldier* s);  // HandleMsg(MRequestReconPass) 0x1f4960
    bool reconAlways = false;          // +0x31c (a pass whatever the time stamp; nothing in the port sets it)
    void SendSoldierGPSOrder(bool begin);  // 0x1f32f8
    void SoldierEndGPS(CSoldier* s);   // 0x1f3a48 (the soldier put the GPS away)

    int OnButtonDown(const MButtonMsg& m) override;
    int OnButtonUp(const MButtonMsg& m) override;
    int OnButtonRepeat(const MButtonMsg& m) override;
    int OnAxisMove(const MAxisMove& m) override;
    int RefuseLockedButton(int b);

    uint32_t flags = 0;          // +0x114 (bit 0 set up, 0x10 camera flying, 0x20 / 0x40 R1, 0x80 / 0x100 L1, 0x200
                                 // L3 toggle, 0x400 Cross holds the cursor, 0x1800 cineractive, 0x4000 Cross held)
    uint32_t teamFlags[4] = {};  // +0x118 + team x 4
    CHUDCmdStateBase* state = nullptr;  // +0x128
    int currTeam = 0;                   // +0x130 (TUICommandTeam: 1 Alpha, 2 Bravo, 3 the third asset)
    CAISoldier* viewed = nullptr;       // +0x134
    CAISoldier* selected = nullptr;     // +0x138
    CAISoldier* gpsSoldier = nullptr;   // +0x13c (the leader holding the GPS)
    int gpsShown = 0;                   // +0x12c (CHUDGPSState::Enter sets 1)
    float leftX = 0, leftY = 0;         // +0x144 / +0x148
    float rightX = 0, rightY = 0;       // 0x710aa4 / 0x710aa8
    CHUDBusyIndicator busyIndicator;
    ZeroWorld* world = nullptr;         // (the level's world, for the camera's SwitchViewTo)
    float orderTimer[4] = {};           // DAT_004fe420 + team x 4 (FUN_001f1580: 3 s after an order)
    float time = 0;                     // +0x304 (Update adds dt)
    float cancelTimer = 0;              // gp-0x73c4 0x70e72c: SendCancelOrder sets 2 s (gp-0x73bc), Update runs it
                                        // out; RequestGPSMode refuses while it runs
    float timeStamps[5] = {};           // +0x308 (4: the soldier states' D-pad lock)
    bool cornerFireShown = false;       // gp-0x7335 (DisplayCornerFire's last answer; .sbss, one HUD per player)

private:
    static int RemapButton(int id) { return unsigned(id - 0x138) <= 0xdu ? id - 0x138 + 1 : 0; }
    static int RemapAxes(int axis) {
        static const int kAxes[6] = {1, 1, 2, 2, 4, 3};  // 0x4fe468
        return unsigned(axis) <= 5u ? kAxes[axis] : 0;
    }
};

// MActionSetupFailed (CHUDCmd::HandleMsg 0x1f5058).
void CHUDCmdOrderFailed(int team, uint32_t cinematic = 0, bool eventCinematic = true);

}  // namespace fsw::game

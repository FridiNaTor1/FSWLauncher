#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/CHUDTextWordWrap.h"
#include "fswth/hud/hud_util/HUDStandardIcon.h"
#include "fswth/libraries/input/InputCapture.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

enum HUDTeamFlag : int {
    HUD_TEAM_FLAG_NONE, HUD_TEAM_FLAG_BUSY, HUD_TEAM_FLAG_EN_ROUTE, HUD_TEAM_FLAG_PREV_AI_EN_ROUTE = 4,
    HUD_TEAM_FLAG_INCAPACITATED = 8,
};
enum HUDSpectatorMode : int {
    HUD_SPECTATOR_MODE_NONE, HUD_SPECTATOR_MODE_WAITING, HUD_SPECTATOR_MODE_PERMANENT, HUD_SPECTATOR_MODE_COUNT,
};
enum HUDTeamDeathType : int {
    HUD_TEAM_DEATH_NONE, HUD_TEAM_DEATH_SELECT, HUD_TEAM_DEATH_SPECTATING, HUD_TEAM_DEATH_ELIMINATED,
    HUD_TEAM_DEATH_REINFORCEMENTS, HUD_TEAM_DEATH_COUNT,
};

struct MPTalkerIcon {
    HUDStandardIcon _SpeakerIcon;
    HUDStandardIcon _Name;
};

class HUD {
public:
    HUD(const HUD &) = default;
    HUD();
    ~HUD();
    void Setup();
    void Cleanup();
    void Update(float dt);
    bool IsValid() const;
    bool SetTeam(CAITeam *pTeam, bool bForce, bool bForceViewed);
    CAITeam *GetTeam() const;
    CAITeam *GetNonRootTeam() const;
    CAITeamHandle GetTeamHandle() const;
    bool IsTeamValid() const;
    void SetTeamFlag(HUDTeamFlag Flag, bool b);
    void ClearTeamFlag(HUDTeamFlag);
    bool IsTeamFlag(HUDTeamFlag Flag) const;
    bool IsTeamInterruptible() const;
    bool IsTeamIdle() const;
    void ResetHUDStateCapture();
    void SetHUDStateCaptureFocus(CRC);
    void ReleaseHUDStateCaptureFocus();
    void SetSpectatorMode(HUDSpectatorMode Mode);
    HUDSpectatorMode GetSpectatorMode() const;
    bool IsSpectatorMode() const;
    void ShowTeamDestroyedMessage(HUDTeamDeathType DeathType);
    void UpdateAutoAttach();
    void UpdateSwitchToSpectator();
    void UpdateFloodFill();
    void Clear();
    void UpdateMPTalkers();
    HUD &operator=(const HUD &) = default;

    InputCapture _HUDStateInputCapture;
    HUDTeamDeathType _TeamDeathType;
    bool _bInitialized : 1;
    bool _bDoNotAutoAttach : 1;
    HUDSpectatorMode _SpectatorMode;
    CHUDTextWordWrap _DeathMessage;
    MPTalkerIcon _MPTalkerList[8];
    CAICell *_pInitialFloodfillCell;
};

extern local_players::PerPlayer<HUD> g_HUD;

}  // namespace fswth

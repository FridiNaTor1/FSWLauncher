#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/actors/CAISoldier.h"

namespace fswth {

namespace HUDFacade {

CAITeam *GetCurrentTeam();
bool IsCurrentTeamValid();
void HideItemsForRadialMenu(bool bHide);
void RegisterTeam(CAITeam *pAITeam);
void UnregisterTeam(CAITeam *pAITeam);
void ProcessPingEvent(HUDPingMarkerEvent Event, CAITeam *pAITeam, ZeroVector3);
void InGameShellActivated(bool bActivated);
void CoreIncapacitated(CCore *pDeadCore, bool bReattachToAnyTeam);
void SoldierSpawned(CCore *pCore, bool bReplacement);
void ActorTeamed(CCore *pCore);
bool CanUserControlSoldier(CAISoldier *pAISoldier);
void RestartFloodFill();
void RequestZoom(bool bZoom, bool bForce);
bool IsUserGroup(CRC, bool);
CAITeam *FindUserTeam(CRC);
CCore *FindUserVehicle(CRC);
bool ShowTeamQuery(CRC, bool);
bool ShowGroupQuery(CRC, bool);
bool PickTeamSwitch(CRC);
int GetNextTeamSelection(CAITeam *pCurrAITeam);
void ProcessSwitchTeam(CAITeam *pTeam);
void SetRole(CAISoldier::TRole role);
bool SwitchBuddyTeam();
bool IsOKToFire();
void DoSwitch();
void ActivateMovementCursor(bool bActivate);
void UpdateControlledCore(CCore *pCore);

}  // namespace HUDFacade

}  // namespace fswth

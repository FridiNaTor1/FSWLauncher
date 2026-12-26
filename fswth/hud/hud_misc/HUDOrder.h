#pragma once
#include "fswth/fwd.h"
#include "fswth/main/Messages.h"
#include "fswth/network/CNetCommands.h"

namespace fswth {

namespace HUDOrder {

void TeamMove(CAITeamHandle, BuddyTeam, MCommandOrder::TOrderType);
void OpForMove(CAITeamHandle, MCommandOrder::TOrderType);
void BuddyTeamFireSector(int buddyTeam, bool bSuppress);
void TeamCancel();
void TeamReorient();
void TeamTakeCover();
void SplitRegroupTeam(bool bSplit);
void TeamReload(CAITeam *pTeam);
void SoldierPrecisionFire(MSoldierPrecisionFire::Type type);
void SoldierGrenade(GRENADE_TYPE GrenadeType);
void SoldierFireM4203();
void PosseOrder(CCore *pCore, bool bHold, ZeroVector3 *pPos);
void FakeFire(CCore *pCore, ZeroVector3 *pDir);

}  // namespace HUDOrder

}  // namespace fswth

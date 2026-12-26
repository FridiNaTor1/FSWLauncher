#include "fswth/ai/CAILiveFormation.h"

#include <utility>

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/network/player_view.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/own_work.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

static CAIFormationCache s_Caches[5];  // for the cursors

void CAILiveFormation::Setup() {
    for (CAIFormationCache &cache : s_Caches)
        cache.Reset();
    _bHaveLiveFormation = 0;
    _pLiveFormation = new CAIFormation;
    const ZeroVector3 none(0.0f, 0.0f, 0.0f);
    _pLiveFormation->Setup(CAITeamHandle(), CAIFormationManager::VEE, none, none, false, false);
    _LastOrder = none;
    _OPFORProxy = none;
}

void CAILiveFormation::Cleanup() {
    delete _pLiveFormation;
    _pLiveFormation = nullptr;
}

bool CAILiveFormation::Extract(CAITeamHandle kTeamHandle, ZeroVector3 cursorPoint, ZeroVector3 *pOutArray, int
        &outCount) {
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    if (!pTeam)
        return false;
    const bool bOldLFSetting = g_bLiveFormations;
    CAIManager::Get().SnapPoint(cursorPoint, pTeam->GetLeader()->GetFeetPos());
    g_bLiveFormations = true;
    Compute(kTeamHandle, &cursorPoint);
    g_bLiveFormations = bOldLFSetting;
    if (!_bHaveLiveFormation)
        return false;
    int roles[5];
    _pLiveFormation->GetLinearArray(_pLiveFormation->_Origin, pOutArray, roles, outCount);
    return true;
}

void CAILiveFormation::Update(float dt) {
    player_view::Any([this](const player_view::View &view) {
        CAISoldier *pSoldier = view.pViewed ? view.pViewed->GetAISoldier() : nullptr;
        CAITeam *pTeam = pSoldier && !g_bAICoverPreview ? pSoldier->GetTeam() : nullptr;
        if (!pTeam)
            return false;
        CAITeamHandle teamHandle = pTeam->FindHandle();
        // A buddy team that takes the whole team along: together for the calculation, then apart again. That sorts the
        // men anew, so with several players every machine does it for all of them; the calculation itself changes
        // nothing in the game and is only for the cursors of this machine.
        const bool bWhole = g_bLiveFormations && view.Has(player_view::RADAR_LOCKED) &&
                !view.Has(player_view::SPECTATOR) && pTeam->IsBuddyTeam() && !pTeam->GetRoot()->_bBuddiesMoved;
        if (bWhole) {
            pTeam->GetRoot()->Regroup();
            teamHandle = pTeam->GetRoot()->FindHandle();
        }
        if (const int player = view.LocalIndex(); player >= 0) {
            local_players::Scope scope(player);
            ComputeOwn(teamHandle);
        }
        if (bWhole)
            pTeam->GetRoot()->Split(false);
        return false;
    });
}

// With caches of its own: a hit may be a centimetre beside the place that was asked for, and the scripts ask with the same
// ones (Extract). The original shares them, for its only player.
void CAILiveFormation::ComputeOwn(CAITeamHandle kTeamHandle) {
    CAIFormationCache *const game[] = {&cacheFitToPoint, &cacheFitToCorner, &cacheFitToWindow, &cacheFitToTerrain, &cacheFitToBody};
    const own_work::Scope own("the formation at the cursor");
    for (int i = 0; i < 5; i++)
        std::swap(s_Caches[i], *game[i]);
    Compute(kTeamHandle, nullptr);
    for (int i = 0; i < 5; i++)
        std::swap(s_Caches[i], *game[i]);
}

void CAILiveFormation::Compute(CAITeamHandle kTeamHandle, ZeroVector3 *pSpecialPoint) {
    _bHaveLiveFormation = 0;
    if (!g_bLiveFormations || (MovementCursor()._State == CMovementCursor::INACTIVE_ACTST && !pSpecialPoint))
        return;
    CAITeam *pTeam = kTeamHandle.GetAITeam();
    if (!pTeam)
        return;
    int members = pTeam->_Soldiers.GetCount();
    for (CAIBuddyTeam *pBuddies : pTeam->_pBuddyTeams) {
        if (pBuddies)
            members += pBuddies->GetSoldierCount(false);
    }
    if (members == 0)
        return;
    CAIManager::ActionData actionData;
    actionData.Target = pSpecialPoint ? *pSpecialPoint : MovementCursor()._PresentLocationData._LogicalPos;
    actionData.bLiveForm = 1;
    actionData.Mode = CAIManager::MODE_MOVEMENT;
    actionData.Priority = CAIManager::PRIORITY_HIGH;
    actionData.pSoldierCore = pSpecialPoint ? nullptr : MovementCursor()._pDeadOrInjured;
    actionData.bUseFormationDir = !pSpecialPoint && MovementCursor()._bUseFormOrient;
    actionData.FormationDir = pSpecialPoint ? ZeroVector3(0.0f, 0.0f, 0.0f) : MovementCursor()._FormOrient;
    actionData.kBuddyTeam = -1;
    if (g_AITargetLock)
        actionData.Target = ZeroVector3(17.4f, 0.0f, -44.2f);
    actionData.pStorage = &_VirtualAction;
    if (CAIManager::Get().SetupAction(kTeamHandle, &actionData)) {
        CAIAction *pAction = _VirtualAction.GetPtr();
        CAIFormation *pFormation = pAction ? pAction->GetTargetFormation() : nullptr;
        if (pFormation) {
            _bHaveLiveFormation = 1;
            *_pLiveFormation = *pFormation;
            ZeroList<CCore *> soldiers;
            pTeam->GetSoldiersDeep(soldiers, false);
            unsigned short fPos[5];
            _pLiveFormation->Assign(_pLiveFormation->_Origin, pTeam->GetLeader()->GetFeetPos(), soldiers, nullptr, fPos,
                    CAIFormation::REFORM_ROLE);
        }
    }
    if (_bHaveLiveFormation) {
        ZeroVector3 markers[5];
        int roles[5];
        int count = 0;
        _pLiveFormation->GetLinearArray(_pLiveFormation->_Origin, markers, roles, count);
        if (!pSpecialPoint)
            MovementCursor().SetLiveMarkers(markers, count, roles);
    }
}

CAILiveFormation::CAILiveFormation() {
    _pLiveFormation = nullptr;  // inlined
    _OPFORProxy = _LastOrder = ZeroVector3(0.0f, 0.0f, 0.0f);
    _Flags = 0;
}

void CAILiveFormation::SetLastOrder(const ZeroVector3 &value) {
    _LastOrder = value;  // inlined
}

ZeroVector3 CAILiveFormation::GetLastOrder() {
    return _LastOrder;  // inlined
}

ZeroVector3 CAILiveFormation::GetOPFORProxy() {
    return _OPFORProxy;  // inlined
}

}  // namespace fswth

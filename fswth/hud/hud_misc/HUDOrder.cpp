#include "fswth/hud/hud_misc/HUDOrder.h"

#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/opfor_behaviors/CRecruitment.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIMisc.h"

namespace fswth {

static const float BLOCK_GPS_TIME = 2.0f;

// inlined
static CAISoldier *ViewedSoldier() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    return pCore ? pCore->GetAISoldier() : nullptr;
}

// inlined
static bool ViewedSoldierHasTeam() {
    CAISoldier *pAISoldier = ViewedSoldier();
    return pAISoldier && pAISoldier->GetTeam() && pAISoldier->GetTeam()->GetRoot();
}

// inlined
static int GetSplitBuddyTeam(CAISoldier *pAISoldier) {
    if (pAISoldier->GetTeam() && pAISoldier->GetTeam()->IsBuddyTeam() && g_HUD->GetTeam()->_bBuddiesMoved)
        return pAISoldier->GetBuddyTeamIndex();
    return BUDDY_TEAM_NONE;
}

// inlined
static bool CanSecureBody(CAITeam *pTeam) {
    return !pTeam->GetRoot()->GetBuddyTeamDragPtr() && pTeam->GetLeader() && !pTeam->AllCarryingDeep();
}

void HUDOrder::TeamMove(CAITeamHandle teamHandle, BuddyTeam buddyTeam, MCommandOrder::TOrderType Type) {
    CAITeam *pTeam = teamHandle.GetAITeam();
    if (!pTeam || (buddyTeam != BUDDY_TEAM_NONE && pTeam->ComputeBuddyTeamSize(buddyTeam) < 1))
        return;
    CAITeam *pBuddyTeam = buddyTeam != BUDDY_TEAM_NONE ? pTeam->_pBuddyTeams[buddyTeam] : nullptr;
    CAITeam *pOrderedTeam = buddyTeam != BUDDY_TEAM_NONE ? pBuddyTeam : pTeam;
    if (!pOrderedTeam || pOrderedTeam->IsBusySpawnActionsDeep())
        return;

    CMovementCursor &cursor = MovementCursor();
    if (!cursor._bAtValidPos || !ViewedSoldier()) {
        UIPlaySound(UI_DENY_SOUND);
        return;
    }
    if (cursor._pInteract) {
        CNetCommands::Get().SendInteract(cursor._pInteract);
        return;
    }
    cursor.RecordDestinationMarkers(teamHandle, buddyTeam);
    const ZeroVector3 facing = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___.GetNormalizeXZ();
    CAISoldier *pMover = ViewedSoldier();
    CAITeam *pMovingTeam = CAIManager::Get().GetTeamByCRC(pTeam->_Label, false);
    if (pMovingTeam != g_HUD->GetTeam()) {
        if (buddyTeam != BUDDY_TEAM_NONE)
            pMovingTeam = pMovingTeam->_pBuddyTeams[buddyTeam];
        pMover = pMovingTeam->GetLeader();
    }

    uint32_t useObjectID = 0xffffffffu;
    CAISoldier *pBodyToSecure = nullptr;
    bool bCasevac = false;
    if (Type == MCommandOrder::SPECIAL_ACTION_CMDORD) {
        useObjectID = cursor.GetHighestPriorityUseObject(cursor._PresentLocationData._LogicalPos, pMover);
        CBaseObject *pObject = static_cast<int>(useObjectID) >= 0
                ? CScriptManager::Get()._pMPGameManager->GetGameplayObject(static_cast<int>(useObjectID))
                : nullptr;
        if (!pObject || static_cast<int>(pObject->_objectType) <= 0xd) {
            if (cursor._pDeadOrInjured && CanSecureBody(pMovingTeam)) {
                pBodyToSecure = cursor._pDeadOrInjured->GetAISoldier();
                useObjectID = 0xffffffffu;
            }
            if (cursor.IsAnyCASEVACType()) {
                useObjectID = 0xffffffffu;
                bCasevac = true;
            }
        }
    } else if (Type == MCommandOrder::SPECIAL_ORDER_CMDORD) {
        if (cursor._pDeadOrInjured && CanSecureBody(pMovingTeam))
            pBodyToSecure = cursor._pDeadOrInjured->GetAISoldier();
    } else if (pTeam->IsCarryingDeep() && cursor._CursorType == CASEVAC_CURSOR_TYPE) {
        bCasevac = true;
    }
    CNetCommands::Get().SendMoveFast(pTeam->_Label, Type, buddyTeam, facing, ViewedSoldier(),
            cursor._PresentLocationData._LogicalPos, cursor._bUseFormOrient, cursor._FormOrient, bCasevac,
            pBodyToSecure, useObjectID);

    // around a corner the leader is the one to look with
    if (pTeam == g_HUD->GetTeam() && pTeam->GetLeader() &&
            cursor._CursorType == CORNER_CURSOR_TYPE) {
        CAISoldier *pViewed = ViewedSoldier();
        CAISoldier *pLeader = nullptr;
        if (buddyTeam == BUDDY_TEAM_NONE)
            pLeader = pTeam->GetLeader();
        else if (pBuddyTeam && pBuddyTeam == pViewed->GetTeam())
            pLeader = pBuddyTeam->GetLeader();
        if (pLeader && pLeader != pViewed)
            CHUDCmd::Get().SetViewedCore(pLeader->_pCore, false, true, true, false);
    }
    if (HUDTeamData *pTeamData = pTeam->_pHUDTeamData) {
        pTeamData->_EnRouteTimer = 0.0f;
        pTeamData->_HUDTeamFlags |= 3;
    }
    UIPlaySound(UI_CONFIRM_SOUND);
}

// Men of a faction without squads go one by one: all that are grouped on the d-pad get the same order.
void HUDOrder::OpForMove(CAITeamHandle teamHandle, MCommandOrder::TOrderType Type) {
    CAITeam *pTeam = teamHandle.GetAITeam();
    if (!pTeam || !pTeam->GetLeader() || pTeam->IsBusySpawnActionsDeep())
        return;
    CHUDDPad &pad = CHUDDPad::Get();
    if (!pad.IsIndividualInGroup(pTeam->GetLeader()->_pCore)) {
        TeamMove(teamHandle, BUDDY_TEAM_NONE, Type);
        return;
    }
    ZeroList<CCore *> cores;
    pad.GetGroupList(cores);
    const ZeroVector3 facing = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___.GetNormalizeXZ();
    for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCore *pCore = pNode->info;
        if (pCore == CHUDCmd::Get().GetViewedCore()) {
            TeamMove(teamHandle, BUDDY_TEAM_NONE, Type);
            continue;
        }
        CAISoldier *pIndividual = pCore->GetAISoldier();
        if (!pIndividual || pIndividual->IsOut())
            continue;
        CMovementCursor &cursor = MovementCursor();
        CNetCommands::Get().SendMoveFast(CRC(), MCommandOrder::GROUP_MOVE_TO_AREA_CMDORD, BUDDY_TEAM_NONE, facing, pIndividual,
                cursor._PresentLocationData._LogicalPos, cursor._bUseFormOrient, cursor._FormOrient, false, nullptr,
                0xffffffffu);
    }
}

void HUDOrder::BuddyTeamFireSector(int buddyTeam, bool bSuppress) {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    if (!ViewedSoldierHasTeam() || !g_HUD->GetTeam()->GetRoot())
        return;
    CAITeam *pRoot = g_HUD->GetTeam()->GetRoot();
    if (pRoot->IsBusySpawnActionsDeep())
        return;
    CAISoldier *pAISoldier = pCore->GetAISoldier();

    MFireOrder Order;
    Order._Type = bSuppress ? MFireOrder::SUPPRESS_FIRE_MFTYP : MFireOrder::POINT_FIRE_MFTYP;
    Order._SectorsUsage = MFireOrder::SECTORS_USAGE_DOWNRANGE_TWO;
    Order._TeamHandle = pRoot->FindHandle();
    Order._BuddyTeam = static_cast<BuddyTeam>(buddyTeam);
    Order._pIndividualCore = pAISoldier->_pCell && pAISoldier->_pCell->IsIndoor() ? pCore : nullptr;
    if (!Order._TeamHandle)
        return;
    Order._pCore = nullptr;
    const CAITeam *pOrderedTeam = Order._TeamHandle.GetAITeam();
    Order._bTeamSplit = pOrderedTeam->_bSplit && pOrderedTeam->_bBuddiesMoved;
    for (MFireOrderSoldierInfo &info : Order._SoldierInfo) {
        info._pCore = nullptr;
        info._Origin = ZeroVector3(0.0f, 0.0f, 0.0f);
        info._Direction = ZeroVector3(1.0f, 0.0f, 0.0f);
        info._CosineOfArc = 1.0f;
    }

    ZeroVector3 origin(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___);
    ZeroVector3 direction = CTargetCursor::Get()._TargetBoxInfo._Center;
    const float cosOfArc = CRulesManager::Get().FIRING_SECTORDOT;

    // The other buddy team gets the order from where it stands, at what the viewed soldier aims at.
    CAITeam *pFiringTeam = pRoot;
    if (buddyTeam != BUDDY_TEAM_NONE)
        pFiringTeam = pRoot->_pBuddyTeams[buddyTeam];
    CAITeam *pOwnTeam = pAISoldier->GetTeam();
    const bool bSplit = pFiringTeam->GetRoot()->_bSplit && pFiringTeam->GetRoot()->_bBuddiesMoved;
    if (pFiringTeam->GetLeader() && pFiringTeam != pOwnTeam &&
            (pOwnTeam->GetParent() != pFiringTeam->GetParent() || bSplit)) {
        pCore = pFiringTeam->GetLeader()->_pCore;
        if (pCore->GetAISoldier()) {
            const CAIThreat *pThreat =
                    pAISoldier->_ThreatTracker.ChooseThreatInArc(cosOfArc, &direction, nullptr, false, false);
            const ZeroVector3 target = pThreat ? pThreat->_LastKnownPos
                                               : CAITeamFireAction::GenerateTargetPointFromRay(origin, direction,
                                                         nullptr, false, false, 100.0f);
            const ZeroVector3 offset = origin - pAISoldier->GetWorldPos();
            origin = pCore->GetAISoldier()->GetWorldPos() + offset;
            direction = Normalize(target - origin);
        }
    }
    Order._SoldierInfo[0]._pCore = pCore;
    Order._SoldierInfo[0]._Origin = origin;
    Order._SoldierInfo[0]._Direction = direction;
    Order._SoldierInfo[0]._CosineOfArc = cosOfArc;
    CNetCommands::Get().SendFirePoint(Order);
}

void HUDOrder::TeamCancel() {
    if (!ViewedSoldierHasTeam() || g_HUD->GetTeam()->IsBusySpawnActionsDeep())
        return;
    CAISoldier *pAISoldier = ViewedSoldier();
    const int buddyTeam = GetSplitBuddyTeam(pAISoldier);
    CAISoldier *pIndoor = pAISoldier->_pCell && pAISoldier->_pCell->IsIndoor() ? pAISoldier : nullptr;
    CNetCommands::Get().SendCancel(g_HUD->GetTeam()->_Label, buddyTeam, pIndoor);
    g_HUD->SetTeamFlag(HUD_TEAM_FLAG_EN_ROUTE, false);
    g_HUD->SetTeamFlag(HUD_TEAM_FLAG_BUSY, true);
    UIPlaySound(UI_CONFIRM_SOUND);
    *s_HACKBlockGPSTimer = BLOCK_GPS_TIME;
}

void HUDOrder::TeamReorient() {
    CAISoldier *pAISoldier = ViewedSoldier();
    CAITeam *pTeam = pAISoldier ? pAISoldier->GetTeam() : nullptr;
    if (!pTeam || pTeam->IsBusySpawnActionsDeep())
        return;
    CNetCommands::Get().SendTeamReorient(pTeam->_Label,
            ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___));
    g_HUD->SetTeamFlag(HUD_TEAM_FLAG_EN_ROUTE, false);
    g_HUD->SetTeamFlag(HUD_TEAM_FLAG_BUSY, true);
}

void HUDOrder::TeamTakeCover() {
    if (!ViewedSoldierHasTeam() || g_HUD->GetTeam()->IsBusySpawnActionsDeep())
        return;
    CNetCommands::Get().SendTakeCover(g_HUD->GetTeam()->_Label, GetSplitBuddyTeam(ViewedSoldier()));
    UIPlaySound(UI_CONFIRM_SOUND);
    g_HUD->SetTeamFlag(HUD_TEAM_FLAG_EN_ROUTE, false);
    g_HUD->SetTeamFlag(HUD_TEAM_FLAG_BUSY, true);
}

// The original tests the root of the root team, which is the team itself: the order is never sent, teams split
// and regroup by their move orders.
void HUDOrder::SplitRegroupTeam(bool bSplit) {
    if (!g_HUD->GetTeam() || g_HUD->GetTeam()->GetRoot())
        return;
    CAITeam *pRoot = g_HUD->GetTeam()->GetRoot();
    if (pRoot && !pRoot->IsBusySpawnActionsDeep() && pRoot->_bSplit != bSplit)
        CNetCommands::Get().SendTeamSplitRegroup(pRoot->_Label, bSplit);
}

void HUDOrder::TeamReload(CAITeam *pTeam) {
    if (pTeam && !pTeam->IsBusySpawnActionsDeep())
        CNetCommands::Get().SendTeamReload(pTeam->_Label);
}

void HUDOrder::SoldierPrecisionFire(MSoldierPrecisionFire::Type type) {
    CAISoldier *pAISoldier = ViewedSoldier();
    if (!pAISoldier || !pAISoldier->GetTeam() || pAISoldier->GetTeam()->IsBusySpawnActionsDeep())
        return;
    CNetCommands::Get().SendSoldierPrecisionFire(type, pAISoldier,
            ZeroVector3(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___),
            g_HUDCursorPrecisionFire->CalcDirection(),
            HUDUtil::CalcCosFromTan(g_HUDCursorPrecisionFire->GetTargetConeTan()), g_HUDCursorPrecisionFire->_Accuracy);
}

void HUDOrder::SoldierGrenade(GRENADE_TYPE GrenadeType) {
    CAITeam *pTeam = g_HUD->GetTeam();
    if (!pTeam || pTeam->IsBusySpawnActionsDeep())
        return;
    CAISoldier *pAISoldier = ViewedSoldier();
    if (!pAISoldier || !pAISoldier->_pSoldier) {
        UIPlaySound(UI_DENY_SOUND);
        return;
    }
    const CGrenadeCursor &cursor = CGrenadeCursor::Get();
    CNudgeInfo nudgeInfo;
    nudgeInfo._Team = pTeam->_Label;
    nudgeInfo._Role = pAISoldier->_Role;
    CNetCommands::Get().SendGrenade(nudgeInfo, cursor._kLastOrigin, cursor._bLastWasHighToss, cursor._kLastDirection,
            cursor._kLastTarget, cursor._eSideOffset, GrenadeType);
    UIPlaySound(UI_CONFIRM_SOUND);
}

void HUDOrder::SoldierFireM4203() {
    if (!ViewedSoldierHasTeam() || g_HUD->GetTeam()->IsBusySpawnActionsDeep())
        return;
    CCore *pCore = CHUDCmd::Get().GetCore(CAISoldier::ROLE_GRENADIER);
    CAISoldier *pGrenadier = pCore ? pCore->GetAISoldier() : nullptr;
    if (pGrenadier)
        CNetCommands::Get().SendSoldierFireM4203(pGrenadier, CTargetCursor::Get()._TargetBoxInfo);
    UIPlaySound(pGrenadier ? UI_CONFIRM_SOUND : UI_DENY_SOUND);
}

void HUDOrder::PosseOrder(CCore *pCore, bool bHold, ZeroVector3 *pPos) {
    if (pCore && pCore->GetAISoldier() && CRecruitment::HasPosse(pCore))
        CNetCommands::Get().SendPosseOrder(pCore, bHold, pPos);
}

// once every net turn
void HUDOrder::FakeFire(CCore *pCore, ZeroVector3 *pDir) {
    if (pCore && pDir && (ZeroTime::GetSimTime()._lCurrentTime / 33) % 10 == 0)
        CNetCommands::Get().SendFakeFire(pCore, pDir);
}

}  // namespace fswth

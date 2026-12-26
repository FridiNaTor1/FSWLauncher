#include "fswth/hud/hud_misc/HUDFacade.h"

#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hud_misc/HUDFloodFill.h"
#include "fswth/hud/hud_misc/HUDTeamDataManager.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UICompass.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

CAITeam *HUDFacade::GetCurrentTeam() {
    return g_HUD->GetTeam();
}

bool HUDFacade::IsCurrentTeamValid() {
    return g_HUD->GetTeam() != nullptr;
}

void HUDFacade::HideItemsForRadialMenu(bool bHide) {
    g_HUDIconManager->_bEnable = !bHide;
    CHUDDesignatorManager::Get()._bZoom = bHide;
    CHUDDPad::Get()._hide = bHide;
    CUICompass::Get()._bEnable = !bHide;
}

void HUDFacade::RegisterTeam(CAITeam *pAITeam) {
    g_HUDTeamDataManager.RegisterTeam(pAITeam);
}

void HUDFacade::UnregisterTeam(CAITeam *pAITeam) {
    if (pAITeam->_pHUDTeamData) {
        pAITeam->_pHUDTeamData->Cleanup();
        delete pAITeam->_pHUDTeamData;
    }
    pAITeam->_pHUDTeamData = nullptr;
}

void HUDFacade::ProcessPingEvent(HUDPingMarkerEvent Event, CAITeam *pAITeam, ZeroVector3 Pos) {
    if (!pAITeam || !pAITeam->_pHUDTeamData)
        return;
    bool bOwnSide = false;
    local_players::ForEach([&] {
        CAITeam *pViewedTeam = g_HUD->GetTeam();
        bOwnSide = bOwnSide || (pViewedTeam && pAITeam->_Side == pViewedTeam->_Side);
    });
    if (bOwnSide)
        pAITeam->_pHUDTeamData->ProcessPingEvent(Event, Pos);
}

void HUDFacade::InGameShellActivated(bool bActivated) {
    if (bActivated && g_HUDRadialMenu->_bEnabled && g_HUDRadialMenu->_Prototype->_pCancelCB)
        g_HUDRadialMenu->_Prototype->_pCancelCB(g_HUDRadialMenu->_Prototype);
}

// For the player whose turn it is
static void PlayerCoreIncapacitated(CCore *pDeadCore, bool bReattachToAnyTeam) {
    CHUDDPad::Get().RemoveIndividual(pDeadCore);
    CAISoldier *pDeadSoldier = pDeadCore->GetAISoldier();
    CAITeam *pDeadTeam = pDeadSoldier ? pDeadSoldier->GetTeam() : nullptr;
    if (pDeadSoldier && pDeadSoldier->_pSoldier && pDeadTeam && pDeadTeam->_pHUDTeamData &&
            pDeadTeam->_pHUDTeamData->_GPS._pHuman == pDeadSoldier->_pSoldier) {
        pDeadTeam->_pHUDTeamData->_GPS.AttachToSoldier(nullptr);
        pDeadTeam->_pHUDTeamData->_GPS._Vis._Flags &= ~2;
    }
    if (pDeadCore != CHUDCmd::Get().GetViewedCore())
        return;

    g_HUD->_bDoNotAutoAttach = false;
    if (CReportingManager::_View->_bReportingMode && !CReportingManager::_View->_bReportingDone)
        CReportingManager::_View->_bReportingDone = true;
    if (g_CameraManager->_CameraStack[CAMERA_STACK_INDEX_CINEMATIC] != CAMERA_ID_BLEND)
        g_CameraManager->_CameraBlend._pBlendToMat = nullptr;
    g_HUDRadialMenu->SetEnable(false);

    // the highest role left in the team takes over
    if (pDeadTeam) {
        CAITeam *pTeam = pDeadTeam->GetRoot()->IsFullySplit() ? pDeadTeam : pDeadTeam->GetRoot();
        CCore *pBestCore = nullptr;
        if (pTeam) {
            int bestRole = CAISoldier::ROLE_NONE;
            ZeroList<CCore *> soldiers;
            pTeam->GetSoldiersDeep(soldiers, false);
            for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
                CCore *pCore = pNode->info;
                CAISoldier *pAISoldier = pCore && pCore != pDeadCore ? pCore->GetAISoldier() : nullptr;
                if (pAISoldier && pAISoldier->GetStartingRole() >= bestRole && HUDFacade::CanUserControlSoldier(pAISoldier)) {
                    bestRole = pAISoldier->GetStartingRole();
                    pBestCore = pCore;
                }
            }
        }
        if (pBestCore) {
            CHUDCmd::Get().SetViewedCore(pBestCore, false, true, true, false);
            g_HUDStateMachine->SetDefaultTeamState();
            return;
        }
    }

    if (bReattachToAnyTeam) {
        const ZeroList<CCore *> &cores = CPlayerManager::Get().GetViewableCoreList(g_HUD->IsSpectatorMode());
        for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->GetNext()) {
            CCore *pCore = pNode->info;
            if (pCore == pDeadCore || !pCore->_pActor || pCore->_pActor->IsOut())
                continue;
            if (pCore->_eType == CCore::CT_VEHICLE) {
                CHUDCmd::Get().SetViewedCore(pCore, false, true, true, false);
                g_HUDStateMachine->SetDefaultVehicleState();
                return;
            }
            if (pCore->GetAISoldier() && HUDFacade::CanUserControlSoldier(pCore->GetAISoldier())) {
                g_HUD->SetTeam(pCore->GetAISoldier()->GetTeam(), true, false);
                g_HUDStateMachine->SetDefaultTeamState();
                return;
            }
        }
    } else {
        g_HUD->_bDoNotAutoAttach = true;
    }
    CHUDCmd::Get().SetViewedCore(nullptr, false, true, true, false);
    g_HUDStateMachine->SetDefaultTeamState();
    g_CameraManager->_CameraMain._pReference = nullptr;
    g_CameraManager->_CameraMain._pReferenceHelmet = nullptr;
    if (!g_HUD->IsSpectatorMode())
        g_HUD->ShowTeamDestroyedMessage(HUD_TEAM_DEATH_SELECT);
}

void HUDFacade::CoreIncapacitated(CCore *pDeadCore, bool bReattachToAnyTeam) {
    if (pDeadCore)
        local_players::ForEach([&] { PlayerCoreIncapacitated(pDeadCore, bReattachToAnyTeam); });
}

static void PlayerSoldierSpawned(CCore *pCore, bool bReplacement) {
    if (pCore->_pControllingPlayer == CPlayerManager::Get().GetLocalPlayer()) {
        CAISoldier *pAISoldier = pCore->GetAISoldier();
        if (!bReplacement && g_HUD->_bInitialized && pAISoldier && pAISoldier->GetTeam() &&
                !CHUDCmd::Get().GetViewedCore()) {
            g_HUD->SetTeam(pAISoldier->GetTeam(), true, false);
            g_HUDStateMachine->SetDefaultState();
        }
        if (pCore->_pActor) {
            CFaction *pFaction = CFactionManager::Get().GetFaction(pCore->_pActor->_pCore->_cFaction);
            if (pFaction && !CFactionManager::Get().GetFaction(pCore->_pActor)->_bUseSquadInterface)
                CHUDDPad::Get().AddIndividual(pCore);
        }
    }
}

void HUDFacade::SoldierSpawned(CCore *pCore, bool bReplacement) {
    local_players::ForEach([&] { PlayerSoldierSpawned(pCore, bReplacement); });
    ActorTeamed(pCore);
}

void HUDFacade::ActorTeamed(CCore *pCore) {
    local_players::ForEach([&] {
        if (pCore->GetAISoldier())
            CHUDDesignatorManager::Get().AddSoldier(pCore);
        if (pCore->GetAIVehicle())
            CHUDDesignatorManager::Get().AddVehicle(pCore);
    });
}

bool HUDFacade::CanUserControlSoldier(CAISoldier *pAISoldier) {
    if (!pAISoldier || pAISoldier->IsOut() || !pAISoldier->GetTeam() || !pAISoldier->GetTeam()->GetLeader())
        return false;
    CHumanScript *pScript = pAISoldier->_pCore->GetHumanScript();
    return pScript && !pScript->IsSpawning() && !pScript->IsDespawning();
}

void HUDFacade::RestartFloodFill() {
    local_players::ForEach([] {
        g_HUD->_pInitialFloodfillCell = nullptr;
        g_HUDFloodFill->Reset();
        g_HUDFloodFill->ClearCellCursorFlags();
    });
}

void HUDFacade::RequestZoom(bool bZoom, bool bForce) {
    if (g_CameraManager->_CameraMain._bZoom == bZoom && !bForce)
        return;
    g_CameraManager->_CameraMain._bZoom = bZoom;
    g_CameraManager->_CameraWindow._bZoom = bZoom;
    g_CameraManager->_CameraVehicle._bZoom = bZoom;
    CHUDDesignatorManager::Get().NotifyZoom(bZoom);
    CHUDDPad::Get()._hide = bZoom;
    CTargetCursor::Get().SetZoom(bZoom);
    CUICompass::Get()._bEnable = !bZoom;
}

bool HUDFacade::IsUserGroup(CRC GroupCRC, bool bUseCache) {
    CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
    if (CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(GroupCRC))
        for (auto *pNode = pGroup->_coreList.GetFirst(); pNode; pNode = pNode->GetNext())
            if (pNode->info->_pControllingPlayer == pPlayer)
                return true;
    return false;
}

CAITeam *HUDFacade::FindUserTeam(CRC GroupCRC) {
    if (!IsUserGroup(GroupCRC, false) || GroupCRC == CRC())
        return nullptr;
    return CGroupManager::Get().FindTeamByGroup(GroupCRC);
}

CCore *HUDFacade::FindUserVehicle(CRC GroupCRC) {
    if (!IsUserGroup(GroupCRC, false))
        return nullptr;
    CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(GroupCRC);
    if (!pGroup || !pGroup->_coreList.GetFirst())
        return nullptr;
    CCore *pCore = pGroup->_coreList.GetFirst()->info;
    return pCore->GetAIVehicle() ? pCore : nullptr;
}

bool HUDFacade::ShowTeamQuery(CRC GroupCRC, bool bUseGroupCache) {
    CAITeam *pTeam = FindUserTeam(GroupCRC);
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    if (!pLeader || pLeader->IsOut())
        return false;
    CGroupMemberScript *pScript = pLeader->_pCore->GetGroupMemberScript();
    return !pScript->IsDespawning() && !pScript->IsSpawning();
}

bool HUDFacade::ShowGroupQuery(CRC GroupCRC, bool bUseGroupCache) {
    if (!IsUserGroup(GroupCRC, bUseGroupCache))
        return false;
    if (ShowTeamQuery(GroupCRC, bUseGroupCache))
        return true;
    CCore *pVehicleCore = FindUserVehicle(GroupCRC);
    return pVehicleCore && !pVehicleCore->GetAIVehicle()->IsOut();
}

// inlined
static CFaction *GetLocalFaction() {
    CFactionManager &factions = CFactionManager::Get();
    CFaction *pFaction = factions.GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return pFaction ? pFaction : factions.GetFaction(CRC("FirstFaction"));
}

bool HUDFacade::PickTeamSwitch(CRC groupCRC) {
    if (!GetLocalFaction() || groupCRC == CRC())
        return false;
    if (CAITeam *pTeam = CGroupManager::Get().FindTeamByGroup(groupCRC)) {
        ProcessSwitchTeam(pTeam);
        return true;
    }
    CCore *pVehicleCore = FindUserVehicle(groupCRC);
    if (!pVehicleCore || !HUDUtil::IsVehicleControllable(pVehicleCore))
        return false;
    CHUDCmd::Get().SetViewedCore(pVehicleCore, false, true, true, false);
    g_HUDStateMachine->SetDefaultVehicleState();
    return true;
}

int HUDFacade::GetNextTeamSelection(CAITeam *pCurrAITeam) {
    CFaction *pFaction = GetLocalFaction();
    if (!pFaction)
        return 4;
    if (!(pCurrAITeam && pCurrAITeam->IsAlpha()) && ShowGroupQuery(pFaction->_alphaGroup, true))
        return 0;
    if (!(pCurrAITeam && pCurrAITeam->IsBravo()) && ShowGroupQuery(pFaction->_bravoGroup, true))
        return 1;
    if (!(pCurrAITeam && pCurrAITeam->IsCharlie()) && ShowGroupQuery(pFaction->_charlieGroup, true))
        return 2;
    if (!(pCurrAITeam && pCurrAITeam->IsDelta()) && ShowGroupQuery(pFaction->_deltaGroup, true))
        return 3;
    return 4;
}

// The guides around the d-pad: the four roles of a team, or the single men of a faction without squads.
static void SetDPadState() {
    CFaction *pFaction = CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    CHUDDPad::Get()._state =
            pFaction && pFaction->_bUseSquadInterface ? HUD_DPAD_STATE_ROLES : HUD_DPAD_STATE_INDIVIDUALS;
}

void HUDFacade::ProcessSwitchTeam(CAITeam *pTeam) {
    SetDPadState();
    g_HUD->SetTeam(pTeam, true, false);
    g_HUDStateMachine->SetDefaultState();
    RequestZoom(false, false);
}

void HUDFacade::SetRole(CAISoldier::TRole role) {
    CCore *pCore = CHUDCmd::Get().GetCore(role);
    CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;
    if (pAISoldier && !g_HUD->IsTeamFlag(HUD_TEAM_FLAG_INCAPACITATED)) {
        CHUDCmd::Get().SetViewedCore(pAISoldier->_pCore, false, true, true, false);
        CSoundEngine::Get().Play(UI_SELECT_SOUND);
        return;
    }
    CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_CANNOTOBEY);
}

bool HUDFacade::SwitchBuddyTeam() {
    CAITeam *pTeam = g_HUD->GetTeam();
    if (!pTeam || !pTeam->_bSplit)
        return false;
    CAISoldier *pAISoldier = CHUDCmd::Get().GetViewedCore()->GetAISoldier();
    CAITeam *pOwnTeam = pAISoldier ? pAISoldier->GetTeam() : nullptr;
    if (!pOwnTeam || !pOwnTeam->IsBuddyTeam())
        return false;
    CAIBuddyTeam *pSibling = static_cast<CAIBuddyTeam *>(pOwnTeam)->_pSiblingTeam;
    CAISoldier *pLeader = pSibling ? pSibling->GetLeader() : nullptr;
    if (!pLeader || !pLeader->_pCore)
        return false;
    CHUDCmd::Get().SetViewedCore(pLeader->_pCore, false, true, true, false);
    return true;
}

bool HUDFacade::IsOKToFire() {
    if (g_HUDCursorPrecisionFire->IsLockedOn() || !CHUDCmd::Get().GetViewedCore())
        return true;
    CWeapon *pWeapon = HUDUtil::GetCurrentWeapon();
    return !(pWeapon && pWeapon->_pParams && pWeapon->_pParams->bPrecisionWait);
}

void HUDFacade::DoSwitch() {
    if (CAITeam *pTeam = g_HUDRadar->_pSelectedTeam.GetAITeam()) {
        CSoundEngine::Get().Play(UI_SELECT_SOUND);
        g_HUD->SetTeam(pTeam, true, false);
        g_HUDStateMachine->SetDefaultTeamState();
    } else if (g_HUDRadar->_pSelectedVehicleCore) {
        CHUDCmd::Get().SetViewedCore(g_HUDRadar->_pSelectedVehicleCore, false, true, true, false);
        g_HUDStateMachine->SetDefaultVehicleState();
    }
    if (CCore *pCore = CHUDCmd::Get().GetViewedCore())
        CPlayerManager::Get().SetSpectatorFactionName(pCore->_cFaction);
}

void HUDFacade::ActivateMovementCursor(bool bActivate) {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;
    CMovementCursor &cursor = MovementCursor();
    if (bActivate) {
        if (CHUDCmd::Get().IsBusyIndicatorShowing() || (pAISoldier && pAISoldier->IsVehicleGunner())) {
            g_HUDStateMachine->SetDefaultState();
            return;
        }
        if (pAISoldier) {
            cursor.SetActiveState(CMovementCursor::MOVEMENT_ACTST, pAISoldier->GetFeetPos());
            cursor.SetMode(CMovementCursor::MODE_MOVEMENT);
            cursor.SetFormOrientState(false);
        }
        return;
    }
    CHUDCmd::Get().ClearFlag(CHUDCmd::FORM_ORIENT);
    CHUDCmd::Get().ClearFlag(CHUDCmd::CURSOR_FROZEN);
    if (cursor._State != CMovementCursor::INACTIVE_ACTST)
        cursor.SetActiveState(CMovementCursor::INACTIVE_ACTST, cursor.GetSoldierPos());
    SetDPadState();
}

void HUDFacade::UpdateControlledCore(CCore *pCore) {
    SoldierSpawned(pCore, false);
}

}  // namespace fswth

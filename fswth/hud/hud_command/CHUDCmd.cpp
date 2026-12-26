#include "fswth/hud/hud_command/CHUDCmd.h"

#include "engine/once.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/ai/CAIGesticulator.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierMapAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOReportmanager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/effects/CFogOfWar.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveIndicator.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDOrder.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hudstate/HUDState.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

static const char *const RoleKey[6] = {"None", "rifleman", "grenadier", "autorifleman", "team_leader", "squad_leader"};
static const float DURATION = 30.0f;
static const float OFF_TIME = 0.2f;
static const float ON_TIME = 0.1f;

local_players::PerPlayer<float> s_HACKBlockGPSTimer;

// inlined
static bool IsBusyWithVehicle(CAISoldier *pAISoldier) {
    CHuman *pHuman = pAISoldier->_pSoldier;
    return pHuman->IsRidingInVehicle() || pHuman->IsEnteringVehicle() || pHuman->IsExitingVehicle();
}

// inlined
static bool IsLeavingOrComing(CGroupMemberScript *pScript) {
    return pScript->IsSpawning() || pScript->IsDespawning();
}

// inlined
static CCore *GetScriptedMan(CCore *pCore) {
    const bool bMan = pCore && (pCore->_eType == CCore::CT_CIVILIAN || pCore->_eType == CCore::CT_SOLDIER);
    return bMan && pCore->_pScript ? pCore : nullptr;
}

// inlined
static CFaction *GetLocalFaction() {
    return CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
}

// inlined
static CRC FormatKey(const char *pFormat, const char *pName) {
    char key[64];
    std::snprintf(key, sizeof(key), pFormat, pName);
    return CRC(key);
}

// inlined
static CAISoldier *ViewedSoldier() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    return pCore ? pCore->GetAISoldier() : nullptr;
}

// inlined
static CAITeam *ViewedRootTeam() {
    CAISoldier *pAISoldier = ViewedSoldier();
    CAITeam *pTeam = pAISoldier ? pAISoldier->GetTeam() : nullptr;
    return pTeam ? pTeam->GetRoot() : nullptr;
}

bool CHUDCmd::IsFlag(CHUDCmd::TFlags f) const {
    return (_Flags & f) || (f == CINERACTIVE_MODE && CScriptManager::Get()._bGameOver);
}

CHUDCmd &CHUDCmd::Get() {
    return *fsw::Once([]() -> auto & {
        static local_players::PerPlayer<CHUDCmd> singleton;
        return singleton;
    });
}

void CHUDCmd::EarlySetup() {
    if (_bInitialized)
        return;
    g_HUDStateMachine->SetDefaultState();
    _bInitialized = true;
    _bStickyZoom = false;
}

void CHUDCmd::InitHandlerSetup() {
    // What arrives here belongs to the game, not to one player's interface: once for all
    if (!local_players::Current()) {
        CCASEVACManager::Get().Initialize();
        CSavePointManager::Get().Initialize();
        CAIManager::Get()._MsgGroup.Attach(_ID, false);
        CAIVOManager::Get()._MsgGroup.Attach(_ID, false);
        CHUDObjectiveIndicator::Get().Setup();
    }
    _BusyIndicator.Init();
}

void CHUDCmd::Cleanup() {
    if (!_bInitialized)
        return;
    if (!local_players::Current()) {
        CCASEVACManager::Get().Shutdown();
        CSavePointManager::Get().Shutdown();
        CAIVOManager::Get()._MsgGroup.Detach(_ID);
        CAIManager::Get()._MsgGroup.Detach(_ID);
    }
    for (CHUDRadioFlash &flash : _RadioFlash)
        flash.Cleanup();
    Wipe();
    if (!local_players::Current())
        CHUDObjectiveIndicator::Get().Cleanup();
    _BusyIndicator._Icon.Clear();
    _bStickyZoom = false;
}

void CHUDCmd::Update(float dt) {
    if (!_bInitialized)
        return;
    *s_HACKBlockGPSTimer = std::max(*s_HACKBlockGPSTimer - dt, 0.0f);
    CAISoldier *pAISoldier = _pViewedCore ? _pViewedCore->GetAISoldier() : nullptr;
    CAITeam *pTeam = pAISoldier ? pAISoldier->GetTeam() : nullptr;
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    _BusyIndicator._bShow = pTeam && ((pLeader && IsBusyWithVehicle(pLeader)) || pTeam->IsBusyAtomic(true));
    _BusyIndicator.Update(dt);
    _ReportingCooldown = std::max(_ReportingCooldown - dt, -1.0f);
    _ObjectiveCooldown = std::max(_ObjectiveCooldown - dt, -1.0f);
}

// The camera, the fog of war, the d-pad and the command state move to another man or vehicle.
void CHUDCmd::SetViewedCore(CCore *pCore, bool, bool bSlideTrans, bool bUpdateNetwork, bool bForce) {
    if (!bForce && pCore && pCore->GetAISoldier() && pCore->GetAISoldier()->_pSoldier) {
        CGroupMemberScript *pScript = pCore->GetGroupMemberScript();
        CAITeam *pTeam = pCore->GetAISoldier()->GetTeam();
        CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
        CGroupMemberScript *pLeaderScript = pLeader ? pLeader->_pCore->GetGroupMemberScript() : nullptr;
        if (pScript && pLeaderScript && (IsLeavingOrComing(pScript) || IsLeavingOrComing(pLeaderScript)))
            return;
    }
    g_HUDRadialMenu->SetEnable(false);
    CCore *pOldCore = _pViewedCore;
    _pViewedCore = pCore;
    const bool bVehicle = pCore && pCore->_eType == CCore::CT_VEHICLE;
    CAISoldier *pAISoldier = pCore ? pCore->GetAISoldier() : nullptr;

    const CameraViewType viewType = g_CameraManager->DetermineViewType(_pViewedCore);
    float radius = g_CameraTune._DefaultRadius, offset = 0.0f;
    if (viewType == CAMERA_VIEW_TYPE_CINEMATIC_SPACE) {
        if (g_CameraManager->_bTEMPUseCinematicSpaceParams) {
            radius = g_CameraTune._CinematicSpaceRadius;
            offset = g_CameraTune._CinematicSpaceVertOffset;
        }
    } else if (viewType == CAMERA_VIEW_TYPE_RIDEALONG) {
        radius *= 3.0f;
    }
    g_CameraManager->_CameraMain._ViewRadius = radius;
    g_CameraManager->_CameraMain._CinematicSpaceOffset = offset;
    if (!bVehicle)
        g_CameraManager->SwitchGameplayViewTo(_pViewedCore ? _pViewedCore->GetSoldier() : nullptr,
                bSlideTrans ? g_CameraTune._SlideDist : 0.0f);
    CMovementCursor &cursor = MovementCursor();
    if (cursor._State == CMovementCursor::MOVEMENT_ACTST)
        cursor.SetActiveState(CMovementCursor::RELEASABLE_ACTST, cursor.GetSoldierPos());
    CFogOfWar::Get()._pCurrCore = pCore;

    if (bVehicle) {
        if (_pViewedCore->GetAIVehicle() && _pViewedCore->GetAIVehicle()->GetVehicle())
            g_CameraManager->SwitchViewToVehicle(_pViewedCore->GetVehicle());
        if (g_HUDStateMachine->GetState()->GetSuperstate() != HUD_SUPERSTATE_VEHICLE)
            g_HUDStateMachine->SetDefaultVehicleState();
        return;
    }
    g_CameraManager->_CameraVehicle._pVehicle = nullptr;
    if (bUpdateNetwork) {
        // the man no longer looked after gets the computer's control back
        CCore *pOldMan = GetScriptedMan(pOldCore), *pNewMan = GetScriptedMan(pAISoldier ? pCore : nullptr);
        if ((pOldMan || pNewMan) && !(pAISoldier && pOldCore == pCore) &&
                g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE && !CReplayManager::Get()._pPlaybackData)
            CNetCommands::Get().SendSetGroupAI(pNewMan, 0, pOldMan, 1);
    }
    if (pOldCore != _pViewedCore)
        g_HUDStateMachine->SetDefaultState();
    const CFaction *pFaction = GetLocalFaction();
    const bool bSquads = pFaction && pFaction->_bUseSquadInterface;
    if (pAISoldier && bSquads)
        CHUDDPad::Get().SetSelectedSoldier(pAISoldier->GetStartingRole());
    if (!bSquads)
        CHUDDPad::Get().SetSelectedIndividual(pCore, g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE);
    SetFlag(CURSOR_LOCK_OUT, pAISoldier && pAISoldier->_pVehicle && !pAISoldier->IsVehicleGunner());
}

// A cinematic takes the picture: no zoom, no menu, no d-pad, the subtitles move down into the black bar.
void CHUDCmd::SetCineractiveMode(bool bCineractive) {
    if (bCineractive == IsFlag(CINERACTIVE_MODE))
        return;
    if (bCineractive) {
        g_CameraManager->_CameraMain._bZoom = false;
        g_HUDRadialMenu->SetEnable(false);
        g_HUDStateMachine->SetDefaultState();
        g_CameraManager->_CameraBlend._ZoomTarget = 1.0f;
        g_CameraManager->_CameraBlend._Zoom = 1.0f;
        if (CNetState::Get()._Flow->_State == NETSTATE_REPORTING && !CReportingManager::_View->_bReportingDone)
            CReportingManager::_View->_bReportingDone = true;
        g_HUDSubtitleManager._DesiredTop = 410;
        g_HUDSubtitleManager._DesiredBottom = 410;
        g_HUDSubtitleManager._DesiredLeft = 50;
        g_HUDSubtitleManager._DesiredRight = 590;
    } else {
        HUDFacade::RequestZoom(false, true);
        g_HUDSubtitleManager._DesiredTop = 362;
        g_HUDSubtitleManager._DesiredBottom = 362;
        g_HUDSubtitleManager._DesiredLeft = 120;
        g_HUDSubtitleManager._DesiredRight = 480;
    }
    SetFlag(HIDE_DPAD_GUIDES, bCineractive);
    *CHuman::_bNoTransparencies = bCineractive;
    g_CameraManager->_CameraBlend._SteadyCamMultiplier = bCineractive ? 1.0f : 0.0f;
    SetFlag(CINERACTIVE_MODE, bCineractive);
}

bool CHUDCmd::RequestReportingMode() {
    if (_ReportingCooldown > 0.0f || !RequestGPSMode())
        return false;
    _ReportingCooldown = 3.0f;
    _ObjectiveCooldown = -1.0f;
    if (!CReplayManager::Get()._pPlaybackData && g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE)
        CReportingManager::_View->_bSeenRequest = true;
    return true;
}

bool CHUDCmd::RequestObjectiveMode() {
    if (_ObjectiveCooldown > 0.0f || !RequestGPSMode())
        return false;
    _ReportingCooldown = -1.0f;
    _ObjectiveCooldown = 3.0f;
    if (!CReplayManager::Get()._pPlaybackData)
        CObjectiveManager::_View->_bSeenRequest = true;
    return true;
}

// The team leader takes out the GPS
bool CHUDCmd::RequestGPSMode() {
    if (IsFlag(CINERACTIVE_MODE) || g_HUDRadar->_bEnabled)
        return false;
    if (_pViewedCore && _pViewedCore->GetAIVehicle())
        return true;
    if (!g_HUD->IsTeamIdle()) {
        PlayUIDenyVO(VOMACROEVENT_CANNOTOBEY);
        return false;
    }
    CAITeam *pTeam = g_HUD->GetTeam();
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    CAITeam *pOwnTeam = pLeader ? pLeader->GetTeam() : nullptr;
    if (!pOwnTeam || pOwnTeam->IsBusyAtomic(true) || !pOwnTeam->IsIdleDeep() || pLeader->IsOut() ||
            !pLeader->_pSoldier || pLeader->_pSoldier->IsIdle(IDLE_KNL_MAP) ||
            (pOwnTeam->_pHUDTeamData->_GPS._Vis._Flags & 2) || pLeader->IsCarrying())
        return false;
    _pGPSCore = pLeader->_pCore;
    SetViewedCore(_pGPSCore, false, false, true, false);
    if (CReplayManager::Get()._pPlaybackData)
        return false;
    CNetCommands::Get().SendSoldierGPSOrderBegin(_pGPSCore->GetAISoldier());
    return true;
}

void CHUDCmd::SoldierEndGPS(ZeroObject *pSoldierObj) {
    if (!pSoldierObj || !_pGPSCore || !_pGPSCore->GetAISoldier() || _pGPSCore->GetSoldier() != pSoldierObj)
        return;
    CHuman *pHuman = _pGPSCore->GetSoldier();
    pHuman->_HideHead = false;
    pHuman->_HideHeadDelay = 2;
    pHuman->UpdateWorldMatrix(true);
    g_CameraManager->_CameraStack[1] = CAMERA_ID_NONE;
    g_CameraManager->DetermineStackIndex();
    if (_pGPSCore == _pViewedCore)
        g_HUDStateMachine->SetDefaultState();
    if (_pGPSCore->GetAISoldier()->IsOut())
        CHUDGPSManager::Get().ReleaseGPS(_pGPSCore->GetSoldier());
    _pGPSCore = nullptr;
}

// The view goes to the leader, who reports over the radio.
bool CHUDCmd::RequestReport() {
    if (!g_HUD->IsTeamIdle()) {
        PlayUIDenyVO(VOMACROEVENT_CANNOTOBEY);
        return false;
    }
    CAITeam *pTeam = ViewedRootTeam();
    if (!pTeam) {
        CSoundEngine::Get().Play(UI_DENY_SOUND);
        return false;
    }
    CAISoldier *pLeader = pTeam->GetLeader();
    if (!pLeader || pLeader->IsOut() || !pLeader->_pSoldier)
        return false;
    if (pLeader->_pCore != _pViewedCore)
        SetViewedCore(pLeader->_pCore, true, true, true, false);
    g_HUDStateMachine->SetDefaultState();
    if (g_HUD->GetTeam())
        CNetCommands::Get().SendTeamReport(g_HUD->GetTeam());
    return true;
}

void CHUDCmd::AddThirdAssetMember(CAITeam *pAITeam, CAISoldier *pAISoldier) {
    if (!pAITeam || !pAISoldier || !pAISoldier->_pSoldier)
        return;
    CHUDDesignatorManager::Get().SetupThirdAssetDesignator(pAITeam);
    CHUDDesignatorManager::Get().DynamicCreateDesignator(pAISoldier);
}

CRC CHUDCmd::GetUIRoleKeyLong(CAISoldier *pAISoldier) {
    return FormatKey("code.role.%s.long", RoleKey[pAISoldier->GetStartingRole()]);
}

CRC CHUDCmd::GetUIRoleKeyShort(CAISoldier *pAISoldier) {
    return FormatKey("code.role.%s.short", RoleKey[pAISoldier->GetStartingRole()]);
}

CRC CHUDCmd::GetUITeamKeyShort(CAITeam *pAITeam, int index) {
    if (pAITeam)
        index = pAITeam->GetTeamIndex();
    return FormatKey("faction.default.Team_%s.short", std::to_string(index + 1).c_str());
}

CRC CHUDCmd::GetUITeamKeyLong(CAITeam *pAITeam, int index) {
    if (pAITeam)
        index = pAITeam->GetTeamIndex();
    return index < 4 ? FormatKey("faction.default.Team_%s.long", std::to_string(index + 1).c_str()) : CRC();
}

void CHUDCmd::ReportReady(bool bFlashOn) {
    if (bFlashOn)
        SetReportDuration(DURATION);
    else
        ClearRadioLights();
}

float CHUDCmd::GetReportDuration(int team) {
    return _RadioFlash[team]._DurationCDTimer;
}

void CHUDCmd::SetReportDuration(float Duration) {
    for (CHUDRadioFlash &flash : _RadioFlash)
        flash.Activate(ON_TIME, OFF_TIME, Duration);
}

void CHUDCmd::PlayUIDenyVO(TVOMacroEventType eventType) {
    CAISoldier *pAISoldier = ViewedSoldier();
    if (pAISoldier && pAISoldier->GetTeam())
        CNetCommands::Get().SendUIDenyVO(pAISoldier->GetTeam(), eventType);
}

void CHUDCmd::ClearRadioLights() {
    for (CHUDRadioFlash &flash : _RadioFlash)
        flash.Deactivate();
}

// A dead man who was brought out. The original also works out which team is short of a man and describes a
// substitute for it, but does nothing with the result.
ZeroMsgHandlerResult CHUDCmd::HandleMsg(MAICASEVAC &Msg, const ZeroMsgInfo &Info) {
    CAITeam *pTeam = Msg._hAITeam.GetAITeam();
    CAISoldier *pAISoldier = pTeam ? Msg._pDeadOrInjured->GetAISoldier() : nullptr;
    if (pAISoldier && pAISoldier->IsDead()) {
        pAISoldier->KillActions(true, nullptr, true, false, static_cast<TActionEndReason>(1));
        pAISoldier->CAIActor::Update(0.0f);
        pAISoldier->_bActive = false;
        if (pAISoldier->GetTeam()) {
            WLDSoldier desc;
            CreateSoldierDescriptor(desc, FindTeam(pTeam, pAISoldier));
        }
    }
    return UNUSED_MSGRES;
}

ZeroMsgHandlerResult CHUDCmd::HandleMsg(MFireIndirect &Msg, const ZeroMsgInfo &Info) {
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CHUDCmd::HandleMsg(MTeamReportOrder &Msg, const ZeroMsgInfo &Info) {
    CAIVOReportManager::Get().PlayReport(Msg._pAITeam);
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CHUDCmd::HandleMsg(MInteractOrder &Msg, const ZeroMsgInfo &Info) {
    MovementCursor().Interact(Msg._pCore->GetAISoldier());
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CHUDCmd::HandleMsg(MSoldierSelected &Msg, const ZeroMsgInfo &Info) {
    return PROCESSED_MSGRES;
}

// The man the camera goes to looks back over the shoulder.
ZeroMsgHandlerResult CHUDCmd::HandleMsg(MSoldierViewed &Msg, const ZeroMsgInfo &Info) {
    CAISoldier *pAISoldier = Msg._pCore ? Msg._pCore->GetAISoldier() : nullptr;
    if (pAISoldier && !pAISoldier->IsBusy() && !pAISoldier->_pSoldier->IsPlayingTrigger()) {
        float length = 0.0f;
        pAISoldier->_pSoldier->TriggerAnimation(TRIGGER_LOOK_BACK, length);
    }
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CHUDCmd::HandleMsg(MBulletDetected &Msg, const ZeroMsgInfo &Info) {
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CHUDCmd::HandleMsg(MTeamVOOrder &Msg, const ZeroMsgInfo &Info) {
    MVOMacroEvent event;
    event._TeamHandle = Msg._TeamHandle;
    event._Type = static_cast<TVOMacroEventType>(Msg._VOMacroEventType);
    event._Point = ZeroVector3(0.0f, 0.0f, 0.0f);
    event._pSoldier = nullptr;
    event._pOther = nullptr;
    event._bFlush = false;
    event._bThroughRadio = false;
    SendMsg(event, CAIVOManager::Get().GetID(), GetID());
    return PROCESSED_MSGRES;
}

// A weapon that leaves its owner lies in the world where it was.
void CHUDCmd::RemoveWeapon(CWeapon *pWeapon) {
    if (!pWeapon || !pWeapon->GetParent())
        return;
    const ZeroMatrix world = pWeapon->_WorldMtx;
    pWeapon->AddRef();
    pWeapon->Detach();
    pWeapon->SetLocalMatrix(world);
    CSceneManager::Get().AddSceneObject(pWeapon, 4);
}

// An order that leads out of the mission: the team is free again and the leader says why.
ZeroMsgHandlerResult CHUDCmd::HandleMsg(MActionSetupFailed &Msg, const ZeroMsgInfo &Info) {
    CAITeam *pRoot = ViewedRootTeam();
    if (pRoot && pRoot->_pHUDTeamData)
        pRoot->_pHUDTeamData->_HUDTeamFlags &= ~2;
    if (Msg._bNoGoZone) {
        CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(Msg._Team, false);
        if (Msg._crcCinematic != CRC() && pTeam->GetLeader())
            CCinematicManager::Get().StartIncidentalCinematic(new CIncidentalCinematicSetup(
                    pTeam->GetLeader()->_pCore, Msg._crcCinematic, false, !Msg._bCommonCinematic, false, false, false,
                    false, false, false, false, false, false, -1.0f, false, 0, false));
    }
    return PROCESSED_MSGRES;
}

CHUDCmd::CHUDCmd() : _ID(ZeroID::Create()) {
    _AICASEVACHandler.Init(*this);
    _ActionSetupFailedHandler.Init(*this);
    _FireIndirectHandler.Init(*this);
    _MTeamReportOrderHandler.Init(*this);
    _MInteractOrderHandler.Init(*this);
    _MSoldierSelectedHandler.Init(*this);
    _MSoldierViewedHandler.Init(*this);
    _MBulletDetectedHandler.Init(*this);
    _MTeamVOOrderHandler.Init(*this);
    _bStickyZoom = false;
    _ReportingCooldown = 0.0f;
    _ObjectiveCooldown = 0.0f;
    Wipe();
}

CCore *CHUDCmd::GetCore(int Role) {
    CAITeam *pTeam = ViewedRootTeam();
    return pTeam ? GetCore(Role, pTeam) : nullptr;
}

CCore *CHUDCmd::GetCore(int Role, CAITeam *pTeam) {
    ZeroList<CCore *> soldiers;
    pTeam->GetSoldiersDeep(soldiers, false);
    for (auto *pNode = soldiers.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CAISoldier *pAISoldier = pNode->info->GetAISoldier();
        if (pAISoldier && pAISoldier->GetStartingRole() == Role)
            return pAISoldier->_pCore;
    }
    return nullptr;
}

// The square of the distance, below 0 without a team or with a full one
float CHUDCmd::GetDistanceBetnTeamAndDead(CRC team, ZeroVector3 &pos) {
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(team, false);
    if (!pTeam)
        return -1.0f;
    CAISoldier *pLeader = pTeam->GetLeader();
    ZeroList<CCore *> soldiers;
    pTeam->GetSoldiersDeep(soldiers, false);
    const int full = team == CFactionManager::Get().GetLocalCharlie() ? 2 : 4;
    if (!pLeader || soldiers.GetCount() == full)
        return -1.0f;
    return pLeader->_Pos.DistanceSq(pos);
}

void CHUDCmd::Heal(CAITeam *pTeam) {
    if (!pTeam)
        return;
    ZeroList<CCore *> soldiers;
    pTeam->GetSoldiersDeep(soldiers, false);
    for (auto *pNode = soldiers.GetFirst(); pNode && pNode->info->GetAISoldier(); pNode = pNode->GetNext())
        pNode->info->GetAISoldier()->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
}

// The team that lost a man, or when it is full the one that is short of one
CRC CHUDCmd::FindTeam(CAITeam *pAITeam, CAISoldier *pAISoldier) {
    ZeroVector3 pos = pAITeam->GetLeader() ? pAITeam->GetLeader()->_Pos : pAISoldier->_Pos;
    CFactionManager &factions = CFactionManager::Get();
    const CRC alphaTeam = factions.GetLocalAlpha(), bravoTeam = factions.GetLocalBravo(),
              charlieTeam = factions.GetLocalCharlie();
    const float alpha = GetDistanceBetnTeamAndDead(alphaTeam, pos);
    const float bravo = GetDistanceBetnTeamAndDead(bravoTeam, pos);
    const float charlie = GetDistanceBetnTeamAndDead(charlieTeam, pos);
    const CRC label = pAITeam->_Label;
    if (label == alphaTeam)
        return alpha >= 0.0f ? label : bravo >= 0.0f ? bravoTeam : charlie >= 0.0f ? charlieTeam : label;
    if (label == bravoTeam)
        return bravo >= 0.0f ? label : alpha >= 0.0f ? alphaTeam : charlie >= 0.0f ? charlieTeam : label;
    if (label != charlieTeam || charlie >= 0.0f || (alpha <= 0.0f && bravo <= 0.0f))
        return label;
    return alpha > 0.0f && (bravo <= 0.0f || alpha <= bravo) ? alphaTeam : bravoTeam;
}

void CHUDCmd::CreateSoldierDescriptor(WLDSoldier &desc, CRC team) {
    desc = WLDSoldier();
    desc.matrix = GetIdentityMatrix();
    desc.matrix.posit___ = ZeroVector4(-81.0f, 0.1f, -89.0f, 1.0f);
    desc.mesh = CRC("US_ch_usdesert_04");
    desc.head = CRC("US_ch_usHead_04");
    desc.active = true;
    const bool bAlpha = team == CFactionManager::Get().GetLocalAlpha();
    const bool bBravo = !bAlpha && team == CFactionManager::Get().GetLocalBravo();
    desc.name = bAlpha ? CRC("AlphaR") : bBravo ? CRC("BravoR") : CRC("CharlieR");
    desc.fireteam = bAlpha ? 0 : bBravo ? 1 : 2;
}

void CHUDCmd::Wipe() {
    _Flags = 0;
    _pViewedCore = nullptr;
    _pGPSCore = nullptr;
    _bInitialized = false;
}

bool CHUDCmd::IsOKToOpenGrenadeCursor() {
    CAISoldier *pAISoldier = _pViewedCore && g_HUD->IsTeamIdle() ? _pViewedCore->GetAISoldier() : nullptr;
    return pAISoldier && pAISoldier->GetTeam() && pAISoldier->GetTeam()->GetRoot();
}

void CHUDCmd::ToggleInGroup(CCore *pCore) {
    if (pCore && pCore->GetAISoldier())
        CHUDDPad::Get().ToggleInGroup(pCore);
}

void CHUDCmd::TogglePosseOrder(CCore *pCore) {
    CHUDDPad::Get().TogglePosseOrder(pCore);
    HUDOrder::PosseOrder(pCore, CHUDDPad::Get().GetIndividualPosseHold(pCore), nullptr);
}

// Above 0 while the leader takes the GPS out, holds it or has just put it away
float CHUDCmd::IsRequestingGPS() {
    if (CAISoldier *pAISoldier = _pGPSCore ? _pGPSCore->GetAISoldier() : nullptr) {
        const CAISoldierMapAction *pAction = pAISoldier->GetMapActionPtr();
        if (pAction && pAction->_bRequestedPosture && !pAISoldier->_pSoldier->IsIdle(IDLE_KNL_MAP))
            return 1.0f;
        const CHuman::CAnim *pAnim = pAISoldier->_pSoldier->_pAnim;
        const bool bMap = !pAnim || (pAnim->_Mode == CHuman::MODE_IDLE && pAnim->_Idle == IDLE_KNL_MAP);
        if (bMap && g_HUDStateMachine->GetState() == &g_HUDStateMachine->_HUDStateGPS)
            return 1.0f;
    }
    return _ReportingCooldown > 0.0f || _ObjectiveCooldown > 0.0f ? 1.0f : 0.0f;
}

void CHUDCmd::SetFlag(CHUDCmd::TFlags f, bool b) {
    _Flags = b ? _Flags | f : _Flags & ~f;
}

void CHUDCmd::ClearFlag(CHUDCmd::TFlags f) {
    _Flags &= ~f;
}

void CHUDCmd::ToggleFlag(CHUDCmd::TFlags f) {
    _Flags ^= f;
}

bool CHUDCmd::IsValid() const {
    return _bInitialized;
}

CCore *CHUDCmd::GetViewedCore() const {
    return _pViewedCore;  // inlined
}

CCore *CHUDCmd::GetSelectedCore() const {
    return _pViewedCore;
}

bool CHUDCmd::IsCurrTeamIncapacitated() {
    return g_HUD->IsTeamFlag(HUD_TEAM_FLAG_INCAPACITATED);
}

CCore *CHUDCmd::GetGPSSoldier() const {
    return _pGPSCore;
}

void CHUDCmd::SoldierSelectVO(CAISoldier *pAISoldier) {}

void CHUDCmd::CinemaTeamKillActions(CAITeam *pAITeam) {}

bool CHUDCmd::IsBusyIndicatorShowing() {
    return _BusyIndicator._bShow;
}

bool CHUDCmd::GetStickyZoom() {
    return _bStickyZoom;  // inlined
}

void CHUDCmd::SetStickyZoom(bool value) {
    _bStickyZoom = value;  // inlined
}

ZeroID CHUDCmd::GetID() {
    return _ID;
}

CHUDCmd::~CHUDCmd() {}

}  // namespace fswth

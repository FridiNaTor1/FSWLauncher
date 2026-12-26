#include "fswth/hud/HUD.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDFloodFill.h"
#include "fswth/hud/hud_misc/HUDManager.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hudstate/HUDState.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysMapManager.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/MissionShells.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

local_players::PerPlayer<HUD> g_HUD;

static CAISoldier *GetViewedAISoldier() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    return pCore ? pCore->GetAISoldier() : nullptr;
}

static CAIVehicle *GetViewedAIVehicle() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    return pCore ? pCore->GetAIVehicle() : nullptr;
}

static CFaction *GetLocalFaction() {
    return CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
}

static bool CanViewSomething(bool bSpectator) {
    CPlayerManager &players = CPlayerManager::Get();
    const ZeroList<CCore *> &cores =
            bSpectator ? *players._SpectatorControlList : players.GetLocalPlayer()->_controlledCoreList;
    for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCore *pCore = pNode->info;
        if (pCore->_eType == CCore::CT_VEHICLE && pCore->GetAIVehicle() && !pCore->GetAIVehicle()->IsOut())
            return true;
        if (pCore->GetAISoldier() && HUDFacade::CanUserControlSoldier(pCore->GetAISoldier()))
            return true;
    }
    return false;
}

static bool HasReinforcements() {
    if (CPlayerManager::Get().GetLocalPlayer()->GetTicketCount())
        return true;
    CFaction *pFaction = GetLocalFaction();
    return pFaction && pFaction->_iReserves;
}

// inlined
static void LayoutDeathMessage(CHUDTextWordWrap &message) {
    const float width = static_cast<float>(ZeroVideo::GetVideo()->_Width);
    const float height = static_cast<float>(ZeroVideo::GetVideo()->_Height);
    message.SetPos(ZeroPoint<int>(static_cast<int>(width * 0.5f), static_cast<int>(height * 0.85f)));
    message.SetFlags(0x140);
    message.SetFont(CUIFont::GetFont(CRC("CONSOLE")));
    message.SetLineLen(static_cast<int>(width * 0.5f));
}

void HUD::Setup() {
    ResetHUDStateCapture();
    _bInitialized = true;
    _DeathMessage.SetAlpha(0.0f, 0.0f);
    _DeathMessage._Alpha = 0.0f;
    LayoutDeathMessage(_DeathMessage);
    _TeamDeathType = HUD_TEAM_DEATH_NONE;
}

void HUD::Cleanup() {
    Clear();
    _DeathMessage.Clear();
}

// The viewed team can't be led in the present state any more: it is gone, takes no orders, or takes no fire orders.
static bool MustLeaveState(HUDSuperstate superstate) {
    CAITeam *pTeam = g_HUD->GetNonRootTeam();
    HUDState *pState = g_HUDStateMachine->GetState();
    if (!pTeam || !pTeam->_bAllowOrders)
        return g_HUDStateMachine->GetStateRadial() != CRC("PickTeam") &&
                pState != &g_HUDStateMachine->_HUDStateTeamRadar && pState != &g_HUDStateMachine->_HUDStateTeamSpectator;
    if (pTeam->_bAllowFireOrders)
        return false;
    return superstate == HUD_SUPERSTATE_PRECISION || superstate == HUD_SUPERSTATE_GRENADE_PICK_TYPE ||
            superstate == HUD_SUPERSTATE_GRENADE || g_HUDStateMachine->GetStateRadial() == CRC("TeamPickFireOrder") ||
            pState == &g_HUDStateMachine->_HUDStateTeamTargetSector;
}

void HUD::Update(float dt) {
    if (CNetState::Get().IsMultiplayer())
        UpdateMPTalkers();
    UpdateAutoAttach();
    UpdateSwitchToSpectator();
    UpdateFloodFill();

    const HUDSuperstate superstate = g_HUDStateMachine->GetSuperstate();
    if (superstate != HUD_SUPERSTATE_VEHICLE && !(superstate == HUD_SUPERSTATE_GPS && GetViewedAIVehicle()) &&
            MustLeaveState(superstate))
        g_HUDStateMachine->SetState(&g_HUDStateMachine->_HUDStateTeamInactive, false);

    // what the message in the lower half of the screen says
    if (_SpectatorMode == HUD_SPECTATOR_MODE_PERMANENT) {
        ShowTeamDestroyedMessage(HUD_TEAM_DEATH_NONE);
    } else if (CHUDCmd::Get().GetViewedCore()) {
        _bDoNotAutoAttach = false;
        const bool bReinforcements = _SpectatorMode == HUD_SPECTATOR_MODE_WAITING && HasReinforcements() &&
                !CPlayerManager::Get().IsSquadControls();
        ShowTeamDestroyedMessage(bReinforcements ? HUD_TEAM_DEATH_REINFORCEMENTS : HUD_TEAM_DEATH_NONE);
    } else {
        CFaction *pFaction = GetLocalFaction();
        if (!(pFaction && pFaction->_bUseSquadInterface) && _SpectatorMode == HUD_SPECTATOR_MODE_NONE &&
                !CanViewSomething(false) && HasReinforcements())
            ShowTeamDestroyedMessage(HUD_TEAM_DEATH_REINFORCEMENTS);
        else if (_SpectatorMode == HUD_SPECTATOR_MODE_WAITING)
            ShowTeamDestroyedMessage(CanViewSomething(true) ? HUD_TEAM_DEATH_SPECTATING : HUD_TEAM_DEATH_ELIMINATED);
    }

    _DeathMessage.Update(dt);
    if ((!CMenuSystem::Get()._bShellActive || CNetState::Get()._Flow->_State == NETSTATE_HINT) &&
            !CScriptManager::Get()._bGameOver && !CCinematicManager::Get()._bCineractiveMode &&
            !CReplayManager::Get()._pPlaybackData) {
        LayoutDeathMessage(_DeathMessage);
        _DeathMessage.Submit(ZeroColor::WHITE);
    }
}

bool HUD::SetTeam(CAITeam *pTeam, bool bForce, bool bForceViewed) {
    if (pTeam == GetTeam() && !bForce)
        return true;
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    CHUDCmd::Get().SetViewedCore(pLeader ? pLeader->_pCore : nullptr, false, true, true, bForceViewed);
    if (!pLeader || pLeader->IsOut() || g_HUDStateMachine->GetSuperstate() != HUD_SUPERSTATE_TEAM)
        g_HUDStateMachine->SetDefaultTeamState();
    if (CAITeam *pViewedTeam = GetTeam())
        MovementCursor()._SelectedTeam = pViewedTeam->_Label;
    return true;
}

CAITeam *HUD::GetNonRootTeam() const {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    return pCore && pCore->_pActor ? pCore->_pActor->GetTeam() : nullptr;
}

CAITeam *HUD::GetTeam() const {
    CAITeam *pTeam = GetNonRootTeam();
    return pTeam ? pTeam->GetRoot() : nullptr;
}

CAITeamHandle HUD::GetTeamHandle() const {
    CAITeam *pTeam = GetTeam();
    return pTeam ? pTeam->FindHandle() : CAITeamHandle();
}

static HUDTeamData *GetTeamData() {
    CAITeam *pTeam = g_HUD->GetNonRootTeam();
    return pTeam ? pTeam->_pHUDTeamData : nullptr;
}

void HUD::SetTeamFlag(HUDTeamFlag Flag, bool b) {
    if (HUDTeamData *pData = GetTeamData()) {
        if (b)
            pData->_HUDTeamFlags |= Flag;
        else
            pData->_HUDTeamFlags &= ~Flag;
    }
}

bool HUD::IsTeamFlag(HUDTeamFlag Flag) const {
    HUDTeamData *pData = GetTeamData();
    return pData && (pData->_HUDTeamFlags & Flag);
}

bool HUD::IsTeamInterruptible() const {
    HUDTeamData *pData = GetTeamData();
    return pData && pData->IsInterruptible();
}

bool HUD::IsTeamIdle() const {
    HUDTeamData *pData = GetTeamData();
    return pData && pData->IsIdle();
}

void HUD::ResetHUDStateCapture() {
    g_InputSysManager->SetupCapture(_HUDStateInputCapture, CRC("GAMEPLAY_COMMON"),
            HUDManager::InputDigitalEventCallback, HUDManager::InputTickCallback, HUDManager::InputAnalogEventCallback);
}

void HUD::SetHUDStateCaptureFocus(CRC inputSysMapID) {
    InputMap *pMap = g_InputSysMapManager->GetInputMap(inputSysMapID);
    if (_HUDStateInputCapture._pInputMap == pMap)
        return;
    const bool bMenuHasInput = mission_shells::HasInput();
    if (!bMenuHasInput)
        g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&_HUDStateInputCapture);
    _HUDStateInputCapture._pInputMap = pMap;
    if (!bMenuHasInput)
        g_InputSysManager->_PrimaryCaptureQueue.SetFocus(&_HUDStateInputCapture);
}

void HUD::ReleaseHUDStateCaptureFocus() {
    g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&_HUDStateInputCapture);
}

void HUD::ShowTeamDestroyedMessage(HUDTeamDeathType DeathType) {
    if (DeathType == _TeamDeathType)
        return;
    if (_TeamDeathType == HUD_TEAM_DEATH_NONE || DeathType == HUD_TEAM_DEATH_NONE)
        _DeathMessage.SetAlpha(DeathType == HUD_TEAM_DEATH_NONE ? 0.0f : 1.0f, 1.0f);
    _TeamDeathType = DeathType;
    static const CRC messageKeys[HUD_TEAM_DEATH_COUNT] = {CRC(), CRC("code.teamdeath.select"),
            CRC("code.teamdeath.spectating"), CRC("code.teamdeath.eliminated"), CRC("code.teamdeath.reinforcements")};
    if (_TeamDeathType >= 0 && _TeamDeathType < HUD_TEAM_DEATH_COUNT && messageKeys[_TeamDeathType] != CRC())
        _DeathMessage.SetText(LocationGetString(messageKeys[_TeamDeathType]));
}

void HUD::SetSpectatorMode(HUDSpectatorMode Mode) {
    if (CHUDCmd::Get().GetViewedCore())
        CHUDCmd::Get().SetViewedCore(nullptr, false, true, true, false);
    _SpectatorMode = Mode;
    g_HUDStateMachine->SetDefaultState();
}

// A spectator gets the first actor there is to look at, a player who waits the first one that comes in for them.
void HUD::UpdateAutoAttach() {
    if (_bDoNotAutoAttach)
        return;
    const bool bViewed = CHUDCmd::Get().GetViewedCore() != nullptr;
    const bool bWaiting = _SpectatorMode == HUD_SPECTATOR_MODE_WAITING;
    if (!bWaiting && !(_SpectatorMode == HUD_SPECTATOR_MODE_PERMANENT && !bViewed))
        return;
    CPlayerManager &players = CPlayerManager::Get();
    const ZeroList<CCore *> &cores =
            bViewed ? players.GetLocalPlayer()->_controlledCoreList : *players._SpectatorControlList;
    for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCore *pCore = pNode->info;
        if (!pCore->_pActor || pCore->_pActor->IsOut())
            continue;
        CAISoldier *pAISoldier = pCore->GetAISoldier();
        const bool bSoldier = pAISoldier && pAISoldier->GetTeam() && HUDFacade::CanUserControlSoldier(pAISoldier);
        if (!bSoldier && !pCore->GetAIVehicle())
            continue;
        if (bWaiting && bViewed)
            SetSpectatorMode(HUD_SPECTATOR_MODE_NONE);
        if (bSoldier) {
            SetTeam(pAISoldier->GetTeam(), true, false);
            g_HUDStateMachine->SetDefaultTeamState();
            return;
        }
        CHUDCmd::Get().SetViewedCore(pCore, false, true, true, false);
        g_HUDStateMachine->SetDefaultVehicleState();
    }
}

void HUD::UpdateSwitchToSpectator() {
    if (_SpectatorMode != HUD_SPECTATOR_MODE_NONE || !CNetState::Get().IsMultiplayer())
        return;
    CFaction *pFaction = GetLocalFaction();
    if (!(pFaction && pFaction->_bUseSquadInterface) && HasReinforcements())
        return;
    if (!CHUDCmd::Get().GetViewedCore() && !CanViewSomething(false))
        SetSpectatorMode(HUD_SPECTATOR_MODE_WAITING);
}

// Spreads the cells the movement cursor may reach, a few cells a frame, whenever the viewed soldier changes cells.
void HUD::UpdateFloodFill() {
    if (!CHUDCmd::Get().GetViewedCore() || CCinematicManager::Get()._bCineractiveMode)
        return;
    ZeroVector3 pos;
    CAICell *pCell;
    if (CAISoldier *pAISoldier = GetViewedAISoldier()) {
        CHuman *pHuman = pAISoldier->_pSoldier;
        if (pHuman->IsRidingInVehicle() || pHuman->IsEnteringVehicle() || pHuman->IsExitingVehicle())
            return;
        pos = pAISoldier->GetFeetPos();
        pCell = pAISoldier->_pCell;
    } else if (CAIVehicle *pAIVehicle = GetViewedAIVehicle()) {
        pos = pAIVehicle->GetFeetPos();
        CAICellmap::Get()._bHideWeakCells = true;
        pCell = CAICellmap::Get().GetCell(pos, nullptr, 2.0f);
    } else {
        return;
    }

    const bool bPointer = g_CameraManager->IsMouseInput();
    if (pCell != _pInitialFloodfillCell || bPointer != g_HUDFloodFill->_bPointer) {
        _pInitialFloodfillCell = pCell;
        g_HUDFloodFill->_bPointer = bPointer;
        if (pCell)
            g_HUDFloodFill->PrepareForFill(pCell, pos, bPointer ? s_MaxCursorDist + 5.0f : s_MaxFloodfillDist, bPointer);
        else
            g_HUDFloodFill->ClearCellCursorFlags();
    }
    if (_pInitialFloodfillCell)
        for (unsigned int i = 0; g_HUDFloodFill->_Count && (bPointer || i < 10); ++i)  // a finger doesn't wait for it
            g_HUDFloodFill->ProcessNextCell();
    CAICellmap::Get()._bHideWeakCells = false;
}

void HUD::Clear() {
    _bInitialized = false;
    _bDoNotAutoAttach = false;
    _TeamDeathType = HUD_TEAM_DEATH_NONE;
    _SpectatorMode = HUD_SPECTATOR_MODE_NONE;
    _pInitialFloodfillCell = nullptr;
    for (MPTalkerIcon &talker : _MPTalkerList) {
        talker._Name.Cleanup();
        talker._SpeakerIcon.Cleanup();
    }
}

// inlined
static CNetPlayer *GetNthPlayer(CNetGame &game, unsigned int index) {
    for (CNetPlayer &player : game._Player)
        if (!player._bEmpty && index-- == 0)
            return &player;
    return nullptr;
}

void HUD::UpdateMPTalkers() {
    const ZeroColor white = ZeroColor::WHITE;
    CNetGame &game = CNetManager::Get()._game;
    unsigned int talkers = 0;
    for (unsigned int i = 0; i < game._NumPlayers; ++i) {
        CNetPlayer *pPlayer = GetNthPlayer(game, i);
        if (!pPlayer || pPlayer->_bLocal || !CNetState::Get()._bPlayerTalking[pPlayer->_Index])
            continue;
        MPTalkerIcon &talker = _MPTalkerList[talkers];
        const float y = 308.0f - static_cast<float>(talkers) * 16.0f;
        talker._Name._Icon._Color = white;
        talker._Name._Icon._Pos = ZeroPoint<float>(530.0f, y);
        talker._Name._Icon._bUseTextLabel = true;
        talker._Name.SetManagedIcon(false);
        talker._Name._Icon._pTexGroup = nullptr;
        talker._Name._Icon._HUDJustifyFlags = 0x24;
        talker._Name.SetTextLabel(pPlayer->_szPlayerName, CRC("CONSOLE"));
        g_HUDIconManager->Add(&talker._Name._Icon);

        talker._SpeakerIcon._Icon._Color = white;
        talker._SpeakerIcon._Icon._Pos = ZeroPoint<float>(550.0f, y);
        talker._SpeakerIcon._Icon._Dims = ZeroPoint<float>(14.0f, 14.0f);
        talker._SpeakerIcon.SetManagedIcon(false);
        talker._SpeakerIcon._Icon._pTexGroup = CHUDTexGroups::Get().GetTexGroup(HUD_DPAD_ICON_RADIO);
        talker._SpeakerIcon._Icon._HUDJustifyFlags = 0x24;
        g_HUDIconManager->Add(&talker._SpeakerIcon._Icon);
        ++talkers;
    }
}

bool HUD::IsValid() const {
    return _bInitialized;
}

bool HUD::IsTeamValid() const {
    return GetTeam() != nullptr;
}

void HUD::ClearTeamFlag(HUDTeamFlag Flag) {
    SetTeamFlag(Flag, false);
}

HUDSpectatorMode HUD::GetSpectatorMode() const {
    return _SpectatorMode;
}

bool HUD::IsSpectatorMode() const {
    return _SpectatorMode != HUD_SPECTATOR_MODE_NONE;
}

HUD::HUD() {
    _bInitialized = false;
    _bDoNotAutoAttach = false;
    _TeamDeathType = HUD_TEAM_DEATH_NONE;
    _SpectatorMode = HUD_SPECTATOR_MODE_NONE;
    _pInitialFloodfillCell = nullptr;
}

HUD::~HUD() {}

}  // namespace fswth

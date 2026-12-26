#include "fswth/input/InputCallbackManager.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDOrder.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hudstate/HUDState.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/hud/hudstate/HUDStateTeamMovementCursor.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/input/InputSysMapManager.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/Messages.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/opfor_behaviors/CRecruitment.h"
#include "fswth/script/debugmenu/CReplayMenu.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

// The header had these: every file that included it registered them again, which AddCallback ignores.
static RegisterInputCallback s_Action(eInputCallbackTestActionCB, "Action", reinterpret_cast<void *>(ActionCallback));
static RegisterInputCallback s_FragGrenadeAction(eInputCallbackTestActionCB, "FragGrenadeAction",
        reinterpret_cast<void *>(FragGrenadeActionCallback));
static RegisterInputCallback s_SmokeGrenadeAction(eInputCallbackTestActionCB, "SmokeGrenadeAction",
        reinterpret_cast<void *>(SmokeGrenadeActionCallback));
static RegisterInputCallback s_ActionNoBlock(eInputCallbackTestActionCB, "ActionNoBlock",
        reinterpret_cast<void *>(ActionNoBlockCallback));
static RegisterInputCallback s_CineractiveAction(eInputCallbackTestActionCB, "CineractiveAction",
        reinterpret_cast<void *>(CineractiveActionCallback));
static RegisterInputCallback s_CursorAction(eInputCallbackTestActionCB, "CursorAction",
        reinterpret_cast<void *>(CursorActionCallback));
static RegisterInputCallback s_UnitCursorAction(eInputCallbackTestActionCB, "UnitCursorAction",
        reinterpret_cast<void *>(UnitCursorActionCallback));
static RegisterInputCallback s_UnitAction(eInputCallbackTestActionCB, "UnitAction",
        reinterpret_cast<void *>(UnitActionCallback));
static RegisterInputCallback s_UnitActionNoBlock(eInputCallbackTestActionCB, "UnitActionNoBlock",
        reinterpret_cast<void *>(UnitActionNoBlockCallback));
static RegisterInputCallback s_TeamAction(eInputCallbackTestActionCB, "TeamAction",
        reinterpret_cast<void *>(TeamActionCallback));
static RegisterInputCallback s_VehicleAction(eInputCallbackTestActionCB, "VehicleAction",
        reinterpret_cast<void *>(VehicleActionCallback));
static RegisterInputCallback s_SquadAction(eInputCallbackTestActionCB, "SquadAction",
        reinterpret_cast<void *>(SquadActionCallback));
static RegisterInputCallback s_OpForAction(eInputCallbackTestActionCB, "OpForAction",
        reinterpret_cast<void *>(OpForActionCallback));
static RegisterInputCallback s_MultiplayerAction(eInputCallbackTestActionCB, "MultiplayerAction",
        reinterpret_cast<void *>(MultiplayerActionCallback));
static RegisterInputCallback s_SoloAction(eInputCallbackTestActionCB, "SoloAction",
        reinterpret_cast<void *>(SoloActionCallback));
static RegisterInputCallback s_PermanentSpectatorAction(eInputCallbackTestActionCB, "PermanentSpectatorAction",
        reinterpret_cast<void *>(PermanentSpectatorActionCallback));
static RegisterInputCallback s_InputActionSetInputMap(eInputCallbackInputActionCB, "InputActionSetInputMap",
        reinterpret_cast<void *>(InputActionSetInputMap));
static RegisterInputCallback s_InputActionSetHUDState(eInputCallbackInputActionCB, "InputActionSetHUDState",
        reinterpret_cast<void *>(InputActionSetHUDState));
static RegisterInputCallback s_InputActionRadialMenu(eInputCallbackInputActionCB, "InputActionRadialMenu",
        reinterpret_cast<void *>(InputActionRadialMenu));
static RegisterInputCallback s_InputActionThrowGrenade(eInputCallbackInputActionCB, "InputActionThrowGrenade",
        reinterpret_cast<void *>(InputActionThrowGrenade));
static RegisterInputCallback s_InputActionSelectGrenadeType(eInputCallbackInputActionCB, "InputActionSelectGrenadeType",
        reinterpret_cast<void *>(InputActionSelectGrenadeType));
static RegisterInputCallback s_InputActionSetFallBackPos(eInputCallbackInputActionCB, "InputActionSetFallBackPos",
        reinterpret_cast<void *>(InputActionSetFallBackPos));
static RegisterInputCallback s_InputActionFallBack(eInputCallbackInputActionCB, "InputActionFallBack",
        reinterpret_cast<void *>(InputActionFallBack));
static RegisterInputCallback s_InputActionTeamMoveOrder(eInputCallbackInputActionCB, "InputActionTeamMoveOrder",
        reinterpret_cast<void *>(InputActionTeamMoveOrder));
static RegisterInputCallback s_InputActionSelectTeamForMove(eInputCallbackInputActionCB, "InputActionSelectTeamForMove",
        reinterpret_cast<void *>(InputActionSelectTeamForMove));
static RegisterInputCallback s_InputActionTeamFireOrder(eInputCallbackInputActionCB, "InputActionTeamFireOrder",
        reinterpret_cast<void *>(InputActionTeamFireOrder));
static RegisterInputCallback s_InputActionSelectTeam(eInputCallbackInputActionCB, "InputActionSelectTeam",
        reinterpret_cast<void *>(InputActionSelectTeam));
static RegisterInputCallback s_InputActionSelectBuddyTeam(eInputCallbackInputActionCB, "InputActionSelectBuddyTeam",
        reinterpret_cast<void *>(InputActionSelectBuddyTeam));
static RegisterInputCallback s_InputActionRequestRecon(eInputCallbackInputActionCB, "InputActionRequestRecon",
        reinterpret_cast<void *>(InputActionRequestRecon));
static RegisterInputCallback s_InputActionGPSZoom(eInputCallbackInputActionCB, "InputActionGPSZoom",
        reinterpret_cast<void *>(InputActionGPSZoom));
static RegisterInputCallback s_InputActionGPSPan(eInputCallbackInputActionCB, "InputActionGPSPan",
        reinterpret_cast<void *>(InputActionGPSPan));
static RegisterInputCallback s_InputActionGrenadeThrow(eInputCallbackInputActionCB, "InputActionGrenadeThrow",
        reinterpret_cast<void *>(InputActionGrenadeThrow));
static RegisterInputCallback s_InputActionPrecisionFireShot(eInputCallbackInputActionCB, "InputActionPrecisionFireShot",
        reinterpret_cast<void *>(InputActionPrecisionFireShot));
static RegisterInputCallback s_InputActionSwitchTeam(eInputCallbackInputActionCB, "InputActionSwitchTeam",
        reinterpret_cast<void *>(InputActionSwitchTeam));
static RegisterInputCallback s_InputActionFaceDirection(eInputCallbackInputActionCB, "InputActionFaceDirection",
        reinterpret_cast<void *>(InputActionFaceDirection));
static RegisterInputCallback s_InputActionRadarChangeMode(eInputCallbackInputActionCB, "InputActionRadarChangeMode",
        reinterpret_cast<void *>(InputActionRadarChangeMode));
static RegisterInputCallback s_InputActionRadarChangeFaction(eInputCallbackInputActionCB, "InputActionRadarChangeFaction",
        reinterpret_cast<void *>(InputActionRadarChangeFaction));
static RegisterInputCallback s_InputActionRadarSelect(eInputCallbackInputActionCB, "InputActionRadarSelect",
        reinterpret_cast<void *>(InputActionRadarSelect));
static RegisterInputCallback s_InputActionRadarSelectCharacter(eInputCallbackInputActionCB, "InputActionRadarSelectCharacter",
        reinterpret_cast<void *>(InputActionRadarSelectCharacter));
static RegisterInputCallback s_InputActionRadarSwitchTeam(eInputCallbackInputActionCB, "InputActionRadarSwitchTeam",
        reinterpret_cast<void *>(InputActionRadarSwitchTeam));
static RegisterInputCallback s_InputActionRadarZoom(eInputCallbackInputActionCB, "InputActionRadarZoom",
        reinterpret_cast<void *>(InputActionRadarZoom));
static RegisterInputCallback s_InputActionRadarAxis(eInputCallbackInputActionCB, "InputActionRadarAxis",
        reinterpret_cast<void *>(InputActionRadarAxis));
static RegisterInputCallback s_InputActionCameraAxis(eInputCallbackInputActionCB, "InputActionCameraAxis",
        reinterpret_cast<void *>(InputActionCameraAxis));
static RegisterInputCallback s_InputActionTargetCursorAxis(eInputCallbackInputActionCB, "InputActionTargetCursorAxis",
        reinterpret_cast<void *>(InputActionTargetCursorAxis));
static RegisterInputCallback s_InputActionMoveCursorAxis(eInputCallbackInputActionCB, "InputActionMoveCursorAxis",
        reinterpret_cast<void *>(InputActionMoveCursorAxis));
static RegisterInputCallback s_InputActionGrenadeCursorAxis(eInputCallbackInputActionCB, "InputActionGrenadeCursorAxis",
        reinterpret_cast<void *>(InputActionGrenadeCursorAxis));
static RegisterInputCallback s_InputActionGrenadeCursorSecondaryAxis(eInputCallbackInputActionCB, "InputActionGrenadeCursorSecondaryAxis",
        reinterpret_cast<void *>(InputActionGrenadeCursorSecondaryAxis));
static RegisterInputCallback s_InputActionGrenadeCursorToggleAxis(eInputCallbackInputActionCB, "InputActionGrenadeCursorToggleAxis",
        reinterpret_cast<void *>(InputActionGrenadeCursorToggleAxis));
static RegisterInputCallback s_InputActionPrecisionCursorAxis(eInputCallbackInputActionCB, "InputActionPrecisionCursorAxis",
        reinterpret_cast<void *>(InputActionPrecisionCursorAxis));
static RegisterInputCallback s_InputActionVehicleMoveCursorAxis(eInputCallbackInputActionCB, "InputActionVehicleMoveCursorAxis",
        reinterpret_cast<void *>(InputActionVehicleMoveCursorAxis));
static RegisterInputCallback s_InputActionCancelOrder(eInputCallbackInputActionCB, "InputActionCancelOrder",
        reinterpret_cast<void *>(InputActionCancelOrder));
static RegisterInputCallback s_InputActionTakeCover(eInputCallbackInputActionCB, "InputActionTakeCover",
        reinterpret_cast<void *>(InputActionTakeCover));
static RegisterInputCallback s_InputActionSelectDPadDirection(eInputCallbackInputActionCB, "InputActionSelectDPadDirection",
        reinterpret_cast<void *>(InputActionSelectDPadDirection));
static RegisterInputCallback s_InputActionCameraZoom(eInputCallbackInputActionCB, "InputActionCameraZoom",
        reinterpret_cast<void *>(InputActionCameraZoom));
static RegisterInputCallback s_InputActionCameraZoomAnalog(eInputCallbackInputActionCB, "InputActionCameraZoomAnalog",
        reinterpret_cast<void *>(InputActionCameraZoomAnalog));
static RegisterInputCallback s_InputActionSendPing(eInputCallbackInputActionCB, "InputActionSendPing",
        reinterpret_cast<void *>(InputActionSendPing));
static RegisterInputCallback s_InputActionVehicleMoveOrder(eInputCallbackInputActionCB, "InputActionVehicleMoveOrder",
        reinterpret_cast<void *>(InputActionVehicleMoveOrder));
static RegisterInputCallback s_InputActionVehicleFireOrder(eInputCallbackInputActionCB, "InputActionVehicleFireOrder",
        reinterpret_cast<void *>(InputActionVehicleFireOrder));
static RegisterInputCallback s_InputActionRadialSelect(eInputCallbackInputActionCB, "InputActionRadialSelect",
        reinterpret_cast<void *>(InputActionRadialSelect));
static RegisterInputCallback s_InputActionRadialCancel(eInputCallbackInputActionCB, "InputActionRadialCancel",
        reinterpret_cast<void *>(InputActionRadialCancel));
static RegisterInputCallback s_InputActionRadialToggle(eInputCallbackInputActionCB, "InputActionRadialToggle",
        reinterpret_cast<void *>(InputActionRadialToggle));
static RegisterInputCallback s_InputActionRadialSelectDirection(eInputCallbackInputActionCB, "InputActionRadialSelectDirection",
        reinterpret_cast<void *>(InputActionRadialSelectDirection));
static RegisterInputCallback s_InputActionClearButtonStatus(eInputCallbackInputActionCB, "InputActionClearButtonStatus",
        reinterpret_cast<void *>(InputActionClearButtonStatus));
static RegisterInputCallback s_InputActionSplitTeam(eInputCallbackInputActionCB, "InputActionSplitTeam",
        reinterpret_cast<void *>(InputActionSplitTeam));
static RegisterInputCallback s_InputActionRegroupTeam(eInputCallbackInputActionCB, "InputActionRegroupTeam",
        reinterpret_cast<void *>(InputActionRegroupTeam));
static RegisterInputCallback s_InputActionForceReload(eInputCallbackInputActionCB, "InputActionForceReload",
        reinterpret_cast<void *>(InputActionForceReload));
static RegisterInputCallback s_InputActionOpenCursorAtSoldier(eInputCallbackInputActionCB, "InputActionOpenCursorAtSoldier",
        reinterpret_cast<void *>(InputActionOpenCursorAtSoldier));
static RegisterInputCallback s_InputActionToggleInGroup(eInputCallbackInputActionCB, "InputActionToggleInGroup",
        reinterpret_cast<void *>(InputActionToggleInGroup));
static RegisterInputCallback s_InputActionTogglePosseOrder(eInputCallbackInputActionCB, "InputActionTogglePosseOrder",
        reinterpret_cast<void *>(InputActionTogglePosseOrder));
static RegisterInputCallback s_InputActionReplayPlayPause(eInputCallbackInputActionCB, "InputActionReplayPlayPause",
        reinterpret_cast<void *>(InputActionReplayPlayPause));
static RegisterInputCallback s_InputActionReplayCamera(eInputCallbackInputActionCB, "InputActionReplayCamera",
        reinterpret_cast<void *>(InputActionReplayCamera));
static RegisterInputCallback s_InputActionReplayChangeSpeed(eInputCallbackInputActionCB, "InputActionReplayChangeSpeed",
        reinterpret_cast<void *>(InputActionReplayChangeSpeed));
static RegisterInputCallback s_InputActionReplayOpenMenu(eInputCallbackInputActionCB, "InputActionReplayOpenMenu",
        reinterpret_cast<void *>(InputActionReplayOpenMenu));
static RegisterInputCallback s_InputActionReplayViewNextSoldier(eInputCallbackInputActionCB, "InputActionReplayViewNextSoldier",
        reinterpret_cast<void *>(InputActionReplayViewNextSoldier));
static RegisterInputCallback s_InputActionReplayToggleFullscreen(eInputCallbackInputActionCB, "InputActionReplayToggleFullscreen",
        reinterpret_cast<void *>(InputActionReplayToggleFullscreen));
static RegisterInputCallback s_InputActionReplayPlay(eInputCallbackInputActionCB, "InputActionReplayPlay",
        reinterpret_cast<void *>(InputActionReplayPlay));
static RegisterInputCallback s_InputActionReplayPause(eInputCallbackInputActionCB, "InputActionReplayPause",
        reinterpret_cast<void *>(InputActionReplayPause));
static RegisterInputCallback s_InputActionReplayRestart(eInputCallbackInputActionCB, "InputActionReplayRestart",
        reinterpret_cast<void *>(InputActionReplayRestart));
static RegisterInputCallback s_InputActionReplayZoom(eInputCallbackInputActionCB, "InputActionReplayZoom",
        reinterpret_cast<void *>(InputActionReplayZoom));
static RegisterInputCallback s_InputActionReplayJumpTimeOn(eInputCallbackInputActionCB, "InputActionReplayJumpTimeOn",
        reinterpret_cast<void *>(InputActionReplayJumpTimeOn));
static RegisterInputCallback s_InputActionReplayJumpTimeOff(eInputCallbackInputActionCB, "InputActionReplayJumpTimeOff",
        reinterpret_cast<void *>(InputActionReplayJumpTimeOff));
static RegisterInputCallback s_InputActionReplayQuit(eInputCallbackInputActionCB, "InputActionReplayQuit",
        reinterpret_cast<void *>(InputActionReplayQuit));
static RegisterInputCallback s_InputActionReplayOpenRadar(eInputCallbackInputActionCB, "InputActionReplayOpenRadar",
        reinterpret_cast<void *>(InputActionReplayOpenRadar));
static RegisterInputCallback s_InputActionReplayCloseRadar(eInputCallbackInputActionCB, "InputActionReplayCloseRadar",
        reinterpret_cast<void *>(InputActionReplayCloseRadar));
static RegisterInputCallback s_InputActionReplayRadarSelect(eInputCallbackInputActionCB, "InputActionReplayRadarSelect",
        reinterpret_cast<void *>(InputActionReplayRadarSelect));

[[maybe_unused]] InputCallbackManager &InputCallbackManager::Get() {
    static InputCallbackManager singleton;
    return singleton;
}

bool (*InputCallbackManager::GetTestActionCB(CRC name))() {
    InputCallback *pCallback = GetCallback(name);
    if (pCallback && pCallback->_eType == eInputCallbackTestActionCB)
        return reinterpret_cast<bool (*)()>(pCallback->_pPtr);
    return nullptr;
}

void InputCallbackManager::AddCallback(InputCallback &callback) {
    if (!GetCallback(callback._Name))
        _CallbackList.Append(callback);
}

InputCallback *InputCallbackManager::GetCallback(CRC name) {
    for (auto i = _CallbackList.GetHead(); i; ++i)
        if ((*i)._Name == name)
            return &*i;
    return nullptr;
}

RegisterInputCallback::RegisterInputCallback(InputCallbackType etype, CRC name, void *pPtr) {
    InputCallback callback;
    callback._eType = etype;
    callback._Name = name;
    callback._pPtr = pPtr;
    InputCallbackManager::Get().AddCallback(callback);
}

static const int RADIAL_HELD_BUTTON = 49, RADAR_SELECT = 52;  // rows of g_LogicalDigitalIDMap

static bool Playing() {
    return !(CHUDCmd::Get()._Flags & 0x1000) && !CScriptManager::Get()._bGameOver;
}

static CAIActor *ViewedActor() {
    const CCore *pCore = CHUDCmd::Get()._pViewedCore;
    return pCore ? pCore->_pActor : nullptr;
}

static CAISoldier *ViewedSoldier() {
    CAIActor *pActor = ViewedActor();
    return pActor ? pActor->GetSoldierPtr() : nullptr;
}

static CAIVehicle *ViewedVehicle() {
    CAIActor *pActor = ViewedActor();
    return pActor ? pActor->GetVehiclePtr() : nullptr;
}

static CAITeam *ViewedTeam() {
    CAIActor *pActor = ViewedActor();
    CAITeam *pTeam = pActor ? pActor->GetTeam() : nullptr;
    return pTeam ? pTeam->GetRoot() : nullptr;
}

static HUDTeamData *ViewedTeamData() {
    CAITeam *pTeam = ViewedTeam();
    return pTeam ? pTeam->_pHUDTeamData : nullptr;
}

static bool IsAllowedOrders() {
    CAITeam *pTeam = ViewedTeam();
    return !pTeam || pTeam->_bAllowOrders;
}

static CVehicle *LivingVehicle(CCore *pCore) {
    CAIVehicle *pAIVehicle = pCore && pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
    CVehicle *pVehicle = pAIVehicle ? pAIVehicle->GetVehicle() : nullptr;
    return pVehicle && pVehicle->_eVehicleState != VEHICLE_STATE_DEAD ? pVehicle : nullptr;
}

static CFaction *LocalFaction() {
    CFactionManager &factions = CFactionManager::Get();
    CFaction *pFaction = factions.GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    return pFaction ? pFaction : factions.GetFaction(CRC("FirstFaction"));
}

static void OpenRadial(CRC name, int PhysicalID, int DeviceID) {
    if (InputMapDigitalItem *pItem = InputSysMapManager::FindDigitalItem(g_HUDRadialMenu->_InputCapture._pInputMap,
                RADIAL_HELD_BUTTON)) {
        pItem->_DeviceIndex = static_cast<unsigned char>(DeviceID);
        pItem->_PhysicalID = static_cast<unsigned short>(PhysicalID);
    }
    g_HUDRadialMenu->_bInputFrameLock = true;
    g_HUDStateMachine->SetStateRadial(name);
}

static void SelectMoveTeam(CAITeam *pTeam) {
    if (pTeam)
        g_HUDStateMachine->_HUDStateTeamMovementCursor._TeamSel = pTeam->GetRoot()->FindHandle();
}

// "quick" picks on the closed radar, everything else on the open one
static bool CanSelectOnRadar(CRC param) {
    if (param == CRC("quick") && g_HUDRadar->_bVisible)
        return false;
    return g_HUDRadar->_bVisible ? !g_HUDRadar->_bOpenLocked : !g_HUDRadar->_bDefaultLocked;
}

static bool IsMouse(int DeviceID) {
    return DeviceID == INPUT_DEVICE_MOUSE;
}

// The camera takes either the stick or the mouse, whichever the player uses
static CRC GetAxis(bool bAcross) {
    if (g_CameraManager->IsMouseInput())
        return bAcross ? CRC("XMOUSE") : CRC("YMOUSE");
    return bAcross ? CRC("X_AXIS") : CRC("Y_AXIS");
}

bool ActionCallback() {
    return Playing() && IsAllowedOrders();
}

bool ActionNoBlockCallback() {
    return Playing();
}

bool CineractiveActionCallback() {
    return true;
}

bool CursorActionCallback() {
    return Playing() && !(CHUDCmd::Get()._Flags & 0x4000);
}

bool UnitCursorActionCallback() {
    return CursorActionCallback() && CHUDCmd::Get()._pViewedCore && IsAllowedOrders();
}

bool UnitActionCallback() {
    return Playing() && CHUDCmd::Get()._pViewedCore && IsAllowedOrders();
}

bool UnitActionNoBlockCallback() {
    return Playing() && CHUDCmd::Get()._pViewedCore;
}

bool TeamActionCallback() {
    return Playing() && ViewedSoldier() && IsAllowedOrders();
}

bool VehicleActionCallback() {
    return Playing() && ViewedVehicle();
}

bool SquadActionCallback() {
    return Playing() && LocalFaction()->_bUseSquadInterface;
}

bool OpForActionCallback() {
    return Playing() && !LocalFaction()->_bUseSquadInterface && IsAllowedOrders();
}

bool MultiplayerActionCallback() {
    return CNetState::Get().IsMultiplayer();
}

bool SoloActionCallback() {
    return !CNetState::Get().IsMultiplayer();
}

bool PermanentSpectatorActionCallback() {
    return g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_PERMANENT;
}

// The PC version's keys for the grenades: allowed when the radial menu would offer them
static bool CanTakeGrenade(bool (*pVisible)(RadialPrototype *)) {
    const RadialPrototype *pMenu = HUDRadialPrototypeManager::Get().GetPrototype(CRC("TeamPickTargeting"));
    if (!ActionCallback() || !pMenu || pMenu->_bOpenLocked)
        return false;
    if (pVisible(nullptr))
        return true;
    if (ViewedActor())
        CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_CANNOTOBEY);
    return false;
}

bool FragGrenadeActionCallback() {
    return CanTakeGrenade(FragVisibleCallback);
}

bool SmokeGrenadeActionCallback() {
    return CanTakeGrenade(SmokeVisibleCallback);
}

bool InputActionThrowGrenade(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (!g_HUD->IsTeamIdle()) {
        CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_CANNOTOBEY);
        return false;
    }
    const GRENADE_TYPE type = CGrenadeCursor::Get()._GrenadeType;
    if ((type != GRENADE_FRAG && type != GRENADE_SMOKE) || !CHUDCmd::Get()._pViewedCore)
        return false;
    const CInventory *pInventory = ViewedSoldier()->GetTeam()->_pInventory;
    const int item = type == GRENADE_FRAG ? 4 : 5;
    const bool bUnlimited = CGameWorld::_bUnlimitedGrenades ||
            CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlimitedGrenades);
    if ((bUnlimited ? pInventory->_MaxCount : pInventory->_Count)[item] > 0)
        HUDOrder::SoldierGrenade(type);
    return false;
}

bool InputActionSetFallBackPos(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CAISoldier *pSoldier = ViewedSoldier();
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    HUDTeamData *pData = pTeam ? pTeam->_pHUDTeamData : nullptr;
    if (pData && pTeam->GetLeader()) {
        pData->_FallbackPosition = pTeam->GetLeader()->GetFeetPos();
        pData->_FallbackAvailable = true;
    }
    return false;
}

bool InputActionFallBack(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CAISoldier *pSoldier = ViewedSoldier();
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    const HUDTeamData *pData = pTeam ? pTeam->_pHUDTeamData : nullptr;
    if (!pData)
        return false;
    if (!pData->_FallbackAvailable) {
        UIPlaySound(UI_DENY_SOUND);
        return false;
    }
    MovementCursor()._PresentLocationData._LogicalPos = pData->_FallbackPosition;
    CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_FALLBACK);
    if (CPlayerManager::Get().IsSquadControls())
        HUDOrder::TeamMove(pTeam->FindHandle(), BUDDY_TEAM_NONE, MCommandOrder::MOVE_ORDER_CMDORD);
    else
        HUDOrder::OpForMove(pTeam->FindHandle(), MCommandOrder::MOVE_ORDER_CMDORD);
    return false;
}

bool InputActionTeamMoveOrder(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
    const RadialPrototype *pMenu = HUDRadialPrototypeManager::Get().GetPrototype(CRC("TeamPickMove"));
    if (state._BuddyTeamSel != BUDDY_TEAM_NONE && pMenu && pMenu->_bAltLocked)
        return false;
    CPlayerManager &players = CPlayerManager::Get();
    if (param == CRC("tight")) {
        HUDOrder::TeamMove(state._TeamSel, state._BuddyTeamSel, MCommandOrder::MOVE_ORDER_CMDORD);
    } else if (param == CRC("hot")) {
        HUDOrder::TeamMove(state._TeamSel, state._BuddyTeamSel, MCommandOrder::HOT_MOVE_ORDER_CMDORD);
    } else if (param == CRC("drag") || param == CRC("scout")) {
        HUDOrder::TeamMove(state._TeamSel, state._BuddyTeamSel, MCommandOrder::SPECIAL_ORDER_CMDORD);
    } else if (param == CRC("special")) {
        HUDOrder::TeamMove(state._TeamSel, state._BuddyTeamSel, MCommandOrder::SPECIAL_ACTION_CMDORD);
    } else if (param == CRC("group") && !players.IsSquadControls()) {
        HUDOrder::OpForMove(state._TeamSel, MCommandOrder::MOVE_ORDER_CMDORD);
    } else if (param == CRC("posse") && !players.IsSquadControls()) {
        CCore *pCore = CHUDCmd::Get()._pViewedCore;
        if (CRecruitment::HasPosse(pCore)) {
            ZeroVector3 pos = MovementCursor()._PresentLocationData._LogicalPos;
            HUDOrder::PosseOrder(pCore, false, &pos);
            CHUDDPad::Get().SetIndividualPosseHold(pCore, true);
            g_HUDStateMachine->SetDefaultState();
        }
    }
    CScoreManager::Get()._PlayerScoreArray[0]++;
    state._bLeaveCursorOpen = false;
    return false;
}

bool InputActionSelectTeamForMove(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
    CAITeam *pTeam = nullptr;
    const CFaction *pFaction = LocalFaction();
    if (!pFaction)
        return false;
    static const struct {
        const char *name;
        CRC CFaction::*group;
    } GROUPS[] = {{"US_A", &CFaction::_alphaGroup}, {"US_B", &CFaction::_bravoGroup}, {"US_C", &CFaction::_charlieGroup},
            {"US_D", &CFaction::_deltaGroup}};
    for (const auto &group : GROUPS)
        if (param == CRC(group.name)) {
            if (pFaction->*group.group == CRC(0))
                return false;
            SelectMoveTeam(CGroupManager::Get().FindTeamByGroup(pFaction->*group.group));
            return false;
        }
    static const char *const BUDDIES[] = {"BuddyTeamNone", "BuddyTeam1", "BuddyTeam2"};
    static const BuddyTeam BUDDY_TEAMS[] = {BUDDY_TEAM_NONE, BUDDY_TEAM_0, BUDDY_TEAM_1};
    for (int i = 0; i < 3; i++)
        if (param == CRC(BUDDIES[i])) {
            state._BuddyTeamSel = BUDDY_TEAMS[i];
            return false;
        }
    static const char *const INDIVIDUALS[] = {"OF_A", "OF_B", "OF_C", "OF_D"};
    for (int i = 0; i < 4; i++)
        if (param == CRC(INDIVIDUALS[i])) {
            const CCore *pCore = CHUDDPad::Get()._Individuals[i]._pCore;
            state._BuddyTeamSel = BUDDY_TEAM_NONE;
            SelectMoveTeam(pCore && pCore->_pActor ? pCore->_pActor->GetTeam() : nullptr);
            return false;
        }
    if (param == CRC("CURRENT")) {
        pTeam = g_HUD->GetTeamHandle().GetAITeam();
        state._BuddyTeamSel = BUDDY_TEAM_NONE;
    } else if (param == CRC("SELECTED")) {
        pTeam = state._TeamSel.GetAITeam();
        state._BuddyTeamSel = BUDDY_TEAM_NONE;
    } else if (param == CRC("CURRENT_BUDDY")) {
        pTeam = g_HUD->GetTeamHandle().GetAITeam();
        CCore *pCore = CHUDCmd::Get()._pViewedCore;
        state._BuddyTeamSel = pCore && pTeam->_bSplit && pTeam->_bBuddiesMoved
                ? static_cast<BuddyTeam>(pCore->GetAISoldier()->GetBuddyTeamIndex())
                : BUDDY_TEAM_NONE;
    }
    SelectMoveTeam(pTeam);
    return false;
}

bool InputActionTeamFireOrder(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = pCore ? pCore->GetAISoldier() : nullptr;
    CAITeam *pRoot = pSoldier && pSoldier->GetTeam() ? pSoldier->GetTeam()->GetRoot() : nullptr;
    if (param == CRC("buddyteam1")) {
        HUDOrder::BuddyTeamFireSector(0, false);
    } else if (param == CRC("buddyteam2")) {
        HUDOrder::BuddyTeamFireSector(1, false);
    } else if (param == CRC("suppress")) {
        HUDOrder::BuddyTeamFireSector(0, true);
    } else if (param == CRC("bothbuddies") && pRoot) {
        if (pRoot->GetSoldierCount(true) < 2) {
            HUDOrder::BuddyTeamFireSector(-1, false);
        } else {
            HUDOrder::BuddyTeamFireSector(0, false);
            HUDOrder::BuddyTeamFireSector(1, false);
        }
    } else if (param == CRC("team") && pSoldier) {
        const bool bBuddy = !(pRoot && pRoot->GetSoldierCount(true) < 2) && pRoot->IsFullySplit();
        HUDOrder::BuddyTeamFireSector(bBuddy ? pSoldier->GetBuddyTeamIndex() : -1, false);
    }
    UIPlaySound(UI_CONFIRM_SOUND);
    return false;
}

bool InputActionSelectTeam(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    const CFaction *pFaction = LocalFaction();
    if (!pFaction)
        return true;
    CRC group = param == CRC("US_A") ? pFaction->_alphaGroup
            : param == CRC("US_B") ? pFaction->_bravoGroup
            : param == CRC("US_C") ? pFaction->_charlieGroup
            : param == CRC("US_D") ? pFaction->_deltaGroup
                                   : CRC(0);
    UIPlaySound(HUDFacade::PickTeamSwitch(group) ? UI_SELECT_SOUND : UI_DENY_SOUND);
    return true;
}

bool InputActionSelectBuddyTeam(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    UIPlaySound(HUDFacade::SwitchBuddyTeam() ? UI_SELECT_SOUND : UI_DENY_SOUND);
    return false;
}

bool InputActionSetInputMap(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    g_HUD->SetHUDStateCaptureFocus(param);
    return false;
}

bool InputActionSetHUDState(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("Default"))
        g_HUDStateMachine->SetDefaultState();
    else
        g_HUDStateMachine->SetState(param, false);
    return true;
}

bool InputActionReplayPlayPause(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    return CReplayDisplay::Get().ReplayPlayPause(!CReplayManager::Get().IsPaused());
}

bool InputActionReplayCamera(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (g_CameraManager->_CameraStack[5] != CAMERA_ID_NONE) {
        g_CameraManager->_CameraStack[5] = CAMERA_ID_NONE;
        g_CameraManager->DetermineStackIndex();
        return false;
    }
    ZeroCamera *pCamera = ZeroVideo::GetVideo()->_pCamera;
    g_CameraManager->_CameraStack[5] = CAMERA_ID_REPLAY_FREE;
    g_CameraManager->DetermineStackIndex();
    g_CameraManager->_CameraReplayFree.SetWorldMatrix(pCamera->_WorldMtx);
    return false;
}

bool InputActionReplayChangeSpeed(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayManager &replay = CReplayManager::Get();
    replay.SetPlaybackSpeed(replay._lPlaybackSpeed < 2 ? 5 : 1);
    return false;
}

bool InputActionReplayOpenMenu(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float) {
    return false;
}

bool InputActionReplayViewNextSoldier(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayDisplay::Get().ViewNextSoldier();
    return false;
}

bool InputActionReplayToggleFullscreen(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (CReplayMenu *pMenu = CReplayDisplay::Get()._pBackgroundDisplay)
        pMenu->ToggleFullscreen();
    return false;
}

bool InputActionReplayPlay(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayManager &replay = CReplayManager::Get();
    if (!replay.CanEnterLevel())
        return false;
    if (replay._bWasPaused || replay._bLocked) {
        CSoundEngine::Get().Resume(CSoundEngine::CATEGORY_EFFECTS);
        CSoundEngine::Get().Resume(CSoundEngine::CATEGORY_SPEECH);
        replay._bPaused = false;
        replay.SetPlaybackSpeed(1);
        CReplayDisplay::Get()._bReplayPaused = false;
        CProfileManager::Get().SetLastPlayedL(CSettings::Get()._currentCampaign, CSettings::Get()._currentLevel, true);
    }
    replay._bEnteredGameFromReplay = true;
    replay.Stop(true);
    return false;
}

bool InputActionReplayPause(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayDisplay::Get().ReplayPlayPause(!CReplayManager::Get().IsPaused());
    return false;
}

bool InputActionReplayRestart(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayDisplay::Get()._bWantRestart = true;
    return false;
}

bool InputActionReplayZoom(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("in"))
        HUDFacade::RequestZoom(true, false);
    else if (param == CRC("out"))
        HUDFacade::RequestZoom(false, false);
    return false;
}

bool InputActionReplayJumpTimeOn(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    InputActionReplayChangeSpeed(PhysicalID, DeviceID, LogicalID, param, bAnalog, value);
    return false;
}

bool InputActionReplayJumpTimeOff(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float) {
    return false;
}

bool InputActionReplayQuit(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayDisplay &display = CReplayDisplay::Get();
    display._bWantQuitToShell = true;
    display._bHideDisplay = true;
    display._bUserQuit = true;
    return false;
}

bool InputActionReplayOpenRadar(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayDisplay::Get().OpenRadar();
    return false;
}

bool InputActionReplayCloseRadar(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CReplayDisplay::Get().CloseRadar();
    return false;
}

bool InputActionRadialMenu(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    OpenRadial(param, PhysicalID, DeviceID);
    return true;
}

bool InputActionRequestRecon(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float) {
    return false;
}

bool InputActionGPSZoom(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    HUDTeamData *pData = ViewedTeamData();
    if (pData && pData->_GPS._bGPSInitialized)
        pData->_GPS._DesiredZoomLevel = (bAnalog ? value : param == CRC("in") ? 1.0f : -1.0f) * 0.4f;
    return false;
}

bool InputActionGPSPan(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    HUDTeamData *pData = ViewedTeamData();
    if (pData && bAnalog)
        pData->_GPS.PanControl(param == CRC("X_AXIS") ? value : 0.0f, param == CRC("Y_AXIS") ? value : 0.0f);
    return false;
}

bool InputActionGrenadeThrow(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    HUDOrder::SoldierGrenade(CGrenadeCursor::Get()._GrenadeType);
    return false;
}

bool InputActionPrecisionFireShot(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    HUDCursorPrecisionFire &cursor = *g_HUDCursorPrecisionFire;
    if (cursor._State != HUD_PRECISION_STATE_LOCKED) {
        const CWeapon *pWeapon = CHUDCmd::Get()._pViewedCore ? HUDUtil::GetCurrentWeapon() : nullptr;
        if ((pWeapon && pWeapon->_pParams && pWeapon->_pParams->bPrecisionWait) ||
                cursor._State == HUD_PRECISION_STATE_SHOOTING) {
            UIPlaySound(UI_DENY_SOUND);
            return false;
        }
    }
    cursor._bHasFired = true;
    cursor._State = HUD_PRECISION_STATE_SHOOTING;
    HUDOrder::SoldierPrecisionFire(MSoldierPrecisionFire::FIRE);
    g_CameraManager->_CameraPrecisionFire._bProcessUpdates = false;
    return false;
}

bool InputActionSwitchTeam(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    const CFaction *pFaction = CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    if (pFaction && pFaction->_bUseSquadInterface) {
        OpenRadial("PickTeam", PhysicalID, DeviceID);
        return true;
    }
    if (g_HUDStateMachine->_pState->GetSuperstate() == HUD_SUPERSTATE_VEHICLE)
        g_HUDStateMachine->SetState(&g_HUDStateMachine->_HUDStateVehicleRadar, false);
    else
        g_HUDStateMachine->SetState(&g_HUDStateMachine->_HUDStateTeamRadar, false);
    return true;
}

bool InputActionFaceDirection(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    HUDOrder::TeamReorient();
    return false;
}

bool InputActionRadarChangeMode(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_PERMANENT)
        return false;
    if (g_HUDRadar->_Mode == HUD_RADAR_MODE_TEAM_SWITCH) {
        g_HUDRadar->_Mode = HUD_RADAR_MODE_SPAWN_POINTS;
        g_HUD->SetHUDStateCaptureFocus(CRC("SPAWN_COMMON"));
        g_HUDRadar->UpdateCachedValues();
        g_HUDRadar->SelectInitialSpawnPoint();
    } else if (g_HUDRadar->_Mode == HUD_RADAR_MODE_SPAWN_POINTS) {
        g_HUDRadar->_Mode = HUD_RADAR_MODE_TEAM_SWITCH;
        g_HUD->SetHUDStateCaptureFocus(CRC("RADAR_COMMON"));
        g_InputSysManager->_LogicalDigital._pData[RADAR_SELECT]._bLogical = true;
    }
    return false;
}

bool InputActionRadarChangeFaction(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CPlayerManager &players = CPlayerManager::Get();
    CFactionManager &factions = CFactionManager::Get();
    const CFaction *pCurrent = factions.GetFaction(*players._spectatorFactionCRC);
    CFaction *pNext = nullptr;
    bool bFound = false;
    for (auto it = factions._factionList.GetHead(); it.GetNode(); ++it) {
        if (!pNext || bFound)
            pNext = *it;
        if (bFound)
            break;
        bFound = *it == pCurrent;
    }
    if (pNext) {
        *players._spectatorFactionCRC = pNext->_crcFactionName;
        players.UpdateSpectatorControlList();
    }
    return false;
}

bool InputActionReplayRadarSelect(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (!CanSelectOnRadar(param))
        return false;
    if (param == CRC("click")) {
        g_HUDRadar->ClickSelection();
        return false;
    }
    if (g_HUDRadar->_Mode == HUD_RADAR_MODE_TEAM_SWITCH)
        HUDFacade::DoSwitch();
    else if (g_HUDRadar->_Mode == HUD_RADAR_MODE_SPAWN_POINTS)
        g_HUDRadar->SpawnSelectedCharacter();
    CReplayDisplay::Get().CloseRadar();
    return false;
}

bool InputActionRadarSelect(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (!CanSelectOnRadar(param))
        return false;
    if (param == CRC("click")) {
        // The map a finger opened stays open: a tap on a unit is the choice, and the button goes up behind it
        if (g_HUDRadar->ClickSelection() && g_HUDRadar->_Mode == HUD_RADAR_MODE_TEAM_SWITCH && mission_touch::IsActive())
            mission_touch::Get().CloseMap();
        return false;
    }
    if (g_HUDRadar->_Mode == HUD_RADAR_MODE_TEAM_SWITCH) {
        HUDFacade::DoSwitch();
    } else if (g_HUDRadar->_Mode == HUD_RADAR_MODE_SPAWN_POINTS && !g_HUDRadar->SpawnSelectedCharacter()) {
        g_HUDRadar->_bBlockSpawn = true;
        g_HUDRadar->_fBlockSpawnTimer = 2.0f;
        UIPlaySound(UI_DENY_SOUND);
        return false;
    }
    g_HUDStateMachine->SetDefaultState();
    return false;
}

bool InputActionRadarSelectCharacter(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("left"))
        g_HUDRadar->SelectSpawnCharacter(-1);
    else if (param == CRC("right"))
        g_HUDRadar->SelectSpawnCharacter(1);
    return false;
}

bool InputActionRadarZoom(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("in"))
        g_HUDRadar->_bZoom = true;
    else if (param == CRC("out"))
        g_HUDRadar->_bZoom = false;
    return false;
}

bool InputActionRadarZoomAnalog(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (value != 0.0f)
        g_HUDRadar->_bZoom = value > 0.0f;
    return false;
}

bool InputActionCameraAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == GetAxis(true))
        g_CameraManager->_inputX = value;
    else if (param == GetAxis(false))
        g_CameraManager->_inputY = IsMouse(DeviceID) ? value * mission_mouse::CameraTiltSign() : value;
    return false;
}

bool InputActionRadarAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (value == 0.0f)
        return false;
    if (param == CRC("X_AXIS"))
        g_HUDRadar->_inputX = value;
    else if (param == CRC("Y_AXIS"))
        g_HUDRadar->_inputY = value;
    else if (param == CRC("NEG_Y_AXIS"))
        g_HUDRadar->_inputY = -value;
    return false;
}

bool InputActionTargetCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("X_AXIS"))
        CTargetCursor::Get().HandleStickAxes(value, 0.0f, ZeroTime::GetVisTime()._fCurrentStep);
    else if (param == CRC("Y_AXIS"))
        CTargetCursor::Get().HandleStickAxes(0.0f, value, ZeroTime::GetVisTime()._fCurrentStep);
    return false;
}

bool InputActionMoveCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("X_AXIS"))
        MovementCursor()._axisInputX = value;
    else if (param == CRC("Y_AXIS"))
        MovementCursor()._axisInputY = value;
    return false;
}

bool InputActionGrenadeCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("X_AXIS"))
        CGrenadeCursor::Get().HandleStickAxes(param, value, 0.0f, ZeroTime::GetVisTime()._fCurrentStep);
    else if (param == CRC("Y_AXIS"))
        CGrenadeCursor::Get().HandleStickAxes(param, 0.0f, value, ZeroTime::GetVisTime()._fCurrentStep);
    else if (param == CRC("XMOUSE"))
        CGrenadeCursor::Get().HandleMouseAxes(param, value, 0.0f, ZeroTime::GetVisTime()._fCurrentStep);
    else if (param == CRC("YMOUSE"))
        CGrenadeCursor::Get().HandleMouseAxes(param, 0.0f, value, ZeroTime::GetVisTime()._fCurrentStep);
    return false;
}

bool InputActionGrenadeCursorSecondaryAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("X_AXIS"))
        CGrenadeCursor::Get().HandleStickAxes(param, value, 0.0f, ZeroTime::GetVisTime()._fCurrentStep);
    else if (param == CRC("W_AXIS"))
        CGrenadeCursor::Get().HandleStickAxes(param, 0.0f, value, ZeroTime::GetVisTime()._fCurrentStep);
    else if (param == CRC("WMOUSE"))
        CGrenadeCursor::Get().HandleMouseAxes(param, 0.0f, -value, ZeroTime::GetVisTime()._fCurrentStep);
    return false;
}

bool InputActionGrenadeCursorToggleAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CGrenadeCursor &cursor = CGrenadeCursor::Get();
    cursor._bToggleAxis = !cursor._bToggleAxis;
    return false;
}

bool InputActionPrecisionCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (g_HUDCursorPrecisionFire->_State == HUD_PRECISION_STATE_SHOOTING)
        return false;
    const float dt = ZeroTime::GetVisTime()._fCurrentStep;
    if (param == CRC("X_AXIS"))
        g_HUDCursorPrecisionFire->HandleStickAxes(value, 0.0f, dt);
    else if (param == CRC("Y_AXIS"))
        g_HUDCursorPrecisionFire->HandleStickAxes(0.0f, value, dt);
    else if (param == CRC("XMOUSE"))
        g_HUDCursorPrecisionFire->HandleMouseAxes(value, 0.0f, dt);
    else if (param == CRC("YMOUSE"))
        g_HUDCursorPrecisionFire->HandleMouseAxes(0.0f, value, dt);
    return false;
}

bool InputActionVehicleMoveCursorAxis(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("X_AXIS"))
        g_HUDCursorVehicleMove->_AxisInputX = value;
    else if (param == CRC("Y_AXIS"))
        g_HUDCursorVehicleMove->_AxisInputY = value;
    return false;
}

bool InputActionRadarSwitchTeam(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (g_HUDRadar->_Mode == HUD_RADAR_MODE_TEAM_SWITCH)
        HUDFacade::DoSwitch();
    return false;
}

bool InputActionCancelOrder(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (LivingVehicle(pCore))
        CNetCommands::Get().SendVehicleCancel(pCore->_cCoreName);
    else if (g_HUD->IsTeamInterruptible() && g_HUD->IsTeamFlag(HUD_TEAM_FLAG_BUSY))
        HUDOrder::TeamCancel();
    else
        CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_CANNOTOBEY);
    return false;
}

bool InputActionTakeCover(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (g_HUD->IsTeamInterruptible())
        HUDOrder::TeamTakeCover();
    else
        CHUDCmd::Get().PlayUIDenyVO(VOMACROEVENT_CANNOTOBEY);
    return false;
}

bool InputActionSelectDPadDirection(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CHUDDPad &dpad = CHUDDPad::Get();
    CPlayerManager &players = CPlayerManager::Get();
    if (dpad._bSelectLocked)
        return false;
    if (!CHUDCmd::Get()._pViewedCore) {
        const CFaction *pFaction = CFactionManager::Get().GetFaction(players.GetLocalPlayer()->_cFactionName);
        if (pFaction && pFaction->_bUseSquadInterface)
            return false;
    }
    static const struct {
        const char *name;
        CAISoldier::TRole role;
        int individual;
    } DIRECTIONS[] = {{"up", CAISoldier::ROLE_TEAMLEADER, 0}, {"down", CAISoldier::ROLE_RIFLEMAN, 2},
            {"left", CAISoldier::ROLE_GRENADIER, 3}, {"right", CAISoldier::ROLE_AUTORIFLEMAN, 1}};
    for (const auto &direction : DIRECTIONS) {
        if (param != CRC(direction.name))
            continue;
        if (players.IsSquadControls()) {
            HUDFacade::SetRole(direction.role);
            return true;
        }
        CCore *pCore = dpad._Individuals[direction.individual]._pCore;
        if (!pCore || !pCore->_pActor || pCore->_pActor->IsOut())
            return true;
        if (CAITeam *pTeam = pCore->_pActor->GetTeam()) {
            g_HUD->SetTeam(pTeam, true, false);
        } else {
            CHUDCmd::Get().SetViewedCore(pCore, false, true, true, false);
            dpad.SetSelectedIndividual(pCore, true);
        }
        break;
    }
    return true;
}

bool InputActionSelectGrenadeType(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("frag"))
        CGrenadeCursor::Get().SetSelectedGrenade(GRENADE_FRAG);
    else if (param == CRC("smoke"))
        CGrenadeCursor::Get().SetSelectedGrenade(GRENADE_SMOKE);
    return false;
}

bool InputActionCameraZoom(int PhysicalID, int DeviceID, int LogicalID, CRC, bool, float) {
    return false;
}

bool InputActionCameraZoomAnalog(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (value > 0.2f) {
        CHUDCmd::Get()._bStickyZoom = true;
        HUDFacade::RequestZoom(true, false);
    } else if (value < -0.2f) {
        CHUDCmd::Get()._bStickyZoom = false;
        HUDFacade::RequestZoom(false, false);
    }
    return false;
}

bool InputActionVehicleMoveOrder(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (!LivingVehicle(pCore)) {
        UIPlaySound(UI_DENY_SOUND);
        return false;
    }
    CNetCommands::Get().SendVehicleMove(pCore->_cCoreName, g_HUDCursorVehicleMove->_PresentLocationData._WorldPos);
    CScoreManager::Get()._PlayerScoreArray[0]++;
    return false;
}

bool InputActionSendPing(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (!CNetState::Get().IsMultiplayer())
        return false;
    CAITeam *pTeam = ViewedTeam();
    if (!pTeam)
        return false;
    ZeroVector3 pos;
    if (ViewedVehicle() && g_HUDCursorVehicleMove->_bAtValidPos)
        pos = g_HUDCursorVehicleMove->_PresentLocationData._WorldPos;
    else if (ViewedSoldier() && MovementCursor()._bAtValidPos)
        pos = MovementCursor()._PresentLocationData._LogicalPos;
    else
        return true;
    pos.y += TUNE_PING_VERT_OFFSET;
    CNetCommands::Get().SendPing(pTeam, 0, pos);
    return true;
}

bool InputActionVehicleFireOrder(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    CVehicle *pVehicle = LivingVehicle(pCore);
    if (!pVehicle) {
        UIPlaySound(UI_DENY_SOUND);
        return false;
    }
    CNetCommands &commands = CNetCommands::Get();
    const float now = ZeroTime::GetSimTime()._fCurrentTime;
    if (param == CRC("precision")) {
        HUDCursorPrecisionFire &cursor = *g_HUDCursorPrecisionFire;
        if (cursor._State == HUD_PRECISION_STATE_SHOOTING ||
                now <= pCore->GetVehicle()->_fCannonShotTime + CVehicle::CANNON_SHOT_TIME) {
            UIPlaySound(UI_DENY_SOUND);
            return false;
        }
        cursor._State = HUD_PRECISION_STATE_SHOOTING;
        const float cosine = HUDUtil::CalcCosFromTan(cursor.GetTargetConeTan());
        commands.SendVehicleFire(pCore->_cCoreName, g_CameraManager->_CameraPrecisionFire._WorldMat.posit___,
                cursor.CalcDirection(), cosine, WEAPON_CANNON);
        g_CameraManager->_CameraPrecisionFire._bProcessUpdates = false;
        return false;
    }
    const bool bSmoke = param == CRC("smoke");
    if (bSmoke && now <= pCore->GetVehicle()->_fSmokeShotTime + CVehicle::SMOKE_SHOT_TIME) {
        UIPlaySound(UI_DENY_SOUND);
        return false;
    }
    const CTargetCursor &cursor = CTargetCursor::Get();
    commands.SendVehicleFire(pCore->_cCoreName, cursor._Pos, cursor._TargetBoxInfo._Center,
            cursor._TargetBoxInfo._CosOfAngle, bSmoke ? WEAPON_SMOKE : WEAPON_MACHINEGUN);
    return false;
}

bool InputActionRadialSelect(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (!g_HUDRadialMenu->_bMonitorButton)
        g_HUDRadialMenu->ExecuteRadialActionList(param, PhysicalID, DeviceID, LogicalID);
    return false;
}

bool InputActionRadialCancel(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    RadialPrototype *pPrototype = g_HUDRadialMenu->_Prototype;
    if (pPrototype->_pCancelCB)
        pPrototype->_pCancelCB(pPrototype);
    return false;
}

bool InputActionRadialToggle(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    RadialPrototype *pPrototype = HUDRadialPrototypeManager::Get().GetPrototype(g_HUDRadialMenu->_Prototype->_ToggleRadial);
    if (pPrototype) {
        g_HUDRadialMenu->_Prototype = pPrototype;
        g_HUDRadialMenu->Reset();
        g_HUDRadialMenu->Enter();
    }
    return false;
}

bool InputActionRadialSelectDirection(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    if (param == CRC("up"))
        g_HUDRadialMenu->UserSelectDir(HUDRadialMenu::DIR_UP);
    else if (param == CRC("down"))
        g_HUDRadialMenu->UserSelectDir(HUDRadialMenu::DIR_DOWN);
    else if (param == CRC("left"))
        g_HUDRadialMenu->UserSelectDir(HUDRadialMenu::DIR_LEFT);
    else if (param == CRC("right"))
        g_HUDRadialMenu->UserSelectDir(HUDRadialMenu::DIR_RIGHT);
    else if (param == CRC("center"))
        g_HUDRadialMenu->UserSelectDir(HUDRadialMenu::DIR_CENTER);
    return false;
}

bool InputActionClearButtonStatus(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    for (InputCaptureListNode *pItem = g_InputSysManager->_PrimaryCaptureQueue._CaptureList._pNext;
            pItem && pItem->_pCapture && pItem->_pCapture->_pInputMap; pItem = pItem->_pNext)
        for (InputMap *pMap = pItem->_pCapture->_pInputMap; pMap; pMap = pMap->_pNextMap)
            for (unsigned int i = 0; i < pMap->_DigitalMap._Size; i++) {
                InputMapDigitalItem &item = pMap->_DigitalMap._pData[i];
                if (item._PhysicalID != PhysicalID || item._DeviceIndex != DeviceID)
                    continue;
                item._bWaitForClear = false;
                item._bPrevLogical = item._bLogical = item._bPhysical = true;
            }
    return true;
}

bool InputActionSplitTeam(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CAITeam *pTeam = g_HUD->GetTeamHandle().GetAITeam();
    if (pTeam->_bSplit && pTeam->_bBuddiesMoved) {
        HUDFacade::SwitchBuddyTeam();
    } else if (ViewedSoldier()) {
        HUDStateTeamMovementCursor &state = g_HUDStateMachine->_HUDStateTeamMovementCursor;
        HUDOrder::SplitRegroupTeam(true);
        state._TeamSel = pTeam->FindHandle();
        state._BuddyTeamSel = static_cast<BuddyTeam>(ViewedSoldier()->GetBuddyTeamIndex());
    }
    return false;
}

bool InputActionRegroupTeam(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CAITeam *pTeam = g_HUD->GetTeamHandle().GetAITeam();
    if (pTeam->_bSplit) {
        HUDOrder::SplitRegroupTeam(false);
        g_HUDStateMachine->_HUDStateTeamMovementCursor._BuddyTeamSel = BUDDY_TEAM_NONE;
        g_HUDStateMachine->_HUDStateTeamMovementCursor._TeamSel = pTeam->FindHandle();
    }
    return false;
}

bool InputActionForceReload(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CAISoldier *pSoldier = ViewedSoldier();
    CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
    if (pTeam && !pTeam->IsBusySpawnActionsDeep())
        CNetCommands::Get().SendTeamReload(pTeam->_Label);
    return false;
}

bool InputActionOpenCursorAtSoldier(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    *g_bOpenCursorAtSoldier = true;
    *g_bCursorWaitUntilDownReleased = true;
    g_HUDStateMachine->SetState(&g_HUDStateMachine->_HUDStateTeamMovementCursor, false);
    *g_bOpenCursorAtSoldier = false;
    return false;
}

bool InputActionToggleInGroup(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CCore *pCore = CHUDCmd::Get()._pViewedCore;
    if (ViewedSoldier())
        CHUDDPad::Get().ToggleInGroup(pCore);
    return false;
}

bool InputActionTogglePosseOrder(int PhysicalID, int DeviceID, int LogicalID, CRC param, bool bAnalog, float value) {
    CHUDCmd &cmd = CHUDCmd::Get();
    cmd.TogglePosseOrder(cmd._pViewedCore);
    return false;
}

InputCallbackManager::InputCallbackManager() {
}

RegisterInputCallback::RegisterInputCallback() {
}

bool (*InputCallback::GetTestActionCB())() {
    return _eType == eInputCallbackTestActionCB ? reinterpret_cast<bool (*)()>(_pPtr) : nullptr;  // inlined
}

InputCallbackManager::~InputCallbackManager() {
}

}  // namespace fswth

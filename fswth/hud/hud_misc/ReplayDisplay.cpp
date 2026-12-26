#include "fswth/hud/hud_misc/ReplayDisplay.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/input/InputCallbackManager.h"
#include "fswth/input/InputSysDefs.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/objects/soldiers/human_parts.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/debugmenu/CReplayMenu.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/UIIcon.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth {

CReplayDisplay::CReplayDisplay()
    : _FreezeCountdown(0), _pIndicator{}, _thickNess(0.0f), _nextJump(-1), _pViewedCore(nullptr),
      _pBackgroundDisplay(nullptr), _bXAICamera(false), _bActive(false), _bWantQuitToShell(false),
      _bWantRestart(false), _bRadarOpen(false), _bReplayPaused(false), _bHideDisplay(false), _bUserQuit(false) {}

void CReplayDisplay::Setup() {
    _pIndicator[0] = new CUIIcon(CRC("ind_1"));
    _pIndicator[1] = new CUIIcon(CRC("ind_2"));
    _pIndicator[2] = new CUIIcon(CRC("ind_pause"));
    for (int i = 0; i < 3; i++)
        _pIndicator[i]->SetFlags(CUIIcon::DISPLAY_ACTUAL_SIZE_UICFLG | CUIIcon::CENTER_HORIZ_UICFLG |
                CUIIcon::CENTER_VERT_UICFLG);
    _nextJump = -1;
    _bXAICamera = false;
    _FreezeCountdown = 0;
    g_InputSysManager->SetupCapture(_InputCapture, CRC("REPLAY_DISPLAY"), InputDigitalEventCallback, nullptr,
            InputAnalogEventCallback);
    _pViewedCore = nullptr;
    _pBackgroundDisplay = new CReplayMenu;
    _bWantQuitToShell = false;
    _bWantRestart = false;
    _bRadarOpen = false;
    _bReplayPaused = false;
    _bHideDisplay = false;
    _bUserQuit = false;
}

void CReplayDisplay::SetupInput() {
    g_InputSysManager->_PrimaryCaptureQueue.SetFocus(&_InputCapture);
}

void CReplayDisplay::Cleanup() {
    for (int i = 0; i < 3; i++) {
        delete _pIndicator[i];
        _pIndicator[i] = nullptr;
    }
    delete _pBackgroundDisplay;
    _pBackgroundDisplay = nullptr;
    _bWantQuitToShell = false;
    _bWantRestart = false;
    _bRadarOpen = false;
    _bReplayPaused = false;
    _bHideDisplay = false;
    _bUserQuit = false;
}

void CReplayDisplay::SetActiveState(bool bActive) {
    _bActive = bActive;
}

void CReplayDisplay::Update(float dt) {
    _pBackgroundDisplay->Update(dt);
}

void CReplayDisplay::Submit(ZeroCamera *) {
    CReplayManager &replay = CReplayManager::Get();
    if ((s_UIOpt >> 9 & 1) || _bRadarOpen || _bHideDisplay || !replay._pPlaybackData)
        return;
    _pBackgroundDisplay->Render(ZeroVideo::GetVideo()->_pCamera, GetIdentityMatrix());
    _startPos.x = 100.0f;
    _startPos.y = 390.0f;
    _endPos.x = 540.0f;
    _endPos.y = 390.0f;
    _nextJump = -1;
    _thickNess = 3.0f;
    int state = 0;
    if (replay.IsPaused() || _FreezeCountdown > 0)
        state = 2;
    else if (replay._lPlaybackSpeed > 1)
        state = 1;
    const auto now = static_cast<uint32_t>(ZeroTime::GetSimTime()._lCurrentTime);
    const float fElapsed = static_cast<float>(now - replay._lPlaybackStart);
    float fTotal = static_cast<float>(static_cast<int32_t>(replay._lPlaybackTime - replay._lPlaybackStart));
    if (fTotal <= 0.0f)
        fTotal = 1.0f;
    const ZeroVector3 pos = _pBackgroundDisplay->GetSliderPos(std::min(fElapsed, fTotal) / fTotal);
    const float height = _pBackgroundDisplay->GetSliderHeight() * 0.75f;
    CUIIcon *pIcon = _pIndicator[state];
    pIcon->SetDimensions(height + height, height);
    pIcon->SetPos(pos.x * (1.0f / 640.0f), (pos.y - height * 0.3f) * (1.0f / 480.0f));
    pIcon->Submit(ZeroVideo::GetVideo()->_pCamera);
}

void CReplayDisplay::InputDigitalEventCallback(InputEventDigital &Event) {
    const InputLogicalDigital &item = Event._pCapture->_LogicalDigital[Event._DigitalID];
    if (Event._Type & item._Event) {
        bool (*pTest)() = InputCallbackManager::Get().GetTestActionCB(item._Action);
        if (pTest && pTest() && g_LogicalDigitalIDMap[Event._DigitalID]._fn)
            Event._bChanged = g_LogicalDigitalIDMap[Event._DigitalID]._fn(Event._PhysicalID, Event._DeviceID,
                    Event._DigitalID, item._Param, false, 0.0f);
    }
    if (!(Event._Type & INPUT_EVENT_DIGITAL_DOWN))
        return;
    if (Event._DigitalID == 0x54)
        CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_PAUSE_MENU;
    else if (Event._DigitalID == 0x55 && g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE)
        CHUDCmd::Get().RequestReportingMode();
}

void CReplayDisplay::InputAnalogEventCallback(InputEventAnalog &Event) {
    const InputLogicalAnalog &item = Event._pCapture->_LogicalAnalog[Event._AnalogID];
    const float value = static_cast<float>(item._Value) * mission_mouse::AxisScale(Event._DeviceID);
    bool (*pTest)() = InputCallbackManager::Get().GetTestActionCB(item._Action);
    if (pTest && pTest() && g_LogicalAnalogIDMap[Event._AnalogID]._fn)
        g_LogicalAnalogIDMap[Event._AnalogID]._fn(Event._PhysicalID, Event._DeviceID, Event._AnalogID, item._Param,
                true, value);
}

void CReplayDisplay::ViewNextSoldier() {
    ZeroList<CCore *> cores;
    for (auto *pPlayer = CPlayerManager::Get()._PlayerList.GetFirst(); pPlayer; pPlayer = pPlayer->GetNext()) {
        if (!pPlayer->info->_bInGame)
            continue;
        for (auto *pNode = pPlayer->info->_controlledCoreList.GetFirst(); pNode; pNode = pNode->GetNext()) {
            CCore *pCore = pNode->info;
            if ((pCore->GetAISoldier() && pCore->GetAISoldier()->GetTeam()) || pCore->GetAIVehicle())
                cores.Append(pCore);
        }
    }
    if (cores.GetCount() <= 1)
        return;
    CCore *pNext = cores.GetFirst()->info;
    if (CCore *const pViewed = CHUDCmd::Get()._pViewedCore) {
        for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->GetNext())
            if (pNode->info == pViewed && pNode->GetNext())
                pNext = pNode->GetNext()->info;
    }
    CHUDCmd::Get().SetViewedCore(pNext, false, true, true, false);
    _pViewedCore = pNext;
}

void CReplayDisplay::ToggleFullscreen() {
    _pBackgroundDisplay->ToggleFullscreen();
}

void CReplayDisplay::Restart() {
    _bWantRestart = true;
}

void CReplayDisplay::JumpTime_On() {
    CReplayManager::Get().SetPlaybackSpeed(8);
}

void CReplayDisplay::JumpTime_Off() {
    CReplayManager::Get().SetPlaybackSpeed(1);
}

void CReplayDisplay::Quit(bool flag, bool bUserQuit) {
    _bWantQuitToShell = flag;
    _bHideDisplay = flag;
    _bUserQuit = bUserQuit;
}

void CReplayDisplay::OpenRadar() {
    g_HUDRadar->SetEnable(true);
    CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_RADAR_MENU;
    g_HUD->SetHUDStateCaptureFocus(CRC("REPLAY_RADAR"));
    _bRadarOpen = true;
}

void CReplayDisplay::CloseRadar() {
    CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_NONE;
    g_HUDRadar->SetEnable(false);
    _bRadarOpen = false;
    g_InputSysManager->_PrimaryCaptureQueue.SetFocus(&_InputCapture);
}

bool CReplayDisplay::ReplayPlayPause(bool pause) {
    CSoundEngine &sound = CSoundEngine::Get();
    CReplayManager &replay = CReplayManager::Get();
    if (pause) {
        sound.Pause(CSoundEngine::CATEGORY_EFFECTS);
        sound.Pause(CSoundEngine::CATEGORY_SPEECH);
        replay._bPaused = true;
    } else {
        sound.Resume(CSoundEngine::CATEGORY_EFFECTS);
        sound.Resume(CSoundEngine::CATEGORY_SPEECH);
        replay._bPaused = false;
        replay.SetPlaybackSpeed(1);
    }
    _bReplayPaused = pause;
    return false;
}

void CReplayDisplay::SetFreezeCountdown(int value) {
    _FreezeCountdown = value;  // inlined
}

void CReplayDisplay::SetUserQuit(bool value) {
    _bUserQuit = value;  // inlined
}

bool CReplayDisplay::GetUserQuit() {
    return _bUserQuit;  // inlined
}

bool CReplayDisplay::WantQuitToShell() {
    return _bWantQuitToShell;  // inlined
}

bool CReplayDisplay::WantRestart() {
    return _bWantRestart;  // inlined
}

void CReplayDisplay::Pause() {
    UNPORTED("CReplayDisplay::Pause");  // inlined
}

bool CReplayDisplay::IsRadarOpen() {
    return _bRadarOpen;  // inlined
}

bool CReplayDisplay::IsReplayPaused() {
    return _bReplayPaused;  // inlined
}

void CReplayDisplay::SetReplayPaused(bool value) {
    _bReplayPaused = value;  // inlined
}

CReplayDisplay &CReplayDisplay::Get() {
    static CReplayDisplay singleton;
    return singleton;
}

bool CReplayDisplay::IsActive() {
    return _bActive;
}

CReplayDisplay::~CReplayDisplay() {
    Cleanup();
}

}  // namespace fswth

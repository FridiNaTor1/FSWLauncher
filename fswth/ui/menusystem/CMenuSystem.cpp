#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/NewsTicker.h"
#include "fswth/ui/menusystem/PortMenus.h"

#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/input/InputCallbackManager.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/controls/CUILineControl.h"
#include "fswth/libraries/menu/controls/CUITexture.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/menu/menu/CUIMenu.h"
#include "fswth/libraries/menu/menu/CUIMenuItemList.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/prompts.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/ui/UIMouseCursor.h"
#include "fswth/ui/manager/CBattleDrillsManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUIRecentPlayerManager.h"
#include "fswth/ui/manager/CUIScoreManager.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CShellHandler.h"
#include "fswth/ui/menusystem/CStateUpdate.h"
#include "fswth/ui/menusystem/MissionShells.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/video/Decoder.h"

namespace fswth {

InputKeyCapture CMenuSystem::_InputKeyCapture;
local_players::PerShell<CMenuSystem *> CMenuSystem::_pMenuSystem;
bool CMenuSystem::_bBkgdIsAnimating;
bool g_bShowSafeAreaOutline;
static const float ratioHDTV = 16.0f / 9.0f;

static void ResumeMission() {
    MissionHandler &mission = MissionHandler::Get();
    if (!mission._bPaused)
        return;
    mission._bPaused = false;
    CSoundEngine::Get().Resume(CSoundEngine::CATEGORY_SPEECH);
    CSoundEngine::Get().Resume(CSoundEngine::CATEGORY_EFFECTS);
    CReplayManager::Get()._bPaused = CReplayDisplay::Get()._bReplayPaused;
}

static void PauseMission() {
    if (!CNetState::Get().IsShared())
        MissionHandler::Get().Pause(true);
}

static void CloseBlackImages() {
    if (g_BackGround->BlackImage1)
        g_BackGround->BlackImage1->SetHeight(0.0f);
    if (g_BackGround->BlackImage2)
        g_BackGround->BlackImage2->SetHeight(0.0f);
}

CMenuSystem &CMenuSystem::Get() {
    return **_pMenuSystem;
}

void CMenuSystem::Init() {
    if (*_pMenuSystem)
        Cleanup();
    *_pMenuSystem = new CMenuSystem;
    CBackGroundUI::Init();
    CUIMenuManager::Init();
    CUIInputSystem::Init();
    g_battledrillsManager.Cleanup();
    g_battledrillsManager.Read();
    Get().SetupCaptures();
    _InputKeyCapture._pKeyEventCallback = HandleKeyEvent;
}

// With the current player's devices
void CMenuSystem::SetupCaptures() {
    g_InputSysManager->SetupCapture(_InputCapture, CRC("MENU_COMMON"), InputDigitalEventCallback, nullptr, nullptr);
    g_InputSysManager->SetupCapture(_AttractModeCapture, CRC("ATTRACT"), nullptr, nullptr, nullptr);
}

void CMenuSystem::ReleaseCaptures() {
    g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&_AttractModeCapture);
    g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&_InputCapture);
}

void CMenuSystem::CleanupShell() {
    delete *_pMenuSystem;
    *_pMenuSystem = nullptr;
    CBackGroundUI::Cleanup();
    CUIMenuManager::Cleanup();
}

void CMenuSystem::Cleanup() {
    CleanupShell();
    CUITexture::Cleanup();
    CUIControl::CleanZDisableMaterial();
    g_battledrillsManager.Cleanup();
    g_ScoreManager.CleanUp();
}

void CMenuSystem::LaunchMenu(CRC menuName) {
    _bMenuValid = false;
    if (!g_pShellHandler.IsShellRunning()) {
        if (!globals._bVideoDone) {
            globals._video.Cleanup();
            globals._bVideoDone = true;
            globals._videoFrameCount = 0;
            ActivateInGameShell(false, true);
        }
        if (!g_pShellHandler.IsShellRunning() && !_bShellActive && CNetState::Get().GetState() == NETSTATE_MPLOSTHOST) {
            _MenuRequest = REQUEST_NETWORKCABLELOST_MENU;
            ActivateInGameShell(true, true);
        }
    }
    if (CNetState::Get().GetState() != _menuState && g_bLoadingBar)
        StopLoadingBar();
    if (menuName == CRC() || !CUIMenuManager::Get().LaunchMenu(menuName))
        return;
    _bMenuValid = true;
    _menuState = CNetState::Get().GetState();
    PostProcess();
    if (CUIMenuManager::Get().GetTopMenu())
        CUIMenuManager::Get().Update(0);
    PostProcess();
    CUIInputSystem::Get().ClearEvents();
}

void CMenuSystem::CleanLastMenu() {
    if (g_bLoadingBar)
        StopLoadingBar();
}

void CMenuSystem::Update(int dt) {
    if (!_bShellActive && !_bIsInGame) {
        CBackGroundUI::Update(static_cast<unsigned int>(dt));
        return;
    }
    if (!_bBkgdIsAnimating && !_Early.empty()) {  // one a step, as fingers do
        CUIInputSystem::Get().SetEvent(_Early.front());
        _Early.erase(_Early.begin());
    }
    CUIMenuManager &menus = CUIMenuManager::Get();
    CStateUpdate::Get().Update(menus.GetTopMenu());
    if (!local_players::CurrentShell()) {
        CUIPlayerManager &players = CUIPlayerManager::Get();
        players._bUpdate = CNetState::Get().IsMultiplayer();
        players.Update();
        if (!CNetService::Get().IsLoggedIn())
            CUIRecentPlayerManager::Get()._playerCount = 0;
    }
    if (_bMenuValid && menus.GetTopMenu())
        menus.Update(static_cast<unsigned int>(dt));
    PostProcess();
    CUIInputSystem::Get().ClearEvents();
    CBackGroundUI::Update(static_cast<unsigned int>(dt));
}

void CMenuSystem::Render(ZeroCamera *pCam) {
    const prompts::InMenu buttons;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->OverrideState(ZERO_RENDERSTATE_ZENABLE, 0);
    _bBkgdIsAnimating = false;
    const bool drawn = CBackGroundUI::Render(pCam);
    if (_bMenuValid && _bShellActive) {
        _bBkgdIsAnimating = !drawn;
        if (drawn)
            CUIMenuManager::Get().Render(pCam);
        news_ticker::Render();
    }
    pVideo->ClearOverride(ZERO_RENDERSTATE_ZENABLE);
}

void CMenuSystem::RenderSafeArea(ZeroCamera *pCam) {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const float width = static_cast<float>(pVideo->_Width), height = static_cast<float>(pVideo->_Height);
    const bool hdtv = !pVideo->_pCamera || pVideo->_pCamera->GetAspectRatio() >= ratioHDTV;
    const float part = hdtv ? 0.9f : 0.85f;
    const float left = (1.0f - part) * width * 0.5f, top = (1.0f - part) * height * 0.5f;
    ZeroVector3 corners[4] = {ZeroVector3(left, top, 0.0f), ZeroVector3(part * width + left, top, 0.0f),
            ZeroVector3(part * width + left, part * height + top, 0.0f), ZeroVector3(left, part * height + top, 0.0f)};
    const ZeroMatrix matrix = GetIdentityMatrix();
    pVideo->SetMatrices(&matrix, 1);
    CUILineControl line;
    const ZeroColor color(0xff, 0xff, 0xff, 0xff);
    for (int i = 0; i < 4; i++)
        line.DrawMyLine(pCam, color, corners[i], corners[(i + 1) & 3], 1);
}

void CMenuSystem::LoadMenus(const char *filename) {
    ZeroFile file(filename, "rb");
    CUIMenuManager::Get().LoadControls(&file);
    AddPortMenus();
    globals._bLoadingDone = true;
}

void CMenuSystem::ActivateInGameShell(bool bActivate, bool bGrabInput) {
    if (bActivate && bGrabInput && g_HUDRadialMenu->_bEnabled && g_HUDRadialMenu->_Prototype->_pCancelCB)
        g_HUDRadialMenu->_Prototype->_pCancelCB(g_HUDRadialMenu->_Prototype);
    CUIMenuManager::Get().ClearMenuStack();
    _Early.clear();
    SetShellActive(bActivate, bGrabInput);
    _bIsInGame = true;
    if (!bActivate) {
        const enetstate state = CNetState::Get().GetState();
        if (!local_players::CurrentShell() && (!CNetState::Get().IsShared() || state == NETSTATE_INTROMOVIE ||
                state == NETSTATE_OUTROMOVIE || state == NETSTATE_GAMEFAILEDMOVIE))
            ResumeMission();
        g_BackGround->bActive = false;
        CloseBlackImages();
        g_InputSysRumbleManager->_bRumbleEnabled2 = true;
        return;
    }
    switch (_MenuRequest) {
    case REQUEST_PAUSE_MENU:
    case REQUEST_REPLAYQUIT:
        g_InputSysRumbleManager->KillRumble();
        g_InputSysRumbleManager->_bRumbleEnabled2 = false;
        [[fallthrough]];
    case REQUEST_GAMEFAILEDMSG_MENU:
        PauseMission();
        if (_MenuRequest != REQUEST_REPLAYQUIT)
            g_CameraManager->Pause(true);
        g_BackGround->bActive = true;
        CloseBlackImages();
        _bIsInGameShell = true;
        break;
    case REQUEST_SCORE_MENU:
        MissionHandler::Get().Pause(true);
        g_CameraManager->Pause(true);
        g_BackGround->bActive = true;
        CloseBlackImages();
        _bIsInGameShell = true;
        break;
    case REQUEST_REPORTING_MENU:
    case REQUEST_OBJECTIVES_MENU:
    case REQUEST_RADAR_MENU:
    case REQUEST_SPAWN_MENU:
        g_BackGround->bActive = true;
        CloseBlackImages();
        break;
    case REQUEST_CONTROLLERLOST_MENU:
        PauseMission();
        CBackGroundUI::SetBackGroundActive(true, !_bBkgdWasActiveBefore);
        g_InputSysRumbleManager->KillRumble();
        g_InputSysRumbleManager->_bRumbleEnabled2 = false;
        break;
    case REQUEST_NETWORKCABLELOST_MENU:
        PauseMission();
        CBackGroundUI::SetBackGroundActive(true, !_bBkgdWasActiveBefore);
        if (!globals._bVideoDone) {
            if (globals._video._pdecoder)
                globals._video._pdecoder->Pause(true);
            globals._bvideoPaused = true;
            globals.SetPausedVideoName(globals.GetMovieName());
        }
        _MenuRequest = REQUEST_NONE;
        break;
    case REQUEST_INGAME_VIDEO_MENU:
        MissionHandler::Get().Pause(true);
        g_BackGround->bActive = false;
        CloseBlackImages();
        break;
    default:
        break;
    }
}

void CMenuSystem::SetShellActive(bool flag, bool bGrabInput) {
    _bShellActive = flag;
    if (flag && bGrabInput) {
        _bHasInput = true;
        g_InputSysManager->_PrimaryCaptureQueue.SetFocus(&_InputCapture);
        if (!local_players::CurrentShell())
            Input::SetKeyFocus(&_InputKeyCapture);
        return;
    }
    _bHasInput = false;
    g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&_InputCapture);
    if (!local_players::CurrentShell())
        _InputKeyCapture.Unlink();
}

void CMenuSystem::SetInGame(bool flag) {
    _bIsInGame = flag;
}

void CMenuSystem::SetInGameShell(bool flag) {
    _bIsInGameShell = flag;
}

void CMenuSystem::SetWasBkgdActiveBefore(bool flag) {
    _bBkgdWasActiveBefore = flag;
}

bool CMenuSystem::IsShellActive() {
    return _bShellActive;
}

bool CMenuSystem::IsInGame() {
    return _bIsInGame;
}

bool CMenuSystem::WasBkgdActiveBefore() {
    return _bBkgdWasActiveBefore;
}

bool CMenuSystem::HasInput() const {
    return g_pShellHandler.IsShellRunning() || _bHasInput;
}

bool CMenuSystem::QueryAndClearEvent(CUIInputSystem::TEvents type, CMenuSystem::CueType cuetype) {
    return CUIInputSystem::Get().QueryAndClearEvent(type);
}

// The sounds of the buttons a menu has used
void CMenuSystem::PostProcess() {
    CUIInputSystem &input = CUIInputSystem::Get();
    for (int i = 0; i < CUIInputSystem::eCount; i++) {
        if (!input._bEventProcessed[i])
            continue;
        switch (i) {
        case CUIInputSystem::eAction:
        case CUIInputSystem::eBack:
        case CUIInputSystem::eStart:
        case CUIInputSystem::eDelete:
        case CUIInputSystem::eYButton:
        case CUIInputSystem::eBButton:
        case CUIInputSystem::eRefresh:
            Get().PlaySound(eActionCue);
            break;
        case CUIInputSystem::eUp:
        case CUIInputSystem::eDown:
        case CUIInputSystem::eLeft:
        case CUIInputSystem::eRight:
        case CUIInputSystem::eLeftTrigger:
        case CUIInputSystem::eRightTrigger:
            Get().PlaySound(eSelectCue);
            break;
        default:
            break;
        }
    }
    input.ClearEventsProcessed();
}

bool CMenuSystem::PlaySound(CMenuSystem::CueType type) {
    if (type == eNone)
        return true;
    if (_cueOverrideType != eNone) {
        type = _cueOverrideType;
        _cueOverrideType = eNone;
    }
    return CSoundEngine::Get().Play(_cues[type]);
}

bool CMenuSystem::QueryEvent(CUIInputSystem::TEvents type, bool clearflag, CMenuSystem::CueType cuetype) {
    return CUIInputSystem::Get().QueryEvent(type, clearflag);
}

// The original drops what is pressed while the black bars of a page grow. On the pause pages, which the player has asked
// for, the port keeps it until the page is there. Not on pages that come by themselves: that press was meant for the game.
static void KeepEarlyPress(CUIInputSystem::TEvents type) {
    const mission_shells::Focus focus(local_players::Current());
    const CUIMenu *pMenu = CUIMenuManager::Get().GetTopMenu();
    if (AsOriginal() || !pMenu || (pMenu->_nameCRC != CRC("PauseMenuUI") && pMenu->_nameCRC != CRC("MPInGameLobbyUI")))
        return;
    switch (type) {
    case CUIInputSystem::eAction:
    case CUIInputSystem::eUp:
    case CUIInputSystem::eDown:
    case CUIInputSystem::eLeft:
    case CUIInputSystem::eRight:
    case CUIInputSystem::eBack:
    case CUIInputSystem::eStart:
    case CUIInputSystem::eBButton: CMenuSystem::Get()._Early.push_back(type); break;
    default: break;
    }
}

void CMenuSystem::InputDigitalEventCallback(InputEventDigital &Event) {
    if (Event._DigitalID >= CUIInputSystem::eCount || !(Event._Type & 1))
        return;
    if (_bBkgdIsAnimating) {
        KeepEarlyPress(static_cast<CUIInputSystem::TEvents>(Event._DigitalID));
        return;
    }
    const mission_shells::Focus focus(local_players::Current());
    CUIInputSystem &input = CUIInputSystem::Get();
    const auto type = static_cast<CUIInputSystem::TEvents>(Event._DigitalID);
    input.SetEvent(type);
    if (type != CUIInputSystem::eMouseClick)
        return;
    const CUIPoint mouse = input._mousepos;
    input.SetEvent(CUIInputSystem::eMouseMove, mouse);
    CUIMenuManager &menus = CUIMenuManager::Get();
    CUIMenu *pMenu = menus.GetTopMenu();
    if (CUIMenuItemList *pItems = pMenu ? pMenu->GetMenuItemList() : nullptr) {
        pItems->MoveOnPos(mouse.x, mouse.y, false);
        if (menus.MenuItemHasFocus() && !input._lockForKeys)
            input.SetEvent(CUIInputSystem::eAction);
    }
}

CMenuSystem::CMenuSystem()
    : _MenuRequest(REQUEST_NONE), _bShellActive(false), _bIsInGame(false), _bIsInGameShell(false),
      _bActivateInGameReporting(false), _bBkgdWasActiveBefore(false), _cueOverrideType(eNone), _bMenuValid(false),
      _menuState(NETSTATE_IDLE), _bHasInput(false) {
    _cues[eNone] = CRC(-1);
    _cues[eActionCue] = CRC("menu::poc_confirmbeep");
    _cues[eSelectCue] = CRC("menu::poc_selectbeep");
    _cues[eMovieCue] = CRC("menu::poc_selectbeep_movies");
    _cues[eSpeechCue] = CRC("menu::poc_selectbeep_speech");
    _cues[eMusicCue] = CRC("menu::poc_selectbeep_music");
    _cues[eEffectsCue] = CRC("menu::poc_selectbeep");
    _cues[eRejectCue] = CRC("menu::hud_deny");
}

CMenuSystem::~CMenuSystem() {
    ReleaseCaptures();
    if (!local_players::CurrentShell())
        _InputKeyCapture.Unlink();
}

void CMenuSystem::HandleKeyEvent(InputKeyEvent &Event) {
    if (Event._Type != INPUT_KEY_EVENT_DOWN)
        return;
    CUIInputSystem &input = CUIInputSystem::Get();
    if (Event._VirtualKey == '\b') {
        input.SetEvent(CUIInputSystem::eErase);
    } else if (static_cast<unsigned char>(Event._Char) >= ' ' && static_cast<unsigned char>(Event._Char) != 0x7f) {
        input.SetEvent(CUIInputSystem::eCharDown);
        input.SetChar(Event._Char);
    }
}

void CMenuSystem::CreateMenus() {}

void CMenuSystem::CreateErrorMenu() {
    UNPORTED("CMenuSystem::CreateErrorMenu");  // inlined
}

void CMenuSystem::RequestMenu(CMenuSystem::RequestType value) {
    _MenuRequest = value;
}

bool CMenuSystem::GetInGameShell() {
    return _bIsInGameShell;  // inlined
}

bool CMenuSystem::IsInited() {
    return *_pMenuSystem != nullptr;
}

bool CMenuSystem::IsBkgdAnimating() {
    return _bBkgdIsAnimating;
}

CMenuSystem::RequestType CMenuSystem::GetMenuRequest() const {
    return _MenuRequest;  // inlined
}

void CMenuSystem::SetCueOverrideType(CMenuSystem::CueType value) {
    _cueOverrideType = value;  // inlined
}

void CMenuSystem::SetupUpdateRegistry() {}

InputKeyCapture::InputKeyCapture() : _pKeyEventCallback(nullptr), _pPrev(this), _pNext(this) {}

InputKeyCapture *InputKeyCapture::GetPrev() const {
    return _pPrev;  // inlined
}

InputKeyCapture *InputKeyCapture::GetNext() const {
    return _pNext;  // inlined
}

void InputKeyCapture::LinkAfter(InputKeyCapture *capture) {
    _pPrev = capture;
    _pNext = capture->_pNext;
    capture->_pNext->_pPrev = this;
    capture->_pNext = this;
}

void InputKeyCapture::LinkBefore(InputKeyCapture *capture) {
    _pNext = capture;
    _pPrev = capture->_pPrev;
    capture->_pPrev->_pNext = this;
    capture->_pPrev = this;
}

void InputKeyCapture::Unlink() {
    _pPrev->_pNext = _pNext;
    _pNext->_pPrev = _pPrev;
    _pPrev = this;
    _pNext = this;
}

bool InputKeyCapture::IsLinked() const {
    return _pNext != this;
}

bool InputKeyCapture::IsUnlinked() const {
    return _pNext == this;
}

}  // namespace fswth

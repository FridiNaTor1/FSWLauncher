#include "fswth/ui/menusystem/CShellHandler.h"

#include <chrono>
#include <string>
#include <thread>

#include "engine/platform/fatal.h"
#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CDiskSpaceManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCreditsManager.h"
#include "fswth/managers/CacheManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetService.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/manager/CBonusManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUILeaderBoardManager.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/MenuKeyboard.h"
#include "fswth/ui/menusystem/UIGlobals.h"

namespace fswth {

int g_LegalScreenTime;
CShellHandler g_pShellHandler;

// The letterbox of the briefing
static void CloseBlackImages() {
    if (g_BackGround->BlackImage1)
        g_BackGround->BlackImage1->SetHeight(0.0f);
    if (g_BackGround->BlackImage2)
        g_BackGround->BlackImage2->SetHeight(0.0f);
}

CShellHandler::CShellHandler()
    : CApplicationContext("Shell"), _pMusicController(nullptr), _bShellRunning(false), _CurrentVOChapter(0) {
}

// The original shut the shell down here; a static's end comes after the managers' own here, and Run has done it.
CShellHandler::~CShellHandler() {
}

CShellHandler &CShellHandler::Get() {
    return g_pShellHandler;
}

void CShellHandler::Setup() {
    static bool bOnce = false;
    if (bOnce)
        StartLoadingBar(false);
    _bShellRunning = true;
    CCampaignManager::Init(true);
    CSettings::Get().SetLoadShellFlag(false);
    const ZeroStrT<64> path = CSettings::Get().GetShellPakFilePath();
    if (!LoadLevel(path.GetString())) {  // the original went on without its menus
        fsw::fatal::quit(GetLevelFailure() == LevelFailure::MEMORY ? "There is not enough memory for the menus. Start the game again; your saves are safe."
                : (std::string("The menus can't be loaded: the game's data is damaged, or was made by another version of the launcher. ") + files::REMEDY).c_str());
    }
    g_InputSysManager->Setup();
    g_InputSysManager->InitMaps(false);
    ZeroVideo *video = ZeroVideo::GetVideo();
    video->CreateDefaultSurface("default");
    fswth::InitShell();
    FreeTMP();
    if (bOnce)
        StopLoadingBar();
    bOnce = true;
    CSoundEngine &sound = CSoundEngine::Get();
    if (!sound.LoadPs2Sounds("FSW2ASHL")) {
        sound.RegisterWaveBank("ui-mem", nullptr, 0);
        sound.RegisterWaveBank("shell-mem", nullptr, 0);
        sound.LoadWaveBank("music-dvd", 2000, 0);
    }
    CMenuSystem::Init();
    CMenuSystem &menus = CMenuSystem::Get();
    CBonusManager::Get().Init();
    CBonusManager::Get().Read();
    menus.SetShellActive(true, true);
    g_InputSysManager->_PrimaryCaptureQueue.SetFocus(&menus._AttractModeCapture);
    menus.SetInGame(false);
    menus.LoadMenus("menu.ui");
    g_TopMovieSubtitleManager.Setup();
    g_BottomMovieSubtitleManager.Setup();
    g_BriefingSubtitleManager.Setup();
    g_BackGround->bActive = false;
    CloseBlackImages();
    CSceneManager::Get().Setup();
    ZeroSetPrecision(0);
    const ZeroSurface *back = video->GetBackbuffer();
    CSceneManager::Get().SetUIMatrices(back ? back->GetWidth() : 640, back ? back->GetHeight() : 480);
    CCreditsManager::Get().Setup();
    // The speech, main.tex and the game's sounds were queued for the hard disk here.
    _CurrentVOChapter = 1;
    if (g_LegalScreenTime)
        while (!frame::FixedStep() &&
                ZeroTime::GetRealTimeMs() - static_cast<uint32_t>(g_LegalScreenTime) < 5000 && frame::KeepAlive())
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CUIDataRegistry::Get()._unicodeStringRegistry.RemoveAll();
    CUIGlobals::Get().RegisterUnicodeStrings();
    CUIGlobals::Get().RegisterStrings();
    CBackGroundUI::PositionLiveIcons(true);
}

void CShellHandler::Shutdown() {
    g_BackGround->bActive = false;
    CloseBlackImages();
    g_SHLPlayerTicker._Queue.RemoveAll();
    const CRC levelName = CSettings::Get().GetCurrentLevel();
    CCampaignManager &campaigns = CCampaignManager::Get();
    const CCampaign &campaign = campaigns.GetCampaign(CSettings::Get().GetCurrentCampaign());
    campaigns.SetCurrentDLPath(campaign.GetDLPath());
    if (campaign._LevelCount)  // none yet when the player leaves from the start page
        campaigns.SetCurrentPakName(campaign.GetLevel(levelName).file);
    CCampaignManager::SetCampaignPath(CRC(campaign.GetFileName()));
    const MULTIPLAYER_GAME_STATE state = CNetManager::Get()._state;
    if (state != MULTIPLAYER_GAME_STATE_NET_TIME_SYNC && state != MULTIPLAYER_GAME_STATE_IN_GAME &&
            state != MULTIPLAYER_GAME_STATE_IN_LOBBY)
        CUIPlayerManager::Get().SetSinglePlayerLevelName(levelName);
    StopMusic();
    CCreditsManager::Get().Cleanup();
    CUILeaderBoardManager::Cleanup();
    CMenuSystem::Cleanup();
    CSceneManager::Get().Cleanup();
    CSceneManager::Get().ClearData();
    CCampaignManager::Cleanup();
    CSpawnManager::Get()._replacementTracker.ClearData();
    _bShellRunning = false;
    OffsetLoadingBar(0.0f);
    // The mission's files went to the hard disk behind a loading bar here (CCacheManager); ours are there already.
}

void CShellHandler::Restart() {
    Shutdown();
    Setup();
}

void CShellHandler::Update() {
    display::BeginStep();
    Process();
    Render();
    display::EndStep();
}

void CShellHandler::StartMusic() {
    if (_pMusicController)
        return;
    CSoundEngine &sound = CSoundEngine::Get();
    sound.SetVariable(1, CCacheManager::Get().IsDone(nullptr) ? 10000 : 0);
    _pMusicController = sound.PlayControlled("music::shell_music");
}

void CShellHandler::StopMusic() {
    if (!_pMusicController)
        return;
    _pMusicController->Stop(true);
    _pMusicController->Release();
    _pMusicController = nullptr;
}

bool CShellHandler::InitShell() {
    CProfileManager &profiles = CProfileManager::Get();
    if (!profiles.SetUp(false)) {
        uint32_t shortby;
        return CDiskSpaceManager::Get().HasSpace(0x185, shortby);
    }
    const ZeroWideStrT<17> name = profiles.GetCurrentProfileName();
    if (!profiles._bUnsaved)
        profiles.SetSelectedProfile(name.GetString());
    g_bLiveStatusVisible = true;
    return true;
}

void CShellHandler::RestoreShell() {
    StartMusic();
    g_BackGround->bActive = true;
    CloseBlackImages();
    if (g_InputSysPort->_bPrimaryPortValid)
        g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&CMenuSystem::Get()._AttractModeCapture);
    InitShell();
}

void CShellHandler::Process() {
    ZeroTime &time = ZeroTime::GetVisTime();
    time.Update(frame::StepMs());
    const uint32_t dtMS = time.GetStepMs();
    g_InputSysManager->Update(dtMS);
    menu_keyboard::Update();
    CNetState &net = CNetState::Get();
    // The sign-in, the friends and their invitations are there in every menu; the original asked for them only once the
    // player had gone online.
    if (!net._bNetworking)
        CNetService::Get().Update();
    if (net.GetState() == NETSTATE_DOWNLOADEDLEVELVERIFY)
        net.Update(VerifyDLLevel(net.GetLevel()) ? NETSTATEEVENT_OK : NETSTATEEVENT_CANCEL, 0, nullptr);
    else
        CMenuSystem::Get().Update(static_cast<int>(dtMS));
    CSoundEngine &sound = CSoundEngine::Get();
    sound.SetVariable(1, CCacheManager::Get().IsDone(nullptr) ? 10000 : 0);
    sound.Update(time.GetStep());
    CCacheManager::Get().Update();
    CCampaignManager::Get().UpdateLevelAnimations();
    // The chosen level's speech was moved to the front of the copies to the hard disk here.
}

void CShellHandler::Render() {
    ZeroVideo *video = ZeroVideo::GetVideo();
    ZeroCamera *camera = video->_pCamera;
    XBWarmEffect::Get();
    if (g_EnableGamma && g_FixedGamma)
        XBWarmEffect::SetFixedGammaRamp();
    video->ClearZBuffer();
    const ZeroSurface *back = video->GetBackbuffer();
    CSceneManager::Get().SetUIMatrices(back ? back->GetWidth() : 640, back ? back->GetHeight() : 480);
    video->BeginScene();
    CMenuSystem::Get().Render(camera);
    video->EndScene();
    video->Blit();
}

bool CShellHandler::IsShellRunning() {
    return _bShellRunning;  // inlined
}

}  // namespace fswth

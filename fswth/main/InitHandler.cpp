#include "fswth/main/InitHandler.h"

#include <cstdio>
#include <string>
#include <vector>

#include "engine/platform/fatal.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CFogOfWar.h"
#include "fswth/effects/CScreenBloom.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hud_misc/HUDManager.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroDirectStream.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Constants.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/CSubtitleManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/network/CNetGame.h"
#include "fswth/network/CNetHandshake.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetObject.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/leaderboards.h"
#include "fswth/network/player_view.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"
#include "fswth/objects/props/CGateManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/sky/SkyHorizon.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "fswth/spawning/CReplacementTracker.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/UICompass.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/CRealtimeTuner.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static CNetGame UnpackGame(const CNetGameHelper &helper) {
    static_assert(sizeof(CNetGame) <= sizeof(CNetGameHelper));
    CNetGame game;
    std::memcpy(static_cast<void *>(&game), helper._bytes, sizeof(game));
    return game;
}

static void LoadMissionWaveBanks(const CamLevel &level) {
    CSoundEngine &sound = CSoundEngine::Get();
    // The PS2 has everything of a chapter together
    char list[16];
    std::snprintf(list, sizeof(list), "FSW2ACH%d", level.flags & CamLevel::FLAG_CHAPTERVO ? level.vochapter : 1);
    if (sound.LoadPs2Sounds(list)) {
        UpdateLoadingBar(45.0f, -1.0f);
        return;
    }
    sound.RegisterWaveBank("UI-Mem", nullptr, 0);
    sound.RegisterWaveBank("Ingame-Mem", nullptr, 0);
    UpdateLoadingBar(45.0f, -1.0f);
    sound.LoadWaveBank("Music-DVD", 1000, 0);
    sound.LoadWaveBank("Ingame-HD", 250, 0);
    sound.LoadWaveBank("SpeechCommon-HD", 250, 0);
    char name[300];
    if (level.flags & CamLevel::FLAG_CHAPTERVO) {
        std::snprintf(name, sizeof(name), "SpeechChapter%d-HD", level.vochapter);
        sound.LoadWaveBank(name, 250, 0);
    }
    if (level.flags & CamLevel::FLAG_CAMPAIGNVO) {
        // A campaign's own speech: from the disc by the campaign's file name, or beside a downloaded one
        if (CCampaignManager::_DLPath[0])
            std::snprintf(name, sizeof(name), "%s\\campaign.xwb", CCampaignManager::_DLPath);
        else
            std::snprintf(name, sizeof(name), "%s-HD", CCampaignManager::Get().GetCampaign(CSettings::Get().GetCurrentCampaign()).GetFileName());
        sound.LoadWaveBank(name, 250, 0);
    }
}

// The mission from a save or from the save a recording starts with; false: none asked for or not readable
static bool LoadSavedMission() {
    CSettings &settings = CSettings::Get();
    if (settings._bLoadingSave ? !settings.LoadSave(false) : !settings._bLoadingReplay || !settings.LoadReplaySave())
        return false;
    CBitStream *stream = CSettings::_pSaveStream;
    if (!CLoadSaveManager::Begin(stream)) {
        std::fputs("The save is one of another version of this mission, which begins at its start\n", stderr);
        settings._bLoadingSave = false;
        CNetManager::Get()._bSaveUnusable = CNetState::Get()._bNetworking && !CNetManager::Get()._isHost;
        return false;
    }
    if (!CLoadSaveManager::Get().Load(stream))  // the original does not ask
        std::fputs("The save could not be read to its end\n", stderr);
    coop_save::TakePlayers();
    HUDManager::Setup();
    HUDManager::FinalizeLoad();
    leaderboards::BeginMission(stream);
    // A recording made from here on starts with this save.
    stream->SeekBit(0);
    const auto *data = static_cast<const unsigned char *>(stream->GetBuffer());
    files::Write(g_szReplayFileName, {data, data + stream->GetByteSize()});
    delete stream;
    CSettings::_pSaveStream = nullptr;
    local_players::ForEach([] { g_CameraManager->_CameraFlyby.CutToDestination(); });
    return true;
}

static void StartReplay(bool bLoaded) {
    CSettings &settings = CSettings::Get();
    CReplayManager &replay = CReplayManager::Get();
    if (!settings._bLoadingReplay) {
        CNetGame &game = CNetState::Get()._GameCopy;
        if (!bLoaded) {
            CRandomManager::Get().Reset();
            CPlayerManager::Get().InitializePlayerData(game);
        }
        replay.StartRecording();
        if (CReplayHeader *header = replay.GetRecordingReplayHeader()) {
            header->_kData.SetShellVariables(CUIGameSettings::Get().GetShellVariables());
            std::memcpy(header->_kData._NetGameHelper._bytes, static_cast<const void *>(&game), sizeof(game));
        }
        return;
    }
    settings.LoadReplay(settings._replayName);
    replay.StartPlayback();
    if (CReplayHeader *header = replay.GetPlayBackReplayHeader()) {
        CUIGameSettings::Get().SetShellVariables(header->_kData.GetShellVariables());
        CNetGame game = UnpackGame(header->_kData._NetGameHelper);
        CPlayerManager::Get().InitializePlayerData(game);
    }
}

static void PopulateMission() {
    CSpawnManager &spawns = CSpawnManager::Get();
    spawns.InitializeActiveCharacters();
    spawns.ActivateInitialEncounters();
    spawns.PresetInitialNodes();
    spawns.InitializeCores();
    while (spawns.ForceUpdate())
        ;
    CFactionManager::Get().CreateInitialGroups();
    spawns.LoadReplacementData();
    CReplacementTracker &tracker = spawns._replacementTracker;
    if (!tracker._savedTriggers[0])
        tracker.CreateTriggers();
    tracker.InitializeTriggers();
    tracker.InitializeCores();
    HUDManager::Setup();
}

void PerMissionInit() {
    CRandomManager::Get().SetSeeds(0);
    CNetObject::Get().Reset();
    player_view::Reset();
    CScriptManager &script = CScriptManager::Get();
    script._pMPGameManager->_bPakLoading = true;
    script._bNoExpressions = true;
    if (!HUDManager::IsEarlySetup())
        HUDManager::EarlySetup();
    local_players::ForEach([] {
        g_InputSysManager->_PrimaryCaptureQueue.ResetFocus();
        g_InputSysManager->_DebugCaptureQueue.ResetFocus();
        g_InputSysManager->_bConsoleActive = false;
    });
    ZeroVideo &video = *ZeroVideo::GetVideo();
    video.Flush();
    CCampaignManager &campaigns = CCampaignManager::Get();
    if (campaigns.IsVSMultiplayer())
        CSpawnManager::Get()._fRespawnDelay = 30.0f;
    CSettings &settings = CSettings::Get();
    const CamLevel &level = campaigns.GetCampaign(settings.GetCurrentCampaign()).GetLevel(settings.GetCurrentLevel());
    UpdateLoadingBar(44.0f, -1.0f);
    CGameWorld::Setup();
    video.CreateDefaultSurface("default");
    CSceneManager &scene = CSceneManager::Get();
    scene.Setup();
    CFogOfWar::Get()._bOkToRun = false;
    CScreenBloom &bloom = CScreenBloom::Get();
    if (bloom.initDescriptors())
        bloom.initMaterials();
    CRealtimeTuner::Get().Setup();
    // All let go of the icons before the first one loads them again: they share the textures of the last mission
    local_players::ForEach([] { CUICompass::Get().Cleanup(); });
    local_players::ForEach([] { CUICompass::Get().Setup(); });
    CReplayDisplay::Get().Setup();
    UpdateLoadingBar(44.0f, -1.0f);
    LoadMissionWaveBanks(level);
    UpdateLoadingBar(46.0f, -1.0f);
    CSoundEngine &sound = CSoundEngine::Get();
    g_UIAudioSettings.ApplyChanges();
    sound.SetCategoryVolume(CSoundEngine::CATEGORY_EFFECTS, 0.0f, 0.0f);
    sound.SetCategoryVolume(CSoundEngine::CATEGORY_MUSIC, 0.0f, 0.0f);
    sound.Update(0.0f);
    script.Setup();
    CDecalManager::Get().Setup();
    CParticleManager::Get();
    Init_Sky();
    CGroupManager &groups = CGroupManager::Get();
    groups.Initialize();
    CAITuning::Get().Setup();
    CAIResourceManager::Get().Setup();
    CFlagManager::Get().Setup();
    CAIRSPManager::Get().Init();
    UpdateLoadingBar(47.0f, -1.0f);
    CPropManager::Get().Setup();
    CHavokManager::Get().Setup();
    CRulesManager::Get().LoadHostiltyGrid();
    UpdateLoadingBar(49.0f, -1.0f);
    UpdateLoadingBar(50.0f, 66.0f);
    const int loaded = LoadWLD(CRC(level.file));
    UpdateLoadingBar(67.0f, -1.0f);
    CAirstrikeChopper::Get().Setup();
    if (!loaded) {
        // An exception nobody caught
        fsw::fatal::quit(("The level " + std::string(level.file) + " can't be loaded: the game's data is damaged. " + files::REMEDY).c_str());
    }
    groups.ConvertGroupDefinitions();
    groups._strategicData.InitializeLocalNodeGraphs();
    CPhysicsManager::Get().Setup();
    CEffectsManager::Get().Setup();
    CBulletManager::Get().Setup();
    CProjectileManager::Get().Setup();
    CGateManager::Get().Setup();
    CScoreManager::Get()._featTable.Initialize();
    local_players::ForEach([] { g_CameraManager->Setup(); });
    CSubtitleManager::Get().Setup();
    UIConfigSetup();
    UpdateLoadingBar(72.0f, -1.0f);
    scene.LoadLightTree("level.ltr");
    DeleteTMP("level.ltr");
    FlushTMP();
    CSpawnManager &spawns = CSpawnManager::Get();
    spawns.InitializeSpawnPools();
    spawns.InitializeEncounterParentSlots();
    CFactionManager::Get().CreateDefaults();
    CFactionManager::Get().PutSoldiersInFactions();
    CLoadSaveManager::Get().Setup();
    UpdateLoadingBar(73.0f, -1.0f);
    CAIManager::Get().Setup();
    UpdateLoadingBar(77.0f, -1.0f);
    CRulesManager::Get().Setup();
    UpdateLoadingBar(78.0f, -1.0f);
    CCinematicManager::Get().Setup();
    CPhysicalVehicleMoveToPoint::LoadWeights();
    CWeapon::LoadSmokeLauncher();
    CVehicle::LoadWeaponTimes();
    CHavokManager::Get().InitLoaded();
    UpdateLoadingBar(81.0f, -1.0f);
    script._bNoExpressions = false;
    script._pMPGameManager->_bPakLoading = false;
    CLoadSaveManager::Get().NumberLevel();
    CLoadSave::MarkAllOwned();
    files::Remove(g_szReplayFileName);
    local_players::ForEach([] { HUDRadialPrototypeManager::Get().Setup(); });
    const bool bLoaded = LoadSavedMission();
    if (!bLoaded)
        leaderboards::BeginMission(nullptr);
    StartReplay(bLoaded);
    if (!bLoaded)
        PopulateMission();
    UpdateLoadingBar(82.0f, -1.0f);
    if (!bLoaded)
        HUDManager::SetupFinalize();
    MsgManager().UpdateHandlers();
    CAIVOManager::Get().Setup();
    scene._bPostLoadState = true;
    UpdateLoadingBar(84.0f, 94.0f);
    CAICellmap::Get().Update(0.0f);
    UpdateLoadingBar(94.0f, -1.0f);
    if (!bLoaded)
        script.Activate();
    UpdateLoadingBar(100.0f, -1.0f);
    scene.PostLoad();
    Debug::Setup();
    CUIGlobals::Get()._bLoadingDone = true;
    CUIGameSettings::Get().SetupShellVariables();
    CManualTrigger::SetManualTrigger("_XBOX_", true, CRC());
    sound.SetCategoryVolume(CSoundEngine::CATEGORY_EFFECTS, g_UIAudioSettings._audioOptions._soundVolume, 5.0f);
    sound.SetCategoryVolume(CSoundEngine::CATEGORY_MUSIC, g_UIAudioSettings._audioOptions._musicVolume, 5.0f);
}

// The disc can't be read: the console showed a picture and stopped for good. A file that is gone is a damaged
// installation here.
static void FatalDiskError() {
    fsw::fatal::quit((std::string("A file of the game can't be read. ") + files::REMEDY).c_str());
}

static void InitMessageSystem() {
    const ZeroMsgManager::CInitData data = {0, 0x1000, 100, 1000, 0x600};
    const unsigned int size = MsgManager().QueryMemSize(data);
    static std::vector<unsigned char> memory;
    memory.assign(size, 0);
    MsgManager().Init(data, memory.data(), size);
}

bool ApplicationInit() {
    MissionHandler::Get();
    ZeroSetPrecision(0);
    ZeroDirectStream::SetFatalErrorCallback(FatalDiskError);
    auto *video = new XBVideo;
    video->Create(ZeroVideoDesc(nullptr), true, false);
    XBWarmEffect::SetFixedGammaRamp();
    video->_pCamera = ZeroVideo::GetVideo()->CreateCamera(1.0f, 1000.0f, DEG2RAD * 80.0f, 1.0f);
    video->ClearZBuffer();
    for (int i = 0; i < 2; i++) {
        video->BlitFill(ZeroColor(0xff000000));
        video->Blit();
    }
    g_InputSysManager->Init();
    CSoundEngineXACT::Get();
    InitMessageSystem();
    CSettings::Init();
    LocationInit();
    CProfileManager::Init();
    CUIPlayerManager::Initialise();
    CReportingManager::Create();
    CScoreManager::Create();
    CCheatCodeManager::Get();
    return true;
}

}  // namespace fswth

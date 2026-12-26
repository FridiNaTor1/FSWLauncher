#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/main/MissionHandler.h"

#include <chrono>
#include <thread>
#include <utility>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/debug/CInitSyncManager.h"
#include "fswth/effects/CCameraGFX.h"
#include "fswth/effects/CFogOfWar.h"
#include "fswth/effects/CParticleStorm.h"
#include "fswth/effects/CScreenBloom.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/ParticleSheets.h"
#include "fswth/effects/xbeffects/HeatEffect.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/hud/hud_misc/CHUDActorDataManager.h"
#include "fswth/hud/hud_misc/HUDManager.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/hud/hud_misc/ScorePanel.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysRumble.h"
#include "fswth/libraries/graphic/graphicxb/XBFlatDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/CReplaySaveManager.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/CleanupHandler.h"
#include "fswth/main/InitHandler.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CCreditsManager.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/CSubtitleManager.h"
#include "fswth/managers/CacheManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/managers/StandingScene.h"
#include "fswth/managers/occlusion.h"
#include "fswth/network/player_view.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/objects/foliage/CBillboardTree.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/renderer/DrawInterfaces.h"
#include "fswth/runtime/ahead.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CCreateAITrigger.h"
#include "fswth/sky/SkyInfo.h"
#include "fswth/sound/CAmbientSound.h"
#include "fswth/sound/CInteractiveMusic.h"
#include "fswth/runtime/course_log.h"
#include "fswth/runtime/debug_menu.h"
#include "fswth/runtime/debug_overlays.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/own_work.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/step_clock.h"
#include "fswth/runtime/step_log.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/menueffects/CBackGroundUI.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/MenuKeyboard.h"
#include "fswth/ui/menusystem/MissionShells.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/ui/video/VideoManager.h"
#include "fswth/utility/CRealtimeTuner.h"

namespace fswth {

int g_nMoviePrevFrame = 3;
bool g_bLookAway;
bool (*g_pDraws)(int step);
static float g_fLeftOut;  // game seconds since the last picture
local_players::PerPlayer<bool> g_bDoNotUseCameraDT;
[[maybe_unused]] static CRC MEMMGR_HEATEFFECT("HeatEffect");
[[maybe_unused]] static CRC MEMMGR_PARTICLESTORM("ParticleStorm");
[[maybe_unused]] static CRC MEMMGR_FOGOFWAR("FogOfWar");
[[maybe_unused]] static CRC MEMMGR_FLASHBANG("FlashBang");
[[maybe_unused]] static CRC MEMMGR_MOVIEEFFECT("MovieEffect");
[[maybe_unused]] static CRC MEMMGR_WARMEFFECT("WarmEffect");

MissionHandler::MissionHandler()
    : CApplicationContext("Game"), _bPaused(false), _nFrames(0) {
}

MissionHandler::~MissionHandler() {
}

MissionHandler &MissionHandler::Get() {
    static MissionHandler singleton;
    return singleton;
}

void MissionHandler::Pause(bool bPause) {
    if (_bPaused == bPause)
        return;
    _bPaused = bPause;
    CSoundEngine &sound = CSoundEngine::Get();
    if (bPause) {
        sound.Pause(CSoundEngine::CATEGORY_EFFECTS);
        sound.Pause(CSoundEngine::CATEGORY_SPEECH);
        CReplayManager::Get().Pause(true);
        local_players::ForEach([] { g_InputSysRumbleManager->KillRumble(); });
        return;
    }
    sound.Resume(CSoundEngine::CATEGORY_EFFECTS);
    sound.Resume(CSoundEngine::CATEGORY_SPEECH);
    CReplayManager::Get().Pause(CReplayDisplay::Get()._bReplayPaused);
}

void MissionHandler::ProcessRealtime() {
    ZeroTime &time = ZeroTime::GetVisTime();
    time.Update(frame::StepMs());  // was the time since the last picture: always two refreshes of the console's display
    local_players::ForEach([&] { g_InputSysManager->Update(time.GetStepMs()); });
    menu_keyboard::Update();
    const own_work::Scope own("the sound engine");
    CSoundEngine::Get().Update(time.GetStep());
    CCacheManager::Get().Update();
}

// Nothing calls it: one ninth of the picture's projection, for screen shots of three times the size
void calcHiResMatrix(ZeroMatrix *lpMtx, float bottom, float top, float left, float right, float nearPlane,
        float farPlane, int32_t pos) {
    constexpr float THIRD = 0.33333334f;
    if (pos >= 0 && pos < 9) {
        const float l = left, r = right, b = bottom, t = top;
        switch (pos % 3) {
        case 0: right = l * THIRD; break;
        case 1: left = l * THIRD; right = r * THIRD; break;
        case 2: left = r * THIRD; break;
        }
        switch (pos / 3) {
        case 0: bottom = t * THIRD; break;
        case 1: bottom = b * THIRD; top = t * THIRD; break;
        case 2: top = b * THIRD; break;
        }
    }
    ZeroMatrix &m = *lpMtx;
    m = ZeroMatrix();
    m[2][0] = (left + right) / (right - left);
    m[0][0] = (nearPlane * 2.0f) / (right - left);
    m[2][1] = (bottom + top) / (top - bottom);
    m[1][1] = (nearPlane * 2.0f) / (top - bottom);
    m[3][2] = 0.0f - (nearPlane * farPlane) / (farPlane - nearPlane);
    m[2][2] = farPlane / (farPlane - nearPlane);
    m[2][3] = 1.0f;
}

// In the 640 x 480 of the menus
template <typename F>
static void RenderInMenus(F &&render) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const ZeroMatrix view = video.GetViewMatrix(), proj = video.GetProjMatrix();
    const ZeroSurface *back = video.GetBackbuffer();
    CSceneManager::Get().SetUIMatrices(back ? back->GetWidth() : 640, back ? back->GetHeight() : 480);
    render();
    video.SetProjMatrix(proj);
    video.SetViewMatrix(view);
}

static void LookAway(bool bAway) {
    static ZeroMatrix before;
    static bool bIsAway;
    if (bIsAway == (bAway && g_bLookAway))
        return;
    ZeroCamera &camera = *ZeroVideo::GetVideo()->_pCamera;
    if (bIsAway) {
        camera.SetLocalMatrix(before);
    } else {
        before = camera._LocalMtx;
        ZeroMatrix &m = camera.ChangeLocal();
        m.front___ = ZeroVector4(-m.front___.x, -m.front___.y, -m.front___.z, m.front___.w);
        m.right___ = ZeroVector4(-m.right___.x, -m.right___.y, -m.right___.z, m.right___.w);
        m.posit___.x += 60.0f;
        m.posit___.y += 15.0f;
    }
    bIsAway = !bIsAway;
    camera.UpdatePosition(0.0f);
}

// The second core has until the next step is due. False: it needs longer
static bool WaitForSecond() {
    if (XBTwoLists::IsSplit() && XBTwoLists::Get().ChecksReads() && display::IsLate())
        return false;
    for (; !XBTwoLists::Get().IsThrough(); std::this_thread::sleep_for(std::chrono::microseconds(200)))
        if (display::IsLate())
            return false;
    return true;
}

void MissionHandler::ProcessGame() {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    CReplayManager &replay = CReplayManager::Get();
    const ZeroTime &sim = ZeroTime::GetSimTime();
    const ZeroTime &vis = ZeroTime::GetVisTime();
    const bool bUpdate = !replay.IsPaused();
    const bool bMovie = CVideoManager::Get()._kDecoders.GetCount() > 0;
    // (An open page belongs to a step like a film's picture: there is time enough)
    const bool bPicture = display::HasPicture() || bMovie || _bPaused || mission_shells::IsOpen();
    static int s_nSteps;
    const bool bScene = replay.ShouldRender() && !bMovie;
    const bool bRender = bScene && bPicture && (++s_nSteps, !g_pDraws || g_pDraws(s_nSteps));
    const float simStep = sim.GetStep(), visStep = vis.GetStep();
    // What goes on in the picture alone, like the fading of lights, makes up for the steps that were left out
    const float drawStep = simStep + g_fLeftOut;
    g_fLeftOut = bPicture ? 0.0f : drawStep;
    if (bMovie) {
        g_nMoviePrevFrame = 2;
    } else if (g_nMoviePrevFrame) {
        g_nMoviePrevFrame--;
    }
    _nFrames += replay.ShouldRender();

    step_clock::Mark(step_clock::INPUT);
    if (bUpdate)
        CScriptManager::Get().Update(simStep);
    step_clock::Mark(step_clock::SCRIPT);
    FinishPicture();
    step_clock::Mark(step_clock::PRESENT);
    {
        const own_work::Scope own("the camera");
        split_screen::ForEachWindow([&] { g_CameraManager->Update(*g_bDoNotUseCameraDT ? simStep : visStep); });
    }
    if (bUpdate)
        MsgManager().Update(sim.GetTimeMs());
    CReplayDisplay::Get().Update(simStep);
    {
        const own_work::Scope own("the camera's shaking");
        split_screen::ForEachWindow([&] { g_CameraManager->VisUpdate(visStep); });
    }
    LookAway(true);
    step_clock::Mark(step_clock::CAMERA);

    if (bRender)
        video.ClearZBuffer();
    video.BeginScene();
    video.OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0);
    if (bRender)
        CSceneManager::Get().RenderOccluders(video._pCamera, &video);
    video.ClearOverride(ZERO_RENDERSTATE_COLORWRITEENABLE);
    step_clock::Mark(step_clock::OCCLUDERS);

    if (bUpdate) {
        g_AnimCache.Tick();
        CPropManager::Get().Update(simStep);
        CScoreManager::Get().Update(simStep);
        CReportingManager::Get().Update();
        CObjectiveManager::Get().Update(simStep);
        CAICellmap::Get().Update(simStep);
        step_clock::Mark(step_clock::OBJECTS);
        CAIManager::Get().Update(simStep);
        step_clock::Mark(step_clock::AI);
        CRulesManager::Get().Update(simStep);
        CRealtimeTuner::Get().Update(simStep);
        CSpawnManager::Get().Update(simStep, false);
        step_clock::Mark(step_clock::SPAWN);
        CFactionManager::Get().Update(simStep);
        CGroupManager::Get().Update(simStep);
        CSubtitleManager::Get().Update(simStep);
        CCinematicManager::Get().Update(simStep);
        CBillboardTree::UpdateAll(simStep);
        CFlagManager::Get().Update(simStep);
        step_clock::Mark(step_clock::GROUPS);
        CPropManager::Get().StartPoses();
        if (bRender && !split_screen::IsActive())
            occlusion::Prepare(StandingScene::Get().GetWalls());
        CHavokManager::Get().Update(simStep);
        if (bRender && !split_screen::IsActive())
            StandingScene::Get().AskAhead();  // (Havok shares its work with the second core)
        step_clock::Mark(step_clock::HAVOK);
        CPhysicsManager::Get().Update(simStep);
        CPropManager::Get().EndPoses();
        step_clock::Mark(step_clock::PHYSICS);
        CBulletManager::Get().Update(simStep);
        CEffectsManager::Get().Update(simStep);
        step_clock::Mark(step_clock::EFFECTS);
    }
    LookAway(false);
    {
        const own_work::Scope own("the interface");
        split_screen::ForEachWindow([&] {
            if (!_bPaused)
                HUDManager::Update(visStep);
            MovementCursor().Update(visStep);
            g_HUDCursorVehicleMove->Update(visStep);
        });
    }
    LookAway(true);
    step_clock::Mark(step_clock::HUD);
    CReplaySaveManager::Get().Update(vis.GetStepMs());
    mission_shells::Update(static_cast<int>(vis.GetStepMs()));
    if (bUpdate) {
        // The original counts pictures here, also those in which it waits for another console's turn: the one that waits longer
        // forgets an order before its scripts have looked.
        player_view::CatchUp();
        if (CCreateAITrigger::s_bLookAhead)
            CCreateAITrigger::Update(simStep);
        const own_work::Scope own("the sound");
        UpdateHUDFlash(simStep);
        CAmbientSound::UpdateAll(simStep);
        CInteractiveMusic::Get().Update(simStep);
        CParticleStorm::Get().Update(simStep);
        CFogOfWar::Get().Update(simStep);
    }
    LookAway(false);
    step_clock::Mark(step_clock::SOUND);

    // Several windows: what the picture has in common first, then each window with all its passes
    CSceneManager &scene = CSceneManager::Get();
    const bool bSplit = split_screen::IsActive();
    if (bRender && !bSplit) {
        XBVideo::GetVideo()->BeginAnew();
        XBVideo::GetVideo()->UseScene();
        scene.CullWindow();
        video.ClearZBuffer();
    }
    video.EndScene();
    video.BeginScene();
    if (bRender && !bSplit) {
        video.BlitFill(scene.GetClearColor());
        scene.ResetObjectCounts();
    }
    if (bUpdate) {
        scene.Update(simStep);
        CPropManager::Get().PreRender();
    }
    step_clock::Mark(step_clock::SCENE);
    const own_work::Scope own("the picture");
    if (bSplit) {
        video.EndScene();
        if (bRender) {
            scene.BeginWindows();
            split_screen::ForEachShown([&] {
                video.BeginScene();
                XBVideo::GetVideo()->UseScene();
                scene.CullWindow();
                video.ClearZBuffer();
                video.BlitFill(scene.GetClearColor());
                scene.ResetObjectCounts();
                Draw(drawStep);
                video.EndScene();
                video.BeginScene();
                DrawOver(drawStep);
                video.EndScene();
            });
            scene.EndWindows();
            split_screen::Compose();
            split_screen::DrawFree(SubmitScorePanel);
        }
        video.BeginScene();
        if (bRender)
            DrawShared();
    } else {
        if (bRender) {
            XBVideo &screen = *XBVideo::GetVideo();
            const int nCovered = picture::g_Options.skipCovered ? CCinematicManager::Get().CountCoveredLines(screen.GetPictureHeight()) : 0;
            if (nCovered)
                screen.CoverLines(nCovered);
            // The game stands still from here until its interface is drawn: two threads may draw
            XBTwoLists::Get().Allow(!_bPaused && !mission_shells::IsOpen());
            Draw(drawStep);
            XBTwoLists::Get().Allow(false);
            if (nCovered)
                screen.CoverLines(0);
        }
        step_clock::Mark(step_clock::DRAW);
        video.EndScene();
        video.BeginScene();
        if (bRender)
            DrawOver(drawStep);
        if (!picture::g_Options.overlap)
            XBTwoLists::Get().Join();
        step_clock::Mark(step_clock::OVER);
    }
    if (bPicture && (!bSplit || !bRender || (mission_shells::IsOpen() && !mission_shells::IsInWindow()))) {
        const mission_shells::Machine machine;
        RenderMenus(video._pCamera);
    }
    if (bPicture)
        RenderInMenus([&] { debug_menu::Render(video._pCamera); });
    if (replay.GetPlaybackStream() && bRender && !_bPaused)
        CReplayDisplay::Get().Submit(video._pCamera);
    if (bRender)
        DrawTouch(video._pCamera);
    video.EndScene();
    // What the next step's input and script see
    if (bScene && !bRender && !_bPaused)
        split_screen::ForEachShown([&] { SkipInterfaces(video._pCamera); });
    split_screen::ForEachWindow([&] {
        scene.SetPrevCamera(*video._pCamera);
        MovementCursor().UpdateCameraInfo();
        g_HUDCursorVehicleMove->UpdateCameraInfo();
        if (!bPicture) {  // the drawing does this else
            MovementCursor().LeaveMark();
            g_HUDCursorVehicleMove->LeaveMark();
        }
    });
    course_log::Write();
    if (bUpdate)
        step_log::Write();
    step_clock::Mark(step_clock::MENUS);
    // Was in the middle of the next step, after the occluders' queries: the picture waited while the game went on. The
    // conditions are what that step would have found: not the first one, not the first two after a film.
    const bool bSwap = replay.ShouldSwap();
    if (bPicture && bSwap && _nFrames > 1 && (CVideoManager::Get()._kDecoders.GetCount() > 0 || !g_nMoviePrevFrame)) {
        const bool bFirst = !CVideoManager::Get()._kDecoders.GetCount() && CNetManager::Get().BeforePicture();
        _bUnfinished = !bFirst && !WaitForSecond();
        if (_bUnfinished)
            XBTwoLists::Get().GoOn();
        else
            video.Blit();
    } else {
        XBTwoLists::Get().Join();
        video.FlushDynamicBuffers();
    }
    step_clock::Mark(step_clock::PRESENT);
}

void MissionHandler::FinishPicture() {
    if (!std::exchange(_bUnfinished, false))
        return;
    display::g_bAtOnce = true;
    ZeroVideo::GetVideo()->Blit();
    display::g_bAtOnce = false;
}

// The world as the current player sees it
void MissionHandler::Draw(float simStep) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    ZeroCamera *camera = video._pCamera;
    const int64_t start = ZeroTime::GetCounter();
    ParticleSheets::Get().Begin();
    CParticleManager::Get().PreRender(camera);
    CHUDActorDataManager::Get().PreRender(simStep);
    CEffectsManager::Get().RenderBuffered(camera);
    CSceneManager::Get().RenderAll(simStep);
    Ahead::Get().Close();
    g_CameraManager->_CameraDeath.Render(camera);
    ZeroVideo::s_lRenderTime =
            static_cast<uint32_t>((ZeroTime::GetCounter() - start) * 1000 / ZeroTime::GetCounterFreq());
    if (CRulesManager::Get()._Difficulty != DIFFICULTY_IRON)
        CSavePointManager::Get().Render();
}

// The effects on their finished picture, and their interface. With several windows the fades, the borders and the
// subtitles belong to all of them together: DrawShared
void MissionHandler::DrawOver(float simStep) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    ZeroCamera *camera = video._pCamera;
    const bool bSplit = split_screen::IsActive();
    const float step = local_players::Current() ? 0.0f : simStep;  // these are one for all: time goes on once
    if (!picture::g_Options.shortEnd || (CScreenBloom::IsSmallWanted() && !CScreenBloom::Get().TakeSmall()))
        video.CopyTexture(video.GetBackbuffer(), video.GetTempbuffer(), 1.0f, false);
    CParticleManager::Get().PostRender(camera);
    XBHeatEffect::Get().Render(step);
    CParticleStorm::Get().Render(camera);
    CCameraGFX::Get().Render(camera);
    XBMovieEffect::Get().Render(camera, step);
    XBWarmEffect::Get();
    if (g_EnableGamma && g_FixedGamma)
        XBWarmEffect::SetFixedGammaRamp();
    XBVideo::GetVideo()->ShowScene();
    XBFlatDraws::Get().Begin();
    if (!bSplit) {
        CCinematicManager::Get().RenderFade(camera);
        CCinematicManager::Get().RenderBorders(camera);
    }
    CHUDGPSManager::Get().Submit(camera);
    if (!_bPaused) {
        DrawInterfaces(camera);
        if (!bSplit)
            g_HUDSubtitleManager.Submit();
    }
    // (CAIManager::Render: every actor's first action would draw itself, and none has anything to draw)
    CRealtimeTuner::Get().Render(camera);
    debug_overlays::Render(camera);
    XBFlatDraws::Get().End();
    if (bSplit && !_bPaused) {
        const mission_shells::Focus focus(local_players::Current());
        RenderMenus(camera);
    }
}

void MissionHandler::DrawShared() {
    ZeroCamera *camera = ZeroVideo::GetVideo()->_pCamera;
    CCinematicManager::Get().RenderFade(camera);
    CCinematicManager::Get().RenderBorders(camera);
    if (_bPaused)
        return;
    DrawSharedInterfaces(camera);
    g_HUDSubtitleManager.Submit();
}

void MissionHandler::RenderMenus(ZeroCamera *pCamera) {
    RenderInMenus([&] { CMenuSystem::Get().Render(pCamera); });
}

void MissionHandler::Setup() {
    CSettings &settings = CSettings::Get();
    settings._bIsInShell = false;
    settings._bLoadShell = false;
    settings._bLevelFinished = false;
    CUIGlobals &globals = CUIGlobals::Get();
    if (!LoadLevel(settings.GetPakFilePath().GetString())) {
        // CStateUpdate says so when the menus are there again
        globals._bLevelLoadingFailed = true;
        settings.SetLevel("shell.pak");
        CApplicationManager::Get().ContextSwitch(CRC("Shell"));
        StopLoadingBar();
        return;
    }
    CCampaignManager::Init(false);
    split_screen::Begin();
    local_players::ForEach([] {
        g_InputSysManager->Setup();
        g_InputSysManager->InitMaps(false);
    });
    UpdateLoadingBar(40.0f, -1.0f);
    InitLevel();
    UpdateLoadingBar(43.0f, -1.0f);
    CMenuSystem::Init();
    CMenuSystem &menus = CMenuSystem::Get();
    menus.SetShellActive(false, false);
    menus.SetInGame(true);
    menus.LoadMenus("menu.ui");
    mission_shells::Init("menu.ui");
    CInitSyncManager::Get().Start();
    settings.ApplyOptionSettings();
    ZeroSetPrecision(0);
    UpdateLoadingBar(44.0f, -1.0f);
    PerMissionInit();
    CUIFont::MakeSharp();
    CProfileManager::Get().LookAhead();
    UpdateLoadingBar(100.0f, -1.0f);
    _nFrames = 0;
    _bPaused = false;
    g_fLeftOut = 0.0f;
    SetupLighting();
    FreeTMP();
    CInitSyncManager::Get().Stop();
    CNetManager::Get().AfterLoading();
    CCreditsManager::Get().Setup();
    UpdateLoadingBar(100.0f, -1.0f);
    StopLoadingBar();
    CUIDataRegistry::Get()._unicodeStringRegistry.RemoveAll();
    globals.RegisterUnicodeStrings();
    globals.RegisterStrings();
    CBackGroundUI::PositionLiveIcons(false);
}

void MissionHandler::Shutdown() {
    FinishPicture();
    if (CUIGlobals::Get()._bLevelLoadingFailed)
        return;
    debug_menu::LeaveMission();
    CCreditsManager::Get().Cleanup();
    PerMissionCleanup();
    mission_shells::Cleanup();
    CMenuSystem::Cleanup();
    _bPaused = false;
    g_nMoviePrevFrame = 3;
    CCampaignManager::Cleanup();
    CReplaySaveManager::Get().ResetReplayTimer();
    split_screen::Leave();
}

// The console's "Game.Restart" only. The original read the level over the old one's memory.
void MissionHandler::Restart() {
    Shutdown();
    CApplicationManager::Get().Cleanup(false);
    Setup();
}

void MissionHandler::Update() {
    CNetState::Get().Update(NETSTATEEVENT_NONE, 0, nullptr);
    // As long as others play with this machine, no file makes it stand still.
    files::WriteBehind(CNetState::Get()._bNetworking);
    CSettings &settings = CSettings::Get();
    if (settings._bSavingQueued && --settings._SavingDelay == 0) {
        settings.Save(true, settings._bSavingQueuedFake);
        settings._SavingDelay = 2;
    }
    if (CProfileManager::Get().HandleLateFailure() && !settings.IsInShell())
        local_players::ForEach([] { HUDObjectiveBox->ShowNotice("ui.ingameshell.save.savingfailed.heading", 5.0f); });
    CReplayManager &replay = CReplayManager::Get();
    display::BeginStep();
    debug_menu::BeginStep();
    const bool bLocked = CNetManager::Get().FrameLock_Begin();
    ProcessRealtime();
    replay.Lock(bLocked);
    replay.BeginFrame();
    ProcessGame();
    replay.EndFrame();
    replay.Lock(false);
    CNetManager::Get().FrameLock_End();
    display::EndStep();  // was the console's display: every second one of its 60 refreshes
    CNetManager::Get().AfterPicture();
}

void MissionHandler::ConsoleSetup() {
    ZeroConsole::Get().CreateCmd("Game.Restart", ConsoleProcess, nullptr);
}

void MissionHandler::ConsoleProcess(CRC crc) {
    if (crc == CRC(static_cast<int>(0xfb5e12a7)))
        CApplicationManager::Get()._bContextShouldRestart = true;
}

bool MissionHandler::IsPaused() {
    return _bPaused;  // inlined
}

void MissionHandler::Render() {
    UNPORTED("MissionHandler::Render");  // inlined
}

}  // namespace fswth

#include "fswth/renderer/DrawInterfaces.h"

#include <algorithm>

#include "fswth/ai/CAIManager.h"
#include "fswth/hud/hud_misc/HUDManager.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/input/InputSysTouch.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/main/GameWorld.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/ui/UICompass.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

static bool s_bShow = true;
static int hideAtStartupCounter = 4;

namespace {

// Another space for a while: before the camera, one unit away
class CCamRelStates {
public:
    // The original has two matrices, for 4:3 and for wide displays, where the parts keep their size and place in the
    // middle; this makes one for every shape of the display.
    void SetupStates(ZeroCamera *, bool) {
        XBVideo &video = *XBVideo::GetVideo();
        video.EndScene();
        ZeroMatrix proj;
        const float wide = std::max(video.GetAspectRatio() * 0.75f, 1.0f), tall = std::max(4.0f / 3.0f / video.GetAspectRatio(), 1.0f);
        proj.front___.Set(0.0f, 0.0f, 1.0000833f, 1.0f);
        proj.up___.Set(0.0f, 1.5890049f * s_TVScaleDown / tall, 0.0f, 0.0f);
        proj.right___.Set(1.1917536f * s_TVScaleDown / wide, 0.0f, 0.0f, 0.0f);
        proj.posit___.Set(0.0f, 0.0f, -0.10000833f, 0.0f);
        video.OverrideState(ZERO_RENDERSTATE_ZWRITEENABLE, 0);
        video.OverrideState(ZERO_RENDERSTATE_ZFUNC, 0x207);
        _SavedProjMat = video._mProjMatrix;
        _SavedViewMat = video._mViewMatrix;
        video.SetProjMatrix(proj);
        video.SetViewMatrix(GetIdentityMatrix());
        _SavedTweakColor = video._TweakColor;
        video._TweakColor = ZeroColor::WHITE;
        video.BeginScene();
    }

    void RestoreStates(ZeroCamera *) {
        ZeroVideo &video = *ZeroVideo::GetVideo();
        video.EndScene();
        video.ClearOverride(ZERO_RENDERSTATE_ZWRITEENABLE);
        video.ClearOverride(ZERO_RENDERSTATE_ZFUNC);
        video.SetViewMatrix(_SavedViewMat);
        video.SetProjMatrix(_SavedProjMat);
        video._TweakColor = _SavedTweakColor;
        video.BeginScene();
    }

private:
    ZeroMatrix _SavedProjMat;
    ZeroMatrix _SavedViewMat;
    ZeroColor _SavedTweakColor;
};

}  // namespace

// Not in the first frames of a level, in cut scenes, when the player has switched it off, when the game is over
static bool IsVisible() {
    if (hideAtStartupCounter-- >= 1)
        return false;
    hideAtStartupCounter = 0;
    return true;
}

static bool IsAllowed() {
    const CCinematicManager &cinematic = CCinematicManager::Get();
    return !(s_UIOpt >> 9 & 1) && (cinematic._Border <= 0.0f || cinematic._BorderDelta < 0.0f) &&
            !(CHUDCmd::Get()._Flags & 0x1000) && !CScriptManager::Get()._bGameOver;
}

void DrawGrenadeCursor(ZeroCamera *pCam) {
    if (IsVisible() && !CReplayManager::Get()._pPlaybackData && IsAllowed())
        CGrenadeCursor::Get().Submit(pCam);
}

static void SubmitWorldMeshes(ZeroCamera *pCam) {
    MovementCursor().Submit(pCam);
    HUDManager::Submit();
}

static void SubmitCameraRelativeMeshes(ZeroCamera *pCam) {
    CCamRelStates states;
    states.SetupStates(pCam, false);
    if (g_bNoUSDamage && CGameWorld::_pDefaultFont)
        CGameWorld::_pDefaultFont->Draw("GOD MODE", 40, 430, ZeroColor::WHITE, 0, ZeroColor(0u), -1);
    HUDManager::SubmitCameraRelative();
    MovementCursor().SubmitCameraRelative(pCam);
    states.RestoreStates(pCam);
}

static void SubmitMisc(ZeroCamera *pCam) {
    CUICompass::Get().Render(pCam);
}

void DrawInterfaces(ZeroCamera *camera) {
    if (!IsVisible())
        return;
    if (!split_screen::IsActive())
        g_HUDSubtitleTicker.Submit(camera);
    g_HUDMessageTicker->Submit(camera);
    if (!IsAllowed())
        return;
    SubmitWorldMeshes(camera);
    SubmitMisc(camera);
    SubmitCameraRelativeMeshes(camera);
}

void SkipInterfaces(ZeroCamera *camera) {
    IsVisible();  // DrawGrenadeCursor's
    if (IsVisible() && IsAllowed())
        CUICompass::Get().ChooseObjective(camera);
}

void DrawTouch(ZeroCamera *camera) {
    if (!mission_touch::IsActive())
        return;
    CCamRelStates states;
    states.SetupStates(camera, false);
    mission_touch::Submit(camera);
    states.RestoreStates(camera);
}

// What the players of a split screen see once, over all the windows
void DrawSharedInterfaces(ZeroCamera *camera) {
    if (IsVisible())
        g_HUDSubtitleTicker.Submit(camera);
}

void ShowInterfaces(bool bShow) {
    s_bShow = bShow;
}

}  // namespace fswth

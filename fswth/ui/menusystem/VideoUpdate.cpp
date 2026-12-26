#include "fswth/ui/menusystem/VideoUpdate.h"

#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/files.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/video/CStartFilm.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static const float ratioHDTV = 16.0f / 9.0f;
ZeroStrT<64> g_szVideoName;
CUIDataRegistryObj g_RegistryTHQLogoUpdate("THQLogoUpdate", reinterpret_cast<void *>(THQLogoUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryPandemicLogoUpdate("PandemicLogoUpdate", reinterpret_cast<void *>(PandemicLogoUpdate),
        eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMovieUpdate("MovieUpdate", reinterpret_cast<void *>(MovieUpdate), eRegUpdateFunction);
CUIDataRegistryObj g_RegistryMovieRender("MovieRender", reinterpret_cast<void *>(MovieRender), eRegRenderFunction);

static float s_ScreenWidth = 640.0f, s_ScreenHeight = 480.0f;

// The movies are wide: over the middle of a 4:3 picture, over the whole of a wide one. A display that is wider still has
// black at their sides (the original would stretch them). A PS2's attract film is not: it is the 4:3 in the middle.
void InitVideo(ZeroStrT<64> &filename) {
    const uint32_t start = globals._videoFrameCount;
    if (globals._bvideoPaused && globals._pausedVideoName.CompareCaseInsensitive(filename)) {
        globals._video.Pause(false);
        globals._bvideoPaused = false;
    } else {
        globals._video.Cleanup();
        globals._bVideoDone = false;
        globals._videoFrameCount = 0;
        globals._video.Load(filename, true);
    }
    if (start) {
        globals._video.SetCurrFrame(start);
        globals._videoFrameCount = 0;
    }
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    if (pVideo && pVideo->GetBackbuffer()) {
        s_ScreenWidth = static_cast<float>(pVideo->GetBackbuffer()->widthInPixels);
        s_ScreenHeight = static_cast<float>(pVideo->GetBackbuffer()->heightInPixels);
    }
    float width = s_ScreenWidth, height = s_ScreenHeight;
    if (pVideo && pVideo->_pCamera && pVideo->_pCamera->GetAspectRatio() < ratioHDTV)
        height = s_ScreenWidth / ratioHDTV;
    else if (pVideo && static_cast<XBVideo *>(pVideo)->GetWide() > 1.35f && !AsOriginal())
        width = s_ScreenWidth * 4.0f / 3.0f;  // beyond the 4:3 in the middle, but not over everything
    if (files::IsPs2Attract(filename)) {
        // a pixel more on both sides: one as wide as the 4:3 in the middle would be drawn over all of a wider display
        const bool wide = pVideo && static_cast<XBVideo *>(pVideo)->GetWide() > 1.0f;
        width = s_ScreenWidth + (wide ? 2.0f : 0.0f);
        height = s_ScreenHeight;
    }
    const int top = static_cast<int>((s_ScreenHeight - height) * 0.5f);
    const int left = static_cast<int>((s_ScreenWidth - width) * 0.5f);
    globals._video.SetRect(CRect{left, top, static_cast<int>(static_cast<float>(left) + width), static_cast<int>(static_cast<float>(top) + height)});
}

void MovieUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (!times) {
        InitVideo(globals._szMovieName);
        g_InputSysManager->_LogicalDigitalData[26]._bLogical = false;  // SKIP_VIDEO
    }
    globals._video.Update(times);
    if (!globals._video.isEOF())
        return;
    if (globals._video.GetReplayFlag()) {
        InitVideo(globals._szMovieName);
        return;
    }
    globals._bVideoDone = true;
    globals._videoFrameCount = 0;
}

// QoL: the logos can be left out, for the port's own film in place of the first one or for nothing
static bool IsLogoLeftOut(bool bFirst) {
    const fsw::StartFilm choice = CStartFilm::Choice();
    return choice == fsw::StartFilm::Off || (choice == fsw::StartFilm::New && !bFirst);
}

void THQLogoUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (IsLogoLeftOut(true)) {
        globals._bVideoDone = true;
        return;
    }
    if (!times)
        globals._szMovieName.Set(CStartFilm::Choice() == fsw::StartFilm::New ? CStartFilm::NAME : "THQ.bik");
    MovieUpdate(dt, pControl, bSelected, times);
}

void PandemicLogoUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times) {
    if (IsLogoLeftOut(false)) {
        globals._bVideoDone = true;
        return;
    }
    if (!times)
        globals._szMovieName.Set("Pandemic.bik");
    MovieUpdate(dt, pControl, bSelected, times);
}

void MovieRender(CUIControl *pControl, ZeroMatrix &parentMatrix, ZeroCamera *pCam, float currentChildOffset) {
    globals._video.Submit(pCam, parentMatrix);
    if (!CMenuSystem::Get()._bShellActive || !globals._video.GetFilename().ContainsCaseInsensitive("attract") || files::IsPs2Attract(globals._video.GetFilename()))
        return;
    if (CUIFont *pFont = CUIFont::GetFont(CRC("BookAntiguaBold14"))) {
        const ZeroVideo *pVideo = ZeroVideo::GetVideo();
        pFont->DrawEx(LocationGetString("UI.Shell.StartMenu.PressStart"), static_cast<float>(pVideo->_Width) * 0.5f,
                static_cast<float>(pVideo->_Height) - 80.0f, 0, 0, ZeroColor(0xffffffff), 0xc5, ZeroColor(0u), -1);
    }
}

}  // namespace fswth

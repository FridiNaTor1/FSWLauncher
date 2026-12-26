#include "fswth/script/debugmenu/CReplayMenu.h"

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

[[maybe_unused]] static ZeroColor BACKGROUND_COLOR = ZeroColor(0x64000000);

CReplayMenu::CReplayMenu() : _bFullscreen(false) {
    _pTopDisplay = new CFrame;
    _pTopDisplay->SetRelativePosition(ZeroVector2(0.5f, 0.07f));
    _pTopDisplay->SetRelativeSize(ZeroVector2(1.0f, 0.14f));
    _pTopDisplay->SetBackgroundTopColor(BACKGROUND_COLOR);
    _pTopDisplay->SetBackgroundBottomColor(BACKGROUND_COLOR);
    _pBottomDisplay = new CFrame;
    _pBottomDisplay->SetRelativePosition(ZeroVector2(0.5f, 0.85f));
    _pBottomDisplay->SetRelativeSize(ZeroVector2(1.0f, 0.3f));
    _pBottomDisplay->SetBackgroundTopColor(BACKGROUND_COLOR);
    _pBottomDisplay->SetBackgroundBottomColor(BACKGROUND_COLOR);
    _pSliderBar = new CFrame;
    _pSliderBar->SetRelativePosition(ZeroVector2(0.5f, 0.75f));
    _pSliderBar->SetRelativeSize(ZeroVector2(0.6f, 0.03f));
    _pSliderBar->SetBackgroundTopColor(ZeroColor(0, 0, 0, 0xff));
    _pSliderBar->SetBackgroundBottomColor(ZeroColor(0, 0, 0, 0xff));
}

CReplayMenu::~CReplayMenu() {
    delete _pTopDisplay;
    delete _pBottomDisplay;
    delete _pSliderBar;
}

void CReplayMenu::Render(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    CFrame::Render(pCamera, mParentMatrix);
    RenderBackground(pCamera, mParentMatrix);
    RenderSlider(pCamera);
    RenderButtons(pCamera, mParentMatrix);
}

// The slider's outline; its lower edge is two lines, four pixels apart.

void CReplayMenu::RenderSlider(ZeroCamera *pCamera) {
    const ZeroColor color(0xff, 0xff, 0xff, 100);
    const ZeroVector2 vCenter = _pSliderBar->GetCenter();
    const float left = vCenter.x - _pSliderBar->GetWidth() * 0.5f;
    const float right = _pSliderBar->GetWidth() + left;
    const float top = vCenter.y - _pSliderBar->GetHeight() * 0.5f;
    const float bottom = _pSliderBar->GetHeight() + top;
    RenderLine(pCamera, ZeroVector3(right, top, 0.0f), ZeroVector3(left, top, 0.0f), color);
    RenderLine(pCamera, ZeroVector3(right, bottom, 0.0f), ZeroVector3(right, top, 0.0f), color);
    RenderLine(pCamera, ZeroVector3(left, bottom, 0.0f), ZeroVector3(right, bottom, 0.0f), color);
    RenderLine(pCamera, ZeroVector3(left, top, 0.0f), ZeroVector3(left, bottom, 0.0f), color);
    RenderLine(pCamera, ZeroVector3(right, bottom - 4.0f, 0.0f), ZeroVector3(left, bottom - 4.0f, 0.0f), color);
}

void CReplayMenu::RenderBackground(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    const ZeroColor color(0xff, 0xff, 0xff, 100);
    _pTopDisplay->Render(pCamera, mParentMatrix);
    _pBottomDisplay->Render(pCamera, mParentMatrix);
    _pSliderBar->Render(pCamera, mParentMatrix);
    const ZeroVector2 vTop = _pTopDisplay->GetCenter();
    const float topEdge = _pTopDisplay->GetHeight() * 0.5f + vTop.y;
    const float topWidth = _pTopDisplay->GetWidth() * 0.5f;
    RenderLine(pCamera, ZeroVector3(vTop.x - topWidth, topEdge, 0.0f), ZeroVector3(vTop.x + topWidth, topEdge, 0.0f),
            color);
    const ZeroVector2 vBottom = _pBottomDisplay->GetCenter();
    const float bottomEdge = vBottom.y - _pBottomDisplay->GetHeight() * 0.5f;
    const float bottomWidth = _pBottomDisplay->GetWidth() * 0.5f;
    RenderLine(pCamera, ZeroVector3(vBottom.x - bottomWidth, bottomEdge, 0.0f),
            ZeroVector3(vBottom.x + bottomWidth, bottomEdge, 0.0f), color);
    if (_bFullscreen)
        return;
    CUIFont *pFont = CUIFont::GetFont(CRC("CONSOLE"));
    const wchar *pTitle = LocationGetString(CRC("UI.Replay.Title"));
    const float x = vTop.x - static_cast<float>(pFont->GetWidth(pTitle, true, -1)) * 0.5f;
    const float y = topEdge - static_cast<float>(pFont->GetHeight(true)) * 1.5f;
    pFont->Draw(pTitle, x, y, ZeroColor(0xff, 0xff, 0xff, 0xff), 0, ZeroColor(0u), -1);
}

void CReplayMenu::RenderButtons(ZeroCamera *pCamera, const ZeroMatrix &mParentMatrix) {
    CUIFont *pFont = CUIFont::GetFont(CRC("Console"));
    if (!CUIFont::GetFont(CRC("BookAntiguaBold12")) || !pFont)
        return;
    const auto draw = [pFont](const char *pKey, float x, float y) {
        pFont->Draw(LocationGetString(CRC(pKey)), x, y, ZeroColor(0xff, 0xff, 0xff, 0xff), 0, ZeroColor(0u), -1);
    };
    const bool bCineractive = CCinematicManager::Get()._bCineractiveMode;
    const float width = _pBottomDisplay->GetWidth();
    const float lineHeight = static_cast<float>(pFont->GetHeight(true));
    const ZeroVector2 vCenter = _pBottomDisplay->GetCenter();
    if (_bFullscreen) {
        draw("UI.Replay.ShowControls", lineHeight * 2.5f + (vCenter.x - width * 0.5f),
                lineHeight * 1.5f + _pSliderBar->GetCenter().y);
        return;
    }
    const float columns[4] = {width * 0.0859375f, width * 0.2421875f, width * 0.4296875f, width * 0.671875f};
    float y = lineHeight * 3.0f + (vCenter.y - _pBottomDisplay->GetHeight() * 0.5f);
    CReplayManager &replay = CReplayManager::Get();
    if (!bCineractive)
        draw("UI.Replay.Zoom", columns[0], y);
    if (replay.CanEnterLevel())
        draw("UI.Replay.EnterGame", columns[1], y);
    draw("UI.Replay.Restart", columns[2], y);
    draw("UI.Replay.JumpTime", columns[3], y);
    y += lineHeight * 2.0f;
    draw(replay._bWasPaused || replay._bLocked ? "UI.Replay.Play" : "UI.Replay.Pause", columns[0], y);
    draw("UI.Replay.Quit", columns[1], y);
    draw("UI.Replay.FullScreen", columns[2], y);
    if (!bCineractive)
        draw("UI.Replay.NextTeam", columns[3], y);
}

void CReplayMenu::Update(float fElapsedTime) {
    _pTopDisplay->Update(fElapsedTime);
    _pBottomDisplay->Update(fElapsedTime);
}

ZeroVector3 CReplayMenu::GetSliderPos(float fPercentComplete) {
    const ZeroVector2 vCenter = _pSliderBar->GetCenter();
    const float left = vCenter.x - _pSliderBar->GetWidth() * 0.5f;
    return ZeroVector3(_pSliderBar->GetWidth() * fPercentComplete + left, vCenter.y, 0.0f);
}

float CReplayMenu::GetSliderHeight() {
    return _pSliderBar->GetHeight();
}

void CReplayMenu::ToggleFullscreen() {
    _bFullscreen = !_bFullscreen;
    const float fHeight = _bFullscreen ? 0.2f : 0.3f;
    const float fCenter = 1.0f - fHeight * 0.5f;
    _pBottomDisplay->SetRelativePosition(ZeroVector2(0.5f, fCenter));
    _pBottomDisplay->SetRelativeSize(ZeroVector2(1.0f, fHeight));
    _pSliderBar->SetRelativePosition(ZeroVector2(0.5f, fCenter - fHeight * 0.5f + 0.05f));
    _pSliderBar->SetRelativeSize(ZeroVector2(0.6f, 0.03f));
}

}  // namespace fswth

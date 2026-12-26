#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"

#include <algorithm>
#include <initializer_list>

#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

local_players::PerPlayer<CHUDObjectiveBox> HUDObjectiveBox;

// Where a text's lower middle goes, in pixels: a point of the 640 x 480 picture
static ZeroPoint<int> BoxPos(int yOffset) {
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    return ZeroPoint<int>(static_cast<int>(pVideo->_Width) * HUDConfig.Int(HUD_CFG_INT_OBJECTIVE_POS_X) / 640,
            static_cast<int>(pVideo->_Height) * (HUDConfig.Int(HUD_CFG_INT_OBJECTIVE_POS_Y) + yOffset) / 480);
}

static void HideFrame(HUDFrame &frame, float time) {
    const ZeroPoint<int> pos = BoxPos(-23);
    const ZeroPoint<float> corner(static_cast<float>(pos.x), static_cast<float>(pos.y));
    frame.SetArea(ZeroArea<float>(corner, corner), time);
}

static void ShowTextInFrame(HUDFrame &frame, CHUDTextWordWrap &text, const wchar *pText, int yOffset, float &timer, bool bRestart, float time) {
    text.SetPos(BoxPos(yOffset));
    text.SetLineLen(HUDConfig.Int(HUD_CFG_INT_OBJECTIVE_LINE_LEN));
    text.SetText(pText);
    const ZeroPoint<int> border(HUDConfig.Int(HUD_CFG_INT_OBJECTIVE_BORDER_X), HUDConfig.Int(HUD_CFG_INT_OBJECTIVE_BORDER_Y));
    const ZeroArea<int> &area = text.GetArea();
    const ZeroArea<float> frameArea(
            ZeroPoint<float>(static_cast<float>(area.p0.x - border.x), static_cast<float>(area.p0.y - border.y)),
            ZeroPoint<float>(static_cast<float>(area.p1.x + border.x), static_cast<float>(area.p1.y + border.y)));
    if (bRestart)
        timer = time;
    frame.SetArea(frameArea, timer);
    frame.SetAlpha(1.0f, timer);
}

void CHUDObjectiveBox::Setup() {
    for (CHUDTextWordWrap *pText : {&_Text, &_DistText, &_SaveText})
        pText->_FontFlags = 0xc0;
    SetHiddenArea(0.0f);
    _SaveState = _DistState = _State = STATE_HIDDEN;
    _HideDist = true;
    for (HUDFrame *pFrame : {&_Frame, &_DistFrame, &_SaveFrame})
        pFrame->Setup(CRC("1_HUD_INFOBKGR"), CRC("1_HUD_TEXTBKGRRND"), CRC("4_HUD_TEXTFRAME"));
    _DistCDTimer = _CDTimer = _SaveCDTimer = 0.0f;
    const float textTime = HUDConfig.Float(HUD_CFG_FLT_OBJECTIVE_TEXT_TIME);
    for (CHUDTextWordWrap *pText : {&_Text, &_DistText, &_SaveText})
        pText->SetAlpha(0.0f, textTime);
    HideFrame(_SaveFrame, 0.0f);
    _Notices.clear();
    _NoticeTimer = _NoticeDelay = 0.0f;
}

void CHUDObjectiveBox::Update(float dt) {
    for (HUDFrame *pFrame : {&_Frame, &_DistFrame, &_SaveFrame}) {
        pFrame->SetBackColor(s_HUDGroup1Color);
        pFrame->SetForeColor(s_HUDGroup4Color);
        pFrame->Update(dt);
    }
    for (CHUDTextWordWrap *pText : {&_Text, &_DistText, &_SaveText})
        pText->Update(dt);
    const float textTime = HUDConfig.Float(HUD_CFG_FLT_OBJECTIVE_TEXT_TIME);
    const float frameTime = HUDConfig.Float(HUD_CFG_FLT_OBJECTIVE_FRAME_TIME);

    _CDTimer -= dt;
    if (_CDTimer <= 0.0f) {
        _CDTimer = 0.0f;
        if (_State == STATE_FRAME_GROW) {
            _Text.SetAlpha(1.0f, textTime);
            _DistText.SetAlpha(1.0f, textTime);
            _State = STATE_SHOWN;
        } else if (_State == STATE_SHOWN) {
            _Text.SetAlpha(1.0f, textTime);
        } else if (_State == STATE_TEXT_FADE_OUT) {
            SetHiddenArea(frameTime);
            _Frame.SetAlpha(0.0f, frameTime);
            _DistFrame.SetAlpha(0.0f, frameTime);
            _State = STATE_HIDDEN;
        }
    }
    if (_HideDist) {
        _DistFrame.SetAlpha(0.0f, 0.0f);
        _DistText.SetAlpha(0.0f, 0.0f);
    } else {
        _DistText.SetAlpha(1.0f, textTime);
    }

    _NoticeTimer = std::max(_NoticeTimer - dt, 0.0f);
    _NoticeDelay = std::max(_NoticeDelay - dt, 0.0f);
    const CCinematicManager &cinematic = CCinematicManager::Get();
    if (!_Notices.empty() && _NoticeTimer == 0.0f && _NoticeDelay == 0.0f && (cinematic._Border <= 0.0f || cinematic._BorderDelta < 0.0f)
            && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE)) {
        _NoticeText = _Notices.front().text;
        _NoticeTimer = _Notices.front().seconds;
        SetSaveText(LocationGetString(_NoticeText), _NoticeTimer);
        _Notices.pop_front();
    }

    _SaveCDTimer -= dt;
    if (_SaveCDTimer <= 0.0f) {
        _SaveCDTimer = 0.0f;
        if (_SaveState == STATE_FRAME_GROW) {
            _SaveText.SetAlpha(1.0f, 0.0f);
            _SaveState = STATE_SHOWN;
        } else if (_SaveState == STATE_SHOWN) {
            _SaveText.SetAlpha(1.0f, 0.0f);
            _SaveVisibleTimer -= dt;
            if (_SaveVisibleTimer < 0.0f)
                _SaveState = STATE_TEXT_FADE_OUT;
        } else if (_SaveState == STATE_TEXT_FADE_OUT) {
            HideFrame(_SaveFrame, frameTime);
            _SaveFrame.SetAlpha(0.0f, frameTime);
            _SaveState = STATE_HIDDEN;
            _SaveText.SetAlpha(0.0f, textTime);
        }
    }
}

void CHUDObjectiveBox::Submit(ZeroCamera *pCam, bool bIronMan) {
    const ZeroColor color = HUDConfig.Color(HUD_CFG_INT_COMPASS_TEXT);
    _SaveText.Submit(color);
    if (bIronMan)
        return;
    _Text.Submit(color);
    if (!_HideDist)
        _DistText.Submit(color);
}

void CHUDObjectiveBox::ShowText(const wchar *Text) {
    if (!Text || !*Text) {
        Hide();
        return;
    }
    ShowTextInFrame(_Frame, _Text, Text, 0, _CDTimer, _State == STATE_HIDDEN || _State == STATE_TEXT_FADE_OUT,
            HUDConfig.Float(HUD_CFG_FLT_OBJECTIVE_FRAME_TIME));
    _State = STATE_FRAME_GROW;
}

void CHUDObjectiveBox::ShowDistance(const wchar *pText) {
    ShowTextInFrame(_DistFrame, _DistText, pText, -38, _CDTimer, false, 0.0f);
}

void CHUDObjectiveBox::Hide() {
    if (_State == STATE_HIDDEN || _State == STATE_TEXT_FADE_OUT)
        return;
    const float textTime = HUDConfig.Float(HUD_CFG_FLT_OBJECTIVE_TEXT_TIME);
    _Text.SetAlpha(0.0f, textTime);
    _DistText.SetAlpha(0.0f, textTime);
    _CDTimer = _DistCDTimer = textTime;
    _State = _DistState = STATE_TEXT_FADE_OUT;
}

void CHUDObjectiveBox::SetHiddenArea(float Time) {
    HideFrame(_Frame, Time);
    HideFrame(_DistFrame, Time);
}

void CHUDObjectiveBox::ShowSave(const wchar *Text) {
    if (!Text || !*Text) {
        Hide();
        return;
    }
    if (_NoticeTimer > 0.0f)
        _Notices.push_front({_NoticeText, std::max(_NoticeTimer, 3.0f)});
    _NoticeTimer = 0.0f;
    _NoticeDelay = 1.0f;
    SetSaveText(Text, 1.0f);
}

void CHUDObjectiveBox::SetSaveText(const wchar *Text, float Seconds) {
    ShowTextInFrame(_SaveFrame, _SaveText, Text, 48, _SaveCDTimer,
            _SaveState == STATE_HIDDEN || _SaveState == STATE_TEXT_FADE_OUT, 0.0f);
    _SaveState = STATE_FRAME_GROW;
    _SaveVisibleTimer = Seconds;
}

void CHUDObjectiveBox::ShowNotice(CRC Text, float Seconds) {
    _Notices.push_back({Text, Seconds});
}

void CHUDObjectiveBox::HideSave() {
    if (_SaveState == STATE_HIDDEN || _SaveState == STATE_TEXT_FADE_OUT)
        return;
    _SaveCDTimer = HUDConfig.Float(HUD_CFG_FLT_OBJECTIVE_TEXT_TIME);
    _SaveText.SetAlpha(0.0f, _SaveCDTimer);
    _SaveState = STATE_TEXT_FADE_OUT;
}

void CHUDObjectiveBox::SetFont(CUIFont *pFont) {
    _Text.SetFont(pFont);
    _DistText.SetFont(pFont);
    _SaveText.SetFont(pFont);
}

void CHUDObjectiveBox::HideDist(bool bHide) {
    _HideDist = bHide;
}

CHUDObjectiveBox::TState CHUDObjectiveBox::GetState() {
    return _State;  // inlined
}

void CHUDObjectiveBox::SetDistHiddenArea(float Time) {
    HideFrame(_DistFrame, Time);
}

void CHUDObjectiveBox::Clear() {
    for (HUDFrame *pFrame : {&_Frame, &_DistFrame, &_SaveFrame})
        pFrame->Clear();
    for (CHUDTextWordWrap *pText : {&_Text, &_DistText, &_SaveText})
        pText->Clear();
}

CHUDObjectiveBox::CHUDObjectiveBox()
    : _DistState(STATE_UNINIT), _State(STATE_UNINIT), _HideDist(false), _DistCDTimer(0.0f), _CDTimer(0.0f),
      _SaveState(STATE_UNINIT), _SaveCDTimer(0.0f), _SaveVisibleTimer(0.0f) {}

CHUDObjectiveBox::~CHUDObjectiveBox() {}

}  // namespace fswth

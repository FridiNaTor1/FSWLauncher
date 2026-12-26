#include "fswth/hud/hud_util/HUDTextTicker.h"

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

HUDTextTicker g_HUDSubtitleTicker;
local_players::PerPlayer<HUDTextTicker> g_HUDMessageTicker;
HUDTextTicker g_SHLPlayerTicker;

void HUDTextTicker::Clear() {
    _yPos = 0.0f;
    _Speed = 40.0f;
    _Space = 40.0f;
    _pFont = nullptr;
    _Color = ZeroColor(0xff, 0xff, 0xff, 0xff);
    _Queue.RemoveAll();
}

void HUDTextTicker::ClearQueue() {
    _Queue.RemoveAll();
}

// Each text starts once the one before it has left room at the right edge.
void HUDTextTicker::Update(float dt) {
    const float width = static_cast<float>(ZeroVideo::GetVideo()->_Width);
    for (auto it = _Queue.GetHead(); it;) {
        TickerItem &item = *it;
        item._bActive = true;
        item._xPos -= _Speed * dt;
        const float end = item._Width + _Space + item._xPos;
        if (width < end)
            break;
        if (end >= 0.0f) {
            ++it;
        } else {
            _Queue.Remove(_Queue.first);
            it = _Queue.GetHead();
        }
    }
}

void HUDTextTicker::Submit(ZeroCamera *pCam) {
    if (CReplayManager::Get()._pPlaybackData || !_pFont)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    for (auto it = _Queue.GetHead(); it && pVideo->_pCamera; ++it) {
        const TickerItem &item = *it;
        if (!item._bActive)
            break;
        const ZeroColor shadow(static_cast<unsigned char>(_Color.r * 0.1f), static_cast<unsigned char>(_Color.g * 0.1f),
                static_cast<unsigned char>(_Color.b * 0.1f), _Color.a);
        _pFont->Draw(item._String, static_cast<float>(static_cast<int>(item._xPos)),
                static_cast<float>(static_cast<int>(_yPos)), _Color, 2, shadow, -1);
    }
}

void HUDTextTicker::SetFont(CUIFont *pFont) {
    _pFont = pFont;
    for (auto it = _Queue.GetHead(); it; ++it)
        (*it)._Width = pFont ? static_cast<float>(pFont->GetWidth((*it)._String, true, -1)) : 0.0f;
}

void HUDTextTicker::AddString(const wchar *pString) {
    TickerItem &item = _Queue.Append()->info;
    str::Copy(item._String, pString, 512);
    item._bActive = false;
    item._xPos = static_cast<float>(ZeroVideo::GetVideo()->_Width);
    item._Width = _pFont ? static_cast<float>(_pFont->GetWidth(pString, true, -1)) : 0.0f;
}

void HUDTextTicker::AddKey(CRC key) {
    AddString(LocationGetString(key));
}

void HUDTextTicker::SetPos(float yPos) {
    _yPos = yPos;
}

void HUDTextTicker::SetColor(const ZeroColor &value) {
    _Color = value;  // inlined
}

void HUDTextTicker::SetSpeed(float value) {
    _Speed = value;  // inlined
}

void HUDTextTicker::SetSpace(float value) {
    _Space = value;  // inlined
}

HUDTextTicker::HUDTextTicker()
    : _yPos(0.0f), _Color(0xff, 0xff, 0xff, 0xff), _Speed(40.0f), _Space(40.0f), _pFont(nullptr) {
}

HUDTextTicker::~HUDTextTicker() {
}

}  // namespace fswth

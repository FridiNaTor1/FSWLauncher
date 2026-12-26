#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class HUDTextTicker {
public:
    struct TickerItem {
        wchar _String[512];
        bool _bActive;
        float _Width;
        float _xPos;
    };
    typedef ZeroList<HUDTextTicker::TickerItem> TickerList;

    HUDTextTicker(const HUDTextTicker &) = default;
    HUDTextTicker();
    ~HUDTextTicker();
    void Clear();
    void ClearQueue();
    void Update(float dt);
    void Submit(ZeroCamera *pCam);
    void SetPos(float);
    void SetColor(const ZeroColor &);
    void SetSpeed(float);
    void SetSpace(float);
    void SetFont(CUIFont *pFont);
    void AddKey(CRC);
    void AddString(const wchar *pString);
    HUDTextTicker &operator=(const HUDTextTicker &) = default;

    float _yPos;
    ZeroColor _Color;
    float _Speed;
    float _Space;
    CUIFont *_pFont;
    ZeroList<HUDTextTicker::TickerItem> _Queue;
};

extern HUDTextTicker g_HUDSubtitleTicker;
extern local_players::PerPlayer<HUDTextTicker> g_HUDMessageTicker;
extern HUDTextTicker g_SHLPlayerTicker;

}  // namespace fswth

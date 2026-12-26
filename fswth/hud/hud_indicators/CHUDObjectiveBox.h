#pragma once
#include <deque>

#include "fswth/fwd.h"
#include "fswth/hud/hud_util/CHUDTextWordWrap.h"
#include "fswth/hud/hud_util/HUDFrame.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

class CHUDObjectiveBox {
public:
    enum TState : int {
        STATE_UNINIT, STATE_HIDDEN, STATE_FRAME_GROW, STATE_SHOWN, STATE_TEXT_FADE_OUT,
    };

    CHUDObjectiveBox(const CHUDObjectiveBox &) = default;
    CHUDObjectiveBox();
    ~CHUDObjectiveBox();
    void Setup();
    void SetFont(CUIFont *);
    void Update(float dt);
    void Submit(ZeroCamera *pCam, bool bIronMan);
    void ShowText(const wchar *Text);
    void ShowDistance(const wchar *pText);
    void Hide();
    void HideDist(bool);
    CHUDObjectiveBox::TState GetState();
    void ShowSave(const wchar *Text);
    // Ours: in the place of "Saving...", for so many seconds; one after the other, not before the end of a cut scene, and once
    // more when a ShowSave came into it
    void ShowNotice(CRC Text, float Seconds);
    void HideSave();
    void SetHiddenArea(float Time);
    void SetDistHiddenArea(float);
    void Clear();
    CHUDObjectiveBox &operator=(const CHUDObjectiveBox &) = default;
    void SetSaveText(const wchar *Text, float Seconds);

    HUDFrame _Frame;
    CHUDTextWordWrap _Text;
    HUDFrame _DistFrame;
    CHUDTextWordWrap _DistText;
    CHUDObjectiveBox::TState _DistState;
    CHUDObjectiveBox::TState _State;
    bool _HideDist;
    float _DistCDTimer;
    float _CDTimer;
    HUDFrame _SaveFrame;
    CHUDTextWordWrap _SaveText;
    CHUDObjectiveBox::TState _SaveState;
    float _SaveCDTimer;
    float _SaveVisibleTimer;
    struct Notice {
        CRC text;
        float seconds;
    };
    std::deque<Notice> _Notices;
    CRC _NoticeText;  // the one that is shown, or was last
    float _NoticeTimer = 0.0f;
    float _NoticeDelay = 0.0f;  // as long as the box belongs to a ShowSave
};

extern local_players::PerPlayer<CHUDObjectiveBox> HUDObjectiveBox;

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDIcon.h"

namespace fswth {

class CHUDBusyIndicator {
public:
    CHUDBusyIndicator(const CHUDBusyIndicator &) = default;
    CHUDBusyIndicator();
    ~CHUDBusyIndicator();
    void Init();
    void CleanUp();
    void Show(bool);
    bool IsVisible();
    virtual void Submit(ZeroCamera *pCam);
    virtual void Update(float dt);
    CHUDBusyIndicator &operator=(const CHUDBusyIndicator &) = default;

    HUDIcon _Icon;
    bool _bShow;
    int _AlphaBits;
};

}  // namespace fswth

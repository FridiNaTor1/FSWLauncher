#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/CHUDIconPanel.h"

namespace fswth {

class CHUDRadioFlash {
public:
    CHUDRadioFlash(const CHUDRadioFlash &) = default;
    CHUDRadioFlash();
    ~CHUDRadioFlash();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Submit(ZeroCamera *pCam);
    void SetParent(ZeroObject *);
    void AttachToSoldierBackpack(CSoldier *pSoldier);
    void Activate(float, float, float);
    void Deactivate();
    float GetDuration();
    CHUDRadioFlash &operator=(const CHUDRadioFlash &) = default;

    CHUDIconPanel _Panel;
    ZeroObject *_pParent;
    float _OnTime;
    float _OffTime;
    bool _bOn;
    float _FlashCDTimer;
    float _DurationCDTimer;
};

}  // namespace fswth

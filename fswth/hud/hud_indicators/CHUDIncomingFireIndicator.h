#pragma once
#include "fswth/fwd.h"

namespace fswth {

enum THUDIncomingFireDir : int {
    HUD_INCOMING_FIRE_DIR_LEFT, HUD_INCOMING_FIRE_DIR_RIGHT, HUD_INCOMING_FIRE_DIR_COUNT,
};

class CHUDIncomingFireIndicator {
public:
    CHUDIncomingFireIndicator(const CHUDIncomingFireIndicator &) = default;
    CHUDIncomingFireIndicator();
    ~CHUDIncomingFireIndicator();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Submit(ZeroCamera *pCam, THUDIncomingFireDir Dir);
    void SetAlphaMultiplier(float);
    CHUDIncomingFireIndicator &operator=(const CHUDIncomingFireIndicator &) = default;

    float _AlphaMultiplier;
};

class CHUDIncomingFireIndMgr {
public:
    CHUDIncomingFireIndMgr(const CHUDIncomingFireIndMgr &) = default;
    CHUDIncomingFireIndMgr();
    ~CHUDIncomingFireIndMgr();
    static CHUDIncomingFireIndMgr &Get();
    void Setup();
    void Cleanup();
    void Update(float);
    void Submit(ZeroCamera *);
    void IncomingFire(MBulletDetected &Msg);
    CHUDIncomingFireIndMgr &operator=(const CHUDIncomingFireIndMgr &) = default;

    CHUDIncomingFireIndicator _Indicator[2];
};

}  // namespace fswth

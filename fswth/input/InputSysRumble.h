#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

struct CRumble {
    void Reset(int iMode);
    void Update(InputSysRumbleManager &kInputMapManager, float dt);

    int _iRumbleMode;
    float _currentLinearRumbleLifeLeft;
    float _currentLinearRumbleLifeRight;
    float _currentLinearRumbleDecayLeft;
    float _currentLinearRumbleDecayRight;
    float _currentLinearRumbleFallOffLeft;
    float _currentLinearRumbleFallOffRight;
    bool _bRumbleLeftRightInterVal;
    bool _bRumbleLeftInterValLeftActive;
    float _rumbleLeftInterValStrength;
    float _rumbleRightInterValStrength;
    float _rumbleLeftRightIntervalDelay;
    float _currentRumbleLeftRightIntervalDelay;
};

class InputSysRumbleManager {
public:
    InputSysRumbleManager(const InputSysRumbleManager &) = default;
    InputSysRumbleManager();
    ~InputSysRumbleManager() = default;
    void Update(float dt);
    int GetRumblePlaybackMode();
    void SetRumbleModifyMode(bool bMenu);
    void SetRumblePlayMode(bool bMenu);
    void StartLinearFallofRumble(float startStrengthLeft, float lengthLeft, float startStrengthRight,
            float lengthRight);
    void StartRumbleInterval(float strengthLeft, float strengthRight, float delay);
    void AdjustRumbleIntervalStrength(float strengthLeft, float strengthRight);
    void StopRumbleInterval();
    void KillRumble();
    void SetRumbleFlag(bool flag);
    bool GetRumbleFlag();
    void SetRumble(float leftMotor, float rightMotor);
    InputSysRumbleManager &operator=(const InputSysRumbleManager &) = default;

    int _iPRumble;
    int _iMRumble;
    CRumble _akRumbles[2];
    bool _bRumbleEnabled;
    bool _bRumbleEnabled2;
};

extern local_players::PerPlayer<InputSysRumbleManager> g_InputSysRumbleManager;

}  // namespace fswth

#include "fswth/input/InputSysRumble.h"

#include "fswth/input/InputCallbackManager.h"
#include <algorithm>

#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/input/Input.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

local_players::PerPlayer<InputSysRumbleManager> g_InputSysRumbleManager;

InputSysRumbleManager::InputSysRumbleManager() :
    _iPRumble(0), _iMRumble(0), _bRumbleEnabled(false), _bRumbleEnabled2(true) {
    _akRumbles[0].Reset(0);
    _akRumbles[1].Reset(1);
}

void InputSysRumbleManager::Update(float dt) {
    _akRumbles[0].Update(*this, dt);
    _akRumbles[1].Update(*this, dt);
}

void InputSysRumbleManager::SetRumble(float leftMotor, float rightMotor) {
    if (!_bRumbleEnabled)
        leftMotor = rightMotor = 0.0f;
    const unsigned short levels[2] = {
        static_cast<unsigned short>(std::clamp(static_cast<int>(leftMotor * 65535.0f), 0, 0xffff)),
        static_cast<unsigned short>(std::clamp(static_cast<int>(rightMotor * 65535.0f), 0, 0xffff)),
    };
    Input::SetFeedback(static_cast<InputDeviceID>(g_InputSysPort->GetPrimaryPort()), levels, 2);
}

void InputSysRumbleManager::SetRumbleModifyMode(bool bMenu) {
    _iMRumble = bMenu;
}

void InputSysRumbleManager::SetRumblePlayMode(bool bMenu) {
    _iPRumble = bMenu;
}

void InputSysRumbleManager::StartLinearFallofRumble(float startStrengthLeft, float lengthLeft,
        float startStrengthRight, float lengthRight) {
    if (CReplayManager::Get().GetPlaybackStream() || !_bRumbleEnabled2)
        return;
    CRumble &rumble = _akRumbles[_iMRumble];
    rumble._currentLinearRumbleLifeLeft = lengthLeft;
    rumble._currentLinearRumbleDecayLeft = startStrengthLeft / lengthLeft;
    rumble._currentLinearRumbleLifeRight = lengthRight;
    rumble._currentLinearRumbleDecayRight = startStrengthRight / lengthRight;
    rumble._currentLinearRumbleFallOffLeft = startStrengthLeft;
    rumble._currentLinearRumbleFallOffRight = startStrengthRight;
    if (_iMRumble == _iPRumble)
        SetRumble(startStrengthLeft, startStrengthRight);
}

void InputSysRumbleManager::StartRumbleInterval(float strengthLeft, float strengthRight, float delay) {
    if (CReplayManager::Get().GetPlaybackStream())
        return;
    CRumble &rumble = _akRumbles[_iMRumble];
    rumble._currentRumbleLeftRightIntervalDelay = 0.0f;
    rumble._rumbleLeftInterValStrength = strengthLeft;
    rumble._rumbleRightInterValStrength = strengthRight;
    rumble._bRumbleLeftRightInterVal = true;
    rumble._bRumbleLeftInterValLeftActive = true;
    rumble._rumbleLeftRightIntervalDelay = delay;
}

void InputSysRumbleManager::AdjustRumbleIntervalStrength(float strengthLeft, float strengthRight) {
    if (CReplayManager::Get().GetPlaybackStream())
        return;
    _akRumbles[_iMRumble]._rumbleLeftInterValStrength = strengthLeft;
    _akRumbles[_iMRumble]._rumbleRightInterValStrength = strengthRight;
}

void InputSysRumbleManager::StopRumbleInterval() {
    if (!CReplayManager::Get().GetPlaybackStream())
        _akRumbles[_iMRumble]._bRumbleLeftRightInterVal = false;
}

void InputSysRumbleManager::KillRumble() {
    SetRumble(0.0f, 0.0f);
    _akRumbles[0].Reset(0);
    _akRumbles[1].Reset(1);
}

void InputSysRumbleManager::SetRumbleFlag(bool flag) {
    _bRumbleEnabled = flag;
}

bool InputSysRumbleManager::GetRumbleFlag() {
    return _bRumbleEnabled;
}

void CRumble::Reset(int iMode) {
    *this = {};
    _bRumbleLeftInterValLeftActive = true;
    _iRumbleMode = iMode;
}

void CRumble::Update(InputSysRumbleManager &kInputMapManager, float dt) {
    const bool play = _iRumbleMode == g_InputSysRumbleManager->_iPRumble;
    bool linear = false;
    const auto fallOff = [&](float &life, float &strength, float decay) {
        if (life <= 0.0f) {
            life = strength = 0.0f;
            return;
        }
        linear = true;
        strength -= decay * dt;
        if (strength < 0.0f)
            strength = 0.0f;
        life -= dt;
    };
    fallOff(_currentLinearRumbleLifeLeft, _currentLinearRumbleFallOffLeft, _currentLinearRumbleDecayLeft);
    fallOff(_currentLinearRumbleLifeRight, _currentLinearRumbleFallOffRight, _currentLinearRumbleDecayRight);
    if (linear && play) {
        kInputMapManager.SetRumble(_currentLinearRumbleFallOffLeft, _currentLinearRumbleFallOffRight);
        return;
    }
    if (!_bRumbleLeftRightInterVal) {
        if (play)
            kInputMapManager.SetRumble(0.0f, 0.0f);
        return;
    }
    _currentRumbleLeftRightIntervalDelay -= dt;
    if (_currentRumbleLeftRightIntervalDelay > 0.0f)
        return;
    _currentRumbleLeftRightIntervalDelay = _rumbleLeftRightIntervalDelay;
    _bRumbleLeftInterValLeftActive = !_bRumbleLeftInterValLeftActive;
    if (play)
        kInputMapManager.SetRumble(_bRumbleLeftInterValLeftActive ? _rumbleLeftInterValStrength : 0.0f,
                _bRumbleLeftInterValLeftActive ? 0.0f : _rumbleRightInterValStrength);
}

int InputSysRumbleManager::GetRumblePlaybackMode() {
    return _iPRumble;
}

}  // namespace fswth

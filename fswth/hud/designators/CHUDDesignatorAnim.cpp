#include "fswth/hud/designators/CHUDDesignatorAnim.h"

#include <algorithm>

#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"

namespace fswth {

static const float FLASH_TIME = 0.25f;
static const float FADE_TIME = 5.0f;
static const float ALPHA_SPEED = 4.0f;
static const float TEXT_ALPHA_SPEED = 0.01f * 30.0f;  // the original takes 0.01 off in each of its 30 pictures a second

CHUDDesignatorAnim::CHUDDesignatorAnim()
    : _FlashCDTimer(0.0f), _FlashDurationCDTimer(0.0f), _RoleFadeOutTimer(0.0f), _AlphaLevel(0.0f), _TextAlpha(0.0f),
      _FlashCDTimer2(0.0f), _Flags(NO_FLAGS) {}

// What comes out of hiding shows its name for a while.
void CHUDDesignatorAnim::SetFlag(CHUDDesignatorAnim::TFlags flag, bool b) {
    const bool bWasHidden = flag == HIDE && IsFlag(HIDE);
    _Flags = b ? _Flags | flag : _Flags & ~flag;
    if (bWasHidden && !IsFlag(HIDE)) {
        _RoleFadeOutTimer = FADE_TIME;
        _TextAlpha = 1.0f;
    }
}

void CHUDDesignatorAnim::ClearFlag(CHUDDesignatorAnim::TFlags flag) {
    SetFlag(flag, false);
}

void CHUDDesignatorAnim::InvertFlag(CHUDDesignatorAnim::TFlags flag) {
    _Flags ^= flag;  // inlined
}

bool CHUDDesignatorAnim::IsFlag(CHUDDesignatorAnim::TFlags flag) {
    return (_Flags & flag) != 0;  // inlined
}

const CHUDDesignatorVis &CHUDDesignatorAnim::GetVis() const {
    return _Vis;  // inlined
}

CHUDDesignatorVis &CHUDDesignatorAnim::GetVis() {
    return _Vis;  // inlined
}

void CHUDDesignatorAnim::Flash() {
    _Flags = (_Flags & ~FLASH_ON) | FLASHING;
    _FlashCDTimer = FLASH_TIME;
}

void CHUDDesignatorAnim::Flash(float duration) {
    _FlashDurationCDTimer = duration;
    _Flags = (_Flags & ~FLASH_ON) | FLASHING | FLASH_DURATION_VALID;
    _FlashCDTimer = FLASH_TIME;
}

void CHUDDesignatorAnim::EndFlash() {
    _Flags &= ~(FLASHING | FLASH_ON | FLASH_DURATION_VALID);
}

void CHUDDesignatorAnim::FlashColor(ZeroColor color, float duration) {
    _Vis._FlashColor = color;  // inlined
    _FlashCDTimer2 = duration;
}

void CHUDDesignatorAnim::Update(float dt) {
    _FlashCDTimer2 -= dt;
    if (_FlashCDTimer2 >= 0.0f) {
        _FlashCDTimer -= dt;
        if (_FlashCDTimer < 0.0f) {
            _Vis._bUseFlashColor = !_Vis._bUseFlashColor;
            _FlashCDTimer = FLASH_TIME;
        }
    } else {
        _Vis._bUseFlashColor = false;
        _FlashCDTimer2 = 0.0f;
    }
    if (IsFlag(FLASH_DURATION_VALID)) {
        _FlashDurationCDTimer -= dt;
        if (_FlashDurationCDTimer < 0.0f)
            EndFlash();
    }
    const float target = !IsFlag(HIDE) && (!IsFlag(FLASHING) || IsFlag(FLASH_ON)) ? 1.0f : 0.0f;
    const float change = target - _AlphaLevel, step = ALPHA_SPEED * dt;
    _AlphaLevel = Zero_abs(change) < step ? target : _AlphaLevel + (change < 0.0f ? -step : step);
    if (IsFlag(ALWAYSON)) {
        _TextAlpha = 1.0f;
    } else if (_RoleFadeOutTimer > 0.0f && !IsFlag(HIDE)) {
        _RoleFadeOutTimer -= dt;
        _TextAlpha = std::clamp(_TextAlpha - TEXT_ALPHA_SPEED * dt, 0.0f, 1.0f);
    } else {
        _TextAlpha = 0.0f;
    }
    _Vis._TextColor.a = static_cast<unsigned char>((IsFlag(FLASHING) ? _AlphaLevel : _TextAlpha) * 255.5f);
}

}  // namespace fswth

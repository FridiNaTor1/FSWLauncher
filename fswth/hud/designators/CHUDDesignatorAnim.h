#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/designators/CHUDDesignatorVis.h"

namespace fswth {

class CHUDDesignatorAnim {
public:
    enum TFlags : int {
        NO_FLAGS, FLASHING, FLASH_ON, FLASH_DURATION_VALID = 4, HIDE = 8, ALWAYSON = 16,
    };

    CHUDDesignatorAnim(const CHUDDesignatorAnim &) = default;
    CHUDDesignatorAnim();
    ~CHUDDesignatorAnim() = default;
    void SetFlag(CHUDDesignatorAnim::TFlags flag, bool b);
    void ClearFlag(CHUDDesignatorAnim::TFlags flag);
    void InvertFlag(CHUDDesignatorAnim::TFlags);
    bool IsFlag(CHUDDesignatorAnim::TFlags);
    void Update(float dt);
    const CHUDDesignatorVis &GetVis() const;
    CHUDDesignatorVis &GetVis();
    void Flash(float duration);
    void Flash();
    void EndFlash();
    void FlashColor(ZeroColor, float);
    CHUDDesignatorAnim &operator=(const CHUDDesignatorAnim &) = default;

    CHUDDesignatorVis _Vis;
    float _FlashCDTimer;
    float _FlashDurationCDTimer;
    float _RoleFadeOutTimer;
    float _AlphaLevel;
    float _TextAlpha;
    float _FlashCDTimer2;
    unsigned int _Flags;
};

}  // namespace fswth

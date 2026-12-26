#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum THUDDesignatorDirection : int {
    HUD_DESIGNATOR_UP, HUD_DESIGNATOR_RIGHT, HUD_DESIGNATOR_DOWN, HUD_DESIGNATOR_LEFT, HUD_DESIGNATOR_COUNT,
};

class CHUDDesignatorVis {
public:
    CHUDDesignatorVis(const CHUDDesignatorVis &) = default;
    CHUDDesignatorVis();
    ~CHUDDesignatorVis() = default;
    void Submit(ZeroCamera *pCam);
    void SetDirection(THUDDesignatorDirection);
    THUDDesignatorDirection GetDirection();
    void SetTextKey(CRC);
    void SubmitArrow(ZeroCamera *pCam);
    void SubmitText(ZeroCamera *pCam);
    void SubmitIcon(ZeroCamera *pCam);
    CHUDDesignatorVis &operator=(const CHUDDesignatorVis &) = default;

    HUDStandardIcon *_DesignatorIcon;
    ZeroPoint<int> _ScreenPos;
    ZeroColor _TextColor;
    ZeroColor _ArrowColor;
    bool _bUseFlashColor;
    bool _bUseIcon;
    ZeroColor _FlashColor;
    THUDDesignatorDirection _Direction;
    CRC _TextKey;
    ZeroVector3 _Place;  // what it stands at in the world, if that is in the picture
    bool _bPlace = false;
};

}  // namespace fswth

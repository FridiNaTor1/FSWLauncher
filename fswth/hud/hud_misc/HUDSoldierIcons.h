#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDStandardIcon.h"
#include "fswth/hud/hud_util/HudMeterIcon.h"
#include "fswth/runtime/xbox_types.h"

namespace fswth {

class HUDSoldierIcons {
public:
    HUDSoldierIcons();
    ~HUDSoldierIcons();
    void Setup(CHUDActorData *pActorData);
    void Update(float dt);
    void UpdateOpFor(float dt);
    void UpdateFriendly(float dt);
    void Clear();

    CHUDActorData *_pActorData;
    HUDStandardIcon _Indicator;
    HUDStandardIcon _Status;
    HUDMeterIcon _Shield;
    HUDStandardIcon _Name;
    float _fDeathAlpha;
    int _curStatus;
    int _statusBuffer[8];
    float _statusTime;  // time not yet counted in _statusBuffer
    wchar _wszPlayerName[kNameSize];
};

}  // namespace fswth

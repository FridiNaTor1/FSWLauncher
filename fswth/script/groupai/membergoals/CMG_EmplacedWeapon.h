#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_EmplacedWeapon : public CMemberGoal {
public:
    CMG_EmplacedWeapon(const CMG_EmplacedWeapon &) = default;
    CMG_EmplacedWeapon();
    virtual ~CMG_EmplacedWeapon();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_EmplacedWeapon &operator=(const CMG_EmplacedWeapon &) = default;

    CAIActionHandle _hEngaging;
    ZeroVector3 _vDestPos;
    CRC _cWeaponName;
};

}  // namespace fswth

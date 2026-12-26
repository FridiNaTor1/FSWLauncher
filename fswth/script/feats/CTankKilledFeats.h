#pragma once
#include "fswth/fwd.h"
#include "fswth/script/feats/CFeat.h"

namespace fswth {

class CTankKilledFeat : public CFeat {
public:
    CTankKilledFeat(const CTankKilledFeat &) = default;
    CTankKilledFeat(DAMAGE_SCORE_TYPE);
    virtual ~CTankKilledFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CTankKilledFeat &operator=(const CTankKilledFeat &) = default;

    DAMAGE_SCORE_TYPE _eDamageScoreType;
};

}  // namespace fswth

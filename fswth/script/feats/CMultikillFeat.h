#pragma once
#include "fswth/fwd.h"
#include "fswth/script/feats/CFeat.h"

namespace fswth {

class CMultikillFeat : public CFeat {
public:
    CMultikillFeat(const CMultikillFeat &) = default;
    CMultikillFeat();
    virtual ~CMultikillFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    void SetMinKills(int);
    void SetMaxKills(int);
    bool DamageIsExplosive(DAMAGE_SCORE_TYPE damageType);
    CMultikillFeat &operator=(const CMultikillFeat &) = default;

    int _iMinKills;
    int _iMaxKills;
};

}  // namespace fswth

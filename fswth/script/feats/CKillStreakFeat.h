#pragma once
#include "fswth/fwd.h"
#include "fswth/script/feats/CFeat.h"

namespace fswth {

class CKillStreakFeat : public CFeat {
public:
    CKillStreakFeat(const CKillStreakFeat &) = default;
    CKillStreakFeat();
    virtual ~CKillStreakFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    void SetMinStreakTime(float);
    void SetMaxStreakTime(float);
    void SetMaxDownTime(float);
    CKillStreakFeat &operator=(const CKillStreakFeat &) = default;

    float _fMinStreakTime;
    float _fMaxStreakTime;
    float _fMaxDownTime;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/script/feats/CFeat.h"

namespace fswth {

class CNoCivsLostFeat : public CFeat {
public:
    CNoCivsLostFeat(const CNoCivsLostFeat &) = default;
    CNoCivsLostFeat();
    virtual ~CNoCivsLostFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CNoCivsLostFeat &operator=(const CNoCivsLostFeat &) = default;
};

class CSoldierCrushedFeat : public CFeat {
public:
    CSoldierCrushedFeat(const CSoldierCrushedFeat &) = default;
    CSoldierCrushedFeat();
    virtual ~CSoldierCrushedFeat();
    virtual void SearchForFeat(CScoreTarget *pTarget) override;
    CSoldierCrushedFeat &operator=(const CSoldierCrushedFeat &) = default;
};

}  // namespace fswth

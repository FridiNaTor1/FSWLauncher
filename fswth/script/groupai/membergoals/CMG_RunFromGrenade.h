#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_RunFromGrenade : public CMemberGoal {
public:
    CMG_RunFromGrenade(const CMG_RunFromGrenade &) = default;
    CMG_RunFromGrenade();
    virtual ~CMG_RunFromGrenade();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_RunFromGrenade &operator=(const CMG_RunFromGrenade &) = default;

    CProjectile *_pNearestGrenade;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_SelfPreservation : public CMemberGoal {
public:
    CMG_SelfPreservation(const CMG_SelfPreservation &) = default;
    CMG_SelfPreservation();
    virtual ~CMG_SelfPreservation();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_SelfPreservation &operator=(const CMG_SelfPreservation &) = default;
};

}  // namespace fswth

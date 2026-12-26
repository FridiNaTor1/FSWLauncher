#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_Root : public CMemberGoal {
public:
    CMG_Root(const CMG_Root &) = default;
    CMG_Root();
    virtual ~CMG_Root();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_Root &operator=(const CMG_Root &) = default;
};

}  // namespace fswth

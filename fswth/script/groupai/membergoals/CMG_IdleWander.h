#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_IdleWander : public CMemberGoal {
public:
    CMG_IdleWander(const CMG_IdleWander &) = default;
    CMG_IdleWander();
    virtual ~CMG_IdleWander();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_IdleWander &operator=(const CMG_IdleWander &) = default;

    bool _bRun;
};

}  // namespace fswth

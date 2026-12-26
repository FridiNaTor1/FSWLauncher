#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CMemberStatus {
public:
    CMemberStatus();

    bool _bIsFlanked : 1;
    bool _bIsGrenadeDetected : 1;
    bool _bIsInHoldArea : 1;
    bool _bCanReactToGrenades : 1;
};

class CMemberGoal {
public:
    CMemberGoal(const CMemberGoal &) = default;
    CMemberGoal();
    virtual ~CMemberGoal();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order);
    virtual float Relevance(CMemberStatus &status);
    virtual void Execute();
    CMemberGoal &operator=(const CMemberGoal &) = default;

    ZeroList<CMemberGoal *> _childGoals;
    CMemberSoldier *_pMember;
    CMemberGoal *_pParent;
    CMemberGoal *_pRelevantChild;
};

}  // namespace fswth

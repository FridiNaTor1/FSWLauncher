#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_Search : public CMemberGoal {
public:
    CMG_Search(const CMG_Search &) = default;
    CMG_Search();
    virtual ~CMG_Search();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_Search &operator=(const CMG_Search &) = default;
};

class CMG_SearchAimAtLast : public CMemberGoal {
public:
    CMG_SearchAimAtLast(const CMG_SearchAimAtLast &) = default;
    CMG_SearchAimAtLast();
    virtual ~CMG_SearchAimAtLast();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_SearchAimAtLast &operator=(const CMG_SearchAimAtLast &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
    bool _bFiringPosition;
};

class CMG_SearchFactionThreat : public CMemberGoal {
public:
    CMG_SearchFactionThreat(const CMG_SearchFactionThreat &) = default;
    CMG_SearchFactionThreat();
    virtual ~CMG_SearchFactionThreat();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_SearchFactionThreat &operator=(const CMG_SearchFactionThreat &) = default;

    ZeroVector3 _vFinalDir;
};

}  // namespace fswth

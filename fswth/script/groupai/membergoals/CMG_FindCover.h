#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_FindCover : public CMemberGoal {
public:
    CMG_FindCover(const CMG_FindCover &) = default;
    CMG_FindCover();
    virtual ~CMG_FindCover();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_FindCover &operator=(const CMG_FindCover &) = default;

    ZeroVector3 _vFinalDir;
    ZeroVector3 _vCurrentDestination;
};

}  // namespace fswth

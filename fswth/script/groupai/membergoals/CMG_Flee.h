#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_Flee : public CMemberGoal {
public:
    CMG_Flee(const CMG_Flee &) = default;
    CMG_Flee();
    virtual ~CMG_Flee();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_Flee &operator=(const CMG_Flee &) = default;
};

class CMG_FleeFromVehicles : public CMemberGoal {
public:
    CMG_FleeFromVehicles(const CMG_FleeFromVehicles &) = default;
    CMG_FleeFromVehicles();
    virtual ~CMG_FleeFromVehicles();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_FleeFromVehicles &operator=(const CMG_FleeFromVehicles &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
};

}  // namespace fswth

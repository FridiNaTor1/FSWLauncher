#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_RunFromGrenadeStrict : public CMemberGoal {
public:
    CMG_RunFromGrenadeStrict(const CMG_RunFromGrenadeStrict &) = default;
    CMG_RunFromGrenadeStrict();
    virtual ~CMG_RunFromGrenadeStrict();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_RunFromGrenadeStrict &operator=(const CMG_RunFromGrenadeStrict &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
    CProjectile *_pNearestGrenade;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_FindCoverStrict : public CMemberGoal {
public:
    CMG_FindCoverStrict(const CMG_FindCoverStrict &) = default;
    CMG_FindCoverStrict();
    virtual ~CMG_FindCoverStrict();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_FindCoverStrict &operator=(const CMG_FindCoverStrict &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
};

}  // namespace fswth

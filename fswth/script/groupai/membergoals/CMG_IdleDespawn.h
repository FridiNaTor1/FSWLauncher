#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_IdleDespawn : public CMemberGoal {
public:
    CMG_IdleDespawn(const CMG_IdleDespawn &) = default;
    CMG_IdleDespawn();
    virtual ~CMG_IdleDespawn();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_IdleDespawn &operator=(const CMG_IdleDespawn &) = default;
};

}  // namespace fswth

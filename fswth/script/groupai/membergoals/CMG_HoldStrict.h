#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_HoldStrict : public CMemberGoal {
public:
    CMG_HoldStrict(const CMG_HoldStrict &) = default;
    CMG_HoldStrict();
    virtual ~CMG_HoldStrict();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_HoldStrict &operator=(const CMG_HoldStrict &) = default;
};

}  // namespace fswth

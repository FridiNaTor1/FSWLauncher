#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_EngageStrict : public CMemberGoal {
public:
    CMG_EngageStrict(const CMG_EngageStrict &) = default;
    CMG_EngageStrict();
    virtual ~CMG_EngageStrict();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_EngageStrict &operator=(const CMG_EngageStrict &) = default;
};

}  // namespace fswth

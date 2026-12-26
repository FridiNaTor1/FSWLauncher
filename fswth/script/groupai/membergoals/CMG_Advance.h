#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_Advance : public CMemberGoal {
public:
    CMG_Advance(const CMG_Advance &) = default;
    CMG_Advance();
    virtual ~CMG_Advance();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_Advance &operator=(const CMG_Advance &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
};

class CMG_AdvanceToOrderArea : public CMemberGoal {
public:
    CMG_AdvanceToOrderArea(const CMG_AdvanceToOrderArea &) = default;
    CMG_AdvanceToOrderArea();
    virtual ~CMG_AdvanceToOrderArea();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_AdvanceToOrderArea &operator=(const CMG_AdvanceToOrderArea &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
};

class CMG_RandomAdvance : public CMemberGoal {
public:
    CMG_RandomAdvance(const CMG_RandomAdvance &) = default;
    CMG_RandomAdvance();
    virtual ~CMG_RandomAdvance();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_RandomAdvance &operator=(const CMG_RandomAdvance &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
};

}  // namespace fswth

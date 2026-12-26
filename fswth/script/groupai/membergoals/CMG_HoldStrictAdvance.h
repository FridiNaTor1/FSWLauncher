#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_HoldStrictAdvance : public CMemberGoal {
public:
    CMG_HoldStrictAdvance(const CMG_HoldStrictAdvance &) = default;
    CMG_HoldStrictAdvance();
    virtual ~CMG_HoldStrictAdvance();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_HoldStrictAdvance &operator=(const CMG_HoldStrictAdvance &) = default;

    ZeroVector3 _vFinalDir;
    ZeroVector3 _vCurrentDestination;
};

class CMG_NumericAdvance : public CMemberGoal {
public:
    CMG_NumericAdvance(const CMG_NumericAdvance &) = default;
    CMG_NumericAdvance();
    virtual ~CMG_NumericAdvance();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_NumericAdvance &operator=(const CMG_NumericAdvance &) = default;

    ZeroVector3 _vFinalDir;
    ZeroVector3 _vCurrentDestination;
};

class CMG_StrictRandomAdvance : public CMemberGoal {
public:
    CMG_StrictRandomAdvance(const CMG_StrictRandomAdvance &) = default;
    CMG_StrictRandomAdvance();
    virtual ~CMG_StrictRandomAdvance();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_StrictRandomAdvance &operator=(const CMG_StrictRandomAdvance &) = default;

    ZeroVector3 _vFinalDir;
    ZeroVector3 _vCurrentDestination;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_Engage : public CMemberGoal {
public:
    CMG_Engage(const CMG_Engage &) = default;
    CMG_Engage();
    virtual ~CMG_Engage();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_Engage &operator=(const CMG_Engage &) = default;

    CAIActionHandle _hEngaging;
};

class CMG_Snipe : public CMemberGoal {
public:
    CMG_Snipe(const CMG_Snipe &) = default;
    CMG_Snipe();
    virtual ~CMG_Snipe();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_Snipe &operator=(const CMG_Snipe &) = default;

    CAIActionHandle _hSniping;
};

class CMG_EngageNoFire : public CMemberGoal {
public:
    CMG_EngageNoFire(const CMG_EngageNoFire &) = default;
    CMG_EngageNoFire();
    virtual ~CMG_EngageNoFire();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_EngageNoFire &operator=(const CMG_EngageNoFire &) = default;

    CAIActionHandle _hEngaging;
};

}  // namespace fswth

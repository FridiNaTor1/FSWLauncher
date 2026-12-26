#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_LookSmart : public CMemberGoal {
public:
    CMG_LookSmart(const CMG_LookSmart &) = default;
    CMG_LookSmart();
    virtual ~CMG_LookSmart();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_LookSmart &operator=(const CMG_LookSmart &) = default;
};

class CMG_LookSmart_LDR : public CMemberGoal {
public:
    CMG_LookSmart_LDR(const CMG_LookSmart_LDR &) = default;
    CMG_LookSmart_LDR();
    virtual ~CMG_LookSmart_LDR();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_LookSmart_LDR &operator=(const CMG_LookSmart_LDR &) = default;

    CCore *_pTarget;
};

class CMG_LookSmart_Crowding : public CMemberGoal {
public:
    CMG_LookSmart_Crowding(const CMG_LookSmart_Crowding &) = default;
    CMG_LookSmart_Crowding();
    virtual ~CMG_LookSmart_Crowding();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_LookSmart_Crowding &operator=(const CMG_LookSmart_Crowding &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
};

class CMG_LookSmart_AirStrike : public CMemberGoal {
public:
    CMG_LookSmart_AirStrike(const CMG_LookSmart_AirStrike &) = default;
    CMG_LookSmart_AirStrike();
    virtual ~CMG_LookSmart_AirStrike() = default;
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_LookSmart_AirStrike &operator=(const CMG_LookSmart_AirStrike &) = default;

    ZeroVector3 _vCurrentDestination;
    ZeroVector3 _vFinalDir;
};

}  // namespace fswth

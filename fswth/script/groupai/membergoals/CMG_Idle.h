#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupai/membergoals/CMemberGoal.h"

namespace fswth {

class CMG_Idle : public CMemberGoal {
public:
    CMG_Idle(const CMG_Idle &) = default;
    CMG_Idle();
    virtual ~CMG_Idle();
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_Idle &operator=(const CMG_Idle &) = default;
};

class CMG_IdleHostileLoc : public CMemberGoal {
public:
    CMG_IdleHostileLoc(const CMG_IdleHostileLoc &) = default;
    CMG_IdleHostileLoc();
    virtual ~CMG_IdleHostileLoc();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_IdleHostileLoc &operator=(const CMG_IdleHostileLoc &) = default;
};

class CMG_IdleHostileLoc_Rand : public CMemberGoal {
public:
    CMG_IdleHostileLoc_Rand(const CMG_IdleHostileLoc_Rand &) = default;
    CMG_IdleHostileLoc_Rand();
    virtual ~CMG_IdleHostileLoc_Rand();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_IdleHostileLoc_Rand &operator=(const CMG_IdleHostileLoc_Rand &) = default;
};

class CMG_IdlePatrol : public CMemberGoal {
public:
    CMG_IdlePatrol(const CMG_IdlePatrol &) = default;
    CMG_IdlePatrol();
    virtual ~CMG_IdlePatrol();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    virtual void Initialize(CMemberSoldier *pMember, CMemberGoal *pParent, const CGroupOrder &order) override;
    CMG_IdlePatrol &operator=(const CMG_IdlePatrol &) = default;

    bool _bRun;
};

class CMG_IdleNone : public CMemberGoal {
public:
    CMG_IdleNone(const CMG_IdleNone &) = default;
    CMG_IdleNone();
    virtual ~CMG_IdleNone();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_IdleNone &operator=(const CMG_IdleNone &) = default;
};

class CMG_IdleFollow : public CMemberGoal {
public:
    CMG_IdleFollow(const CMG_IdleFollow &) = default;
    CMG_IdleFollow();
    virtual ~CMG_IdleFollow();
    virtual float Relevance(CMemberStatus &status) override;
    virtual void Execute() override;
    CMG_IdleFollow &operator=(const CMG_IdleFollow &) = default;
};

}  // namespace fswth

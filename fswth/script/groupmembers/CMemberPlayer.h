#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/groupmembers/CMemberSoldier.h"

namespace fswth {

class CMemberPlayer : public CMemberSoldier {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CMemberPlayer();
    virtual bool SetController(CEntityScript::ControllerType newType) override;
    virtual void SetFollow(CCore *pTarget, bool bHumanShield, CRC) override;
    virtual void SetHold(ZeroVector3 *pTarget, CCore *pLeader) override;
    virtual bool UpdateGoal() override;
    virtual bool Idle() override;
    virtual bool Flanked() override;
    virtual bool GrenadeDetected() override;
    virtual bool EnemyClose() override;
    virtual bool KeepMoving(bool bCheckGuts) override;
    virtual bool MemberDown() override;
    virtual bool Spawn() override;
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;

    static const int _LoadSaveType;
};

}  // namespace fswth

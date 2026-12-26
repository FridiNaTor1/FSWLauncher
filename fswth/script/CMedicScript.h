#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CCivilianScript.h"

namespace fswth {

class CMedicScript : public CCivilianScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CMedicScript();
    void CheckCASEVAC();
    virtual void EnterStateIdle(const CCivilianScript::StateData &Data) override;
    virtual void EnterStateDown(const CCivilianScript::StateData &Data) override;
    virtual void EnterStateMedicTakeaway(const CCivilianScript::StateData &Data);
    virtual void EnterStateMedicTakeawayM923(const CCivilianScript::StateData &Data);
    virtual void EnterState(const CCivilianScript::StateData &Data) override;
    virtual void ExitCurrentState() override;
    virtual bool OnNearDowned() override;
    virtual bool OnIdleVO();
    void AssignCASEVAC(int ID, ZeroVector3 *vPosition, ZeroVector3 *vDirection);
    virtual CMedicScript *GetMedicScript() override;
    virtual const char *GetDebugName() const override;
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    int _CASEVACID;
    ZeroVector3 _vCASEVACPosition;
    ZeroVector3 _vCASEVACDirection;
    static const int _LoadSaveType;
    static CRC crcOnNearDowned;
    static CRC crcOnFeelBetterNow;
    static CRC crcOnTreatingDone;
    static CRC crcOnIdleVO;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CBehaviorVehicle : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CBehaviorVehicle(CBehaviorVehicle &) = default;
    CBehaviorVehicle();
    virtual void ParseLine(const char *sToken, char *buf) override;
    void CopyTriggerData(const ZeroList<CRC> &sourceTriggerList, const ZeroList<char> &sourceBoolList,
            ZeroList<CRC> &destTriggerList, ZeroList<char> &destBoolList);
    bool ChangeBehavior(ScriptID);
    virtual void Kill();
    CCore *GetCore();
    void SetCore(CCore *pCore);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    virtual void Reset() override;
    bool OnDownCallback();
    virtual bool OnDown();
    CBehaviorVehicle &operator=(const CBehaviorVehicle &) = default;

    CCore *_pCore;
    bool _bInited;
    CRC _cUnitName;
};

}  // namespace fswth

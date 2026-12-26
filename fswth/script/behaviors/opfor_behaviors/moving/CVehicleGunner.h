#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/behaviors/COpforBehavior.h"

namespace fswth {

class CVehicleGunner : public COpforBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual bool OnDetectGrenade();
    virtual bool OnFire();
    virtual bool OnBail();
    virtual bool OnGottenOut();
    virtual bool OnManGun();
    virtual bool OnEnter();
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    CRC GetEnterLocator();
    CRC GetExitLocator();
    void GetExitInfo(ZeroObject **pObj, char **sAnim, TIdlePosture *endIdle);

    CTrigger _tTargeted;
    CTrigger _tBail;
    CRC _cVehicle;
    CRC _cGottenOutTrigger;
    CRC _cBailTrigger;
    bool _bEnterInstant;
};

}  // namespace fswth

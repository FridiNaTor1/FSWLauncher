#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CFireSectorTargetTrigger : public CTriggerExpression {
public:
    CFireSectorTargetTrigger(const CFireSectorTargetTrigger &) = default;
    CFireSectorTargetTrigger(ZeroVector3 &TargetPos, float threshhold);
    CFireSectorTargetTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(ZeroVector3 &TargetPos, float threshhold);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CFireSectorTargetTrigger &operator=(const CFireSectorTargetTrigger &) = default;

    ZeroVector3 _TargetPos;
    float _DotThreshHold;
    static const CRC _crcTrigger;
};

}  // namespace fswth

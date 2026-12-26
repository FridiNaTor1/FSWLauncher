#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCameraDirectionTrigger : public CTriggerExpression {
public:
    CCameraDirectionTrigger(const CCameraDirectionTrigger &) = default;
    CCameraDirectionTrigger(ZeroVector3 &TargetPos, float threshhold);
    CCameraDirectionTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(ZeroVector3 &TargetPos, float threshhold);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCameraDirectionTrigger &operator=(const CCameraDirectionTrigger &) = default;

    ZeroVector3 _TargetPos;
    float _DotThreshHold;
    static const CRC _crcTrigger;
};

}  // namespace fswth

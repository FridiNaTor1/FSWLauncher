#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCELevelTrigger : public CTriggerExpression {
public:
    CCELevelTrigger(const CCELevelTrigger &) = default;
    CCELevelTrigger(float fMin, float fMax, CRC, CRC);
    CCELevelTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(float fMin, float fMax, CRC, CRC);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual void Reset() override;
    CCELevelTrigger &operator=(const CCELevelTrigger &) = default;

    float _fMin;
    float _fMax;
    CRC _crcTarget;
    CRC _crcObserver;
    static const CRC _crcTrigger;
};

}  // namespace fswth

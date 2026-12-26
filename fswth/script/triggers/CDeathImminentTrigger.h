#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CDeathImminentTrigger : public CTriggerExpression {
public:
    CDeathImminentTrigger(const CDeathImminentTrigger &) = default;
    CDeathImminentTrigger(CCore *pCore, float fTimeLeft);
    CDeathImminentTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, float fTimeLeft);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual void Reset() override;
    CDeathImminentTrigger &operator=(const CDeathImminentTrigger &) = default;

    float _fTimeLeft;
    CCore *_pCore;
    static const CRC _crcTrigger;
};

}  // namespace fswth

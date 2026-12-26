#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CIdleTrigger : public CTriggerExpression {
public:
    CIdleTrigger(const CIdleTrigger &) = default;
    CIdleTrigger(CCore *pCore, bool bIncludeCustomIdles);
    CIdleTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, bool bIncludeCustomIdles);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CIdleTrigger &operator=(const CIdleTrigger &) = default;

    CCore *_pCore;
    bool _bIncludeCustomIdles;
    static const CRC _crcTrigger;
};

}  // namespace fswth

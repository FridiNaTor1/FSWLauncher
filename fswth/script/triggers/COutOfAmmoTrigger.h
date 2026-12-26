#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class COutOfAmmoTrigger : public CTriggerExpression {
public:
    COutOfAmmoTrigger(const COutOfAmmoTrigger &) = default;
    COutOfAmmoTrigger(CCore *pCore);
    COutOfAmmoTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    COutOfAmmoTrigger &operator=(const COutOfAmmoTrigger &) = default;

    CCore *_pCore;
    static const CRC _crcTrigger;
};

}  // namespace fswth

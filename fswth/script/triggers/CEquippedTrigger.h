#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CEquippedTrigger : public CTriggerExpression {
public:
    CEquippedTrigger(const CEquippedTrigger &) = default;
    CEquippedTrigger(CCore *pCore, CRC);
    CEquippedTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, CRC);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CEquippedTrigger &operator=(const CEquippedTrigger &) = default;

    CCore *_pCore;
    CRC _crcWeapon;
    static const CRC _crcTrigger;
};

}  // namespace fswth

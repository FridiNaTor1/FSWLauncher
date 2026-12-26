#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CInRoleTrigger : public CTriggerExpression {
public:
    CInRoleTrigger(const CInRoleTrigger &) = default;
    CInRoleTrigger(CRC, CRC);
    CInRoleTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC, CRC);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual void Reset() override;
    CInRoleTrigger &operator=(const CInRoleTrigger &) = default;

    CCore *_pSoldier;
    signed char _iRole;
    CRC _cRole;
    static const CRC _crcTrigger;
};

}  // namespace fswth

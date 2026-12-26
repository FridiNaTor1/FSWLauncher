#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehicleStreamTrigger : public CTriggerExpression {
public:
    CVehicleStreamTrigger(const CVehicleStreamTrigger &) = default;
    CVehicleStreamTrigger(CCore *pCore);
    CVehicleStreamTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CVehicleStreamTrigger &operator=(const CVehicleStreamTrigger &) = default;

    CCore *_pCore;
    static const CRC _crcTrigger;
};

}  // namespace fswth

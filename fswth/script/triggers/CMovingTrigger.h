#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CMovingTrigger : public CTriggerExpression {
public:
    CMovingTrigger(const CMovingTrigger &) = default;
    CMovingTrigger(CCore *pCore);
    CMovingTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CMovingTrigger &operator=(const CMovingTrigger &) = default;

    CCore *_pCore;
    static const CRC _crcTrigger;
};

}  // namespace fswth

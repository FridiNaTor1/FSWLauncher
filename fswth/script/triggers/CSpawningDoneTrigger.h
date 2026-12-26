#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CSpawningDoneTrigger : public CTriggerExpression {
public:
    CSpawningDoneTrigger(const CSpawningDoneTrigger &) = default;
    CSpawningDoneTrigger(CCore *pObserver);
    CSpawningDoneTrigger(CRC);
    CSpawningDoneTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pObserver);
    static CTrigger CreateTrigger(CRC);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual void Reset() override;
    virtual CCore *GetCore() const override;
    CSpawningDoneTrigger &operator=(const CSpawningDoneTrigger &) = default;

    CCore *_pObserver;
    static const CRC _crcTrigger;
};

}  // namespace fswth

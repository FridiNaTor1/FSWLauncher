#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCoreActiveTrigger : public CTriggerExpression {
public:
    CCoreActiveTrigger(const CCoreActiveTrigger &) = default;
    CCoreActiveTrigger(CCore *pCore, bool bAvailableOnly);
    CCoreActiveTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, bool bAvailableOnly);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCoreActiveTrigger &operator=(const CCoreActiveTrigger &) = default;

    CCore *_pCore;
    bool _bAvailableOnly;
    static const CRC _crcTrigger;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CFlankedTrigger : public CTriggerExpression {
public:
    CFlankedTrigger(const CFlankedTrigger &) = default;
    CFlankedTrigger(CCore *pCore);
    CFlankedTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore);
    virtual uint32_t HashState() const override;
    virtual CCore *GetCore() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CFlankedTrigger &operator=(const CFlankedTrigger &) = default;

    CCore *_pCore;
    float _fUpdateCounter;
    float _fUpdateInterval;
    CCore *_pThreatCore;
    static const CRC _crcTrigger;
};

}  // namespace fswth

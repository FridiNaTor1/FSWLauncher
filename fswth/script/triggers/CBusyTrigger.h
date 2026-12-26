#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CBusyTrigger : public CTriggerExpression {
public:
    CBusyTrigger(const CBusyTrigger &) = default;
    CBusyTrigger(CCore *pCore, bool bTeam);
    CBusyTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, bool bTeam);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CBusyTrigger &operator=(const CBusyTrigger &) = default;

    CCore *_pCore;
    bool _bTeam;
    static const CRC _crcTrigger;
};

}  // namespace fswth

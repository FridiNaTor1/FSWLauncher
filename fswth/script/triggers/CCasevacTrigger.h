#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCasevacTrigger : public CMsgExpression {
public:
    CCasevacTrigger(const CCasevacTrigger &) = default;
    CCasevacTrigger(CCore *pCore);
    CCasevacTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore);
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void HandleMessage(MAICASEVAC &msg) override;
    virtual void ClearMessage(MActionsKilled *msg) override;
    CCasevacTrigger &operator=(const CCasevacTrigger &) = default;

    CCore *_pCore;
    bool _bHasGuy;
    CCore *_pGuy;
    static const CRC _crcTrigger;
};

}  // namespace fswth

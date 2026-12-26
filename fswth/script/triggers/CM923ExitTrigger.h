#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CM923ExitTrigger : public CTriggerExpression {
public:
    CM923ExitTrigger(const CM923ExitTrigger &) = default;
    CM923ExitTrigger(CHuman *pSoldier);
    CM923ExitTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CHuman *pSoldier);
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CM923ExitTrigger &operator=(const CM923ExitTrigger &) = default;

    CHuman *_pPerson;
    static const CRC _crcTrigger;
};

}  // namespace fswth

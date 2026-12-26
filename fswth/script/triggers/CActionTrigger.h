#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActionTrigger : public CTriggerExpression {
public:
    CActionTrigger(const CActionTrigger &) = default;
    CActionTrigger(CAIActionHandle &actionH);
    CActionTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CAIActionHandle &actionH);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CActionTrigger &operator=(const CActionTrigger &) = default;

    CAIActionHandle _ActionH;
    static const CRC _crcTrigger;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CGesticulatingTrigger : public CTriggerExpression {
public:
    CGesticulatingTrigger(const CGesticulatingTrigger &) = default;
    CGesticulatingTrigger(CAISoldier *pAISoldier);
    CGesticulatingTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(EntityID);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CGesticulatingTrigger &operator=(const CGesticulatingTrigger &) = default;

    CAISoldier *_pAISoldier;
    static const CRC _crcTrigger;
};

}  // namespace fswth

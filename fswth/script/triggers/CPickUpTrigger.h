#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CPickUpTrigger : public CMsgExpression {
public:
    CPickUpTrigger(const CPickUpTrigger &) = default;
    CPickUpTrigger(EntityID);
    CPickUpTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(EntityID);
    virtual EntityID GetEntity() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    virtual bool HasUpdate() const override { return false; }
    virtual void HandleMessage(MPickedUpMessage &msg) override;
    virtual void ClearMessage(MActionsKilled *msg) override;
    CPickUpTrigger &operator=(const CPickUpTrigger &) = default;

    EntityID _kID;
    static const CRC _crcTrigger;
};

}  // namespace fswth

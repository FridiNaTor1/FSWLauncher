#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CAnimationTrigger : public CTriggerExpression {
public:
    CAnimationTrigger(const CAnimationTrigger &) = default;
    CAnimationTrigger(CRC);
    CAnimationTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAnimationTrigger &operator=(const CAnimationTrigger &) = default;

    CRC _crcName;
    static const CRC _crcTrigger;
};

}  // namespace fswth

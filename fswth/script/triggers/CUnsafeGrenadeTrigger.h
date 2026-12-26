#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CUnsafeGrenadeTrigger : public CTriggerExpression {
public:
    CUnsafeGrenadeTrigger(const CUnsafeGrenadeTrigger &) = default;
    CUnsafeGrenadeTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CUnsafeGrenadeTrigger &operator=(const CUnsafeGrenadeTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

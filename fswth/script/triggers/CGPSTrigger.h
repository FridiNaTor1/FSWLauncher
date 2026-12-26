#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CGPSTrigger : public CTriggerExpression {
public:
    CGPSTrigger(const CGPSTrigger &) = default;
    CGPSTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CGPSTrigger &operator=(const CGPSTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

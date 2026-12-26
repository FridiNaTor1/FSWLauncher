#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CFadingTrigger : public CTriggerExpression {
public:
    CFadingTrigger(const CFadingTrigger &) = default;
    CFadingTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CFadingTrigger &operator=(const CFadingTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

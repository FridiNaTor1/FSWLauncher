#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CM203CursorTrigger : public CTriggerExpression {
public:
    CM203CursorTrigger(const CM203CursorTrigger &) = default;
    CM203CursorTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CM203CursorTrigger &operator=(const CM203CursorTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

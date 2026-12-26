#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CMovementCursorActiveTrigger : public CTriggerExpression {
public:
    CMovementCursorActiveTrigger(const CMovementCursorActiveTrigger &) = default;
    CMovementCursorActiveTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CMovementCursorActiveTrigger &operator=(const CMovementCursorActiveTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

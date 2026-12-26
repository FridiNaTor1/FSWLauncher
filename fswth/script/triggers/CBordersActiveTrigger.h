#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CBordersActiveTrigger : public CTriggerExpression {
public:
    CBordersActiveTrigger(const CBordersActiveTrigger &) = default;
    CBordersActiveTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CBordersActiveTrigger &operator=(const CBordersActiveTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

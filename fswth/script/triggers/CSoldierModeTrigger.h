#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CSoldierModeTrigger : public CTriggerExpression {
public:
    CSoldierModeTrigger(const CSoldierModeTrigger &) = default;
    CSoldierModeTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CSoldierModeTrigger &operator=(const CSoldierModeTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

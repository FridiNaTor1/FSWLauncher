#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CEventCameraMovingTrigger : public CTriggerExpression {
public:
    CEventCameraMovingTrigger(const CEventCameraMovingTrigger &) = default;
    CEventCameraMovingTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CEventCameraMovingTrigger &operator=(const CEventCameraMovingTrigger &) = default;

    static const CRC _crcTrigger;
};

}  // namespace fswth

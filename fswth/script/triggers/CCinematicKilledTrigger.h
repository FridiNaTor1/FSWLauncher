#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCinematicKilledTrigger : public CTriggerExpression {
public:
    CCinematicKilledTrigger(const CCinematicKilledTrigger &) = default;
    CCinematicKilledTrigger(int uniqueID);
    CCinematicKilledTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(int uniqueID);
    virtual bool Update(float fDelta) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CCinematicKilledTrigger &operator=(const CCinematicKilledTrigger &) = default;

    int _uniqueID;
    static const CRC _crcTrigger;
};

}  // namespace fswth

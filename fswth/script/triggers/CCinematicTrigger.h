#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCinematicTrigger : public CTriggerExpression {
public:
    CCinematicTrigger(const CCinematicTrigger &) = default;
    CCinematicTrigger(int uniqueID);
    CCinematicTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(int uniqueID);
    virtual bool Update(float fDelta) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CCinematicTrigger &operator=(const CCinematicTrigger &) = default;

    int _uniqueID;
    static const CRC _crcTrigger;
};

}  // namespace fswth

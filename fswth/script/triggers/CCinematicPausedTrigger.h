#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCinematicPausedTrigger : public CTriggerExpression {
public:
    CCinematicPausedTrigger(const CCinematicPausedTrigger &) = default;
    CCinematicPausedTrigger(int uniqueID);
    CCinematicPausedTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(int uniqueID);
    virtual bool Update(float fDelta) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CCinematicPausedTrigger &operator=(const CCinematicPausedTrigger &) = default;

    int _uniqueID;
    static const CRC _crcTrigger;
};

}  // namespace fswth

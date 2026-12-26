#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCinematicLoadedTrigger : public CTriggerExpression {
public:
    CCinematicLoadedTrigger(const CCinematicLoadedTrigger &) = default;
    CCinematicLoadedTrigger(int uniqueID);
    CCinematicLoadedTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(int uniqueID);
    virtual bool Update(float fDelta) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CCinematicLoadedTrigger &operator=(const CCinematicLoadedTrigger &) = default;

    int _uniqueID;
    static const CRC _crcTrigger;
};

}  // namespace fswth

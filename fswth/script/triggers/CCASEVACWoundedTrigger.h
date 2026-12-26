#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCASEVACWoundedTrigger : public CTriggerExpression {
public:
    CCASEVACWoundedTrigger(const CCASEVACWoundedTrigger &) = default;
    CCASEVACWoundedTrigger(int CASEVACID);
    CCASEVACWoundedTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(int CASEVACID);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCASEVACWoundedTrigger &operator=(const CCASEVACWoundedTrigger &) = default;

    int _CASEVACID;
    static const CRC _crcTrigger;
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCurrentTeamTrigger : public CTriggerExpression {
public:
    CCurrentTeamTrigger(const CCurrentTeamTrigger &) = default;
    CCurrentTeamTrigger(CRC);
    CCurrentTeamTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCurrentTeamTrigger &operator=(const CCurrentTeamTrigger &) = default;

    CRC _Team;
    static const CRC _crcTrigger;
};

}  // namespace fswth

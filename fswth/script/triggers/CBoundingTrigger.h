#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CBoundingTrigger : public CTriggerExpression {
public:
    CBoundingTrigger(const CBoundingTrigger &) = default;
    CBoundingTrigger(CRC);
    CBoundingTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CBoundingTrigger &operator=(const CBoundingTrigger &) = default;

    CRC _Team;
    CAITeamHandle _hTeam;
    static const CRC _crcTrigger;
};

}  // namespace fswth

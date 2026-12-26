#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CCameraFocusTrigger : public CTriggerExpression {
public:
    CCameraFocusTrigger(const CCameraFocusTrigger &) = default;
    CCameraFocusTrigger(CAITeamHandle);
    CCameraFocusTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCameraFocusTrigger &operator=(const CCameraFocusTrigger &) = default;

    CAITeamHandle _hTeam;
    static const CRC _crcTrigger;
};

}  // namespace fswth

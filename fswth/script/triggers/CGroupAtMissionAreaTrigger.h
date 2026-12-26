#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CGroupAtMissionAreaTrigger : public CTriggerExpression {
public:
    CGroupAtMissionAreaTrigger(const CGroupAtMissionAreaTrigger &) = default;
    CGroupAtMissionAreaTrigger(CRC);
    CGroupAtMissionAreaTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual void Reset() override;
    CGroupAtMissionAreaTrigger &operator=(const CGroupAtMissionAreaTrigger &) = default;

    CRC _crcGroup;
    static const CRC _crcTrigger;
};

}  // namespace fswth

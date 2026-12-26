#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CGrenadeDestinationTrigger : public CTriggerExpression {
public:
    CGrenadeDestinationTrigger(const CGrenadeDestinationTrigger &) = default;
    CGrenadeDestinationTrigger(CRC);
    CGrenadeDestinationTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CGrenadeDestinationTrigger &operator=(const CGrenadeDestinationTrigger &) = default;

    CTriggerParser *_pScriptData;
    CRC _cParserName;
    static const CRC _crcTrigger;
};

}  // namespace fswth

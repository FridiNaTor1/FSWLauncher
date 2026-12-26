#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CFacingDirectionTrigger : public CTriggerExpression {
public:
    CFacingDirectionTrigger(const CFacingDirectionTrigger &) = default;
    CFacingDirectionTrigger(CCore *pCore, ZeroVector3 &Direction, float threshhold);
    CFacingDirectionTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, ZeroVector3 &Direction, float threshhold);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CFacingDirectionTrigger &operator=(const CFacingDirectionTrigger &) = default;

    CCore *_pCore;
    ZeroVector3 _Direction;
    float _DotThreshHold;
    static const CRC _crcTrigger;
};

}  // namespace fswth

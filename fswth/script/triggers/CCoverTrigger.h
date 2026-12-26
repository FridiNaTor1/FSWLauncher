#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCoverTrigger : public CTriggerExpression {
public:
    CCoverTrigger(const CCoverTrigger &) = default;
    CCoverTrigger(CCore *pCore, float fCoverLevel);
    CCoverTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pCore, float fCoverLevel);
    virtual void Clear() override;
    virtual bool Update(float delta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCoverTrigger &operator=(const CCoverTrigger &) = default;

    CCore *_pCore;
    float _fCoverLevel;
    static const CRC _crcTrigger;
};

}  // namespace fswth

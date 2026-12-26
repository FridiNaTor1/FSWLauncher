#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CDownTrigger : public CTriggerExpression {
public:
    CDownTrigger(const CDownTrigger &) = default;
    CDownTrigger(CRC);
    CDownTrigger(CGroupDefinition *pGroup);
    CDownTrigger(CCore *pCore);
    CDownTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    static CTrigger CreateTrigger(CGroupDefinition *pGroup);
    static CTrigger CreateTrigger(CCore *pCore);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual bool UpdateCore(float fDelta);
    virtual bool UpdateGroup(float fDelta);
    virtual bool UpdateProp(float fDelta);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CDownTrigger &operator=(const CDownTrigger &) = default;

    CCore *_pCore;
    CGroupDefinition *_pGroup;
    CRC _crcAIActor;
    static const CRC _crcTrigger;
};

}  // namespace fswth

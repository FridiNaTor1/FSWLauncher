#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CThreatTrigger : public CTriggerExpression {
public:
    CThreatTrigger(const CThreatTrigger &) = default;
    CThreatTrigger(CGroupDefinition *pGroupDef);
    CThreatTrigger(CCore *pCore);
    CThreatTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CGroupDefinition *pGroupDef);
    static CTrigger CreateTrigger(CCore *pCore);
    virtual uint32_t HashState() const override;
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CThreatTrigger &operator=(const CThreatTrigger &) = default;

    CCore *_pObserverCore;
    CGroupDefinition *_pObserverGroupDef;
    CCore *_pThreatCore;
    ZeroList<CCore *> _threatList;
    static const CRC _crcTrigger;
};

}  // namespace fswth

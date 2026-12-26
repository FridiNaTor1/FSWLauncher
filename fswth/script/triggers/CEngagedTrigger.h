#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CEngagedTrigger : public CTriggerExpression {
public:
    CEngagedTrigger(const CEngagedTrigger &) = default;
    CEngagedTrigger(CGroupDefinition *pGroupDef);
    CEngagedTrigger(CCore *pCore);
    CEngagedTrigger();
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
    CEngagedTrigger &operator=(const CEngagedTrigger &) = default;

    CCore *_pObserverCore;
    CGroupDefinition *_pObserverGroupDef;
    CCore *_pEngagedCore;
    ZeroList<CCore *> _EngagedList;
    static const CRC _crcTrigger;
};

}  // namespace fswth

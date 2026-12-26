#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CPinnedTrigger : public CTriggerExpression {
public:
    CPinnedTrigger(const CPinnedTrigger &) = default;
    CPinnedTrigger(CGroupDefinition *pGroupDef);
    CPinnedTrigger(CCore *pCore);
    CPinnedTrigger();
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
    CPinnedTrigger &operator=(const CPinnedTrigger &) = default;

    CCore *_pObserverCore;
    CGroupDefinition *_pObserverGroupDef;
    CCore *_pPinnedCore;
    ZeroList<CCore *> _PinnedList;
    static const CRC _crcTrigger;
};

}  // namespace fswth

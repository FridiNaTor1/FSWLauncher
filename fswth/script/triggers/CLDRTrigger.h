#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CLDRTrigger : public CTriggerExpression {
public:
    CLDRTrigger(const CLDRTrigger &) = default;
    CLDRTrigger(CGroupDefinition *pTargetGroupDef, CGroupDefinition *pGroupDef);
    CLDRTrigger(CCore *pTargetCore, CCore *pCore);
    CLDRTrigger(CCore *pTargetCore, CGroupDefinition *pGroupDef);
    CLDRTrigger(CCore *pTargetCore, unsigned int lFlags);
    CLDRTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CGroupDefinition *pTargetGroupDef, CGroupDefinition *pGroupDef);
    static CTrigger CreateTrigger(CCore *pTargetCore, CCore *pCore);
    static CTrigger CreateTrigger(CCore *pTargetCore, CGroupDefinition *pGroupDef);
    static CTrigger CreateTrigger(CCore *pTargetCore, unsigned int lFlags);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CLDRTrigger &operator=(const CLDRTrigger &) = default;

    CCore *_pTargetCore;
    CGroupDefinition *_pTargetGroupDef;
    ZeroList<CCore *> _coreList;
    CCore *_pCore;
    CGroupDefinition *_pGroupDef;
    unsigned int _lFlags;
    float _fUpdateCounter;
    static const CRC _crcTrigger;
};

extern float LDR_UPDATE_DELAY;

}  // namespace fswth

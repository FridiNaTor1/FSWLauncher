#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CProximityTrigger : public CTriggerExpression {
public:
    CProximityTrigger(const CProximityTrigger &) = default;
    CProximityTrigger(CCore *pTargetCore, float fDist, int lFlags);
    CProximityTrigger(CRC, float, CRC);
    CProximityTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pTargetCore, float fDist, int lFlags);
    static CTrigger CreateTrigger(CRC, float, CRC);
    virtual uint32_t HashState() const override;
    virtual bool Update(float fDelta) override;
    bool UpdateTargetCore();
    bool UpdateTargetGroupDef();
    bool UpdateTargetLocator();
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CProximityTrigger &operator=(const CProximityTrigger &) = default;

    CCore *_pTargetCore;
    CLocator *_pTargetLocator;
    CGroupDefinition *_pTargetGroupDef;
    float _DistanceSq;
    CCore *_pCore;
    CGroupDefinition *_pGroupDef;
    int _lFlags;
    ZeroList<CCore *> _coreList;
    static const CRC _crcTrigger;
};

}  // namespace fswth

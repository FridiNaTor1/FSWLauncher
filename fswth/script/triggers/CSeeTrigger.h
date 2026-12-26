#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CSeeTrigger : public CTriggerExpression {
public:
    CSeeTrigger(const CSeeTrigger &) = default;
    CSeeTrigger(CGroupDefinition *pObserverGroupDef, CGroupDefinition *pTargetGroupDef, float fDist,
            bool bThreatTrackerOnly);
    CSeeTrigger(CCore *pObserver, CGroupDefinition *pTargetGroupDef, float fDist, bool bThreatTrackerOnly);
    CSeeTrigger(CGroupDefinition *pObserverGroupDef, CCore *pTarget, float fDist, bool bThreatTrackerOnly);
    CSeeTrigger(CCore *pObserver, CCore *pTarget, float fDist, bool bThreatTrackerOnly);
    CSeeTrigger(unsigned int lObserverFlags, CCore *pTarget, float fDist);
    CSeeTrigger(CCore *pObserver, unsigned int lTargetFlags, float fDist);
    CSeeTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CGroupDefinition *pObserver, CGroupDefinition *pTarget, float fDist,
            bool bThreatTrackerOnly);
    static CTrigger CreateTrigger(CCore *pObserver, CGroupDefinition *pTarget, float fDist, bool bThreatTrackerOnly);
    static CTrigger CreateTrigger(CGroupDefinition *pObserver, CCore *pTarget, float fDist, bool bThreatTrackerOnly);
    static CTrigger CreateTrigger(CCore *pObserver, CCore *pTarget, float fDist, bool bThreatTrackerOnly);
    static CTrigger CreateTrigger(unsigned int lFlags, CCore *pTarget, float fDist);
    static CTrigger CreateTrigger(CCore *pObserver, unsigned int lFlags, float fDist);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    bool Check(CAIActor *pObserverActor, CAIActor *pTargetActor);
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CSeeTrigger &operator=(const CSeeTrigger &) = default;

    CCore *_pObserver;
    CGroupDefinition *_pObserverGroupDef;
    unsigned int _lObserverFlags;
    CCore *_pTarget;
    CGroupDefinition *_pTargetGroupDef;
    unsigned int _lTargetFlags;
    float _fDist;
    bool _bThreatTrackerOnly;
    ZeroList<CCore *> _targetList;
    static const CRC _crcTrigger;
};

}  // namespace fswth

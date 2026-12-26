#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CBulletSoundTrigger : public CTriggerExpression {
public:
    CBulletSoundTrigger(const CBulletSoundTrigger &) = default;
    CBulletSoundTrigger(const ZeroVector3 &vPos, CCore *pTarget, float fProximity);
    CBulletSoundTrigger(CGroupDefinition *pGroupDef, CGroupDefinition *pTargetGroupDef, float fProximity);
    CBulletSoundTrigger(CGroupDefinition *pGroupDef, CCore *pTarget, float fProximity);
    CBulletSoundTrigger(CCore *pCore, CGroupDefinition *pTargetGroupDef, float fProximity);
    CBulletSoundTrigger(CCore *pCore, CCore *pTarget, float fProximity);
    CBulletSoundTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(const ZeroVector3 &vPos, float fProximity, CCore *pTarget);
    static CTrigger CreateTrigger(CGroupDefinition *pGroupDef, float fProximity, CGroupDefinition *pTargetGroupDef);
    static CTrigger CreateTrigger(CGroupDefinition *pGroupDef, float fProximity, CCore *pTarget);
    static CTrigger CreateTrigger(CCore *pCore, float fProximity, CGroupDefinition *pTargetGroupDef);
    static CTrigger CreateTrigger(CCore *pCore, float fProximity, CCore *pTarget);
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CBulletSoundTrigger &operator=(const CBulletSoundTrigger &) = default;

    ZeroVector3 _vPos;
    CCore *_pCore;
    CGroupDefinition *_pGroupDef;
    CCore *_pTarget;
    CGroupDefinition *_pTargetGroupDef;
    float _fProximitySq;
    ZeroList<CCore *> _coreList;
    static const CRC _crcTrigger;
};

}  // namespace fswth

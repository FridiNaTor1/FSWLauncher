#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CExplosionTrigger : public CTriggerExpression {
public:
    struct ListenerItem {
        ZeroVector3 _vPos;
        float _fRadiusSq;
        float _fTime;
        CExplosion::TYPE _nType;
        CCore *_pOwner;
    };

    CExplosionTrigger(const CExplosionTrigger &) = default;
    CExplosionTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType,
            CGroupDefinition *pTargetGroupDef);
    CExplosionTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType, CCore *pTarget);
    CExplosionTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType, CGroupDefinition *pTargetGroupDef);
    CExplosionTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType, CCore *pTarget);
    CExplosionTrigger(ZeroVector3, float, CExplosion::TYPE);
    CExplosionTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType,
            CGroupDefinition *pTargetGroupDef);
    static CTrigger CreateTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType, CCore *pTarget);
    static CTrigger CreateTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType,
            CGroupDefinition *pTargetGroupDef);
    static CTrigger CreateTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType, CCore *pTarget);
    static CTrigger CreateTrigger(ZeroVector3, float, CExplosion::TYPE);
    static void AddExplosion(CExplosionTrigger::ListenerItem *item);
    static void UpdateExplosions(float dt);
    static bool HaveAnyExplosions();
    static void Cleanup();
    virtual void Clear() override;
    virtual bool Update(float dt) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CExplosionTrigger &operator=(const CExplosionTrigger &) = default;

    ZeroVector3 _vPos;
    CCore *_pCore;
    CGroupDefinition *_pGroupDef;
    float _fRadiusSq;
    CExplosion::TYPE _nType;
    CCore *_pTarget;
    CGroupDefinition *_pTargetGroupDef;
    static const CRC _crcTrigger;
    static ZeroList<CExplosionTrigger::ListenerItem *> _Explosions;
};

}  // namespace fswth

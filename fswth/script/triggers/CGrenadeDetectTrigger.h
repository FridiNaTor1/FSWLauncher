#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CGrenadeDetectTrigger : public CTriggerExpression {
public:
    CGrenadeDetectTrigger(const CGrenadeDetectTrigger &) = default;
    CGrenadeDetectTrigger(CLocator *pLocator, float fDistance);
    CGrenadeDetectTrigger(CCore *pObserver, unsigned int lFlags, float fDistance, bool bSeenOnly);
    CGrenadeDetectTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CLocator *pLocator, float fDistance);
    static CTrigger CreateTrigger(CCore *pObserver, unsigned int lFlags, float fDistance, bool bSeenOnly);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual EntityID GetEntity() const override;
    virtual const ZeroList<EntityID> &GetEntityList() const override;
    virtual ZeroVector3 GetVector() const override;
    virtual ZeroVector3 GetPosition() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CGrenadeDetectTrigger &operator=(const CGrenadeDetectTrigger &) = default;

    CCore *_pObserver;
    ZeroVector3 _vLocator;
    unsigned int _lFlags;
    ZeroList<EntityID> _kTriggerIDs;
    float _fDistance;
    bool _bSeenOnly;
    ZeroVector3 _vAverageDir;
    ZeroVector3 _vAveragePos;
    static const CRC _crcTrigger;
};

}  // namespace fswth

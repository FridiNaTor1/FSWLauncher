#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIActor.h"

namespace fswth {

class CAIProp : public CAIActor {
public:
    CAIProp(const CAIProp &) = default;
    CAIProp(CRC);
    CAIProp(const char *sLabel);
    virtual ~CAIProp();
    bool Setup(CGameObject *pObj, unsigned short TeamNum);
    virtual void Update(float dt) override;
    virtual bool Threat(CAIThreat &ioThreat) override;
    virtual ZeroVector3 GetTargetPos(ZeroVector3 *pFrom) override;
    virtual CAIProp *GetPropPtr() override;
    virtual ZeroVector3 GetWorldPos() override;
    virtual ZeroVector3 GetEyePos(bool bApplyShifting, const bool bDontChangeAnything) override;
    virtual ZeroVector3 GetFeetPos() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool IsDead() override;
    virtual bool IsKOd() override;
    virtual CGameObject *GetProp();
    CAIProp &operator=(const CAIProp &) = default;

    CGameObject *_pGameObject;
    ZeroObject *_pTargetObject;
    unsigned int _bPhysical : 1;
};

}  // namespace fswth

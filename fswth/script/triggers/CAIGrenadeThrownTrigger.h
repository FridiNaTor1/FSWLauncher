#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CAIGrenadeThrownTrigger : public CMsgExpression {
public:
    CAIGrenadeThrownTrigger(const CAIGrenadeThrownTrigger &) = default;
    CAIGrenadeThrownTrigger(CProjectile::TYPE grenadeType, ZeroVector3 *dir, float DotThreshHold);
    CAIGrenadeThrownTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CProjectile::TYPE grenadeType, ZeroVector3 *dir, float DotThreshHold);
    virtual void HandleMessage(MAIGrenadeThrown &msg) override;
    virtual void ClearMessage(MActionsKilled *msg) override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIGrenadeThrownTrigger &operator=(const CAIGrenadeThrownTrigger &) = default;

    bool _bGotMessage;
    MAIGrenadeThrown _RecvMessage;
    CProjectile::TYPE _GrenadeType;
    ZeroVector3 _Direction;
    float _DotThreshHold;
    static const CRC _crcTrigger;
};

}  // namespace fswth

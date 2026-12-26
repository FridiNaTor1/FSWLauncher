#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CAIMoveFormationDoneTrigger : public CMsgExpression {
public:
    CAIMoveFormationDoneTrigger(const CAIMoveFormationDoneTrigger &) = default;
    CAIMoveFormationDoneTrigger(CRC, ZeroVector3 &, float);
    CAIMoveFormationDoneTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC, ZeroVector3 &, float);
    virtual void HandleMessage(MAIMoveActionDone &msg) override;
    virtual void ClearMessage(MActionsKilled *msg) override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIMoveFormationDoneTrigger &operator=(const CAIMoveFormationDoneTrigger &) = default;

    bool _bGotMessage;
    MAIMoveActionDone _RecvMessage;
    CRC _crcFireTeam;
    ZeroVector3 _Target;
    float _DistThreshHold;
    EntityID _idTL;
    EntityID _idAR;
    EntityID _idR;
    EntityID _idG;
    ZeroVector3 _vTLExpectedPos;
    ZeroVector3 _vARExpectedPos;
    ZeroVector3 _vRExpectedPos;
    ZeroVector3 _vGExpectedPos;
    static const CRC _crcTrigger;
};

}  // namespace fswth

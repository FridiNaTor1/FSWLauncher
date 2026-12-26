#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CAIMoveActionDoneTrigger : public CMsgExpression {
public:
    CAIMoveActionDoneTrigger(const CAIMoveActionDoneTrigger &) = default;
    CAIMoveActionDoneTrigger(CRC, ZeroVector3 &, ZeroVector3 &, float, float, CAIFormationManager::TFormationType,
            bool);
    CAIMoveActionDoneTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC, CAIFormationManager::TFormationType);
    static CTrigger CreateTrigger(CRC, CLocator *, float, float, CAIFormationManager::TFormationType);
    static CTrigger CreateTrigger(CRC, CRC, float, float, CAIFormationManager::TFormationType);
    static CTrigger CreateTrigger(CRC, ZeroVector3 &, ZeroVector3 &, float, float,
            CAIFormationManager::TFormationType);
    virtual void Reset() override;
    virtual void HandleMessage(MAIMoveActionDone &msg) override;
    virtual void ClearMessage(MActionsKilled *msg) override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIMoveActionDoneTrigger &operator=(const CAIMoveActionDoneTrigger &) = default;

    bool _bGotMessage;
    MAIMoveActionDone _RecvMessage;
    CRC _crcFireTeam;
    ZeroVector3 _Target;
    CAIFormationManager::TFormationType _FormationType;
    ZeroVector3 _FinalDir;
    float _DotThreshHold;
    float _DistThreshHold;
    bool _bFormationOnly;
    static const CRC _crcTrigger;
};

}  // namespace fswth

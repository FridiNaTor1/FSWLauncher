#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAICivilianFollowActionSetup : public CAIActionSetup {
public:
    CAICivilianFollowActionSetup(const CAICivilianFollowActionSetup &) = default;
    CAICivilianFollowActionSetup(CAISoldier *pSoldier, CAISoldier *pTarget, float fFollowDistance, bool bHumanShield,
            CRC HumanShieldCinematic);
    CAICivilianFollowActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAICivilianFollowActionSetup &operator=(const CAICivilianFollowActionSetup &) = default;

    CAICivilianFollowAction *_pType{};
    CCore *_pTarget{};
    float _fFollowDistance{};
    bool _bHumanShield{};
    CRC _HumanShieldCinematic{};
};

class CAICivilianFollowAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_WAIT, STATE_DELAYING, STATE_CATCHINGUP,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAICivilianFollowActionSetup *pSetup);
    virtual bool Process(float dt) override;
    void GetDestDir(CAISoldier *pTarget, ZeroVector3 &vDest, ZeroVector3 &vDir);
    void MoveNear(CAISoldier *pCivilian, ZeroVector3 vPos, CAISoldier *pTarget, ZeroVector3 vFocusPos, ZeroVector3 vDir);
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void SetHold(ZeroVector3 *pTarget);

    CAICivilianFollowActionSetup _Data{};
    CAICivilianFollowAction::TState _State{};
    float _fDelayTime{};
    float _fKneelTime{};
    ZeroVector3 _vDest{};
    ZeroVector3 _vDir{};
    CCore *_pThreat{};
    float _fThreatTime{};
    bool _bHold{};
    ZeroVector3 _kHoldPos{};
    static CRC _TypeName;
};

}  // namespace fswth

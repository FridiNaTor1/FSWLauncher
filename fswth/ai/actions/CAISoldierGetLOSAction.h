#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierGetLOSActionSetup : public CAIActionSetup {
public:
    CAISoldierGetLOSActionSetup(const CAISoldierGetLOSActionSetup &) = default;
    CAISoldierGetLOSActionSetup(CAISoldier *pSoldier, ZeroVector3 *pPoint, CAIActionHandle, CAISoldier *, float,
            bool, CAIActionHandle *, ZeroVector3 *, ZeroVector3 *, bool, bool, ZeroVector3 *, ZeroVector3 *, bool,
            TMovePosture, float, bool, bool, bool, bool, bool, bool, bool);
    CAISoldierGetLOSActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierGetLOSActionSetup &operator=(const CAISoldierGetLOSActionSetup &) = default;

    CAISoldierGetLOSAction *_pType{};
    CAIManager::ActionData _ActionData{};
    ZeroVector3 _Point{};
    ZeroVector3 _SearchArea{};
    CAIActionHandle _TeamAction{};
    CAISoldier *_pFrontShooter{};
    float _FrontShooterDistance{};
    ZeroVector3 _FrontShooterPos{};
    ZeroVector3 _FailurePos{};
    ZeroVector3 _FailureDir{};
    TMovePosture _MovePosture{};
    float _FocusDot{};
    CAIActionHandle _WaitForGetLOSAction{};
    union {
        struct {
            unsigned int _bAllowCover : 1;
            unsigned int _bStayInCover : 1;
            unsigned int _bUseSearchArea : 1;
            unsigned int _bForceInitialFacing : 1;
            unsigned int _bUseFailurePos : 1;
            unsigned int _bUseFailureDir : 1;
            unsigned int _bUsePool : 1;
            unsigned int _bAllowMovement : 1;
            unsigned int _bFatLOS : 1;
            unsigned int _bStayLow : 1;
            unsigned int _bIgnoreSmoke : 1;
            unsigned int _bForceFailureDir : 1;
            unsigned int _bClearOut : 1;
            unsigned int _bExternalPostureChoice : 1;
            unsigned int _bFireEnRoute : 1;
            unsigned int _bHaveActionData : 1;
        };
        uint32_t _Flags;
    };
};

class CAISoldierGetLOSAction : public CAIAction {
public:
    enum TState : int {
        CLOSING, RUNNING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierGetLOSActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    bool MadeDecision();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierPathAction *GetPathAction();
    bool PosValid(ZeroVector3 &pos, bool bConsiderBlocking, bool bMakeItWork, TIdlePosture &needPosture,
            bool bNeedToShoot);
    bool FindPos(ZeroVector3 &outP, TIdlePosture &needPosture);
    bool BringUpRear(ZeroVector3 &outPos, ZeroVector3 &outDir);
    void GetLOS();

    CAISoldierGetLOSActionSetup _Data{};
    CAIActionHandle _ClosingPathAction{};
    CAIActionHandle _PathAction{};
    TIdlePosture _TrivialPosture{};
    ZeroVector3 _TrivialFacing{};
    float _SyncDelay{};
    CAISoldierGetLOSAction::TState _State{};
    union {
        struct {
            unsigned int _bTrivialPosture : 1;
            unsigned int _bMadeDecision : 1;
        };
        uint32_t _Flags;
    };
    static CRC _TypeName;
};

}  // namespace fswth

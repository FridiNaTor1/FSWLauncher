#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierSelfPreservationActionSetup : public CAIActionSetup {
public:
    CAISoldierSelfPreservationActionSetup(const CAISoldierSelfPreservationActionSetup &) = default;
    CAISoldierSelfPreservationActionSetup(CAISoldier *pSoldier, bool bOpenThreatsOnly, bool bStopWhenNoThreats,
            bool bAttemptGetLOS, ZeroVector3 *pFromPoint, bool bAllowDefensiveSuppression);
    CAISoldierSelfPreservationActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierSelfPreservationActionSetup &operator=(const CAISoldierSelfPreservationActionSetup &) = default;

    CAISoldierSelfPreservationAction *_pType{};
    union {
        struct {
            unsigned int _bOpenThreatsOnly : 1;
            unsigned int _bStopWhenNoThreats : 1;
            unsigned int _bAttemptGetLOS : 1;
            unsigned int _bPartOfTeamFire : 1;
            unsigned int _bUseFromPoint : 1;
            unsigned int _bAllowDefensiveSuppression : 1;
        };
        unsigned int _Flags = 0;
    };
    ZeroVector3 _FromPoint{};
};

class CAISoldierSelfPreservationAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_TAKECOVER, STATE_TAKINGCOVER, STATE_GETLOS, STATE_GETTINGLOS, STATE_REACT, STATE_BEGINFIRE,
        STATE_FIRING, STATE_BEGINGRENADECOVER, STATE_GRENADECOVER, STATE_ENDGRENADECOVER, STATE_RUNNINGAWAY,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierSelfPreservationActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual CAISoldierSelfPreservationAction *GetSelfPreservationPtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool IsDefensiveSuppression();
    bool IsPartOfTeamFire();
    bool InGrenadeState();

    CAISoldierSelfPreservationActionSetup _Data{};
    float _StartDelay{};
    CAISoldierSelfPreservationAction::TState _State{};
    CAIActionHandle _CoverH{};
    CAIActionHandle _GetLOSActionH{};
    CAIActionHandle _ShootActionH{};
    float _ExitTime{};
    union {
        struct {
            unsigned int _bGutsy : 1;
            unsigned int _bBeganDefensive : 1;
            unsigned int _bDidCower : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth

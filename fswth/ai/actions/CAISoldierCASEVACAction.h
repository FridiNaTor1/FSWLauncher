#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierCASEVACActionSetup : public CAIActionSetup {
public:
    CAISoldierCASEVACActionSetup(const CAISoldierCASEVACActionSetup &) = default;
    CAISoldierCASEVACActionSetup(CAISoldier &, TMovePosture, int, ZeroVector3 *);
    CAISoldierCASEVACActionSetup(CAISoldier &, CAIManager::ActionData *, TMovePosture, int);
    CAISoldierCASEVACActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierCASEVACActionSetup &operator=(const CAISoldierCASEVACActionSetup &) = default;

    CAISoldierCASEVACAction *_pType{};
    bool _bLiveForm{};
    bool _bTarget{};
    ZeroVector3 _Target{};
    TMovePosture _MovePosture{};
    int _CasevacID{};
};

class CAISoldierCASEVACAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_CASEVACCHECK, STATE_DROP, STATE_DROPPINGBODY, STATE_MOVETOAMMOBOX, STATE_LOADUPAMMO,
        STATE_LOADINGUPAMMO, STATE_FINISHED,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierCASEVACActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool CarryingWounded(CAITeam *);
    CAISoldier *ChooseResupplier(CAITeam *, bool);

    CAISoldierCASEVACActionSetup _Data{};
    CAISoldierCASEVACAction::TState _State{};
    bool _bCarrying{};
    CAIFormation _TargetFormation{};
    ZeroMatrix _DoorMat{};
    bool _bCanRefill{};
    int _RefillRate{};
    CCore *_pKOd{};
    bool _bPlayedCinematic{};
    bool _bCASEVACRef{};
    static CRC _TypeName;
};

}  // namespace fswth

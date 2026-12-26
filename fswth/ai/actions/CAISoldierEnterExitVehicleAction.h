#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CAISoldierEnterExitVehicleActionSetup : public CAIActionSetup {
public:
    ~CAISoldierEnterExitVehicleActionSetup();
    CAISoldierEnterExitVehicleActionSetup(CAISoldier *pSoldier, CRC, CRC, CCinematicData *, TMovePosture, bool, CRC,
            CRC, bool);
    CAISoldierEnterExitVehicleActionSetup(const CAISoldierEnterExitVehicleActionSetup &original);
    CAISoldierEnterExitVehicleActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierEnterExitVehicleActionSetup &operator=(const CAISoldierEnterExitVehicleActionSetup &) = default;

    CAISoldierEnterExitVehicleAction *_pType{};
    CRC _vehicleCRC{};
    CRC _cPosition{};
    TMovePosture _movePosture{};
    CCinematicData *_pCinData{};
    bool _bEnter{};
    CRC _cFinishedTrigger{};
    CRC _cGroup{};
    bool _bEnterInstant{};
};

class CAISoldierEnterExitVehicleAction : public CAIAction {
public:
    enum TState : int {
        STATE_LOADING, STATE_INIT, STATE_GETOUT_WAIT, STATE_GETOUT, STATE_GETIN,
        STATE_WAIT_FOR_GETIN_ANIMATION_TO_FINISH, STATE_WAIT_FOR_GETOUT_ANIMATION_TO_FINISH,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierEnterExitVehicleActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    const char *GetAnimationName(CRC, bool);
    CRC GetPositionName(CRC);
    void DetachFromVehicle();
    TIdlePosture GetStartIdle();
    TIdlePosture GetEndIdle();
    bool GetInFinished();
    AnimationSet *GetAnimSet();

    CAISoldierEnterExitVehicleActionSetup _Data{};
    CAISoldierEnterExitVehicleAction::TState _State{};
    float _fWaitTimer{};
    CAIActionHandle _moveActionHandle{};
    int _ControllerType{};
    static CRC _TypeName;
};

}  // namespace fswth

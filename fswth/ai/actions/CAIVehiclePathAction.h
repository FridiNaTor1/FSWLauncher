#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIVehiclePathActionSetup : public CAIActionSetup {
public:
    CAIVehiclePathActionSetup(const CAIVehiclePathActionSetup &) = default;
    CAIVehiclePathActionSetup(CAIVehicle *pVehicle, const ZeroVector3 &Target);
    CAIVehiclePathActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIVehiclePathActionSetup &operator=(const CAIVehiclePathActionSetup &) = default;

    CAIVehiclePathAction *_pType{};
    ZeroVector3 _Target{};
};

class CAIVehiclePathAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_PATHFOLLOW, STATE_ENDING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAIVehiclePathActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual CAIVehiclePathAction *GetVehiclePathPtr() override;
    CAIPath &GetPath();
    const ZeroVector3 &GetDestination();
    bool HavePath();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool FindPath();

    CAIVehiclePathActionSetup _Data{};
    CAIPath _Path{};
    CAIVehiclePathAction::TState _State{};
    float _fStuckTimer{};
    float _fBackwardsTimer{};
    ZeroVector3 _vOldPosition{};
    ZeroVector3 _vOldFacing{};
    float _vOldDist{};
    ZeroVector3 _vOldDest{};
    static CRC _TypeName;
};

}  // namespace fswth

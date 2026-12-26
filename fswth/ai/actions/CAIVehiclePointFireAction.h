#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum EVehicleWeapons : int {
    WEAPON_CANNON, WEAPON_MACHINEGUN, WEAPON_SMOKE,
};

class CAIVehiclePointFireActionSetup : public CAIActionSetup {
public:
    CAIVehiclePointFireActionSetup(const CAIVehiclePointFireActionSetup &) = default;
    CAIVehiclePointFireActionSetup(CAIVehicle *pVehicle, const ZeroVector3 &Target, EVehicleWeapons WEAPON_TYPE,
            int nShots, float burstTime, float delayTime, float burstTimeDeltaRange, float delayTimeDeltaRange,
            float *pFocusDot, bool bUseThreatTracker, bool bInitialAim);
    CAIVehiclePointFireActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIVehiclePointFireActionSetup &operator=(const CAIVehiclePointFireActionSetup &) = default;

    CAIVehiclePointFireAction *_pType{};
    ZeroVector3 _Target{};
    EVehicleWeapons _WEAPON_TYPE{};
    int _nShots{};
    float _fBurstTime{};
    float _fDelayTime{};
    float _fBurstTimeDeltaRange{};
    float _fDelayTimeDeltaRange{};
    float _fFocusDot{};
    bool _bFocus{};
    bool _bUseThreatTracker{};
    bool _bInitialAim{};
};

class CAIVehiclePointFireAction : public CAIAction {
public:
    enum TState : int {
        STATE_IDLE, STATE_AIMING, STATE_BEGINFIRE, STATE_FIRING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAIVehiclePointFireActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual CAIVehiclePointFireAction *GetVehicleFirePtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    EVehicleWeapons GetWeapon();
    void SpreadSmoke(ZeroVector3 &vTarget);

    CAIVehiclePointFireActionSetup _Data{};
    CAIVehiclePointFireAction::TState _State{};
    float _BurstTimeLeft{};
    float _DelayTimeLeft{};
    CAIActor *_pLastThreat{};
    union {
        struct {
            unsigned int _bRelocating : 1;
            unsigned int _bWentBack : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth

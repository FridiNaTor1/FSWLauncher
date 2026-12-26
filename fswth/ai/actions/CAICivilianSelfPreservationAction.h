#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAICivilianSelfPreservationActionSetup : public CAIActionSetup {
public:
    CAICivilianSelfPreservationActionSetup(const CAICivilianSelfPreservationActionSetup &) = default;
    CAICivilianSelfPreservationActionSetup(CAISoldier *pCivilian, const ZeroVector3 *pvInitialPos,
            const ZeroVector3 *pvInitialDir);
    CAICivilianSelfPreservationActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAICivilianSelfPreservationActionSetup &operator=(const CAICivilianSelfPreservationActionSetup &) = default;

    CAICivilianSelfPreservationAction *_pType{};
    bool _bInitialThreat{};
    ZeroVector3 _vInitialPos{};
    ZeroVector3 _vInitialDir{};
};

class CAICivilianSelfPreservationAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_MOVING, STATE_DUCKING,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAICivilianSelfPreservationActionSetup *pSetup);
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool FindMoveFromLOF(const ZeroVector3 &vThreatPos, const ZeroVector3 &vThreatDir, ZeroVector3 &vFinalPos,
            ZeroVector3 &vFinalDir);
    bool CheckGunfire();
    bool CheckGrenade();
    void EnterDuck(bool bSafeDuck);

    CAICivilianSelfPreservationActionSetup _Data{};
    CAICivilianSelfPreservationAction::TState _State{};
    float _fDuckTime{};
    float _fEndTime{};
    ZeroVector3 _vDest{};
    ZeroVector3 _vDir{};
    CAISoldier *_pShooter{};
    ZeroVector3 _vShooterPos{};
    ZeroVector3 _vShooterDir{};
    bool _bProjectile{};
    ZeroVector3 _vProjectilePos{};
    ZeroVector3 _vProjectileDir{};
    static CRC _TypeName;
};

}  // namespace fswth

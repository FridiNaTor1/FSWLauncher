#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehicleScript : public CEntityScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehicleScript();
    virtual void InitInstance(const CScriptDescriptor *pDesc) override;
    static void SetActive(EntityID, bool);
    virtual void SetActive(bool Activate) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    EntityID GetMe();
    CAIVehicle &GetVehicle();
    virtual ZeroVector3 GetFacing() override;
    void KillAIActions();
    static EntityID FindEntityIDByCRC(CRC);
    virtual ZeroVector3 GetPosition() override;
    static CVehicleScript *FindVehicleScriptByID(EntityID);
    static CVehicleScript *FindVehicleScriptByCRC(CRC);
    static EntityID FindEntityIDByActor(const CAIActor *);
    static EntityID FindEntityIDByRole(CAISoldier::TRole, CRC);
    void SetFOVDot(float d);
    void SetPosition(ZeroVector3);
    bool PointFire(ZeroVector3 &Target, float *fDot, int nShots, EVehicleWeapons WEAPON_TYPE,
            bool bUseThreatTracker, CAIActionHandle *pHandle, bool bInitialAim);
    void Kill();
    virtual CBehaviorVehicle *GetVehicleBehavior() override;
    void SetBehavior(CBehaviorVehicle *pBeh);
    void RemoveBehavior();
    bool OnAutoFire();
    bool OnResetAutoFire();
    bool OnKillAutoFire();
    void EnableAutoFire(bool);
    void KillAutoFire(bool bAimFront);
    void CreateAutoFireActions();
    virtual void PauseAI() override;
    virtual void UnpauseAI() override;
    void InitData();

    CBehaviorVehicle *_pBehavior;
    CTrigger _tBusy;
    CTrigger _tThreat;
    float _fIdleTime;
    CAIActionHandle _AutoFireAH;
    bool _bAutoFireEnabled;
};

}  // namespace fswth

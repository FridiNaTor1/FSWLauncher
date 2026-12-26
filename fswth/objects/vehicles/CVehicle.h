#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/havok/CPhysicalVehicleData.h"
#include "fswth/objects/props/CProp.h"

namespace fswth {

enum EVehicleState : int {
    VEHICLE_STATE_IDLE, VEHICLE_STATE_DISABLED, VEHICLE_STATE_DEAD,
};

struct WLDVehicle : public WLDProp {
    alignas(16) CRC factory;  // behind the padding of WLDProp, as in the files
    CRC prototype;
    int team;
    CRC weapon;
    float turretSpeed;
    bool controllable;
    WLDPhysicalVehicle physicalVehicle;
};

class CVehicleWheel {
public:
    CVehicleWheel();
    ~CVehicleWheel();

    ZeroMatrix _originalLocalMatrix;
    ZeroObject *_pZeroObject;
    CParticleEffect *_pParticles;
    int _iExtraWheel;
};

class CVehicle : public CProp {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    CVehicle(CVehicle &) = default;
    CVehicle();
    virtual ~CVehicle();
    virtual bool ApplyDamage(const DAMAGE, const int, const ZeroVector3 &, const DAMAGE_SCORE_TYPE, CCore *) override;
    virtual bool ApplyDamage(const DAMAGE, const int, const DAMAGE_SCORE_TYPE, CCore *) override;
    void TankInit();
    virtual void InitInstance(const WLDVehicle *pDesc);
    static CVehicle *CreateVehicle(const WLDVehicle *pDesc);
    virtual void Init();
    virtual void Update(float dt, bool bForceUpdateCell) override;
    virtual void PreRender() override;
    ZeroVector3 GetCurrPosition() const;
    void SetCurrPosition(const ZeroVector3 &pos);
    void SetDetected(bool);
    bool IsDetected() const;
    CCore *GetGunner();
    bool AddPassenger(CCore *pPassenger);
    void RemovePassenger(CCore *pPassenger);
    void RemoveAllPassengers();
    void KillAllPassengers();
    int GetPassengerCount();
    int GetMaxPassengers();
    int GetRemainingPassengerSpace();
    void DetachCharacter();
    virtual void RecordKillByDamage(CCore *pSourceCore, DAMAGE_SCORE_TYPE eDamageScoreType) override;
    ZeroID GetAIEntityID();
    void SetAIVehicle(CAIVehicle *pAIVehicle);
    CAIVehicle *GetAIVehicle();
    float GetRadius();
    CPhysicalVehicle *GetPhysicsVehicle() const;
    CSoundSource *GetSoundSource();
    ZeroVector3 GetFacing();
    bool IsIdle();
    bool IsDead();
    bool IsDisabled();
    bool IsControllable();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Render(uint32_t nFlags) override;
    void MoveToPoint(ZeroVector3, CAIPath &);
    bool IsAiming();
    bool IsNearDoneAiming();
    bool IsLockedFront();
    bool IsFiring();
    void Aim(float fReqHorizAngle, float fReqVertAngle);
    void Aim(ZeroVector3 &reqAimVec);
    void AimFront();
    void Fire(EVehicleWeapons WEAPON_TYPE, ZeroVector3 &target, CAIActor *pTarget);
    void CancelFire();
    virtual bool Kill() override;
    void Disable();
    bool CanShoot();
    ZeroVector3 GetScanVector();
    bool HasTurret();
    void SyncTurret();
    float GetCannonShotTime();
    float GetSmokeShotTime();
    static void LoadWeaponTimes();
    int ArtilleryDamageTaken();
    int GrenadeDamageTaken();
    int BulletDamageTaken();
    CWeapon *GetWeapon(int i);
    CWeapon *GetCannon();
    CWeapon *GetMachinegun();
    CWeapon *GetSmokeLauncher();
    ZeroVector3 GetTurretPos();
    float Get2DLinearVelocity() const;
    void SetMass(float);
    bool IsMoving() const;
    static bool StreamPlayback(CRC, const char *, bool, bool);
    virtual void SetHidden(bool bHidden) override;
    virtual bool EnableHavok(bool bForce) override;
    virtual bool DisableHavok() override;
    virtual uint32_t HashState() const;
    virtual bool IsBulletTimeLeft();
    virtual void SetBulletTime(float fBulletTime);
    ZeroList<CCore *>::Iterator GetPassengerListHead();
    CRC GetGroupCRC();
    void SetGroupCRC(CRC);
    CVehicleEffects *GetEffects();
    void SetInvincibility(bool);
    void DespawnAnyoneUnderUs();
    void BlastGunnerOutRoof();
    void UpdateAiming(float dt);
    void UpdateFiring(float dt);
    ZeroVector3 GetFrontAnglesForTurret();
    void SetupWheels(CPhysicalVehicleData *pData);
    void UpdateWheels();
    void HideWheels();
    CVehicle &operator=(const CVehicle &) = default;

    ZeroObject *_pSwappedMesh;
    EVehicleState _eVehicleState;
    uint32_t _bDetected : 1;
    uint32_t _bForceCellUpdate : 1;
    uint32_t _bForceWheelUpdate : 1;
    uint32_t _bFireReq : 1;
    uint32_t _bInvincible : 1;
    uint32_t _bControllable : 1;
    uint32_t _bAimingFront : 1;
    uint32_t _bLockedFront : 1;
    uint32_t _bAttached : 1;
    CAIVehicle *_pAIVehicle;
    CPhysicalVehicle *_pPhysicalVehicle;
    ZeroList<CVehicleWheel *> _wheelList;
    ZeroObject *_pTurret;
    ZeroObject *_pCannon;
    ZeroObject *_pMachineGun;
    ZeroObject *_pSmokeLauncher;
    float _CurTurretHorizAngle;
    float _ReqTurretHorizAngle;
    float _CurTurretVertAngle;
    float _ReqTurretVertAngle;
    ZeroVector3 _FireTarget;
    float _ROFDelay;
    float _fTurretHorizSpeed;
    float _fTurretVertSpeed;
    CSoundController *_pTurretSound;
    float _fTimeAiming;
    CWeapon *_pWeapons[5];
    CInventory *_pInventory;
    float _BulletTime;
    int _numGrenadeExplosions;
    int _numArtilleryExplosions;
    int _ArtilleryToKill;
    int _ArtilleryToDisable;
    int _numBulletHits;
    int _lastVolleyHit;
    float _fCannonShotTime;
    float _fSmokeShotTime;
    unsigned char _maxPassengers;
    ZeroList<CCore *> _passengerList;
    CVehicleEffects *_pEffects;
    CVehicleForecast *_pForecast;
    CRC _crcGroup;
    float _fHorizAngleVel;
    float _fVertAngleVel;
    static const ZeroRttiInfo rtti;
    static float CANNON_SHOT_TIME;
    static float SMOKE_SHOT_TIME;
    static float AIM_DELTA;
};

ZeroMatrix DetachWheel(ZeroObject *pWheelZeroObject);

}  // namespace fswth

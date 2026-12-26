#pragma once
#include "fswth/fwd.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CProjectileManager.h"

namespace fswth {

enum TReloadType : int {
    RELOAD_NORMAL, RELOAD_OC, RELOAD_OC_LOW, RELOAD_OC_LF, RELOAD_OC_RT, RELOAD_COUNT,
};
enum WEAPON_TYPE : int {
    WEAPON_NONE, WEAPON_M4, WEAPON_M4_AIRSTRIKE, WEAPON_M4_1, WEAPON_M4_2, WEAPON_M4GR, WEAPON_M4GR_1, WEAPON_M4GR_2,
    WEAPON_SAW, WEAPON_HKG3, WEAPON_HKG3_AIRSTRIKE, WEAPON_HKG3GR, WEAPON_M4_MILES, WEAPON_M4GR_MILES,
    WEAPON_SAW_MILES, WEAPON_AK47, WEAPON_AK47_1, WEAPON_AK47_2, WEAPON_RPK, WEAPON_RPG7, WEAPON_RPG7_EMPTY,
    WEAPON_RPG27, WEAPON_M82, WEAPON_M24, WEAPON_M1014, WEAPON_SMAW, WEAPON_MINI50, WEAPON_HKPSG1, WEAPON_DRAGUNOV,
    WEAPON_SA7, WEAPON_HUMVEE_GUN, WEAPON_CREWSERVE, WEAPON_PKMB, WEAPON_BRADLEY_MACHINEGUN, WEAPON_BRADLEY_CANNON,
    WEAPON_BMP_CANNON, WEAPON_SMOKE_LAUNCHER, WEAPON_COUNT,
};
enum AMMO_INDEX : int {
    AMMO_CURRENT = -1, AMMO_BULLETS, AMMO_PROJECTILES,
};
enum PRECISIONFIRE_TYPE : int {
    PRECISIONFIRE_SPRAY, PRECISIONFIRE_SNIPE, PRECISIONFIRE_LAUNCH,
};
enum TWeaponPosture : int {
    POSTURE_KNEEL, POSTURE_KNEEL_SIGHT, POSTURE_KNEEL_OC, POSTURE_STAND, POSTURE_STAND_SIGHT, POSTURE_STAND_OC,
    POSTURE_PRONE, POSTURE_COUNT,
};
enum FIRING_MODE : int {
    FIRING_POINT, FIRING_SUPPRESSION, FIRING_PRECISION, FIRING_PROJECTILE,
};

struct CBulletHitResult {
    TDamageState _DmgState;
    TBodyPart _Bodypart;
};

struct CWeaponParams {
    CRC name;
    int clipSize;
    CRC mesh;
    CRC icon;
    bool bLaserAim;
    bool bInfiniteAmmo;
    bool bCanSuppress;
    bool bPrecisionWait;
    bool bAirStrike;
    bool bSniper;
    bool bDrawStreaks;
    CRC shotSound;
    CRC loopSound;
    CRC tailSound;
    CRC muzzleEffect;
    AMMO_TYPE bulletType;
    int minBurstCount;
    int maxBurstCount;
    int minBurstCountSuppress;
    int maxBurstCountSuppress;
    float minBurstDelay;
    float maxBurstDelay;
    float bulletRate;
    float bulletRadius;
    float firepower;
    float precisionTimer;
    CRC projectile;
    AMMO_TYPE projectileType;
    float velocity;
    CProjectile::TYPE projType;
    CRC projectileSound;
    CRC projectileMuzzleEffect;
    int ShotsPerVolley;
    TIdlePosture idlePostures[7];
    TTriggerAnim reloadAnims[5];
    TTriggerAnim shootAnim;
    int horizLimit;
    int vertLimit;
    PRECISIONFIRE_TYPE precisionType;
    CRC viewedName;
    CRC precisionCursor;
    float precisionConeTan;
};

struct WLDWeapon {
    CRC Name;
    bool used;
    int ClipSize;
    CRC Mesh;
    CRC Icon;
    bool HasLaserAim;
    bool HasInfiniteAmmo;
    int HorizLimit;
    int VertLimit;
    bool DrawStreaks;
    CRC ShotSound;
    CRC LoopSound;
    CRC TailSound;
    CRC MuzzleEffect;
    int MinBurstCount;
    int MaxBurstCount;
    int MinBurstCountSuppress;
    int MaxBurstCountSuppress;
    float MinBurstDelay;
    float MaxBurstDelay;
    float BulletRate;
    float Firepower;
    float PrecisionTimer;
    CRC PrecisionCursor;
    float PrecisionCone;
    CRC ProjectileMesh;
    float Velocity;
    CRC ProjectileSound;
    unsigned char gfxFlags;
    int extra[2];
};

class CWeapon : public CGameObject {
public:
    void EndBurst();
    void FireVisualBullet();
    bool CreateFlash(const ZeroVector3 &kMuzzle);
    void ReleaseShell();
    bool HasLaser();
    bool IsLaserEnabled();
    void EnableLaser(bool bEnable);
    ZeroVector3 GetLaserTarget();
    void RemoveLaser();
    int GetNumVolleys();
    int GetCurShot();
    void SetTarget(const ZeroVector3 &, CCore *);
    void FireBullet();
    static void DistortBullet(const ZeroVector3 &kFrom, ZeroVector3 &kTarget, float fVariance, bool bSuppress);
    static bool FirePhysicalBullet(const ZeroVector3 &kFrom, const ZeroVector3 &kTo, const int lDamage,
            const float fBulletRadius, ZeroVector3 *pHitPos, CGameObject *pSkipObject, bool bPlaySound);
    static void LoadSmokeLauncher();
    static float GetSmokeLauncherArc();
    static float GetSmokeLauncherDetonationTime();
    static float GetSmokeLauncherDelay();
    CWeapon(CWeapon &) = default;
    CWeapon(WEAPON_TYPE type = {});
    virtual ~CWeapon();
    void InitInstance(CVehicle *pVeh);
    void InitInstance();
    void SetInventory(CInventory *inventory);
    CInventory *GetInventory() const;
    WEAPON_TYPE GetType() const;
    PRECISIONFIRE_TYPE GetPrecisionFireType();
    CRC GetViewedName();
    virtual void Update(float dt);
    virtual bool IsProjectileWeapon();
    virtual bool IsMounted() const;
    bool IsBusy() const;
    bool IsReallyBusy() const;
    int GetAmmo(AMMO_INDEX index) const;
    int GetClipSize() const;
    void SetFiringMode(FIRING_MODE mode);
    FIRING_MODE GetFiringMode() const;
    void RefillClip();
    bool NeedRefill();
    void SetLaserAim(bool aim);
    bool FireGun(const ZeroVector3 &target, CCore *pTarget, CSoundSource *source);
    void AbortFire();
    const ZeroVector3 &GetMuzzlePos();
    const ZeroVector3 &GetMuzzleDir();
    ZeroObject *GetMuzzle();
    virtual TTriggerAnim GetReloadAnim(TReloadType type) const;
    virtual TIdlePosture GetIdlePosture(TWeaponPosture height) const;
    static void BulletHit(CAISoldier *pVictim, CCore *pShooterCore, CWeapon *pWeapon, uint32_t Flags,
            CBulletHitResult *pResult, DAMAGE_SCORE_TYPE eDamageScoreType);
    CProjectile *CreateProjectile(CCore *pOwner, int filterGroup);
    void LoadProjectile(CProjectile *projectile);
    bool HasProjectile();
    bool FireProjectile(CCore *pOwner, const ZeroVector3 &target);
    void SetNextBendForce(float);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    static const CWeaponParams *GetParams(WEAPON_TYPE type);
    const CWeaponParams *GetParams();
    static void UpdateWeaponParams(WLDWeapon *pDesc);
    static CWeapon *CreateWeapon(WEAPON_TYPE type);
    static CWeapon *CreateWeapon(CRC);
    static CWeapon *CreateVehicleWeapon(CRC, CVehicle *);
    CWeapon &operator=(const CWeapon &) = default;

    ZeroObject *_pMuzzleObject;
    ZeroObject *_pShellObject;
    CSceneLight *_pLight;
    bool _bBulletFired;
    WEAPON_TYPE _Type;
    const CWeaponParams *_pParams;
    int _Ammo[2];
    CInventory *_pInventory;
    FIRING_MODE _FiringMode;
    float _NextBendForce;
    int _BulletCount;
    float _BulletTime;
    float _BurstTime;
    float _BurstDelay;
    CCore *_pTarget;
    ZeroVector3 _Target;
    CSoundController *_pSoundController;
    CSoundSource *_pSoundSource;
    int _NumVolleys;
    int _CurShot;
    CProjectile *_pProjectile;
    CLaserAim *_pLaserAim;
    static float SMOKE_ARC;
    static float SMOKE_DELAY;
    static float SMOKE_DETONATION;
};

class CMountedWeapon : public CWeapon {
public:
    CMountedWeapon(CMountedWeapon &) = default;
    CMountedWeapon(WEAPON_TYPE type = {});
    void InitInstance();
    const ZeroMatrix &GetFeetPos();
    void SetUser(CCore *user);
    CCore *GetUser();
    virtual void Update(float dt) override;
    virtual void PreRender();
    virtual bool IsMounted() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    static CMountedWeapon *CreateMountedWeapon(CRC);
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    CMountedWeapon &operator=(const CMountedWeapon &) = default;
    void PlaceUser(bool bRequestDirection);  // the port's: shared by Update and PreRender

    CCore *_pUser;
    ZeroObject *_pGunJoint;
    ZeroObject *_pGunObject;
    ZeroObject *_pGunnerObject;
    static const int _LoadSaveType;
};

class CInventory {
public:
    CInventory();
    ~CInventory();
    void InitAddAmmo(AMMO_TYPE type, int count);
    void InitSetAmmo(AMMO_TYPE type, int count);
    void InitRemoveAmmo(AMMO_TYPE type, int count);
    void AddAmmoCASEVAC(AMMO_TYPE type, int count);
    void AddAmmo(AMMO_TYPE type, int count);
    int GetCount(AMMO_TYPE type) const;
    int GetMaxCount(AMMO_TYPE type) const;
    bool GetAmmo(AMMO_TYPE type, int count);
    bool LowOnAmmo(AMMO_TYPE type) const;
    void Split(CAITeam *team1, CAITeam *team2);
    void Combine(CAITeam *team1, CAITeam *team2);
    void Save(CBitStream *pStream);
    void Load(CBitStream *pStream);
    static AMMO_TYPE FindGrenadeAmmo(GRENADE_TYPE type);
    static AMMO_TYPE FindWeaponAmmo(WEAPON_TYPE type, bool projectile);

    int _Count[18];
    int _MaxCount[18];
};

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"

namespace fswth {

// Without ghost walls and what only stops the camera
class CGrenadeCollector : public hkClosestCdPointCollector {
public:
    void addCdPoint(const hkCdPoint &kPointInfo) override;
};

// Rays pass through it
class CGrenadeShape : public hkSphereShape {
public:
    using hkSphereShape::hkSphereShape;
    bool castRay(const hkShapeRayCastInput &input, hkShapeRayCastOutput &results) const override;
};

class CProjectile : public ZeroUnknown, public CLoadSave {
public:
    enum TYPE : int {
        PR_UNDEFINED, PR_HANDGRENADE, PR_SMOKEGRENADE, PR_M4GRENADE, PR_T72SHELL, PR_RPGGRENADE, PR_MORTAR,
        PR_BRADLEYSHELL, PR_BMPSHELL, PR_ROCK,
    };

    CProjectile(const CProjectile &) = default;
    CProjectile(CCore *pOwner, const ZeroVector3 &kPos, CRC, CProjectile::TYPE, bool, int);
    CProjectile();
    virtual ~CProjectile();
    static int GetSmokeEffectCount();
    const ZeroVector3 &GetPos() const;
    CCore *GetOwner() const;
    void CalcPosition();
    void SetSound(CRC);
    void SetDirection(const ZeroVector3 &);
    void SetWantedTarget(const ZeroVector3 &);
    void SetRotation(float);
    void SetDetonation(float);
    void SetGravity(float);
    void SetBounce(bool);
    void SetSurviveDetonation(bool);
    void SetExtendedEnvironmentCollide(bool);
    void SetEnvironmentCollide(bool);
    void SetCharactersCollide(bool);
    void SetThroughWindows(bool);
    void SetAlign(bool);
    void SetSmokeTrail(bool);
    void SetAcceleration(const ZeroVector3 &);
    void Attach(ZeroObject *pParent);
    bool IsAttached();
    ZeroObject *GetParent();
    CProjectile::TYPE GetType();
    ZeroVector3 GetDirection() const;
    ZeroVector3 GetWantedTarget();
    void SetHidden(bool);
    bool HasDetonated();
    float GetDetonation();
    unsigned int GetID() const;
    ZeroObject *GetMesh();
    uint32_t HashState() const;
    void SetKillCubby(const CRC &);
    bool IsDangerous();
    bool IsFrozen() const;
    void Kill();
    void CreateSmoke();
    void CreateSmokeTrail(ZeroObject *pMesh);
    void CreateGrenadeBody();
    void CreatePhantom();
    void NewRotations(float speed);
    void StopSound();
    void Detonate();
    bool Update(float dt);
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CProjectile &operator=(const CProjectile &) = default;
    // The port's: parts of Update
    void Fly(float dt);
    void Splash(const ZeroVector3 &kPoint);
    void Bounce(const ZeroVector3 &kPoint, const ZeroVector3 &kNormal, float fDepth);
    void UpdateSound();
    void UpdateManualEffect(float dt);

    unsigned int _lID;
    CProjectile::TYPE _eType;
    CCore *_pOwner;
    ZeroObject *_pParent;
    CRC _crcMesh;
    ZeroObject *_pMesh;
    CRC _KillCubby;
    int _lFilterGroup;
    CHavokBody *_pGrenadeBody;
    hkSimpleShapePhantom *_pGrenadePhantom;
    CParticleEffect *_pEffect;
    ZeroVector3 _kPos;
    ZeroVector3 _kDir;
    ZeroVector3 _kWantedTarget;
    ZeroVector3 _kImpulse;
    ZeroVector3 _kHitNormal;
    ZeroVector3 _kAcceleration;
    unsigned int _bVirtual : 1;
    unsigned int _bThroughWindows : 1;
    unsigned int _bBounce : 1;
    unsigned int _bAlign : 1;
    unsigned int _bSmokeTrail : 1;
    unsigned int _bCharactersCollide : 1;
    unsigned int _bEnvironmentCollide : 1;
    unsigned int _bExtendedEnvironmentCollide : 1;
    unsigned int _bUseBigExplosion : 1;
    unsigned int _bSurviveDetonation : 1;
    unsigned int _bHasWantedTarget : 1;
    unsigned int _bFrozen : 1;
    unsigned int _bHasDetonated : 1;
    unsigned int _bKill : 1;
    float _fDistance;
    float _fGravity;
    float _fDetonation;
    float _afRotations[3];
    float _fDTError;
    CRC _crcSound;
    CSoundSource *_pSource;
    CSoundController *_pController;
    static int _nSmokeEffects;
    static const int _LoadSaveType;
};

class CProjectileManager {
public:
    CProjectileManager(const CProjectileManager &) = default;
    CProjectileManager();
    static CProjectileManager &Get();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Render(ZeroCamera *pCamera);
    void DebugRender(ZeroCamera *pCamera);
    CProjectile *GrabGrenade(CCore *pShooter, ZeroObject *pHand, GRENADE_TYPE eType);
    bool ReleaseGrenade(CProjectile *pGrenade, const ZeroVector3 &kDirection, const ZeroVector3 *pOrigin,
            const ZeroVector3 *pTarget);
    CProjectile *GrabRock(CCore *pShooter, ZeroObject *pHand, const ZeroVector3 &kDirection);
    bool ReleaseRock(CProjectile *pGrenade);
    CProjectile *GrabProjectile(CCore *pShooter, const ZeroVector3, CProjectile::TYPE, CRC, int);
    bool FireProjectile(CCore *pShooter, const ZeroVector3 &kFrom, const ZeroVector3 &kDirection,
            CProjectile::TYPE eType, CRC, const ZeroVector3 &);
    bool FireProjectile(CProjectile *pShell, const ZeroVector3 &kFrom, const ZeroVector3 &kDirection,
            const ZeroVector3 &wantedTarget, const ZeroVector3 &vAccel);
    ZeroList<CProjectile *> &GetProjectileList();
    CProjectile *FindByID(unsigned int lID);
    void CreateSmoke(const ZeroVector3 &kPos);
    static int CalcPath(CCore *pShooter, CProjectile::TYPE eType, TUISideOffset eOffset,
            const ZeroVector3 &kDirection, float fFrequency, int nEntries, ZeroVector3 *pEntries,
            const ZeroMatrix &Basis, bool bCollide, bool bForceHigh, bool *pbHighToss);
    static CProjectile::TYPE DetermineType(GRENADE_TYPE eGrenade);
    static CProjectile::TYPE DetermineType(WEAPON_TYPE eGun);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState() const;
    static ZeroVector3 GetRelativeOffset(CCore *pShooter, TUISideOffset eOffset, CProjectile::TYPE eType,
            const ZeroVector3 &kDirection, bool bForceHigh, bool *pbHighToss);
    CRC DetermineFiringSound(CProjectile::TYPE eType);
    ~CProjectileManager();
    CProjectileManager &operator=(const CProjectileManager &) = default;

    ZeroList<CProjectile *> _kProjectiles;
    CRC _crcSmokeParticles;
    CRC _crcSmokeTrailParticles;
    CRC _crcMortarBlast;
};

extern unsigned int s_lID;
extern ZeroVector3 lastCasted_kPos;

}  // namespace fswth

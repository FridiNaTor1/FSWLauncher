#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

struct AIBulletSphere {
    CCore *_pCore;
    float radius;
};

class CBulletManager {
public:
    CBulletManager(const CBulletManager &) = default;
    CBulletManager();
    ~CBulletManager();
    static CBulletManager &Get();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void DistortBullet(const ZeroVector3 &kFrom, ZeroVector3 &kTarget, float fVariance);
    void CreateAIBulletSphere(CAISoldier *pAISoldier, float radius);
    bool BulletSphereHit(ZeroVector3, ZeroVector3, float, ZeroVector3, ZeroVector3 *);
    bool TestBulletInAISpheres(CAIActor *pShooter, CAIActor *pTarget, ZeroVector3, ZeroVector3, TBulletType, float,
            WEAPON_TYPE);
    CBulletManager &operator=(const CBulletManager &) = default;

    ZeroList<AIBulletSphere *> _sphereList;
    unsigned int _proneHitProbability;
};

}  // namespace fswth

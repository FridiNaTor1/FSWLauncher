#include "fswth/managers/CBulletManager.h"

#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

CBulletManager::CBulletManager() {
    _sphereList.count = 0;
    _sphereList.last = nullptr;
    _sphereList.first = nullptr;
}

CBulletManager::~CBulletManager() {}

CBulletManager &CBulletManager::Get() {
    static CBulletManager Manager;
    return Manager;
}

bool CBulletManager::Setup() {
    _proneHitProbability = 100;
    return true;
}

void CBulletManager::Cleanup() {
    _sphereList.DeleteAll();
}

void CBulletManager::DistortBullet(const ZeroVector3 &kFrom, ZeroVector3 &kTarget, float fVariance) {
    const float fLength = (kTarget - kFrom).GetLength();
    if (CParticleManager::Get().TraceLine(kFrom, kTarget, nullptr, nullptr))
        fVariance += 10.0f;
    if (fVariance <= 0.0f)
        return;
    ZeroRandom &kRand = CRandomManager::Get().GetProjectileRand();
    for (float *p : {&kTarget.x, &kTarget.y, &kTarget.z}) {
        const float f = (kRand.GetRandFloat() - 0.5f) * (fVariance * 0.01f);
        *p += (f + f) * fLength * 0.25f;
    }
}

void CBulletManager::CreateAIBulletSphere(CAISoldier *pAISoldier, float radius) {
    _sphereList.Append(new AIBulletSphere{pAISoldier->_pCore, radius});
}

bool CBulletManager::TestBulletInAISpheres(CAIActor *pShooter, CAIActor *pTarget, ZeroVector3 from, ZeroVector3 to,
        TBulletType bulletType, float vfrWeight, WEAPON_TYPE weaponType) {
    bool bDetected = false;
    for (auto it = _sphereList.GetHead(); it; it++) {
        CCore *pCore = (*it)->_pCore;
        CAISoldier *pSoldier = pCore->GetAISoldier();
        if (!pSoldier || pSoldier->IsOut() || !pTarget || pTarget->IsOut())
            continue;
        if (pSoldier != pTarget && CAIRSPManager::Get().GetDistance(pTarget->_pCore, pCore) >= 16.0f)
            continue;
        ZeroVector3 hit;
        if (pSoldier == pShooter ||
                !BulletSphereHit(from, to, CRulesManager::Get().BULLETDETECTIONRADIUS, pSoldier->GetWorldPos(), &hit))
            continue;
        MBulletDetected bulletMsg{hit, pShooter, pSoldier, bulletType, vfrWeight};
        pSoldier->LogBullet(bulletMsg);
        DispatchMsg(bulletMsg, CHUDCmd::Get().GetID(), pSoldier->GetID());
        bDetected = true;
    }
    return bDetected;
}

bool CBulletManager::BulletSphereHit(ZeroVector3 from, ZeroVector3 to, float radius, ZeroVector3 position,
        ZeroVector3 *pHit) {
    // From the point of the bullet's way that is nearest to the middle
    const ZeroVector3 way = to - from;
    ZeroVector3 off = position - from;
    const float along = way.Dot(off), length = way.Dot(way);
    if (along > 0.0f)
        off = off - (along < length ? way * along * (1.0f / length) : way);
    if (off.Dot(off) >= radius * radius)
        return false;
    if (pHit) {
        const ZeroVector3 dir = way.GetNormalize();
        *pHit = position - off * (1.0f - dir.Dot(off) / dir.Dot(way));
    }
    return true;
}

void CBulletManager::Update(float dt) {}

}  // namespace fswth

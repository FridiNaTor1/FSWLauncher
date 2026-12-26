#include "fswth/script/behaviors/CDeadBehavior.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CDeadBehavior> g_CDeadBehavior("[CDeadBehaviorDescriptor]");

CDeadBehavior::CDeadBehavior() {
    _fForce = 0.0f;
    _crcTargetPoint = CRC();
    _bThrowDude = false;
}

void CDeadBehavior::OnActivate(bool bActive) {
    CNPCBehavior::OnActivate(bActive);
    CHumanScript *pScript = _pCore->GetHumanScript();
    CAISoldier *pVictim = pScript->_pActor ? pScript->_pActor->GetSoldierPtr() : nullptr;
    if (pVictim && CRulesManager::Get()._bSlowDeath[pVictim->_Side] && pVictim->_pSoldier->GetSoldier()) {
        pVictim->SetDamageState(DMG_IMMOBILE, nullptr, false, DAMAGE_ST_UNKNOWN);
        pVictim->SetDamageState(DMG_AIDED, nullptr, false, DAMAGE_ST_UNKNOWN);
    } else {
        CAISoldier *pShooter = _pCore->GetAISoldier();
        CWeapon::BulletHit(static_cast<CAISoldier *>(pScript->_pActor), _pCore,
                pShooter ? pShooter->_pSoldier->_pCurrentWeapon : nullptr, 1, nullptr, DAMAGE_ST_BULLET);
    }
    if (!_bThrowDude)
        return;
    const ZeroVector3 vTarget = CScriptManager::Get().GetLocator(_crcTargetPoint)->_position;
    const ZeroVector3 ipos = pScript->GetPosition();
    const ZeroVector3 kForce = Normalize(vTarget - ipos) * _fForce;
    CRagdoll *pRagdoll = static_cast<CAISoldier *>(pScript->_pActor)->_pSoldier->_pRagdoll;
    pRagdoll->_fActivationImpulse = 0.2f;
    pRagdoll->_kActivationImpulsePosition = ipos;
    pRagdoll->_kActivationImpulseForce = kForce;
}

void CDeadBehavior::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("TargetPoint", sToken))
        _crcTargetPoint = GetCRC(buf);
    else if (!str::CompareNoCase("Force", sToken))
        _fForce = GetFloat(buf);
    else if (!str::CompareNoCase("ThrowDude", sToken))
        _bThrowDude = GetInt(buf) == 1;
}

CScriptAction *CDeadBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth

#include "fswth/script/groupai/membergoals/CMG_Engage.h"

#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_Engage::CMG_Engage() {
    _hEngaging._ResourceIndex = -1;
}

CMG_Engage::~CMG_Engage() {}

float CMG_Engage::Relevance(CMemberStatus &status) {
    CAIActor *pEnemy = GetThreatActor(_pMember);
    return pEnemy && CanFireAt(_pMember, pEnemy) ? 1.0f : 0.0f;
}

void CMG_Engage::Execute() {
    _pMember->_pActor->_ThreatTracker.ForceChooseThreat();  // forgets the men who are down
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(_hEngaging) &&
            !static_cast<CAISoldier *>(_pMember->_pActor)->_pSoldier->IsOutOfAmmo()) {
        KillActions(_pMember);
        const CWeapon *pWeapon = _pMember->GetSoldierPtr()->_pSoldier->GetSoldier()->_pCurrentWeapon;
        const bool bCanSuppress = pWeapon && pWeapon->_pParams && pWeapon->_pParams->bCanSuppress;
        CAISoldierUseCoverActionSetup setup(_pMember->GetSoldierPtr(), COVER_EITHER, false, false, true, nullptr,
                false, false, false, -1);
        setup._bSuppress = bCanSuppress;
        _hEngaging = Alloc<CAISoldierUseCoverAction>(setup);
        _pMember->_pActor->QueueAction(_hEngaging, AQT_DEFAULT, nullptr, false);
        UpdateGoalWhenDone(_pMember, 0.0f);
    }
    UpdateGoalAfter(_pMember, 8.0f);
    UpdateGoalWhen(_pMember, !_pMember->_tThreat, 0.0f);
    UpdateGoalOnFlanked(_pMember);
    UpdateGoalOnGrenade(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
}

CMG_Snipe::CMG_Snipe() {
    _hSniping._ResourceIndex = -1;
}

CMG_Snipe::~CMG_Snipe() {}

float CMG_Snipe::Relevance(CMemberStatus &status) {
    CAIActor *pEnemy = GetThreatActor(_pMember);
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(_hSniping)) {
        if (!pEnemy || _pMember->_pActor->GetRulesHelperRoot()._Shield != 1.0f ||
                _pMember->_pActor->_RulesHelper.IsUnderFire() || status._bIsFlanked)
            return 0.0f;
    }
    return CanFireAt(_pMember, pEnemy) ? 1.0f : 0.0f;
}

void CMG_Snipe::Execute() {
    if (CAIAction *pAction = CAIResourceManager::Get().GetActionPtrFromHandle(_hSniping)) {
        // He has aimed long enough
        static_cast<CAISoldierFireAction *>(pAction)->_Data._bHoldFire = 0;
        UpdateGoalWhenDone(_pMember, 0.5f);
        return;
    }
    KillActions(_pMember);
    const ZeroVector3 vTargetPos = GetThreatActor(_pMember)->GetEyePos(false, false);
    const ZeroVector3 vCurrentPos = _pMember->_pActor->GetFeetPos();
    CAISoldierFireActionSetup setup(_pMember->GetSoldierPtr(), vTargetPos, MODE_POINT, vCurrentPos, true, nullptr, 0.0f,
            nullptr, true, true, false, false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false, false,
            WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f,
            nullptr, true, nullptr, nullptr, nullptr);
    setup._bHoldFire = 1;
    setup._bLoseCover = 1;
    setup._bPrecision = 1;
    setup._bStopWhenShotsFired = 1;
    _hSniping = Alloc<CAISoldierFireAction>(setup);
    _pMember->_pActor->QueueAction(_hSniping, AQT_DEFAULT, nullptr, false);
    UpdateGoalAfter(_pMember, _pMember->GetSoldierPtr()->GetWeapon()->_pParams->precisionTimer);
}

CMG_EngageNoFire::CMG_EngageNoFire() {
    _hEngaging._ResourceIndex = -1;
}

CMG_EngageNoFire::~CMG_EngageNoFire() {}

float CMG_EngageNoFire::Relevance(CMemberStatus &status) {
    CAIActor *pEnemy = GetThreatActor(_pMember);
    return pEnemy && CanFireAt(_pMember, pEnemy) ? 1.0f : 0.0f;
}

void CMG_EngageNoFire::Execute() {
    _pMember->_pActor->_ThreatTracker.ForceChooseThreat();  // forgets the men who are down
    if (!CAIResourceManager::Get().GetActionPtrFromHandle(_hEngaging) &&
            !static_cast<CAISoldier *>(_pMember->_pActor)->_pSoldier->IsOutOfAmmo()) {
        KillActions(_pMember);
        CAISoldierUseCoverActionSetup setup(_pMember->GetSoldierPtr(), COVER_EITHER, false, false, true, nullptr,
                false, false, false, -1);
        setup._bHoldFire = 1;
        _hEngaging = Alloc<CAISoldierUseCoverAction>(setup);
        _pMember->_pActor->QueueAction(_hEngaging, AQT_DEFAULT, nullptr, false);
        UpdateGoalWhenDone(_pMember, 0.0f);
    }
    UpdateGoalAfter(_pMember, 8.0f);
    UpdateGoalWhen(_pMember, !_pMember->_tThreat, 0.0f);
    UpdateGoalOnFlanked(_pMember);
    UpdateGoalOnGrenade(_pMember);
    UpdateGoalOnEnemyClose(_pMember);
}

}  // namespace fswth

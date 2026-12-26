#include "fswth/script/groupai/membergoals/CMG_EmplacedWeapon.h"

#include "fswth/ai/actions/CAISoldierEquipStationaryAction.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/groupai/membergoals/MemberGoalParts.h"

namespace fswth {

using namespace membergoal;

CMG_EmplacedWeapon::CMG_EmplacedWeapon() {
    _hEngaging._ResourceIndex = -1;
}

CMG_EmplacedWeapon::~CMG_EmplacedWeapon() {}

float CMG_EmplacedWeapon::Relevance(CMemberStatus &status) {
    if (_pMember->_pActor->GetSoldierPtr()->_pSoldier->_IdleReq == IDLE_GNR)
        return 1.0f;
    for (auto *pNode = CPropManager::Get()._kProps.Minimum(); pNode; pNode = pNode->Next()) {
        CProp *pProp = pNode->info;
        if (!pProp->GetMountedWeapon() || (pProp->_Flags & ZeroObject::FLAG_HIDDEN))
            continue;
        const ZeroVector3 vGunnerPos = pProp->GetMountedWeapon()->_pGunnerObject->_WorldMtx.posit___;
        if (_pMember->PositionInOrderArea(vGunnerPos) && _pMember->PositionClear(vGunnerPos) &&
                _pMember->PositionClean(vGunnerPos) && _pMember->PositionNaked(vGunnerPos)) {
            _vDestPos = vGunnerPos;
            _cWeaponName = pProp->id;
            return 1.0f;
        }
    }
    return 0.0f;
}

void CMG_EmplacedWeapon::Execute() {
    if (_pMember->_pActor->GetSoldierPtr()->_pSoldier->_IdleReq == IDLE_GNR) {
        if (!CAIResourceManager::Get().GetActionPtrFromHandle(_hEngaging)) {
            KillActions(_pMember);
            CAISoldierUseCoverActionSetup setup(_pMember->GetSoldierPtr(), COVER_EITHER, false, false, true, nullptr,
                    false, false, false, -1);
            _hEngaging = Alloc<CAISoldierUseCoverAction>(setup);
            _pMember->_pActor->QueueAction(_hEngaging, AQT_DEFAULT, nullptr, false);
        }
        UpdateGoalAfter(_pMember, 10.0f);
        UpdateGoalOnFlanked(_pMember);
    } else {
        KillActions(_pMember);
        CAISoldierEquipStationaryActionSetup setup(static_cast<CAISoldier &>(*_pMember->_pActor), _cWeaponName, true);
        CAIActionHandle equipH = Alloc<CAISoldierEquipStationaryAction>(setup);
        _pMember->_pActor->QueueAction(equipH, AQT_DEFAULT, nullptr, false);
        ReportMovement(_pMember, _vDestPos);
        UpdateGoalWhenDone(_pMember, 0.0f);
    }
    UpdateGoalOnEnemyClose(_pMember);
    UpdateGoalOnGrenade(_pMember);
}

}  // namespace fswth

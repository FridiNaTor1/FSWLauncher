#include "fswth/ai/actions/CAISoldierEquipStationaryAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierEquipStationaryAction::CreateNewInstance, "CAISoldierEquipStationaryAction");
CRC CAISoldierEquipStationaryAction::_TypeName;

bool CAISoldierEquipStationaryAction::Init(CAISoldierEquipStationaryActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _pWeapon = CPropManager::Get().FindProp(_Data._WeaponID);
    return _pWeapon && _pWeapon->GetMountedWeapon();
}

bool CAISoldierEquipStationaryAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    // The gunner stands a little behind the pivot of the gun
    const ZeroMatrix &kGun = _pWeapon->GetMountedWeapon()->_pGunnerObject->_WorldMtx;
    ZeroVector3 pos;
    pos.x = kGun.posit___.x + (kGun.up___.x * 0.0f - kGun.right___.x * 0.117f) + kGun.front___.x * 0.0f;
    pos.y = kGun.posit___.y + (kGun.up___.y * 0.0f - kGun.right___.y * 0.117f) + kGun.front___.y * 0.0f;
    pos.z = kGun.posit___.z + (kGun.up___.z * 0.0f - kGun.right___.z * 0.117f) + kGun.front___.z * 0.0f;
    ZeroVector3 facing(kGun.right___.x, 0.0f, kGun.right___.z);
    facing.Normalize();
    pSoldier->_pSoldier->_crcProp = _Data._WeaponID;
    if (!_Data._bPath) {
        pSoldier->SetStopPosture(IDLE_GNR, true, true);
        End(AER_COMPLETED);
        return true;
    }
    CAISoldierPathActionSetup pathS(*pSoldier, pos, facing, MOVE_RUN, IDLE_GNR, false, nullptr, nullptr, false,
            false, false, false, false, false, nullptr, 0.0f);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &pathS);
    pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
    return true;
}

bool CAISoldierEquipStationaryAction::Process(float dt) {
    return CAIAction::Process(dt);
}

void CAISoldierEquipStationaryActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _WeaponID, _bPath);
}

void CAISoldierEquipStationaryAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pWeapon);
}

CAISoldierEquipStationaryActionSetup::CAISoldierEquipStationaryActionSetup() {}

TAIActionQueueType CAISoldierEquipStationaryAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierEquipStationaryActionSetup::CAISoldierEquipStationaryActionSetup(CAISoldier &kSoldier, CRC kWeaponID, bool
        bPath)
    : CAIActionSetup(&kSoldier) {
    _WeaponID = kWeaponID;
    _bPath = bPath;
}

CRC CAISoldierEquipStationaryAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierEquipStationaryAction::GetDebugName() const {
    return "CAISoldierEquipStationaryAction";
}

CAIAction *CAISoldierEquipStationaryAction::CreateNewInstance() {
    return new CAISoldierEquipStationaryAction;
}

}  // namespace fswth

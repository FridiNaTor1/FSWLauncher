#include "fswth/ai/actions/CAISoldierMapAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/unported.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierMapAction::CreateNewInstance, "CAISoldierMapAction");
CRC CAISoldierMapAction::_TypeName;

bool CAISoldierMapAction::Init(CAISoldierMapActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    return true;
}

bool CAISoldierMapAction::Begin() {
    CAIAction::Begin();
    return GetSoldier()->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE;
}

bool CAISoldierMapAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    if (_bTurning && pSoldier->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE)
        _bTurning = 0;
    if (!_bTurning) {
        pSoldier->SetStopPosture(IDLE_KNL_MAP, true, true);
        _bRequestedPosture = 1;
    }
    return true;
}

bool CAISoldierMapAction::End(TActionEndReason kReason) {
    CAISoldier *pSoldier = GetSoldier();
    if (pSoldier->_pSoldier->_IdleReq == IDLE_KNL_MAP) {
        pSoldier->SetStopPosture(IDLE_KNL, true, true);
        _bRequestedPosture = 0;
    }
    CAIAction::End(kReason);
    return true;
}

void CAISoldierMapActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags);
}

void CAISoldierMapAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags);
}

bool CAISoldierMapAction::PostureChangeImminent() {
    UNPORTED_RETURN("CAISoldierMapAction::PostureChangeImminent", bool);  // inlined
}

CAISoldierMapAction *CAISoldierMapAction::GetSoldierMapPtr() {
    return this;
}

CAISoldierMapActionSetup::CAISoldierMapActionSetup() {}

CAISoldierMapActionSetup::CAISoldierMapActionSetup(CAISoldier &SoldierAI)
    : CAIActionSetup(&SoldierAI) {

}

CRC CAISoldierMapAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierMapAction::GetDebugName() const {
    return "CAISoldierMapAction";
}

CAIAction *CAISoldierMapAction::CreateNewInstance() {
    return new CAISoldierMapAction;
}

}  // namespace fswth

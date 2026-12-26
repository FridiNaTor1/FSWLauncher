#include "fswth/ai/actions/CAISoldierDropAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CSoldier.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierDropAction::CreateNewInstance, "CAISoldierDropAction");
CRC CAISoldierDropAction::_TypeName;

bool CAISoldierDropAction::Init(CAISoldierDropActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CSoldier *pMan = GetSoldier()->_pSoldier->GetSoldier();
    _pCarried = pMan ? pMan->_pCarriedBody : nullptr;
    _State = STATE_INIT;
    return true;
}

bool CAISoldierDropAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    if (pSoldier->IsOut()) {
        End(AER_COMPLETED);
        return true;
    }
    CHuman *pHuman = pSoldier->_pSoldier;
    if (_State == STATE_INIT) {
        pHuman->QueueCustomAnim(CRC("sld1_carryKnl_toCarrySecure"), nullptr, IDLE_KNL_CARRY, IDLE_NONE, false, false,
                nullptr);
        pHuman->QueueCustomAnim(CRC("sld1_carrySecure_toStd_W"), nullptr, IDLE_NONE, IDLE_STD, false, false, nullptr);
        pSoldier->SetStopPosture(IDLE_STD, true, false);
        _State = STATE_DROPPINGBODY;
    } else if (_State == STATE_DROPPINGBODY && pHuman->_pAnim->_Mode == CHuman::MODE_IDLE) {
        if (CSoldier *pMan = pHuman->GetSoldier())
            pMan->SetCarriedBody(nullptr);
        End(AER_COMPLETED);
    }
    return true;
}

void CAISoldierDropActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
}

void CAISoldierDropAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pCarried);
    LoadSave_Values(pStream, pass, _State);
}

CAISoldierDropActionSetup::CAISoldierDropActionSetup(CAISoldier *pSoldier)
    : CAIActionSetup(pSoldier) {
    // inlined
}

CAISoldierDropActionSetup::CAISoldierDropActionSetup() {}

CRC CAISoldierDropAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierDropAction::GetDebugName() const {
    return "CAISoldierDropAction";
}

CAIAction *CAISoldierDropAction::CreateNewInstance() {
    return new CAISoldierDropAction;
}

}  // namespace fswth

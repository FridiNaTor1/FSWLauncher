#include "fswth/ai/actions/CAISoldierActivateObject.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierActivateObject::CreateNewInstance, "CAISoldierActivateObject");
CRC CAISoldierActivateObject::_TypeName;

bool CAISoldierActivateObject::Init(CAISoldierActivateObjectSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    return _Data._pObject != nullptr;
}

bool CAISoldierActivateObject::Begin() {
    CAIAction::Begin();
    CAISoldierPathActionSetup setup(*GetSoldier(), _Data._vDestination, ZeroVector3(0.0f, 0.0f, 1.0f), MOVE_RUN,
            IDLE_STD, false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
    CAIActionHandle hAction =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    GetSoldier()->QueueAction(hAction, AQT_DEFAULT, this, false);
    return true;
}

bool CAISoldierActivateObject::Process(float dt) {
    return CAIAction::Process(dt);
}

bool CAISoldierActivateObject::End(TActionEndReason reason) {
    if (reason == AER_COMPLETED)
        _Data._pObject->UseObject(GetSoldier()->_pCore);
    return CAIAction::End(reason);
}

void CAISoldierActivateObjectSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _vDestination);
    // Nothing is written for no object, though the load always reads a number
    if (pass == LSP_SAVE && _pObject)
        pStream->WriteBits(_pObject->_iID, 32);
    else if (pass == LSP_LOAD)
        _pObject = CScriptManager::Get()._pMPGameManager->GetGameplayObject(static_cast<int>(pStream->ReadBits(32)));
}

void CAISoldierActivateObject::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
}

TAIActionQueueType CAISoldierActivateObject::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierActivateObjectSetup::CAISoldierActivateObjectSetup() {}

CAISoldierActivateObjectSetup::CAISoldierActivateObjectSetup(CAISoldier *pSoldier, ZeroVector3 vDestination,
        CBaseObject *pObject)
    : CAIActionSetup(pSoldier) {
    _vDestination = vDestination;
    _pObject = pObject;
}

CRC CAISoldierActivateObject::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierActivateObject::GetDebugName() const {
    return "CAISoldierActivateObject";
}

CAIAction *CAISoldierActivateObject::CreateNewInstance() {
    return new CAISoldierActivateObject;
}

}  // namespace fswth

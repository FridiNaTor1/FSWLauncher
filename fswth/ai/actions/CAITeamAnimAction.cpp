#include "fswth/ai/actions/CAITeamAnimAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAISoldierAnimAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamAnimAction::CreateNewInstance, "CAITeamAnimAction");
CRC CAITeamAnimAction::_TypeName;

bool CAITeamAnimAction::Init(CAITeamAnimActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    return true;
}

bool CAITeamAnimAction::Begin() {
    for (auto *n = GetTeam()->_Soldiers.GetFirst(); n; n = n->next) {
        CAIActor *pActor = n->info->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pSoldier->IsBusy())
            continue;
        CAISoldierAnimActionSetup setup(pSoldier, _Data._Animation, nullptr, 1.0f, false, IDLE_STD, IDLE_STD, false,
                false, nullptr, nullptr);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierAnimAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
    }
    return true;
}

void CAITeamAnimActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Animation);
}

void CAITeamAnimAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
}

CAITeamAnimActionSetup::CAITeamAnimActionSetup(CAITeam *pTeam, TTriggerAnim Animation)
    : CAIActionSetup(pTeam) {
    _Animation = Animation;  // inlined
}

CAITeamAnimActionSetup::CAITeamAnimActionSetup() {}

CRC CAITeamAnimAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamAnimAction::GetDebugName() const {
    return "CAITeamAnimAction";
}

CAIAction *CAITeamAnimAction::CreateNewInstance() {
    return new CAITeamAnimAction;
}

}  // namespace fswth

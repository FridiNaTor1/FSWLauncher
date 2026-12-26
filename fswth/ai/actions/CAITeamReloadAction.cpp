#include "fswth/ai/actions/CAITeamReloadAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamReloadAction::CreateNewInstance, "CAITeamReloadAction");
CRC CAITeamReloadAction::_TypeName;

bool CAITeamReloadAction::Init(CAITeamReloadActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    _SyncTimeLeft = 0.0f;
    return true;
}

bool CAITeamReloadAction::Begin() {
    CAIAction::Begin();
    CAITeam *pTeam = GetTeam();
    if (pTeam->_Soldiers.GetCount() == 0) {
        End(AER_COMPLETED);
        return false;
    }
    CAIActor *pActor = pTeam->_Soldiers.GetFirst()->info->_pActor;
    CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
    _SyncTimeLeft = pSoldier ? pSoldier->CalcDesyncTime() : 0.0f;
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next)
        _SoldiersLeft.Append(n->info);
    return true;
}

bool CAITeamReloadAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    if (_SoldiersLeft.GetCount() == 0) {
        End(AER_COMPLETED);
        return true;
    }
    _SyncTimeLeft -= dt;
    if (_SyncTimeLeft > 0.0f)
        return true;
    CAIActor *pActor = _SoldiersLeft.GetFirst()->info->_pActor;
    CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
    _SyncTimeLeft = pSoldier ? pSoldier->CalcDesyncTime() : 0.0f;
    if (pSoldier && !pSoldier->IsReloading() && !pSoldier->IsOut()) {
        if (pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            return true;
        pSoldier->TacticalReload(0.0f, false, true);
    }
    _SoldiersLeft.RemoveFirst();
    return true;
}

void CAITeamReloadActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
}

void CAITeamReloadAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_CoreList(_SoldiersLeft, pStream, pass);
    LoadSave_Values(pStream, pass, _SyncTimeLeft, _Flags);
}

CAITeamReloadActionSetup::CAITeamReloadActionSetup(CAITeam &Team)
    : CAIActionSetup(&Team) {
    // inlined
}

CAITeamReloadActionSetup::CAITeamReloadActionSetup() {}

CRC CAITeamReloadAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamReloadAction::GetDebugName() const {
    return "CAITeamReloadAction";
}

CAIAction *CAITeamReloadAction::CreateNewInstance() {
    return new CAITeamReloadAction;
}

}  // namespace fswth

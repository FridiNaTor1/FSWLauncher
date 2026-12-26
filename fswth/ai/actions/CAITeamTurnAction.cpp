#include "fswth/ai/actions/CAITeamTurnAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamTurnAction::CreateNewInstance, "CAITeamTurnAction");
CRC CAITeamTurnAction::_TypeName;

bool CAITeamTurnAction::Init(CAITeamTurnActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    int i = 0;
    for (auto *n = GetTeam()->_Soldiers.GetFirst(); n; n = n->next, i++) {
        CAIActor *pActor = n->info->_pActor;
        if (CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr)
            _StartDelays[i] = pSoldier->CalcDesyncTime();
    }
    return true;
}

bool CAITeamTurnAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    bool bWaiting = false;
    int i = 0;
    for (auto *n = GetTeam()->_Soldiers.GetFirst(); n; n = n->next, i++) {
        CAIActor *pActor = n->info->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        _StartDelays[i] -= dt;
        if (_StartDelays[i] <= 0.0f)
            pSoldier->_Scanner.Scan(&_Data._Facing, false, true, true, false, true);
        else
            bWaiting = true;
    }
    if (!bWaiting)
        End(AER_COMPLETED);
    return true;
}

bool CAITeamTurnAction::End(TActionEndReason reason) {
    CAITeam *pTeam = GetTeam();
    if (!pTeam)
        return true;
    for (auto *n = pTeam->_Soldiers.GetFirst(); n; n = n->next) {
        CAIActor *pActor = n->info->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        if (pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            return false;
        pSoldier->_bAllowSelfPreservation = 1;
    }
    CAIAction::End(reason);
    return true;
}

void CAITeamTurnActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Facing);
}

void CAITeamTurnAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _StartDelays);
}

CAITeamTurnActionSetup::CAITeamTurnActionSetup() {}

CAITeamTurnActionSetup::CAITeamTurnActionSetup(CAITeam *pTeam, ZeroVector3 &Facing)
    : CAIActionSetup(pTeam) {
    _Facing = Facing;
}

CRC CAITeamTurnAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamTurnAction::GetDebugName() const {
    return "CAITeamTurnAction";
}

CAIAction *CAITeamTurnAction::CreateNewInstance() {
    return new CAITeamTurnAction;
}

}  // namespace fswth

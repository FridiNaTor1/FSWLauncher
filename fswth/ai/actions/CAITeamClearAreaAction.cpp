#include "fswth/ai/actions/CAITeamClearAreaAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierClearAreaAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamClearAreaAction::CreateNewInstance, "CAITeamClearAreaAction");
CRC CAITeamClearAreaAction::_TypeName;

bool CAITeamClearAreaAction::Init(CAITeamClearAreaActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAIManager::Get().SendVO(VOMACROEVENT_AVOIDVEHICLE, ZeroVector3(), _TeamHandle, nullptr);
    for (auto *n = GetTeam()->_Soldiers.GetFirst(); n; n = n->next) {
        CAIActor *pActor = n->info->_pActor;
        CAISoldier *pSoldier = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        CAISoldierClearAreaActionSetup setup(pSoldier, pSetup->_Extents, pSetup->_Matrix,
                pSetup->_bUsePreferredDir ? &pSetup->_PreferredDir : nullptr);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierClearAreaAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
    }
    return true;
}

bool CAITeamClearAreaAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    if (_Dependencies.GetCount() == 0)
        End(AER_COMPLETED);
    return true;
}

void CAITeamClearAreaActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Matrix, _Extents, _PreferredDir, _bUsePreferredDir);
}

void CAITeamClearAreaAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
}

CAIAction *CAITeamClearAreaAction::GetClearActionPtr() {
    return this;
}

CAITeamClearAreaActionSetup::CAITeamClearAreaActionSetup(CAITeam &Team, const ZeroVector3 &Extents, const ZeroMatrix
        &Matrix, ZeroVector3 *pPreferredDir)
    : CAIActionSetup(&Team) {
    // inlined
    _Matrix = Matrix;
    _Extents = Extents;
    _bUsePreferredDir = pPreferredDir != nullptr;
    if (pPreferredDir)
        _PreferredDir = *pPreferredDir;
}

CAITeamClearAreaActionSetup::CAITeamClearAreaActionSetup() {}

CRC CAITeamClearAreaAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamClearAreaAction::GetDebugName() const {
    return "CAITeamClearAreaAction";
}

CAIAction *CAITeamClearAreaAction::CreateNewInstance() {
    return new CAITeamClearAreaAction;
}

}  // namespace fswth

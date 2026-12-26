#include "fswth/ai/actions/CAIBuddyTeamSwapAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAIBuddyTeamSwapAction::CreateNewInstance, "CAIBuddyTeamSwapAction");
CRC CAIBuddyTeamSwapAction::_TypeName;

bool CAIBuddyTeamSwapAction::Init(CAIBuddyTeamSwapActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    return true;
}

bool CAIBuddyTeamSwapAction::Begin() {
    CAIAction::Begin();
    CAITeam *pOther = _Data._TeamHandle2.GetAITeam();
    if (!pOther) {
        End(AER_COMPLETED);
        return true;
    }
    CAITeam *pTeam = GetTeam()->GetRoot();
    CAITeam *pOtherTeam = pOther->GetRoot();
    const int kBuddyTeam = _Data._ActionData.kBuddyTeam;
    CAITeam *pWorkingTeam = pTeam->_bSplit ? pTeam->_pBuddyTeams[kBuddyTeam] : pTeam;
    CAITeam *pWorkingOtherTeam = pOtherTeam->_bSplit ? pOtherTeam->_pBuddyTeams[_Data._BuddyTeam2] : pOtherTeam;
    bool bOutdoorIntraTeamSwap = false;
    if (pWorkingTeam == pWorkingOtherTeam) {
        pWorkingTeam->Split(false);
        pWorkingTeam = pTeam->_pBuddyTeams[kBuddyTeam];
        pWorkingOtherTeam = pOtherTeam->_pBuddyTeams[_Data._BuddyTeam2];
        bOutdoorIntraTeamSwap = true;
    }
    CAISoldier *pDude = pWorkingTeam->FindSoldierByFormationPos(3);
    CAISoldier *pOtherDude = pWorkingOtherTeam->FindSoldierByFormationPos(3);
    if (!pDude || !pOtherDude) {
        End(AER_COMPLETED);
        return true;
    }
    pDude->_bStompable = pOtherDude->_bStompable = 1;
    pDude->_bForcePosition = pOtherDude->_bForcePosition = 1;
    // Where a man stands; at a corner, half a metre to the side of where he leans out.
    const auto Place = [](CAISoldier *pSoldier) {
        const ZeroVector3 feet = pSoldier->GetFeetPos();
        CAISoldierFireAction *pFire = pSoldier->GetFirePtr(false);
        if (!pFire || pFire->_Data._Mode != MODE_CORNER)
            return feet;
        return feet + pFire->_Data._pCoverEdge->GetEdgeVector() * (pFire->_Data._bFlipped ? 0.5f : -0.5f);
    };
    const ZeroVector3 vDudePos = Place(pDude), vOtherDudePos = Place(pOtherDude);
    pWorkingTeam->KillActions(true, this, true, false, AER_ABORTED);
    pWorkingOtherTeam->KillActions(true, nullptr, true, false, AER_ABORTED);
    CAIManager::ActionData kData;
    kData.Target = vOtherDudePos;
    kData.bAllowSwapping = 0;
    kData.bAllowSnapping = !bOutdoorIntraTeamSwap;
    kData.kBuddyTeam = kBuddyTeam;
    CAIManager::Get().SetupAction(pTeam->FindHandle(), &kData);
    kData.Target = vDudePos;
    kData.kBuddyTeam = _Data._BuddyTeam2;
    CAIManager::Get().SetupAction(pOtherTeam->FindHandle(), &kData);
    pDude->_bStompable = pOtherDude->_bStompable = 0;
    pDude->_bForcePosition = pOtherDude->_bForcePosition = 0;
    End(AER_COMPLETED);
    return true;
}

bool CAIBuddyTeamSwapAction::Process(float dt) {
    return CAIAction::Process(dt);
}

bool CAIBuddyTeamSwapAction::End(TActionEndReason kReason) {
    CAIAction::End(kReason);
    return true;
}

void CAIBuddyTeamSwapActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _TeamHandle2, _BuddyTeam2);
}

void CAIBuddyTeamSwapAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags);
}

CAIBuddyTeamSwapActionSetup::CAIBuddyTeamSwapActionSetup() {}

CAIBuddyTeamSwapActionSetup::CAIBuddyTeamSwapActionSetup(CAITeam *pTeam, CAITeamHandle kTeamHandle2, int kBuddyTeam2,
        CAIManager::ActionData *pActionData)
    : CAIActionSetup(pTeam) {
    _TeamHandle2 = kTeamHandle2;
    _BuddyTeam2 = kBuddyTeam2;
    _ActionData = *pActionData;
    if (_ActionData.bLiveForm)
        _bVirtual = true;
}

CRC CAIBuddyTeamSwapAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAIBuddyTeamSwapAction::GetDebugName() const {
    return "CAIBuddyTeamSwapAction";
}

CAIAction *CAIBuddyTeamSwapAction::CreateNewInstance() {
    return new CAIBuddyTeamSwapAction;
}

}  // namespace fswth

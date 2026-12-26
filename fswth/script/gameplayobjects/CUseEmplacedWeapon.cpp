#include "fswth/script/gameplayobjects/CUseEmplacedWeapon.h"

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierEquipStationaryAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CUseEmplacedWeapon::CUseEmplacedWeapon() {
    CUseEmplacedWeapon::ClearData();
}

CUseEmplacedWeapon::CUseEmplacedWeapon(int iID) : CPhysicalObject(iID) {
    CUseEmplacedWeapon::ClearData();
}

void CUseEmplacedWeapon::ClearData() {
    CPhysicalObject::ClearData();
    _objectType = EMPLACED_WEAP;
    _pEmplacedWeapon = nullptr;
    MovementCursor().RemoveUseObject(this);
}

void CUseEmplacedWeapon::Update(float fElapsedTime) {
    CPhysicalObject::Update(fElapsedTime);
}

void CUseEmplacedWeapon::UseObject(CCore *pUser) {
    if (!pUser || !_bActive || !CanUseObject(pUser))
        return;
    auto *pScript = static_cast<CEntityScript *>(pUser->_pScript);
    if (pScript->_pActor)
        pScript->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    CAISoldierEquipStationaryActionSetup setup(*pUser->GetAISoldier(), _pEmplacedWeapon->id, true);
    CAIActionHandle hEquip =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierEquipStationaryAction *>(nullptr), &setup);
    pUser->_pActor->QueueAction(hEquip, AQT_DEFAULT, nullptr, false);
}

bool CUseEmplacedWeapon::CanUseObject(CCore *pUser) {
    if (!pUser || !_bActive || !pUser->GetAISoldier() || !pUser->GetGroupMemberScript() || !_pEmplacedWeapon)
        return false;
    CAITeam *pTeam = pUser->_pActor->GetTeam();
    if (!pTeam || !pTeam->GetRoot() || pTeam->GetRoot()->GetSoldierCount(true) != 1 ||
            !pUser->GetGroupMemberScript()->PositionClear(GetPosition()))
        return false;
    return !(_pEmplacedWeapon->_Flags & ZeroObject::FLAG_HIDDEN);
}

void CUseEmplacedWeapon::SetEmplacedWeapon(CProp *pProp) {
    if (pProp->GetMountedWeapon())
        _pEmplacedWeapon = pProp;
    if (_pEmplacedWeapon && _pEmplacedWeapon->GetMountedWeapon())
        SetPosition(_pEmplacedWeapon->GetMountedWeapon()->GetFeetPos().posit___);
}

void CUseEmplacedWeapon::SetPosition(const ZeroVector3 &vPosition) {
    _vPosition = vPosition;
    MovementCursor().RemoveUseObject(this);
    MovementCursor().AddUseObject(this, 3.0f, 30.0f, GetPosition(), false);
}

void CUseEmplacedWeapon::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pEmplacedWeapon);
    } else if (pass == LSP_LINK_LOAD) {
        _pEmplacedWeapon = dynamic_cast<CProp *>(CLoadSave::LoadPtr(pStream));
        MovementCursor().AddUseObject(this, 3.0f, 30.0f, GetPosition(), false);
    }
}

CRC CUseEmplacedWeapon::GetDescriptionKey() {
    CAITeam *pTeam = g_HUDStateMachine->_HUDStateTeamMovementCursor.GetTeamSelection().GetAITeam();
    if (!pTeam)
        return CRC();
    const BuddyTeam eBuddyTeam = g_HUDStateMachine->_HUDStateTeamMovementCursor.GetBuddyTeamSelection();
    if (eBuddyTeam != BUDDY_TEAM_NONE && pTeam->_pBuddyTeams[eBuddyTeam])
        pTeam = pTeam->_pBuddyTeams[eBuddyTeam];
    if (pTeam->_pLeaderAI && pTeam->_pLeaderAI->GetAISoldier()) {
        CWeapon *pWeapon = pTeam->_pLeaderAI->GetAISoldier()->GetWeapon();
        if (pWeapon && pWeapon->IsMounted())
            return CRC("GameObject.DismountWeapon");
    }
    return CRC("GameObject.EmplacedWeapon");
}

CUseEmplacedWeapon::~CUseEmplacedWeapon() {

}

}  // namespace fswth

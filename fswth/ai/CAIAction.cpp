#include "fswth/ai/CAIAction.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CAIActionSetup::CAIActionSetup(CAIActor *pActor) {
    if (CAITeam *pTeam = pActor->GetTeamPtr()) {
        _pCore = nullptr;
        _TeamHandle = CAIManager::Get()._teamHandleManager.FindAITeamHandle(pTeam);
    } else {
        _pCore = pActor->_pCore;
    }
    _ID = 0;
    _bVirtual = false;
}

void CAIActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        _TeamHandle.Save(pStream);
        CLoadSave::SavePtr(pStream, _pCore);
        break;
    case LSP_LINK_LOAD:
        _TeamHandle.Load(pStream);
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteBits(_ID, 32);
        pStream->WriteBit(_bVirtual);
        break;
    case LSP_LOAD:
        _ID = pStream->ReadBits(32);
        _bVirtual = pStream->ReadBit();
        break;
    default:
        break;
    }
}

CAIAction *CAIActionHandle::GetPtr() {
    return CAIResourceManager::Get().GetActionPtrFromHandle(*this);
}

void CAIActionHandle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBits(_ResourceIndex, 32);
        pStream->WriteBits(_ID, 32);
    } else if (pass == LSP_LOAD) {
        _ResourceIndex = pStream->ReadBits(32);
        _ID = pStream->ReadBits(32);
    }
}

CAIAction::CAIAction() {
    _pCore = nullptr;
    _RefCount = 0;
    _ID = 0;
    _ActionFlags = 0;
    _bFinished = 1;
}

CAIAction::~CAIAction() {
    _Dependencies.RemoveAll();
}

void CAIAction::RemoveRef() {
    if (_RefCount < 1)
        _RefCount = 1;
    _RefCount--;
}

bool CAIAction::Init(CAIActionSetup *pSetup) {
    _pCore = pSetup->_pCore;
    _TeamHandle = pSetup->_TeamHandle;
    _ID = pSetup->_ID;
    _bSetupPerformed = 1;
    _bFinished = 0;
    _bVirtual = pSetup->_bVirtual;
    _bLateKill = 0;
    _bLateKillDoomed = 0;
    _bStarted = 0;
    return true;
}

bool CAIAction::Begin() {
    const bool bKillOthers = !_bLateKill && !_bPreQueued;
    _bStarted = 1;
    if (bKillOthers)
        GetActor()->FinishLateKillActions();
    return true;
}

bool CAIAction::End(TActionEndReason kReason) {
    _bFinished = 1;
    for (auto it = _Dependencies.GetHead(); it.ptr; it.ptr = it.ptr->next) {
        CAIAction *pChild = it.ptr->info.GetPtr();
        if (pChild && !pChild->_bFinished)
            pChild->End(kReason);
    }
    if (CAIAction *pParent = _Parent.GetPtr())
        pParent->ChildDied(this, kReason);
    return true;
}

bool CAIAction::Process(float dt) {
    if (!_bSetupPerformed)
        return false;
    if (CAIActor *pActor = GetActor()) {
        if (!pActor->_bActive)
            return false;
        if (!pActor->GetSoldierPtr() || !pActor->IsOut() || pActor->IsSurrendered()) {
            if (_Dependencies.GetCount() == 0)
                return true;
            for (auto it = _Dependencies.GetHead(); it.ptr; it.ptr = it.ptr->next) {
                CAIAction *pChild = it.ptr->info.GetPtr();
                if (pChild && !pChild->_bFinished)
                    return true;
            }
        }
    }
    End(AER_COMPLETED);
    return false;
}

void CAIAction::Resume() {
    _bLateKillDoomed = _bSuspendLateKill;
}

void CAIAction::Suspend() {
    _bSuspendLateKill = _bLateKillDoomed;
    _bLateKillDoomed = 0;
}

void CAIAction::Render(ZeroCamera *pCamera) {}

CAISoldier *CAIAction::GetSoldier() {
    return _pCore && _pCore->_pActor ? _pCore->_pActor->GetSoldierPtr() : nullptr;
}

CAIVehicle *CAIAction::GetVehicle() {
    return _pCore && _pCore->_pActor ? _pCore->_pActor->GetVehiclePtr() : nullptr;
}

CAITeam *CAIAction::GetTeam() {
    return _TeamHandle.GetAITeam();
}

TAIActionQueueType CAIAction::GetDefaultQueue() {
    return AQT_ANYMOVE;
}

bool CAIAction::IsMove() {
    const TAIActionQueueType queue = GetDefaultQueue();
    return queue >= AQT_FIRSTMOVE && queue <= AQT_LASTMOVE;
}

bool CAIAction::IsFire() {
    const TAIActionQueueType queue = GetDefaultQueue();
    return queue >= AQT_FIRSTFIRE && queue <= AQT_LASTFIRE;
}

void CAIAction::AddDependency(CAIActionHandle actionH) {
    _Dependencies.Prepend(actionH);
    CAIAction *pChild = actionH.GetPtr();
    pChild->_Parent = CAIResourceManager::Get().BuildHandleForAction(this);
    if (_bLateKill)
        pChild->_bLateKill = 1;
    if (_bPreQueued)
        pChild->_bPreQueued = 1;
}

void CAIAction::AddLightweightChild(CAIActionHandle kChild) {
    const CAIActionHandle handle = CAIResourceManager::Get().BuildHandleForAction(this);
    kChild.GetPtr()->_Parent = handle;
}

void CAIAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    _Parent.LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCore);
        _TeamHandle.Save(pStream);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        _TeamHandle.Load(pStream);
        break;
    case LSP_SAVE:
        pStream->WriteBits(_ID, 32);
        pStream->WriteBits(static_cast<unsigned char>(_RefCount), 8);
        pStream->WriteBits(_ActionFlags, 32);
        break;
    case LSP_LOAD:
        _ID = pStream->ReadBits(32);
        _RefCount = pStream->ReadBits(8);
        _ActionFlags = pStream->ReadBits(32);
        break;
    default:
        break;
    }
    LoadSave_List(_Dependencies, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
}

uint32_t CAIActionHandle::HashState() const {
    return 0;
}

uint32_t CAIAction::HashState() {
    // Handles hash to nothing, so the dependencies add nothing.
    return _bVirtual ? 0 : _RefCount ^ _ActionFlags;
}

CAIActionHandle::CAIActionHandle() {
    Null();
}

void CAIActionHandle::Null() {
    _ResourceIndex = -1;  // inlined
    _ID = 0;
}

unsigned int CAIAction::GetID() {
    return _ID;  // inlined
}

void CAIAction::AddRef() {
    _RefCount++;  // inlined
}

int CAIAction::GetRefCount() {
    return _RefCount;  // inlined
}

CCore *CAIAction::GetCore() {
    return _pCore;  // inlined
}

CAITeamHandle CAIAction::GetTeamHandle() {
    return _TeamHandle;  // inlined
}

void CAIAction::SetVirtual(bool value) {
    _bVirtual = value;  // inlined
}

bool CAIAction::IsVirtual() {
    return _bVirtual != 0;  // inlined
}

bool CAIAction::IsFinished() {
    return _bFinished != 0;  // inlined
}

bool CAIAction::IsAtomic() {
    return _bAtomic != 0;  // inlined
}

bool CAIAction::HasStarted() {
    return _bStarted != 0;  // inlined
}

void CAIAction::SetAtomic(bool value) {
    _bAtomic = value;  // inlined
}

void CAIAction::SetLateKill(bool value) {
    _bLateKill = value;  // inlined
}

bool CAIAction::IsLateKill() {
    return _bLateKill != 0;  // inlined
}

void CAIAction::SetLateKillDoomed(bool value) {
    _bLateKillDoomed = value;  // inlined
}

bool CAIAction::IsLateKillDoomed() {
    return _bLateKillDoomed != 0;  // inlined
}

bool CAIAction::PlanningToMove() {
    return false;
}

void CAIAction::SetPrequeued(bool value) {
    _bPreQueued = value;  // inlined
}

void CAIAction::ChildDied(CAIAction *pAction, TActionEndReason kReason) {}

const char *CAIAction::GetDebugName() const {
    return nullptr;
}

CAIFormation *CAIAction::GetTargetFormation() {
    return nullptr;
}

CAISoldierPathAction *CAIAction::GetPathAction(CAISoldier *pSoldier) {
    return nullptr;
}

CAITeamHaltAction *CAIAction::GetHaltActionPtr() {
    return nullptr;
}

CAITeamFireAction *CAIAction::GetTeamFirePtr() {
    return nullptr;
}

CAITeamMoveFormationAction *CAIAction::GetTeamMoveFormationPtr() {
    return nullptr;
}

CAITeamCoverPortalAction *CAIAction::GetCoverPortalPtr() {
    return nullptr;
}

CAITeamCoverWindowAction *CAIAction::GetCoverWindowPtr() {
    return nullptr;
}

CAISoldierCoverWindowAction *CAIAction::GetSoldierCoverWindowPtr() {
    return nullptr;
}

CAISoldierSelfPreservationAction *CAIAction::GetSelfPreservationPtr() {
    return nullptr;
}

CAISoldierFireAction *CAIAction::GetSoldierFirePtr() {
    return nullptr;
}

CAISoldierEndFireAction *CAIAction::GetSoldierEndFirePtr() {
    return nullptr;
}

CAISoldierPathAction *CAIAction::GetSoldierPathPtr() {
    return nullptr;
}

CAISoldierGrenadeAction *CAIAction::GetSoldierGrenadePtr() {
    return nullptr;
}

CAIAction *CAIAction::GetClearActionPtr() {
    return nullptr;
}

CAIBuddyTeamMoveAction *CAIAction::GetBuddyTeamMovePtr() {
    return nullptr;
}

CAIBuddyTeamDragAction *CAIAction::GetBuddyTeamDragPtr() {
    return nullptr;
}

CAITeamGetLOSAction *CAIAction::GetTeamGetLOSPtr() {
    return nullptr;
}

CAIVehiclePointFireAction *CAIAction::GetVehicleFirePtr() {
    return nullptr;
}

CAIVehiclePathAction *CAIAction::GetVehiclePathPtr() {
    return nullptr;
}

CAITeamPickupAction *CAIAction::GetTeamPickupPtr() {
    return nullptr;
}

CAISoldierMapAction *CAIAction::GetSoldierMapPtr() {
    return nullptr;
}

CAISoldierTakeCoverAction *CAIAction::GetTakeCoverPtr() {
    return nullptr;
}

CAICivilianSelfPreservationAction *CAIAction::GetCivilianSelfPreservationPtr() {
    return nullptr;
}

CAIActionSetup::CAIActionSetup() {
    _pCore = nullptr;  // inlined
    _ID = 0;
    _bVirtual = false;
}

CAIActor *CAIAction::GetActor() {
    if (CAITeam *pTeam = _TeamHandle.GetAITeam())
        return pTeam;
    return _pCore->_pActor;
}

CRC CAIAction::GetTypeName() {
    return CRC();
}

bool CAIAction::ClearToMove(CAISoldier *pS) {
    return true;
}

}  // namespace fswth

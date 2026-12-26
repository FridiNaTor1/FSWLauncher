#include "fswth/ai/actions/CAIVehiclePathAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/path/CAIAStar.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"

namespace fswth {

static const bool bRevWhenStuck = true;
static const bool bUseStuckTimer = true;

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAIVehiclePathAction::CreateNewInstance, "CAIVehiclePathAction");
CRC CAIVehiclePathAction::_TypeName;

bool CAIVehiclePathAction::Init(CAIVehiclePathActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _State = STATE_INIT;
    _fStuckTimer = 0.0f;
    _fBackwardsTimer = 0.0f;
    CVehicle *pVehicle = GetVehicle()->GetVehicle();
    _vOldPosition = pVehicle->GetWorldMatrixSlow().posit___;
    _vOldFacing = pVehicle->_WorldMtx.front___;
    _vOldDest = ZeroVector3(0.0f, 0.0f, 0.0f);
    _vOldDist = 0.0f;
    return true;
}

bool CAIVehiclePathAction::Begin() {
    return CAIAction::Begin();
}

bool CAIVehiclePathAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CVehicle *pVehicle = GetVehicle()->GetVehicle();
    const ZeroVector3 vCurrPos = pVehicle->GetWorldMatrixSlow().posit___;
    const ZeroVector3 vCurrFacing = pVehicle->_WorldMtx.front___;
    using MTP = CPhysicalVehicleMoveToPoint;
    if (MTP *pMove = pVehicle->_pPhysicalVehicle->GetMoveToPointController()) {
        const ZeroVector3 vMoved = _vOldPosition - vCurrPos;
        const float fTurned = _vOldFacing.y * vCurrFacing.y + _vOldFacing.z * vCurrFacing.z + vCurrFacing.x * _vOldFacing.x;
        if (bRevWhenStuck && vMoved.z * vMoved.z + vMoved.y * vMoved.y + vMoved.x * vMoved.x < MTP::STUCK_DIST &&
                fTurned > MTP::STUCK_DOT) {
            // The place it is compared with stays until it has moved
            _fStuckTimer += dt;
            pMove->IncrementThrottle(_fStuckTimer > MTP::STUCK_DETECT_TIME ? dt / MTP::STUCK_REV_TIME
                                                                           : -1.0f / MTP::STUCK_DECEL_TIME * dt);
        } else {
            _fStuckTimer = 0.0f;
            pMove->IncrementThrottle(-1.0f / MTP::STUCK_DECEL_TIME * dt);
            const ZeroVector3 vToDest = _vOldDest - vCurrPos;
            const float fDist = vToDest.z * vToDest.z + vToDest.y * vToDest.y + vToDest.x * vToDest.x;
            if (pMove->_State == MTP::MTP_BRAKING && fDist > _vOldDist) {
                _fBackwardsTimer += dt;
                if (_fBackwardsTimer > MTP::STUCK_DETECT_TIME)
                    pMove->SetState(MTP::MTP_MAX_GAS);
            } else {
                _vOldDest = pMove->_vDest;
                _fBackwardsTimer = 0.0f;
            }
            _vOldPosition = vCurrPos;
            _vOldFacing = vCurrFacing;
            _vOldDist = fDist;
        }
    } else {
        _vOldPosition = vCurrPos;
        _vOldFacing = vCurrFacing;
        _fStuckTimer = 0.0f;
        _fBackwardsTimer = 0.0f;
    }
    if (_fStuckTimer > MTP::STUCK_MAX_TIME && bUseStuckTimer)
        End(AER_COMPLETED);

    if (_State == STATE_INIT) {
        pVehicle->_pPhysicalVehicle->UnPin();
        CAIDynamicCell *pCell = pVehicle->_pDynamicCell;
        if (pCell && pCell->IsActive()) {
            pCell->SetActive(false);
            return true;
        }
        if (!FindPath())
            return false;
        pVehicle->MoveToPoint(_Data._Target, _Path);
        _State = STATE_PATHFOLLOW;
    } else if (_State == STATE_PATHFOLLOW) {
        const MTP *pMove = pVehicle->_pPhysicalVehicle->GetMoveToPointController();
        if (pMove && pMove->_State == MTP::MTP_OFF)
            End(AER_COMPLETED);
    }
    return true;
}

bool CAIVehiclePathAction::End(TActionEndReason reason) {
    if (reason == AER_ABORTED_CANCEL) {
        CAIAction::End(reason);
        return true;
    }
    if (CPhysicalVehicleMoveToPoint *pMove = GetVehicle()->GetVehicle()->_pPhysicalVehicle->GetMoveToPointController())
        pMove->Stop();
    CAIAction::End(reason);
    return true;
}

bool CAIVehiclePathAction::FindPath() {
    ZeroVector3 vStart = GetVehicle()->GetVehicle()->_pPhysicalVehicle->_pBody->getPosition().zero3();
    CAICellmap::Get()._bHideWeakCells = true;
    const auto result = CAIPathfinder::Get().Pathfind(&vStart, &_Data._Target, &_Path, nullptr, true, false, nullptr, nullptr, nullptr, 5.0f,
            GRAPH_VEHICLES, true, nullptr);
    CAICellmap::Get()._bHideWeakCells = false;
    if (result == CAIAStar<unsigned short>::SEARCH_FAILURE) {
        End(AER_COMPLETED);
        return false;
    }
    return true;
}

void CAIVehiclePathActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Target);
}

void CAIVehiclePathAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _Path.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _fStuckTimer, _vOldPosition, _vOldFacing);
}

CAIVehiclePathAction *CAIVehiclePathAction::GetVehiclePathPtr() {
    return this;
}

CAIPath &CAIVehiclePathAction::GetPath() {
    return _Path;  // inlined
}

const ZeroVector3 &CAIVehiclePathAction::GetDestination() {
    return _Data._Target;  // inlined
}

bool CAIVehiclePathAction::HavePath() {
    return _State == STATE_PATHFOLLOW;  // inlined
}

CAIVehiclePathActionSetup::CAIVehiclePathActionSetup() {}

CAIVehiclePathActionSetup::CAIVehiclePathActionSetup(CAIVehicle *pVehicle, const ZeroVector3 &Target)
    : CAIActionSetup(pVehicle) {
    _Target = Target;
}

CRC CAIVehiclePathAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAIVehiclePathAction::GetDebugName() const {
    return "CAIVehiclePathAction";
}

CAIAction *CAIVehiclePathAction::CreateNewInstance() {
    return new CAIVehiclePathAction;
}

}  // namespace fswth

#include "fswth/ai/actions/CAISoldierUseCoverAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierUseCoverAction::CreateNewInstance, "CAISoldierUseCoverAction");
CRC CAISoldierUseCoverAction::_TypeName;

bool CAISoldierUseCoverAction::Init(CAISoldierUseCoverActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _State = STATE_IDLE;
    _bHadCover = false;
    _bExpectCover = false;
    _bGettingCover = true;
    return true;
}

bool CAISoldierUseCoverAction::Begin() {
    CAIAction::Begin();
    GetSoldier()->_bCanFaceWall = true;
    return true;
}

bool CAISoldierUseCoverAction::Process(float dt) {
    CAISoldier *const pSoldier = GetSoldier();
    if (!CAIAction::Process(dt))
        return false;
    CAIThreat *pThreat;
    if (pSoldier->GetWeapon() && pSoldier->GetWeapon()->IsMounted() && !pSoldier->IsVehicleGunner()) {
        ZeroVector3 refVec = pSoldier->GetStopFacing();
        pThreat = pSoldier->_ThreatTracker.ChooseThreatInArc(0.96f, &refVec, nullptr, false, false);
    } else {
        pThreat = pSoldier->_ThreatTracker.ChooseThreat();
    }
    switch (_State) {
    case STATE_IDLE:
        if (pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        if (_Data._bDumbMode) {
            _State = STATE_FIRING;
        } else if (pThreat) {
            _LastKnownThreatPos = pThreat->_LastKnownPos;
            _State = STATE_FINDINGCORNER;
        }
        break;
    case STATE_FINDINGCORNER: {
        CAISoldierTakeCoverActionSetup setup(pSoldier, CAITakeCoverSearchShape(10.0f), false, nullptr, nullptr,
                _Data._DesiredType, false, true, _Data._bProneAllowed, nullptr, nullptr, false, false, nullptr,
                SEARCH_NEUTRAL, false, 0.0f, 0);
        _TakeCoverH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setup);
        pSoldier->QueueAction(_TakeCoverH, AQT_DEFAULT, nullptr, false);
        _State = STATE_MOVINGTOCORNER;
        break;
    }
    case STATE_MOVINGTOCORNER: {
        CAIAction *const pAction = _TakeCoverH.GetPtr();
        if (pAction && pAction->_bFinished) {
            _State = STATE_FIRING;
            _TakeCoverH._ID = 0;
        }
        break;
    }
    case STATE_FIRING: {
        const ZeroVector3 curPos = pSoldier->GetFeetPos();
        bool bHiV = false;
        CAICellEdge *pCoverEdge = nullptr;
        CAICellmap::Get().GetEdgeDataNearPoint(curPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                &pCoverEdge, nullptr, &bHiV, nullptr);
        if (!pThreat && !_Data._bUseImaginaryThreat) {
            if (pCoverEdge && pCoverEdge->IsHighCover() && !_ShootH.GetPtr()) {
                ZeroVector3 vOrigin;
                _Data._bUseImaginaryThreat = CAISoldierFireAction::ComputeAroundCornerTarget(pCoverEdge, bHiV,
                        _Data._ImaginaryThreatPos, vOrigin, 100.0f);
            }
            if (!_Data._bUseImaginaryThreat) {
                _State = STATE_IDLE;
                break;
            }
        }
        CAIAction *const pShoot = _ShootH.GetPtr();
        if (_Data._bDumbMode)
            _LastKnownThreatPos = pThreat ? pThreat->_LastKnownPos : _Data._ImaginaryThreatPos;
        CCoverZone *pZone = nullptr;
        const bool bHaveCover = CRulesManager::Get().GetCoverageByPos(curPos, _LastKnownThreatPos, pSoldier, &pZone,
                                        false, false) > COVERAGE_NONE;
        const bool bLowCover = pZone && pZone->GetEdge(curPos)->IsLowerCoverOrWindow();
        if (bHaveCover != _bHadCover && _bExpectCover) {
            if (pShoot)
                pShoot->End(AER_ABORTED);
            if (!_Data._bDumbMode) {
                _State = STATE_IDLE;
                break;
            }
        }
        _bHadCover = bHaveCover;
        if (!_bExpectCover && bHaveCover)
            _bExpectCover = true;
        if (pShoot && !pShoot->_bFinished)
            break;
        const bool bExposed = !bHaveCover && (_bExpectCover || _bGettingCover);
        CAISoldierFireActionSetup setup(pSoldier, _LastKnownThreatPos,
                bExposed        ? MODE_POINT
                        : bLowCover ? MODE_COVER
                                    : MODE_CORNER,
                curPos, !bExposed && !bLowCover && _Data._bStandAtCorner, nullptr, 0.0f, nullptr, true, true, false,
                false, nullptr, -1.5f, nullptr, BT_ANY, false, false, false, false, false, false, WEAPON_NONE, false,
                -1, FIRE_NORMAL, false, false, true, false, false, false, false, 1.0f, true, false, 0.0f, nullptr,
                true, nullptr, nullptr, nullptr);
        setup._bFireAtPointOnly = _Data._bFireAtPath;
        setup._bSuppression = _Data._bSuppress;
        setup._bHoldFire = _Data._bHoldFire;
        setup._FocusDot = CRulesManager::Get().FIRING_SECTORDOT;
        setup._nShots = _Data._nShots;
        _ShootH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &setup);
        pSoldier->QueueAction(_ShootH, AQT_DEFAULT, this, false);
        pSoldier->_bCanFaceWall = true;
        _bGettingCover = false;
        break;
    }
    }
    return true;
}

bool CAISoldierUseCoverAction::End(TActionEndReason reason) {
    CAISoldier *const pSoldier = GetSoldier();
    CAIAction::End(reason);
    pSoldier->_bCanFaceWall = false;
    return true;
}

void CAISoldierUseCoverActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _DesiredType, _ImaginaryThreatPos, _Flags);
}

void CAISoldierUseCoverAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _TakeCoverH, _ShootH, _State, _LastKnownThreatPos, _Flags);
}

TAIActionQueueType CAISoldierUseCoverAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierUseCoverActionSetup::CAISoldierUseCoverActionSetup() {}

CAISoldierUseCoverActionSetup::CAISoldierUseCoverActionSetup(CAISoldier *pSoldier, TCoverType DesiredType,
        bool bFullAuto, bool bProneAllowed, bool bDumbMode, ZeroVector3 *pImaginaryThreat, bool bFireAtPath,
        bool bStandAtCorner, bool bSuppress, int nShots)
    : CAIActionSetup(pSoldier) {
    _DesiredType = DesiredType;
    _nShots = nShots;
    _bFullAuto = bFullAuto;
    _bProneAllowed = bProneAllowed;
    _bDumbMode = bDumbMode;
    _bFireAtPath = bFireAtPath;
    _bStandAtCorner = bStandAtCorner;
    _bSuppress = bSuppress;
    if (pImaginaryThreat) {
        _ImaginaryThreatPos = *pImaginaryThreat;
        _bUseImaginaryThreat = true;
    }
}

CRC CAISoldierUseCoverAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierUseCoverAction::GetDebugName() const {
    return "CAISoldierUseCoverAction";
}

CAIAction *CAISoldierUseCoverAction::CreateNewInstance() {
    return new CAISoldierUseCoverAction;
}

}  // namespace fswth

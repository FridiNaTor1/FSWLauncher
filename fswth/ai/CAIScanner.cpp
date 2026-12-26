#include "fswth/ai/CAIScanner.h"

#include <algorithm>

#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"

namespace fswth {

ZeroVector3 Turned(const ZeroVector3 &v, float fAngle) {
    const float s = Zero_sin(fAngle), c = Zero_cos(fAngle);
    return ZeroVector3(s * v.z + c * v.x, v.y, c * v.z - s * v.x);
}

[[maybe_unused]] static const float DISTTOCORNERTOSEEAROUND = 1.5f;
[[maybe_unused]] static const float DISTTOWALLTOLOOKAWAY = 1.0f;
[[maybe_unused]] static const float AIMDOWNTHRESH = -0.6f;

void CAIScanner::Setup(CAISoldier *pParent) {
    _pParent = pParent;
    _Flags = 0;
    _bScanning = true;
    _IdleTime = 0.0f;
    _ScanTime = 0.0f;
    _FOVDistance = CAITuning::Get().SCANNING_FOVDISTANCE;
    _CurMaxAngle = 0.0f;
    _CurMinAngle = 0.0f;
    pParent->GetCurrFacing(&_LastKnownFacing);
    _CurVisualScanVector = _LastKnownFacing;
    _CurScanVector = _LastKnownFacing;
    _pTrackObject = nullptr;
    _DummyObject.ChangeLocal().posit___ = ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f);
    _DummyObject.GetWorldMatrixSlow();
    _LScanAngle = CAITuning::Get().SCANNING_MAXSCANANGLE;
    _RScanAngle = 6.2831855f - CAITuning::Get().SCANNING_MAXSCANANGLE;
}

bool CAIScanner::ScanningAllowed() {
    if (!CAISoldier::_bGlobalScanPermission)
        return false;
    CHuman *const pHuman = _pParent->_pSoldier;
    const CHuman::CAnim *const pAnim = pHuman->_pAnim;
    const bool bWalking = pAnim && (pAnim->_Mode == CHuman::MODE_MOVE || pAnim->_Mode == CHuman::MODE_START ||
                                           pAnim->_Mode == CHuman::MODE_STOP || pAnim->_Mode == CHuman::MODE_ADJUST);
    // Not while a clip plays that needs the whole body, or on the run with the weapon down
    if ((bWalking || (pHuman->IsPlayingTrigger() && !(pAnim && pAnim->_Mode == CHuman::MODE_CUSTOM_IDLE) &&
                             !pHuman->IsCinematicIdle())) &&
            !pHuman->GetCivilian() && !pHuman->IsSighted() && pHuman->_MoveReq != MOVE_WLK &&
            !_pParent->_bInCinematicSpace)
        return false;
    CAISoldier *const pGest = _pParent->_Gesticulator._pParent;
    return pGest->IsDead() || pGest->IsKOd() || _pParent->_Gesticulator._State == CAIGesticulator::STATE_IDLE;
}

void CAIScanner::Abort() {
    _ScanTime = 0.0f;
    if (!_pParent->GetFirePtr(false))
        _pParent->_pSoldier->ClearTweakDirection();
    _pParent->GetCurrFacing(&_CurScanVector);
}

void CAIScanner::Disable() {
    Abort();
    _bDisable = true;
}

void CAIScanner::Enable() {
    _bDisable = false;
}

void CAIScanner::SetLimitArc(float l, float r) {
    _LScanAngle = l;
    _RScanAngle = r;
}

void CAIScanner::SetFOVDistance(float f) {
    _FOVDistance = f;
}

bool CAIScanner::Scan(ZeroVector3 *pV, bool bHeadOnly, bool bAllowBodyTurn, bool bForceBodyTurn,
        bool bErrorIntoWall, bool bAllowBodyIntoWall) {
    CHuman *const pHuman = _pParent->_pSoldier;
    if (pHuman->GetCivilian())
        bHeadOnly = true;
    if (!pV || !g_bAIAllowScanning) {
        if (!_pParent->GetFirePtr(false))
            pHuman->ClearTweakDirection();
        _pParent->GetCurrFacing(&_CurScanVector);
        return true;
    }
    _CurScanVector = *pV;
    _CurScanVector.Normalize();
    CAICellEdge *const pEdge = _pParent->_pCellEdge;
    if (pEdge && !pEdge->IsLowerCoverOrWindow() && !pEdge->IsWorldEdge() && !pEdge->IsWindow() &&
            _pParent->_EdgeDistance < 1.0f && _pParent->_CornerDistance > 1.5f && !_pParent->_bCanFaceWall &&
            pEdge->FacingInto(_CurScanVector) && bErrorIntoWall)
        return false;
    const bool bAimingDown = !bHeadOnly && _CurScanVector.y < AIMDOWNTHRESH;
    if (bAimingDown != (pHuman->_IdleReq == IDLE_WND)) {
        TIdlePosture ePosture = bAimingDown ? IDLE_WND : IDLE_STD_SIGHT;
        const CSoldier *const pSoldier = pHuman->GetSoldier();
        if (pSoldier && pSoldier->_pCarriedBody)
            ePosture = IDLE_KNL_CARRY;
        _pParent->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(ePosture);
    }
    ZeroVector3 v(_CurScanVector.x, 0.0f, _CurScanVector.z);
    v.Normalize();
    const bool bGunner = _pParent->_pVehicle && _pParent->IsVehicleGunner();
    if (bForceBodyTurn && !bAimingDown) {
        _pParent->SetStopFacing(bAllowBodyIntoWall ? *pV : _CurScanVector);
    } else if (bAllowBodyTurn && !bAimingDown) {
        const ZeroVector3 facing = bGunner ? _pParent->_pVehicle->GetScanVector() : _pParent->GetStopFacing();
        const float fLimit = _pParent->_pVehicle ? 0.96f : CAITuning::Get().SCANNING_MAXSCANDOT;
        if (fLimit > v.z * facing.z + v.y * facing.y + v.x * facing.x) {
            const TIdlePosture eIdle = pHuman->_IdleReq;
            const bool bShifted = eIdle == IDLE_KNL_SIGHT_SHIFT_L || eIdle == IDLE_KNL_SIGHT_SHIFT_R ||
                                  eIdle == IDLE_STD_SIGHT_SHIFT_L || eIdle == IDLE_STD_SIGHT_SHIFT_R ||
                                  eIdle == IDLE_STD_SIGHT_OC_L || eIdle == IDLE_STD_SIGHT_OC_R;
            if (bShifted && _pParent->IsStanding())
                _pParent->SetStopPosture(IDLE_STD_SIGHT, true, true);
            if (bGunner)
                _pParent->_pVehicle->Aim(v);
            else
                _pParent->SetStopFacing(v);
        }
    }
    _CurVisualScanVector = _CurScanVector;
    if (bAimingDown) {
        // The body bends down already: the look goes up again by 35 degrees around the axis through the shoulders
        const ZeroVector3 vFront = _pParent->GetStopFacing();
        ZeroVector3 vSide(0.0f - vFront.z, 0.0f, vFront.x);
        vSide.Normalize();
        const float fSin = Zero_sin(0.30269909f);
        const ZeroQuaternion vCorrection(Zero_cos(0.30269909f), fSin * vSide.x, vSide.y * fSin, fSin * vSide.z);
        _CurVisualScanVector = vCorrection.RotateVector(_CurScanVector);
    }
    _bDoingGunScan = !bHeadOnly;
    if (bHeadOnly)
        _pParent->SetTweakDirection(HEAD_TWEAK, _CurVisualScanVector, 1.0f);
    else
        pHuman->SetTweakDirection(GUN_TWEAK, _CurVisualScanVector, 1.0f);
    return true;
}

bool CAIScanner::LookAtCrosshair(ZeroVector3 &outCrosshair) {
    // Asks for a team and for none: never looks there
    return false;
}

bool CAIScanner::LookWithCamera(ZeroVector3 &outCamera) {
    return false;
}

bool CAIScanner::TrackTarget(ZeroVector3 &outTarget) {
    const CAIThreat *const pThreat = _pParent->_ThreatTracker.ChooseThreat();
    if (!pThreat)
        return false;
    const ZeroVector3 kPos = _pParent->GetWorldPos(), &kTarget = pThreat->_LastKnownPos;
    outTarget = Normalize(ZeroVector3(kTarget.x - kPos.x, kTarget.y - kPos.y, kTarget.z - kPos.z));
    return true;
}

bool CAIScanner::TrackCuriosity(ZeroVector3 &outCuriosity) {
    const CAIThreat *const pThreat = _pParent->_ThreatTracker.ChooseCuriosity();
    if (!pThreat || pThreat->_Radius != 0.0f || pThreat->_bTargetLost)
        return false;
    const ZeroVector3 vCurious = pThreat->_LastKnownPos, kEye = _pParent->GetEyePos(false, false);
    const ZeroVector3 toCuriosity =
            Normalize(ZeroVector3(vCurious.x - kEye.x, vCurious.y - kEye.y, vCurious.z - kEye.z));
    if (!_pParent->PointIsForward(vCurious, _pParent->_CurFOVDot, false, false, nullptr))
        return false;
    outCuriosity = toCuriosity;
    return true;
}

bool CAIScanner::LookAtCursor(ZeroVector3 &outCursor) {
    if (!_pParent->GetTeam() || (!_pParent->IsSquadLeader() && !_pParent->IsLeader()) ||
            MovementCursor()._State == CMovementCursor::INACTIVE_ACTST)
        return false;
    const ZeroVector3 Target = MovementCursor()._PresentLocationData._LogicalPos;
    const ZeroVector3 toTarget(Target.x - _pParent->_Pos.x, 0.0f, Target.z - _pParent->_Pos.z);
    if (toTarget.x == 0.0f && toTarget.z == 0.0f)
        return false;
    const ZeroVector3 v = Normalize(toTarget);
    ZeroVector3 facing;
    _pParent->GetCurrFacing(&facing);
    if (facing.z * v.z + facing.y * v.y + facing.x * v.x < 0.0f)
        return false;
    outCursor = v;
    return true;
}

bool CAIScanner::LookAtCamera(ZeroVector3 &outCamera) {
    return false;
}

bool CAIScanner::WallAway(ZeroVector3 &outAway) {
    return true;
}

void CAIScanner::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pParent);
        break;
    case LSP_LINK_LOAD:
        _pParent = static_cast<CAISoldier *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE: {
        pStream->WriteVector3(_CurScanVector);
        pStream->WriteVector3(_CurVisualScanVector);
        pStream->WriteVector3(_LastKnownFacing);
        pStream->WriteF32(_ScanTime);
        pStream->WriteF32(_IdleTime);
        pStream->WriteBit(_pTrackObject == &_DummyObject);
        if (_pTrackObject != &_DummyObject) {
            pStream->WriteBit(_pTrackObject != nullptr);
            if (_pTrackObject)
                pStream->WriteCRC(_pTrackObject->id);
        }
        const ZeroVector4 &kPos = _DummyObject.GetWorldMatrixSlow().posit___;
        pStream->WriteVector3(ZeroVector3(kPos.x, kPos.y, kPos.z));
        for (const float f : {_LScanAngle, _RScanAngle, _CurMinAngle, _CurMaxAngle, _FOVDistance})
            pStream->WriteF32(f);
        pStream->WriteBits(_Flags, 32);
        break;
    }
    case LSP_LOAD: {
        _CurScanVector = pStream->ReadVector3();
        _CurVisualScanVector = pStream->ReadVector3();
        _LastKnownFacing = pStream->ReadVector3();
        _ScanTime = pStream->ReadF32();
        _IdleTime = pStream->ReadF32();
        if (pStream->ReadBit())
            _pTrackObject = &_DummyObject;
        else
            _pTrackObject = pStream->ReadBit() ? CSceneManager::Get().FindByCRC(pStream->ReadCRC(), nullptr) : nullptr;
        const ZeroVector3 vDummyPos = pStream->ReadVector3();
        _DummyObject.ChangeLocal().posit___ = ZeroVector4(vDummyPos.x, vDummyPos.y, vDummyPos.z, 1.0f);
        _DummyObject.GetWorldMatrixSlow();
        for (float *const p : {&_LScanAngle, &_RScanAngle, &_CurMinAngle, &_CurMaxAngle, &_FOVDistance})
            *p = pStream->ReadF32();
        _Flags = pStream->ReadBits(32);
        break;
    }
    default:
        break;
    }
}

float CAIScanner::CalculateAngularWidth(CAISoldier *pSoldier, bool bLeft) {
    const ZeroVector3 &a = _pParent->_Pos, &b = pSoldier->_Pos;
    if (a.x == b.x && a.y == b.y && a.z == b.z)
        return 0.0f;
    const CAITuning &tuning = CAITuning::Get();
    return Zero_atan2((bLeft ? tuning.SCANNING_LEFTSOLDIERTANWIDTH : tuning.SCANNING_RIGHTSOLDIERTANWIDTH) / a.Distance(b),
            1.0f);
}

void CAIScanner::ClearLimitArc() {
    _LScanAngle = CAITuning::Get().SCANNING_MAXSCANANGLE;
    _RScanAngle = 6.2831855f - CAITuning::Get().SCANNING_MAXSCANANGLE;
}

bool CAIScanner::ChooseScanArc(float &outMinAngle, float &outMaxAngle) {
    const CAITuning &tuning = CAITuning::Get();
    CAITeam *const pTeam = _pParent->GetTeam();
    if (!pTeam) {
        outMinAngle = tuning.SCANNING_MAXSCANANGLE;
        outMaxAngle = 6.2831855f - tuning.SCANNING_MAXSCANANGLE;
        return true;
    }
    ZeroVector3 facing = _pParent->GetStopFacing();
    float innermostL = _LScanAngle, innermostR = _RScanAngle;
    // Not into the wall beside him
    CAICellEdge *const pEdge = _pParent->_pCellEdge;
    if (_pParent->_EdgeDistance < tuning.SCANNING_MINDISTANCETOSCANAWAY && pEdge && pEdge->IsHighCover()) {
        ZeroVector3 edge = pEdge->GetEdgeVector();
        float fFrom = CCWVectorAngleDiff(facing, edge);
        if (edge.z * facing.z + edge.y * facing.y + edge.x * facing.x > 0.0f && fFrom > 3.1415927f)
            fFrom = 0.0f;
        const float fTo = std::min(fFrom + 3.1415927f, 6.2831855f);
        if (innermostL > fFrom)
            innermostL = fFrom;
        if (fTo > innermostR)
            innermostR = fTo;
    }
    // And over nobody of his team who is as high as he is
    for (auto *pNode = pTeam->_Soldiers.first; pNode; pNode = pNode->next) {
        CAISoldier *const pMate = pNode->info->GetAISoldier();
        if (!pMate || pMate == _pParent || pMate->GetPostureHeight() < _pParent->GetPostureHeight())
            continue;
        const ZeroVector3 kOurs = _pParent->GetWorldPos(), kTheirs = pMate->GetWorldPos();
        ZeroVector3 toThem(kTheirs.x - kOurs.x, kTheirs.y - kOurs.y, kTheirs.z - kOurs.z);
        if (toThem.x == 0.0f && toThem.z == 0.0f)
            return false;
        toThem = Normalize(toThem);
        const float fAngle = CCWVectorAngleDiff(facing, toThem);
        const float fFrom = fAngle - CalculateAngularWidth(pMate, true);
        const float fTo = CalculateAngularWidth(pMate, false) + fAngle;
        if (innermostL > fFrom)
            innermostL = fFrom;
        if (fTo > innermostR)
            innermostR = fTo;
    }
    if (innermostL < 0.0f)
        innermostL = 0.0f;
    if (innermostR > 6.2831855f)
        innermostR = 6.2831855f;
    outMinAngle = innermostL;
    outMaxAngle = 0.0f - (6.2831855f - innermostR);
    if (outMinAngle == 0.0f && outMaxAngle == 0.0f)
        return false;
    ZeroVector3 kLook;
    _pParent->GetCurrFacing(&kLook);
    const ZeroVector3 end1 = Turned(kLook, outMinAngle), end2 = Turned(kLook, outMaxAngle);
    return end1.y * end2.y + end2.z * end1.z + end2.x * end1.x <= 0.9f;
}

void CAIScanner::Update(float dt) {
    if (_bDisable)
        return;
    const CAITuning &tuning = CAITuning::Get();
    if (!ScanningAllowed()) {
        Abort();
        return;
    }
    if (_pTrackObject) {
        const ZeroVector3 kEye = _pParent->GetEyePos(false, false);
        const ZeroVector4 &kPos = _pTrackObject->_WorldMtx.posit___;
        ZeroVector3 lookDir(kPos.x - kEye.x, kPos.y - kEye.y, kPos.z - kEye.z);
        Scan(&lookDir, !_bTrackObjectGun, _bTrackObjectFeet, _bTrackObjectForceFeet, false, true);
        return;
    }
    if (!_pParent->ShouldEngage()) {
        Abort();
        return;
    }
    if (!_pParent->IsFinished(nullptr, AQT_DEFAULT) && !_pParent->_bScanPermission)
        return;
    ZeroVector3 lookDir;
    if (TrackCuriosity(lookDir)) {
        Scan(&lookDir, true, false, false, false, true);
        return;
    }
    ZeroRandom &kRand = CRandomManager::Get()._aiRand;
    if (_bScanning) {
        _ScanTime -= dt;
        if (_ScanTime > 0.0f) {
            lookDir = _CurScanVector;
            Scan(&lookDir, !_bDoingGunScan, false, false, false, true);
            return;
        }
        _ScanTime = 0.0f;
        _bScanning = false;
        _IdleTime = kRand.GetRandFloat() * tuning.SCANNING_IDLETIME_VARIATION + tuning.SCANNING_IDLETIME -
                    tuning.SCANNING_IDLETIME_VARIATION * 0.5f;
        if (_pParent->_pSoldier->IsMoving())
            _IdleTime *= 0.25f;
        return;
    }
    _IdleTime -= dt;
    if (_IdleTime > 0.0f) {
        Scan(nullptr, true, false, false, false, true);
        return;
    }
    _IdleTime = 0.0f;
    _bScanning = true;
    _ScanTime = kRand.GetRandFloat() * tuning.SCANNING_SCANTIME_VARIATION + tuning.SCANNING_SCANTIME -
                tuning.SCANNING_SCANTIME_VARIATION * 0.5f;
    if (_pParent->_pSoldier->IsMoving())
        _ScanTime *= 0.5f;
    if (!ChooseScanArc(_CurMinAngle, _CurMaxAngle)) {
        _bScanning = false;
        _IdleTime = dt;
        return;
    }
    ZeroVector3 facing = _pParent->GetStopFacing();
    if (_pParent->_pSoldier->IsMoving())
        _pParent->GetCurrFacing(&facing);
    // Left and right in turn
    const float angleXZ = _bWentLeft ? _CurMinAngle : _CurMaxAngle;
    _bWentLeft = !_bWentLeft;
    _CurScanVector = YawMatrix(angleXZ).TransformVector(facing);
    if (_pParent->_pCell && kRand.GetRandFloat() < 0.5f)
        _CurScanVector.y = Zero_tan(kRand.GetRandFloat() * tuning.SCANNING_YSCANANGLE) + _CurScanVector.y;
    _bDoingGunScan = kRand.GetRand() % 100000 < tuning.SCANNING_GUNSCANFREQUENCY * 1000u;
    if (_pParent->IsAtEase())
        _bDoingGunScan = false;
    if (_pParent->_pSoldier->IsMoving())
        _bDoingGunScan = true;
}

ZeroVector3 CAIScanner::GetScanVector(bool bGunVectorOnly) {
    return bGunVectorOnly && !_bDoingGunScan ? _pParent->GetStopFacing() : _CurScanVector;
}

uint32_t CAIScanner::HashState() {
    return _Flags ^
           FloatBits(_FOVDistance + _CurMaxAngle + _CurMinAngle + _RScanAngle + _LScanAngle + _IdleTime + _ScanTime) ^
           FloatBits(_CurScanVector.z + _LastKnownFacing.z + _CurScanVector.y + _LastKnownFacing.y + _LastKnownFacing.x +
                     _CurScanVector.x);
}

ZeroVector3 CAIScanner::GetVisualScanVector() {
    return _CurVisualScanVector;
}

void CAIScanner::TrackObject(ZeroObject *pObject) {
    _pTrackObject = pObject;
}

void CAIScanner::SetTrackOptions(bool bFeet, bool bForceFeet, bool bGun) {
    _bTrackObjectFeet = bFeet;
    _bTrackObjectForceFeet = bForceFeet;
    _bTrackObjectGun = bGun;
}

ZeroObject *CAIScanner::GetTrackObject() {
    return _pTrackObject;  // inlined
}

float CAIScanner::GetFOVDistance() {
    return _FOVDistance;  // inlined
}

void CAIScanner::Cleanup() {}

void CAIScanner::TrackPoint(const ZeroVector3 &vPos) {
    _DummyObject.ChangeLocal().posit___ = ZeroVector4(vPos.x, vPos.y, vPos.z, 1.0f);
    _pTrackObject = &_DummyObject;
    _DummyObject.GetWorldMatrixSlow();
}

const char *CAIScanner::GetDebugName() const {
    return "CAIScanner";
}

}  // namespace fswth

#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleSteering.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/CRealtimeTuner.h"

namespace fswth {

float CPhysicalVehicleMoveToPoint::STUCK_MAX_TIME;
float CPhysicalVehicleMoveToPoint::STUCK_DECEL_TIME;
float CPhysicalVehicleMoveToPoint::STUCK_REV_TIME;
float CPhysicalVehicleMoveToPoint::STUCK_DETECT_TIME;
float CPhysicalVehicleMoveToPoint::STUCK_DOT;
float CPhysicalVehicleMoveToPoint::STUCK_DIST;
float CPhysicalVehicleMoveToPoint::MIN_THROTTLE;
float CPhysicalVehicleMoveToPoint::ALMOST_THERE_STOP_TURNING;
float CPhysicalVehicleMoveToPoint::DECEL_TIME;
float CPhysicalVehicleMoveToPoint::NO_BACKUP_ANGLE;
float CPhysicalVehicleMoveToPoint::BACKUP_ANGLE;
float CPhysicalVehicleMoveToPoint::MAX_BACKUP_DIST;
float CPhysicalVehicleMoveToPoint::MIN_LOOK_AHEAD;
float CPhysicalVehicleMoveToPoint::PROJECT_FUDGE_FACTOR;
float CPhysicalVehicleMoveToPoint::MAX_SPEED_TURN_IN_PLACE;
float CPhysicalVehicleMoveToPoint::STEER_MULTIPLIER;
float CPhysicalVehicleMoveToPoint::MAX_STEER_ANGLE;
float CPhysicalVehicleMoveToPoint::ACCEPTABLE_BRAKE_ANGLE;
float CPhysicalVehicleMoveToPoint::MAX_SPEED_BRAKE_DIST;
float CPhysicalVehicleMoveToPoint::MAX_SPEED;
float CPhysicalVehicleMoveToPoint::MAX_GAS_ACCEL;
float CPhysicalVehicleMoveToPoint::BRAKE_MULTIPLIER;
float CPhysicalVehicleMoveToPoint::MAX_PRETTY_DECEL;

// All driving happens on the ground plane at this height
static constexpr float DRIVE_HEIGHT = 0.1f;

CPhysicalVehicleMoveToPoint::CPhysicalVehicleMoveToPoint(CPhysicalVehicle *pPhysicalVehicle)
    : CPhysicalVehicleController(pPhysicalVehicle), _bPathfind(false), _bFollowPath(false), _bBackup(true),
      _fMinThrottle(0.0f), _fDesiredSpeed(0.0f), _fSpeed(0.0f), _fDist(0.0f), _fLastDist(0.0f), _fTurn(0.0f),
      _fLastTurn(0.0f), _State(MTP_OFF), _fThrottle(0.0f), _fSteer(0.0f), _fLastSpeed(0.0f), _fLastPos(0.0f),
      _fLastDistance(0.0f), _fLastVel(0.0f), _fLastLinVel(0.0f), _dt(0.0f), _tSteerDebug(UNDERSTEERING),
      _tThrottleDebug(UNDERTHROTTLE) {
    _LoadSaveType = LOADSAVE_MOVETOPOINT;
}

CPhysicalVehicleMoveToPoint::~CPhysicalVehicleMoveToPoint() {}

bool CPhysicalVehicleMoveToPoint::LoadWeights() {
    ZeroFile kFile("tanks.ini", "rb");
    if (!kFile)
        return false;
    static const struct {
        const char *pszName;
        float *pValue;
        float fDefault;
    } aWeights[] = {
            {"MAX_SPEED", &MAX_SPEED, 10.0f},
            {"MAX_SPEED_TURN_IN_PLACE", &MAX_SPEED_TURN_IN_PLACE, 10.0f},
            {"MAX_GAS_ACCEL", &MAX_GAS_ACCEL, 5.0f},
            {"MAX_PRETTY_DECEL", &MAX_PRETTY_DECEL, 5.0f},
            {"MAX_BACKUP_DIST", &MAX_BACKUP_DIST, 25.0f},
            {"BACKUP_ANGLE", &BACKUP_ANGLE, 0.7853982f},
            {"MIN_LOOK_AHEAD", &MIN_LOOK_AHEAD, 5.0f},
            {"ACCEPTABLE_BRAKE_ANGLE", &ACCEPTABLE_BRAKE_ANGLE, 0.5f},
            {"PROJECT_FUDGE_FACTOR", &PROJECT_FUDGE_FACTOR, 2.0f},
            {"BRAKE_MULTIPLIER", &BRAKE_MULTIPLIER, 1.0f},
            {"STEER_MULTIPLIER", &STEER_MULTIPLIER, 1.0f},
            {"MAX_STEER_ANGLE", &MAX_STEER_ANGLE, 1.0f},
            {"ALMOST_THERE_STOP_TURNING", &ALMOST_THERE_STOP_TURNING, 1.0f},
            {"MIN_THROTTLE", &MIN_THROTTLE, 0.01f},
            {"STUCK_DIST", &STUCK_DIST, 0.1f},
            {"STUCK_DOT", &STUCK_DOT, 0.001f},
            {"STUCK_DETECT_TIME", &STUCK_DETECT_TIME, 0.1f},
            {"STUCK_REV_TIME", &STUCK_REV_TIME, 0.1f},
            {"STUCK_DECEL_TIME", &STUCK_DECEL_TIME, 0.1f},
            {"STUCK_MAX_TIME", &STUCK_MAX_TIME, 0.1f},
    };
    for (const auto &kWeight : aWeights)
        if (!kFile.ReadSectionToken("[Tanks]", kWeight.pszName, " = %f", kWeight.pValue))
            *kWeight.pValue = kWeight.fDefault;
    return true;
}

void CPhysicalVehicleMoveToPoint::ConsoleSetup() {
    static const struct {
        const char *pszName;
        float *pValue;
        float fIncrement;
    } aVariables[] = {
            {"MAX_SPEED", &MAX_SPEED, 0.1f},
            {"MAX_SPEED_TURN_IN_PLACE", &MAX_SPEED_TURN_IN_PLACE, 0.01f},
            {"MAX_GAS_ACCEL", &MAX_GAS_ACCEL, 0.01f},
            {"MAX_PRETTY_DECEL", &MAX_PRETTY_DECEL, 0.01f},
            {"MAX_BACKUP_DIST", &MAX_BACKUP_DIST, 1.0f},
            {"BACKUP_ANGLE", &BACKUP_ANGLE, 0.01f},
            {"MIN_LOOK_AHEAD", &MIN_LOOK_AHEAD, 0.1f},
            {"ACCEPTABLE_BRAKE_ANGLE", &ACCEPTABLE_BRAKE_ANGLE, 0.1f},  // the original changes MIN_LOOK_AHEAD here
            {"PROJECT_FUDGE_FACTOR", &PROJECT_FUDGE_FACTOR, 0.1f},
            {"NO_BACKUP_ANGLE", &NO_BACKUP_ANGLE, 0.1f},
            {"DECEL_TIME", &DECEL_TIME, 0.1f},
            {"MAX_SPEED_BRAKE_DIST", &MAX_SPEED_BRAKE_DIST, 0.1f},
            {"BRAKE_MULTIPLIER", &BRAKE_MULTIPLIER, 0.01f},
            {"STEER_MULTIPLIER", &STEER_MULTIPLIER, 0.1f},
            {"MAX_STEER_ANGLE", &MAX_STEER_ANGLE, 0.01f},
            {"ALMOST_THERE_STOP_TURNING", &ALMOST_THERE_STOP_TURNING, 0.1f},
            {"MIN_THROTTLE", &MIN_THROTTLE, 0.01f},
            {"STUCK_DIST", &STUCK_DIST, 0.01f},
            {"STUCK_DOT", &STUCK_DOT, 0.001f},
            {"STUCK_DETECT_TIME", &STUCK_DETECT_TIME, 0.1f},
            {"STUCK_REV_TIME", &STUCK_REV_TIME, 0.1f},
            {"STUCK_DECEL_TIME", &STUCK_DECEL_TIME, 0.1f},
            {"STUCK_MAX_TIME", &STUCK_MAX_TIME, 0.1f},
    };
    CRealtimeTuner &kTuner = CRealtimeTuner::Get();
    CTuneVariableBase *pGroup = kTuner.RegisterGroup("Tanks", nullptr, nullptr);
    for (const auto &kVariable : aVariables)
        kTuner.RegisterVariable(kVariable.pszName, kVariable.pValue, kVariable.fIncrement, pGroup);
}

void CPhysicalVehicleMoveToPoint::DebugRender(ZeroCamera *pCamera) {}

CPhysicalVehicleMoveToPoint *CPhysicalVehicleMoveToPoint::GetMoveToPointController() {
    return this;
}

void CPhysicalVehicleMoveToPoint::MoveToPoint(ZeroVector3 &vPoint, CAIPath &Path) {
    vPoint.y = DRIVE_HEIGHT;
    _vDest = vPoint;
    _bPathfind = true;
    SetState(MTP_MAX_GAS);
    _vPathList.RemoveAll();
    Path.GetPointPath(_vPathList);
}

void CPhysicalVehicleMoveToPoint::SetState(CPhysicalVehicleMoveToPoint::TDrivingState state) {
    _State = state;
}

void CPhysicalVehicleMoveToPoint::Stop() {
    _bPathfind = false;
    _bFollowPath = false;
    _fMinThrottle = 0.0f;
    SetState(MTP_STOP);
}

void CPhysicalVehicleMoveToPoint::TurnOff() {
    _pPhysicalVehicle->Pin();
    if (CAIDynamicCell *pCell = _pPhysicalVehicle->_pVehicle->_pDynamicCell) {
        if (!pCell->_bActive)
            pCell->Dirty();
        pCell->_bActive = true;
    }
    SetState(MTP_OFF);
}

void CPhysicalVehicleMoveToPoint::Update(float fDeltaTime) {
    NO_BACKUP_ANGLE = 3.1415927f - BACKUP_ANGLE;
    DECEL_TIME = MAX_SPEED / MAX_PRETTY_DECEL;
    MAX_SPEED_BRAKE_DIST = MAX_SPEED * DECEL_TIME * 0.5f;
    if (_State == MTP_OFF)
        return;
    if (_State == MTP_STOP) {
        if (_pPhysicalVehicle->GetLinearVelocity().GetLengthSq() < 0.01f)
            TurnOff();
        CPhysicalVehicleInput kStop;
        kStop.SetHandbrake(1.0f);
        _pPhysicalVehicle->SetInput(kStop);
        return;
    }
    if (_bPathfind) {
        _itNextNode = _vPathList.GetHead();
        _itCurrNode = _itNextNode;
        if (_itNextNode)
            _itNextNode++;
        _bPathfind = false;
        _bFollowPath = true;
        for (auto *pNode = _vPathList.GetFirst(); pNode; pNode = pNode->next)
            pNode->info.y = DRIVE_HEIGHT;
    }
    if (_bFollowPath)
        Parametrize();
    GetTurnAngle();
    GetDist();
    if (CheckBackup())
        GetTurnAngle();
    CPhysicalVehicleSteering &kSteering = *_pPhysicalVehicle->GetSteering();
    if (ShouldTurnInPlace() && _fDist > ALMOST_THERE_STOP_TURNING) {
        SetState(MTP_TURN_IN_PLACE);
        kSteering.m_rotating = true;
        TurnInPlace(fDeltaTime);
    } else {
        if (_State == MTP_TURN_IN_PLACE)
            _State = MTP_MAX_GAS;
        kSteering.m_rotating = false;
        if (_fDist > ALMOST_THERE_STOP_TURNING)
            Turn(fDeltaTime);
        Drive(fDeltaTime);
    }
    const float fMinThrottle = std::max(_fMinThrottle, MIN_THROTTLE);
    if (_fThrottle != 0.0f && std::fabs(_fThrottle) < fMinThrottle)
        _fThrottle = _fThrottle < 0.0f ? -fMinThrottle : fMinThrottle;

    float fHandbrake = 0.0f;
    if (_State == MTP_MAX_GAS) {
        // Rolling away from the goal: stop first
        const ZeroVector3 kMoving = _pPhysicalVehicle->GetLinearVelocity().GetNormalizeXZ();
        const ZeroVector3 kDest = (_vDest - _pPhysicalVehicle->GetBody()->getPosition().zero3()).GetNormalizeXZ();
        if (kDest.z * kMoving.z + kDest.x * kMoving.x < 0.0f && std::fabs(_fSpeed) > 0.1f) {
            _fThrottle = 0.0f;
            fHandbrake = 1.0f;
        }
    }
    CPhysicalVehicleInput kInput;
    kInput.SetThrottle(_fThrottle);
    kInput.SetSteer(_fSteer);
    kInput.SetHandbrake(fHandbrake);
    _pPhysicalVehicle->SetInput(kInput);
    _dt = fDeltaTime;
}

bool CPhysicalVehicleMoveToPoint::IsDriving() {
    return _State != MTP_OFF && _State != MTP_STOP;  // inlined
}

bool CPhysicalVehicleMoveToPoint::IsTurning() {
    return _State == MTP_TURN_IN_PLACE;  // inlined
}

bool CPhysicalVehicleMoveToPoint::IsBraking() {
    return _State == MTP_BRAKING;  // inlined
}

void CPhysicalVehicleMoveToPoint::IncrementThrottle(float fIncrement) {
    _fMinThrottle = std::clamp(_fMinThrottle + fIncrement, 0.0f, 1.0f);
}

void CPhysicalVehicleMoveToPoint::SetMinThrottle(float fMinThrottle) {
    _fMinThrottle = fMinThrottle;  // inlined
}

float CPhysicalVehicleMoveToPoint::GetMinThrottle() {
    return _fMinThrottle;  // inlined
}

const ZeroVector3 &CPhysicalVehicleMoveToPoint::GetLookAheadDest() {
    return _vLookAhead;  // inlined
}

void CPhysicalVehicleMoveToPoint::ReverseFront() {
    _bBackup = !_bBackup;
    _fSpeed *= -1.0f;
    _fDesiredSpeed *= -1.0f;
}

// Backwards when the goal is close and behind
bool CPhysicalVehicleMoveToPoint::CheckBackup() {
    if (_fDist > MAX_BACKUP_DIST) {
        if (!_bBackup)
            return false;
    } else if (std::fabs(_fTurn) <= (_bBackup ? BACKUP_ANGLE : NO_BACKUP_ANGLE)) {
        return false;
    }
    ReverseFront();
    return true;
}

void CPhysicalVehicleMoveToPoint::TurnToFace(ZeroVector3 &vDest) {
    _vDest = ZeroVector3(vDest.x, DRIVE_HEIGHT, vDest.z);
}

bool CPhysicalVehicleMoveToPoint::ShouldTurnInPlace() {
    return std::fabs(_fTurn) > (_State == MTP_TURN_IN_PLACE ? 0.05f : 1.0471976f);
}

void CPhysicalVehicleMoveToPoint::TurnInPlace(float fDeltaTime) {
    const float fTurn = std::fabs(_fTurn);
    _fSteer = _fTurn > 0.0f ? -1.0f : 1.0f;
    _fThrottle = fTurn > MAX_STEER_ANGLE ? MAX_SPEED_TURN_IN_PLACE : fTurn / MAX_STEER_ANGLE * MAX_SPEED_TURN_IN_PLACE;
}

void CPhysicalVehicleMoveToPoint::Turn(float fDeltaTime) {
    const float fWay = _bBackup ? -1.0f : 1.0f;
    if (std::fabs(_fTurn) > MAX_STEER_ANGLE)
        _fSteer = fWay * (_fTurn > 0.0f ? -1.0f : 1.0f);
    else
        _fSteer = STEER_MULTIPLIER / MAX_STEER_ANGLE * fWay * _fTurn * -1.0f;
}

void CPhysicalVehicleMoveToPoint::Drive(float dt) {
    const ZeroVector3 kVelocity = _pPhysicalVehicle->GetLinearVelocity();
    _fSpeed = kVelocity.GetLength();
    if (GetFront().Dot(kVelocity) < 0.0f)
        _fSpeed *= -1.0f;
    if (_fDist < 0.1f) {
        Stop();
        return;
    }
    if (!_bFollowPath)
        _fDesiredSpeed = ChooseSpeedFromDistance(dt);
    else if (_State == MTP_TURN_IN_PLACE || _fDist > MAX_SPEED_BRAKE_DIST)
        _fDesiredSpeed = MAX_SPEED;
    else
        _fDesiredSpeed = ChooseLowestSpeed(dt);
    AccelTowardsVel(dt);
}

void CPhysicalVehicleMoveToPoint::AccelTowardsVel(float dt) {
    if (_State != MTP_BRAKING) {
        const bool bOver = _fDesiredSpeed < _fSpeed;
        _tThrottleDebug = bOver ? OVERTHROTTLE : UNDERTHROTTLE;
        _fThrottle = bOver ? 0.0f : _bBackup ? MAX_GAS_ACCEL * -1.0f : MAX_GAS_ACCEL;
        return;
    }
    const bool bOver = _fSpeed < _fDesiredSpeed;
    _tThrottleDebug = bOver ? OVERBRAKE : UNDERBRAKE;
    _fThrottle = bOver ? 0.0f : (_bBackup ? 1.0f : -1.0f) * BRAKE_MULTIPLIER * MAX_PRETTY_DECEL;
}

void CPhysicalVehicleMoveToPoint::ApplyAcceleration(float) {
    UNPORTED("CPhysicalVehicleMoveToPoint::ApplyAcceleration");  // inlined: no body in the exe
}

float CPhysicalVehicleMoveToPoint::GetMaxSpeed() {
    return MAX_SPEED;
}

float CPhysicalVehicleMoveToPoint::GetMaxSpeedBrakeDist() {
    return MAX_SPEED_BRAKE_DIST;
}

float CPhysicalVehicleMoveToPoint::GetDesiredVelocityFromDistance() {
    const float fSquare = MAX_PRETTY_DECEL * _fDist;
    return Zero_sqrt(fSquare + fSquare);
}

// None when it isn't rolling towards the goal
float CPhysicalVehicleMoveToPoint::GetBrakingDistance() {
    const ZeroVector3 kMoving = _pPhysicalVehicle->GetLinearVelocity().GetNormalizeXZ();
    const ZeroVector3 kDest = (_vDest - _pPhysicalVehicle->GetBody()->getPosition().zero3()).GetNormalizeXZ();
    if (kMoving.z * kDest.z + kMoving.x * kDest.x < ACCEPTABLE_BRAKE_ANGLE)
        return 0.0f;
    return _fSpeed / MAX_PRETTY_DECEL * _fSpeed * 0.5f;
}

float CPhysicalVehicleMoveToPoint::ChooseSpeedFromDistance(float dt) {
    const float fBraking = GetBrakingDistance();
    _fLastDist = _fDist;
    if (_State != MTP_BRAKING) {
        if (fBraking <= _fDist)
            return MAX_SPEED;
        SetState(MTP_BRAKING);
    }
    return GetDesiredVelocityFromDistance();
}

float CPhysicalVehicleMoveToPoint::ChooseSpeedFromTurn(float dt) {
    return MAX_SPEED;
}

float CPhysicalVehicleMoveToPoint::ChooseLowestSpeed(float fDeltaTime) {
    const float fDistance = ChooseSpeedFromDistance(fDeltaTime), fTurn = ChooseSpeedFromTurn(fDeltaTime);
    return fTurn > fDistance && _State != MTP_TURN_IN_PLACE ? fDistance : fTurn;
}

void CPhysicalVehicleMoveToPoint::GetDist() {
    if (_bFollowPath) {
        GetPathDistance();
        return;
    }
    const ZeroVector3 kWay = _vDest - _pPhysicalVehicle->GetBody()->getPosition().zero3();
    _fDist = Zero_sqrt(kWay.x * kWay.x + kWay.z * kWay.z);
}

ZeroVector3 CPhysicalVehicleMoveToPoint::GetFront() {
    return _pPhysicalVehicle->GetBody()->getTransform().m_rotation.m_col0.zero3().GetScale(_bBackup ? -1.0f : 1.0f);
}

ZeroVector3 CPhysicalVehicleMoveToPoint::GetRight() {
    return _pPhysicalVehicle->GetBody()->getTransform().m_rotation.m_col2.zero3().GetScale(_bBackup ? -1.0f : 1.0f);
}

// To the goal from where it looks; negative to the right
void CPhysicalVehicleMoveToPoint::GetTurnAngle() {
    const auto Flat = [](const ZeroVector3 &v) { return ZeroVector3(v.x, 0.0f, v.z).GetNormalize(); };
    const ZeroVector3 kDest = Flat(_vDest - _pPhysicalVehicle->GetBody()->getPosition().zero3());
    _fTurn = Zero_acos(std::clamp(Flat(GetFront()).Dot(kDest), -1.0f, 1.0f));
    if (Flat(GetRight()).Dot(kDest) > 0.0f)
        _fTurn *= -1.0f;
}

// Where the car is along the path: the closest point of all the pieces it is beside
void CPhysicalVehicleMoveToPoint::ProjectMeOnPath() {
    const ZeroVector3 kBody = _pPhysicalVehicle->GetBody()->getPosition().zero3();
    const ZeroVector3 kMyPos(kBody.x, DRIVE_HEIGHT, kBody.z);
    float fMinDistSq = 10000.0f;
    ZeroVector3 kMinProj;
    ZeroList<ZeroVector3>::Iterator itMin1, itMin2;
    for (auto it1 = _itCurrNode, it2 = _itNextNode; it2; ++it1, ++it2) {
        const ZeroVector3 &kCurr = *it1, &kNext = *it2;
        const ZeroVector3 kSegment = kNext - kCurr, kNorm = kSegment.GetNormalize();
        const ZeroVector3 kProj = kCurr + kNorm.GetScale(kNorm.Dot(kMyPos - kCurr));
        const float fReach = kSegment.GetLength() + PROJECT_FUDGE_FACTOR;
        const float fDistSq = (kMyPos - kProj).GetLengthSq();
        if ((kCurr - kProj).GetLengthSq() < fReach * fReach && (kNext - kProj).GetLengthSq() < fReach * fReach &&
                fDistSq < fMinDistSq) {
            fMinDistSq = fDistSq;
            kMinProj = kProj;
            itMin1 = it1;
            itMin2 = it2;
        }
    }
    if (itMin1) {
        _vMyPosOnPath = kMinProj;
        _itCurrNode = itMin1;
        _itNextNode = itMin2;
    }
}

void CPhysicalVehicleMoveToPoint::GetPathDistance() {
    _fDist = 0.0f;
    for (auto it1 = _itCurrNode, it2 = _itNextNode; it2; ++it1, ++it2) {
        const ZeroVector3 &kFrom = it1 == _itCurrNode ? _vMyPosOnPath : *it1;
        _fDist += (*it2 - kFrom).GetLength();
    }
}

void CPhysicalVehicleMoveToPoint::Parametrize() {
    if (_itNextNode) {
        ProjectMeOnPath();
        _vLookAhead = GetLookAhead(MIN_LOOK_AHEAD);
    } else if (_itCurrNode) {
        _vLookAhead = *_itCurrNode;
    }
    GetPathDistance();
    _vDest = _vLookAhead;
}

// The point of the path fDist further on, or its end
ZeroVector3 CPhysicalVehicleMoveToPoint::GetLookAhead(float fDist) {
    if (!_itNextNode)
        return _vMyPosOnPath;  // (the original reads address 0: nobody asks without a path)
    auto itCurr = _itCurrNode, itNext = _itNextNode;
    ZeroVector3 kSegment = *itNext - _vMyPosOnPath;
    float fSegLength = kSegment.GetLength();
    while (fSegLength < fDist) {
        ++itNext;
        if (!itNext) {
            fDist = fSegLength;
            break;
        }
        ++itCurr;
        fDist -= fSegLength;
        kSegment = *itNext - *itCurr;
        fSegLength = kSegment.GetLength();
    }
    return (itCurr == _itCurrNode ? _vMyPosOnPath : *itCurr) + kSegment.GetNormalize().GetScale(fDist);
}

int CPhysicalVehicleMoveToPoint::GetAvoidancePoints(ZeroVector3 *paPoints, int maxPoints) {
    maxPoints = std::min(maxPoints, 9);
    for (int i = 0; i < maxPoints; i++)
        paPoints[i] = GetLookAhead(static_cast<float>(i) * 4.0f);
    return maxPoints;
}

void CPhysicalVehicleMoveToPoint::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteVector3(_vDest);
        pStream->WriteBits(static_cast<unsigned char>(_vPathList.GetCount()), 8);
        for (auto *pNode = _vPathList.GetFirst(); pNode; pNode = pNode->next)
            pStream->WriteVector3(pNode->info);
        for (auto *it : {&_itCurrNode, &_itNextNode})
            pStream->WriteBits(it->list && it->ptr ? it->GetIndex() & 0xff : 0, 8);
        pStream->WriteBit(_bPathfind);
        pStream->WriteBit(_bFollowPath);
        pStream->WriteBits(static_cast<unsigned char>(_State), 8);
        pStream->WriteVector3(_vMyPosOnPath);
    } else if (pass == LSP_LOAD) {
        _vDest = pStream->ReadVector3();
        for (uint32_t nNodes = pStream->ReadBits(8); nNodes; nNodes--)
            _vPathList.Append(pStream->ReadVector3());
        for (auto *it : {&_itCurrNode, &_itNextNode}) {
            *it = _vPathList.GetHead();
            for (uint32_t i = pStream->ReadBits(8); i && *it; i--)
                ++*it;
        }
        _bPathfind = pStream->ReadBit();
        _bFollowPath = pStream->ReadBit();
        // As in the original: only 8 bits of the state's number come back, which is none of the states. It drives on
        // and finds its state again.
        _State = static_cast<TDrivingState>(pStream->ReadBits(8));
        _vMyPosOnPath = pStream->ReadVector3();
    }
}

}  // namespace fswth

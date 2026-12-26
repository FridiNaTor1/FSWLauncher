#include "fswth/ai/actors/CAIVehicle.h"

#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAIVehiclePathAction.h"
#include "fswth/ai/actions/CAIVehiclePointFireAction.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CAIVehicle::CAIVehicle(const char *sLabel) : CAIActor(sLabel) {
    // Unset in the original until Setup
    _pVehicle = nullptr;
    _bIsDead = false;
    _OffensiveHitPoints = 0;
    _DefensiveHitPoints = 0;
}

CAIVehicle::CAIVehicle(CRC Label) : CAIActor(Label) {
    // Unset in the original until Setup
    _pVehicle = nullptr;
    _bIsDead = false;
    _OffensiveHitPoints = 0;
    _DefensiveHitPoints = 0;
}

CAIVehicle::~CAIVehicle() {

}

bool CAIVehicle::Setup(CVehicle *pVehicle, unsigned short TeamNum) {
    CAIActor::Setup(TeamNum);
    _pVehicle = pVehicle;
    _bIsDead = false;
    _ThreatTracker._bEqualUnknowns = true;
    _OffensiveHitPoints = 0;
    _DefensiveHitPoints = 0;
    return true;
}

void CAIVehicle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CAIActor::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteBit(_bIsDead);
    else if (pass == LSP_LOAD)
        _bIsDead = pStream->ReadBit();
}

void CAIVehicle::Kill() {
    HUDFacade::CoreIncapacitated(_pCore, false);
    GetVehicle()->Kill();
    _ThreatTracker._Threats.RemoveAll();
    _bIsDead = true;
    KillActions(true, nullptr, true, false, AER_ABORTED);
    KillActions(true, nullptr, true, false, AER_ABORTED);
    CAIActor::Update(0.0f);
    _bActive = false;
}

ZeroVector3 CAIVehicle::GetGroundPos() {
    const ZeroVector4 &pos = _pVehicle->_LocalMtx.posit___;
    return ZeroVector3(pos.x, pos.y, pos.z);
}

void CAIVehicle::TweakShootPos(ZeroVector3 &ioTarget, CAIActor *pShooter) {
    ioTarget.y = GetWorldPos().y;
}

bool CAIVehicle::IsFiring() {
    const CWeapon *const pWeapon = _pVehicle->_pWeapons[1];
    return pWeapon && pWeapon->_BurstTime > 0.0f;
}

void CAIVehicle::Update(float dt) {
    if (_bIsDead)
        SetHidden(true);
    else
        CAIActor::Update(dt);
}

bool CAIVehicle::PointReachable(ZeroVector3 &Point, ZeroVector3 &From, float allowedEdgeDistance) {
    CAICell *const pCell = CAICellmap::Get().GetCell(Point, nullptr, 2.0f);
    if (!pCell)
        return false;
    float dToEdge;
    return !CAICellmap::Get().GetEdgeDataNearPoint(Point, nullptr, pCell, nullptr, nullptr, nullptr, &dToEdge, nullptr,
                   nullptr, nullptr, nullptr) ||
            allowedEdgeDistance <= dToEdge;
}

ZeroVector3 CAIVehicle::FindTarget(ZeroVector3 &Target, float Distance) {
    // Turns around the target until a place is 3 m away from every edge: first towards the vehicle, then all around,
    // each round one metre further out
    const ZeroVector4 &pos = _pVehicle->_LocalMtx.posit___;
    const auto Free = [&](const ZeroVector3 &dest) {
        CAICell *const pCell = CAICellmap::Get().GetCell(dest, nullptr, 2.0f);
        float dToEdge;
        return pCell &&
                (!CAICellmap::Get().GetEdgeDataNearPoint(dest, nullptr, pCell, nullptr, nullptr, nullptr, &dToEdge,
                         nullptr, nullptr, nullptr, nullptr) ||
                        3.0f <= dToEdge);
    };
    for (float extraD = 0.0f; extraD < 5.0f; extraD += 1.0f) {
        const float x = pos.x - Target.x, y = pos.y - Target.y, z = pos.z - Target.z;
        const float length = Zero_sqrt(z * z + y * y + x * x);
        const float scale = length == 0.0f ? 0.0f : 1.0f / length;
        const float distance = extraD + Distance;
        const float dx = scale * x * distance, dy = y * scale * distance, dz = z * scale * distance;
        const auto Place = [&](float a) {
            const float s = Zero_sin(a), c = Zero_cos(a);
            return ZeroVector3(Target.x + (s * dz + c * dx), Target.y + dy, Target.z + (c * dz - s * dx));
        };
        for (float a = -0.7853982f; a < 0.7853982f; a += 0.05f) {
            const ZeroVector3 dest = Place(a);
            if (Free(dest))
                return dest;
        }
        for (float a = 0.0f; a < 6.2831855f; a += 0.05f) {
            const ZeroVector3 dest = Place(a);
            if (Free(dest))
                return dest;
        }
    }
    return Target;
}

ZeroVector3 CAIVehicle::GetEyePos(bool bApplyShifting, const bool bDontChangeAnything) {
    const ZeroVector4 &pos = _pVehicle->_WorldMtx.posit___;
    return ZeroVector3(pos.x, pos.y + 2.0f, pos.z);
}

bool CAIVehicle::HaveLOS(ZeroVector3 &point, ZeroVector3 *pSourcePos, bool bFat, bool bApplyShifting,
        bool bCheckSmoke) {
    const ZeroVector3 source = pSourcePos ? *pSourcePos : GetEyePos(false, false);
    return !CHavokUtils::IsBlocked(source, point, HK_LAYER_RAYCAST_DEFAULT);
}

bool CAIVehicle::TakesFireFrom(CAIActor &Actor, TBulletType bulletType) {
    return Actor.IsHostileTo(*this);
}

bool CAIVehicle::PointIsForward(const ZeroVector3 &point, float dotArc, bool bIncludeScanning, bool bGunOnly,
        ZeroVector3 *pRefVec) {
    const ZeroVector3 pos = GetWorldPos();
    const ZeroVector3 toTarget = Normalize(ZeroVector3(point.x - pos.x, 0.0f, point.z - pos.z));
    ZeroVector3 facing;
    if (pRefVec) {
        facing = *pRefVec;
    } else if (bIncludeScanning && !_bVirtual) {
        facing = _pVehicle->GetScanVector();
    } else {
        const ZeroVector4 &front = _pVehicle->_WorldMtx.front___;
        facing = ZeroVector3(front.x, front.y, front.z);
    }
    return dotArc <= facing.z * toTarget.z + facing.y * toTarget.y + facing.x * toTarget.x;
}

CAIVehiclePointFireAction *CAIVehicle::GetVehicleFireActionPtr() {
    for (auto &queue : _ActionQueues)
        for (auto it = queue.GetHead(); it.ptr; it.ptr = it.ptr->next) {
            CAIAction *const pAction = it.ptr->info.GetPtr();
            if (pAction && pAction->GetVehicleFirePtr() && !pAction->_bFinished)
                return pAction->GetVehicleFirePtr();
        }
    return nullptr;
}

CAIVehiclePathAction *CAIVehicle::GetVehiclePathActionPtr() {
    for (auto &queue : _ActionQueues)
        for (auto it = queue.GetHead(); it.ptr; it.ptr = it.ptr->next) {
            CAIAction *const pAction = it.ptr->info.GetPtr();
            if (pAction && pAction->GetVehiclePathPtr() && !pAction->_bFinished)
                return pAction->GetVehiclePathPtr();
        }
    return nullptr;
}

bool CAIVehicle::Threat(CAIThreat &ioThreat) {
    return true;
}

CAIVehicle *CAIVehicle::GetVehiclePtr() {
    return this;
}

ZeroVector3 CAIVehicle::GetWorldPos() {
    const ZeroVector4 &pos = _pVehicle->_WorldMtx.posit___;
    return ZeroVector3(pos.x, pos.y, pos.z);
}

void CAIVehicle::ResetOffensiveHitPoints() {
    _OffensiveHitPoints = 0;  // inlined
}

int CAIVehicle::AddOffensiveHitPoints(int points) {
    return _OffensiveHitPoints += points;  // inlined
}

int CAIVehicle::GetOffensiveHitPoints() {
    return _OffensiveHitPoints;  // inlined
}

void CAIVehicle::ResetDefensiveHitPoints() {
    _DefensiveHitPoints = 0;  // inlined
}

void CAIVehicle::SetDefensiveHitPoints(int value) {
    _DefensiveHitPoints = value;  // inlined
}

int CAIVehicle::GetDefensiveHitPoints() {
    return _DefensiveHitPoints;  // inlined
}

void CAIVehicle::ShowCell(bool) {
    UNPORTED("CAIVehicle::ShowCell");  // inlined
}

ZeroVector3 CAIVehicle::GetFacing() {
    // inlined
    const ZeroVector4 &front = _pVehicle->_WorldMtx.front___;
    return ZeroVector3(front.x, front.y, front.z);
}

ZeroVector3 CAIVehicle::GetTargetPos(ZeroVector3 *pFrom) {
    return GetEyePos(false, false);
}

CAIThreatTracker &CAIVehicle::GetThreatTracker() {
    return _ThreatTracker;
}

ZeroVector3 CAIVehicle::GetFeetPos() {
    const ZeroVector4 &pos = _pVehicle->_LocalMtx.posit___;
    return ZeroVector3(pos.x, pos.y, pos.z);
}

float CAIVehicle::GetFOVDistance() {
    return 10000.0f;
}

const char *CAIVehicle::GetDebugName() const {
    return "CAIVehicle";
}

CWeapon *CAIVehicle::GetWeapon() {
    return _pVehicle->_pWeapons[0];
}

bool CAIVehicle::IsKOd() {
    return _bIsDead;
}

bool CAIVehicle::IsDead() {
    return _bIsDead;
}

CVehicle *CAIVehicle::GetVehicle() {
    return _pVehicle;
}

}  // namespace fswth

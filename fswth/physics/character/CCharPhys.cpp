#include "fswth/physics/character/CCharPhys.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/physics/CPhysWorld.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

bool g_bForceUpdateCharacters;

CCollisionBone::CCollisionBone() : locObj{nullptr, nullptr}, cylinderRadius(0.0f) {
}

CPhysicalCharacter::CPhysicalCharacter(CHuman *pOwner, float cylinderRadius, ZeroVector3, float mass)
    : _pOwner(pOwner), _mass(mass), _ooMass(1.0f / mass), _cylinderRadius(cylinderRadius) {
    Reset();
    CPhysicsManager::Get()._pPhysWorld->_CCList.Append(this);
}

CPhysicalCharacter::~CPhysicalCharacter() {
    CPhysicsManager::Get()._pPhysWorld->_CCList.Remove(this);
}

void CPhysicalCharacter::Reset() {
    _linearMomentum = _velocity = _position = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bIsOnGround = false;
    _bIsProne = false;
    _nFramesInAir = 0;
    _lastFramePosition = ZeroVector3(100.0f, 0.0f, 0.0f);
    _bActive = true;
}

// The four corners of a moving cell's front, which stands in the way before the thing itself does
static bool IsAtFront(const ZeroVector3 &corner, const ZeroMatrix &kMatrix) {
    const ZeroVector3 d(corner.x - kMatrix.posit___.x, corner.y - kMatrix.posit___.y, corner.z - kMatrix.posit___.z);
    const auto &front = kMatrix.front___;
    const auto &right = kMatrix.right___;
    return d.y * front.y + d.z * front.z + d.x * front.x > 0.5f &&
            Zero_abs(d.y * right.y + d.z * right.z + d.x * right.x) < 0.3f;
}

static constexpr int FRONT_CORNERS = 4;

template <typename F>
static void ForFrontCorners(CAIDynamicCell *pCell, F f) {
    const ZeroMatrix &kMatrix = pCell->GetObject()->GetWorldMatrixFast();
    for (int i = 0; i < pCell->GetEdgeCount(); i++) {
        CAICellEdge *pEdge = pCell->GetEdge(static_cast<unsigned char>(i));
        if (IsAtFront(pEdge->_v1, kMatrix))
            f(pEdge->_v1, kMatrix);
        if (IsAtFront(pEdge->_v2, kMatrix))
            f(pEdge->_v2, kMatrix);
    }
}

void CPhysicalCharacter::Evolve(float t) {
    _pOwner->Update(t);
    if (!_pOwner->_bPhysical)
        return;
    _position = _pOwner->_CurPos;
    if (_bActive) {
        ZeroList<CAIDynamicCell *> &kMoving = CAIManager::Get()._movingDynamicCells;
        if (kMoving.GetCount())
            g_bForceUpdateCharacters = true;
        ZeroVector3 kPos = _position;
        if (!_bIsOnGround) {
            _linearMomentum.y += _mass * -10.0f * t;
            _velocity = ZeroVector3(_linearMomentum.x * _ooMass, _linearMomentum.y * _ooMass, _linearMomentum.z * _ooMass);
            float fFall = _velocity.y * t;
            if (fFall < -0.5f)
                fFall = -0.5f;
            kPos.y += fFall;
        } else {
            _linearMomentum.y = 0.0f;
        }
        if (!g_bForceUpdateCharacters && ZeroTime::GetSimTime().GetTimeMs() > 5000 && !_bIsProne &&
                Magnitude(_lastFramePosition - _position) < 0.001f) {
            _lastFramePosition = _position;
            return;
        }
        if (_pOwner->_pAnim->_Mode != CHuman::MODE_TRANSITION)
            _bIsProne = false;

        const ZeroVector3 kFrom(kPos.x, kPos.y + 0.6f, kPos.z), kTo(kPos.x, kPos.y - 0.5f, kPos.z);
        CHavokUtils::CCastResult kHit(CHavokUtils::CCastResult::TYPE_STATIC);
        bool bGround = CHavokUtils::CastRay(kFrom, kTo, kHit, HK_LAYER_RAYCAST_STATICONLY, 0);
        if (!bGround) {
            kHit = CHavokUtils::CCastResult(CHavokUtils::CCastResult::TYPE_STATIC);
            bGround = CHavokUtils::CastRay(kFrom, kTo, kHit, HK_LAYER_RAYCAST_DEFAULT, 0);
        }
        if (bGround) {
            kPos.y = (kHit._kPoint.y - kPos.y) + kPos.y;
            _bIsOnGround = true;
        }
        if (!g_bForceUpdateCharacters && Magnitude(_lastFramePosition - kPos) < 0.001f)
            return;

        const float fRadius = _cylinderRadius;
        CAICellmap &kMap = CAICellmap::Get();
        ZeroVector3 kFree;
        if (kMoving.GetCount()) {
            // What moves reaches two metres ahead for as long as the question takes
            ZeroList<ZeroVector3> kCorners;
            for (auto *pNode = kMoving.first; pNode; pNode = pNode->next) {
                if (!pNode->info->GetObject())
                    continue;
                ZeroVector3 akCorner[FRONT_CORNERS];
                int nCorners = 0;
                ForFrontCorners(pNode->info, [&](const ZeroVector3 &kCorner, const ZeroMatrix &) {
                    if (nCorners < FRONT_CORNERS)
                        akCorner[nCorners] = kCorner;
                    nCorners++;
                });
                if (nCorners != FRONT_CORNERS)
                    continue;
                for (const ZeroVector3 &kCorner : akCorner)
                    kCorners.Append(kCorner);
                ForFrontCorners(pNode->info, [](ZeroVector3 &kCorner, const ZeroMatrix &kMatrix) {
                    const auto &front = kMatrix.front___;
                    kCorner = ZeroVector3(front.x * 2.0f + kCorner.x, front.y * 2.0f + kCorner.y, front.z * 2.0f + kCorner.z);
                });
            }
            ZeroList<ZeroVector3> kConstraints;
            if (kMap.FreeCircleFromDynamicCellList(this, kPos, fRadius, kFree, kMoving, &kConstraints)) {
                kPos.x = kFree.x;
                kPos.z = kFree.z;
            }
            for (auto *pNode = kMoving.first; pNode; pNode = pNode->next) {
                if (!pNode->info->GetObject())
                    continue;
                int nCorners = 0;
                ForFrontCorners(pNode->info, [&nCorners](const ZeroVector3 &, const ZeroMatrix &) { nCorners++; });
                if (nCorners != FRONT_CORNERS)
                    continue;
                ForFrontCorners(pNode->info, [&kCorners](ZeroVector3 &kCorner, const ZeroMatrix &) {
                    if (kCorners.first) {
                        kCorner = kCorners.first->info;
                        kCorners.Remove(kCorners.first);
                    }
                });
            }
        }
        CAISoldier *pSoldier = _pOwner->_pAISoldier;
        CAICell *pCell = pSoldier->_pCell;
        ZeroList<ZeroVector3> kWalls;
        if (kMap.FreeCircleFromClosedEdges(kPos, fRadius, kFree, pCell, &kWalls, false, pSoldier->_pCore, false)) {
            kPos.x = kFree.x;
            kPos.z = kFree.z;
        }
        // The head, when it leans out of the circle: the walls that the feet have met still count
        const auto &kWorldHead = _pOwner->_pCtHead->GetWorldMatrixFast().posit___;
        const ZeroVector3 kHead(kWorldHead.x, kWorldHead.y, kWorldHead.z);
        const float fHeadX = kHead.x - kPos.x, fHeadZ = kHead.z - kPos.z;
        if (Zero_sqrt(fHeadX * fHeadX + fHeadZ * fHeadZ) > fRadius) {
            if (kMap.FreeCircleFromClosedEdges(kHead, fRadius * 0.5f, kFree, pCell, &kWalls, false, pSoldier->_pCore, false)) {
                kPos.x = (kFree.x - kHead.x) + kPos.x;
                kPos.z = (kFree.z - kHead.z) + kPos.z;
            }
        }
        if (!bGround && _nFramesInAir++ >= 3) {
            _bIsOnGround = false;
            _nFramesInAir = 0;
        }
        _position = _lastFramePosition = kPos;
    }
    const ZeroVector3 &kCurrent = _pOwner->_CurPos;
    if (_position.x != kCurrent.x || _position.y != kCurrent.y || _position.z != kCurrent.z) {
        _pOwner->SetCurrPosition(_position);
        _pOwner->UpdateWorldMatrix(true);
    }
}

// The bones are balls about their first joints, as in the original, which passes the same end twice
bool CPhysicalCharacter::TraceLine(ZeroVector3 p0, ZeroVector3 p1, ZeroVector3 &ip, float &t, CCollisionBone **hitBone) const {
    CCollisionBone *pBones = _pOwner->_collBones;
    ZeroVector3 onBone, onLine;
    ZeroRayRayDistance(pBones[0].GetStart(), pBones[0].GetStart(), p0, p1, onBone, onLine);
    if (!(Magnitude(onBone - onLine) < _cylinderRadius))
        return false;
    bool bHit = false;
    float bestT = 3.4028235e+38f;
    for (int i = 1; i < 11; i++) {
        const ZeroVector3 &kBone = pBones[i].GetStart();
        ZeroRayRayDistance(kBone, kBone, p0, p1, onBone, onLine);
        if (!(Magnitude(onBone - onLine) < pBones[i].cylinderRadius))
            continue;
        const ZeroVector3 kLine = p1 - p0;
        const float lt = Magnitude(onBone - p0) / Magnitude(kLine);
        if (!(lt < bestT))
            continue;
        bestT = lt;
        ip = ZeroVector3(kLine.x * lt + p0.x, kLine.y * lt + p0.y, kLine.z * lt + p0.z);
        t = lt;
        bHit = true;
        if (hitBone)
            *hitBone = &pBones[i];
    }
    return bHit;
}

void CPhysicalCharacter::Save(CBitStream *pStream) {
    pStream->WriteI32(static_cast<uint32_t>(_nFramesInAir));
    pStream->WriteBit(_bIsOnGround);
    pStream->WriteBit(_bActive);
    pStream->WriteBit(_bIsProne);
    pStream->WriteVector3(_lastFramePosition);
    pStream->WriteVector3(_velocity);
    pStream->WriteVector3(_position);
    pStream->WriteVector3(_linearMomentum);
}

void CPhysicalCharacter::Load(CBitStream *pStream) {
    _nFramesInAir = static_cast<int>(pStream->ReadI32());
    _bIsOnGround = pStream->ReadBit();
    _bActive = pStream->ReadBit();
    _bIsProne = pStream->ReadBit();
    _lastFramePosition = pStream->ReadVector3();
    _velocity = pStream->ReadVector3();
    _position = pStream->ReadVector3();
    _linearMomentum = pStream->ReadVector3();
}

CPhysicalCharacter::CPhysicalCharacter() : _pOwner(nullptr), _mass(0.0f), _ooMass(0.0f), _cylinderRadius(0.0f) {
    Reset();  // inlined
}

CHuman *CPhysicalCharacter::GetOwner() const {
    return _pOwner;  // inlined
}

void CPhysicalCharacter::Activate() {
    _bActive = true;  // inlined
}

void CPhysicalCharacter::DeActivate() {
    _bActive = false;  // inlined
}

bool CPhysicalCharacter::IsActive() const {
    return _bActive;  // inlined
}

float CPhysicalCharacter::GetRadius() const {
    return _cylinderRadius;  // inlined
}

void CPhysicalCharacter::SetPosition(const ZeroVector3 &value) {
    _position = value;  // inlined
}

const ZeroVector3 &CPhysicalCharacter::GetPosition() const {
    return _position;  // inlined
}

const ZeroVector3 &CCollisionBone::GetStart() const {
    return static_cast<const ZeroVector3 &>(locObj[0]->GetWorldMatrixFast().posit___);  // inlined
}

const ZeroVector3 &CCollisionBone::GetEnd() const {
    return static_cast<const ZeroVector3 &>(locObj[1]->GetWorldMatrixFast().posit___);  // inlined
}

}  // namespace fswth

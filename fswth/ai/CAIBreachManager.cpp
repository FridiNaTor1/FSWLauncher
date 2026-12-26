#include "fswth/ai/CAIBreachManager.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/actions/CAISoldierGrenadeAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

static const float BREACH_KILLTIME = 0.25f;

static CAISoldier *SoldierOf(const CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

static CAIRoom *RoomOf(CAISoldier *pSoldier) {
    return CAIRoomManager::Get().FindRoom(pSoldier->GetFeetPos());
}

void CAIBreachManager::Update(float dt) {
    for (auto it = _Breaches.GetHead(); it;) {
        if ((*it).Update(dt))
            it = _Breaches.Remove(it);
        else
            ++it;
    }
}

void CAIBreachManager::CheckForBreach(CAISoldier *pSoldier, bool bMoving, bool bGrenade) {
    CAICell *const pCell = CAICellmap::Get().GetCell(pSoldier->GetFeetPos(), nullptr, 2.0f);
    if (!pCell || pSoldier->_RulesHelper._bBreaching)
        return;
    CAIRoom *pPortalRoom = nullptr, *pOtherRoom = nullptr;
    if (bMoving && pCell->IsPortal()) {
        // On a door sill: the room he looks into. A sill outdoors has no room (the original doesn't check).
        pPortalRoom = CAIRoomManager::Get().FindRoom(pCell);
        for (auto *n = pPortalRoom ? pPortalRoom->_Cells.GetFirst() : nullptr; n; n = n->next) {
            for (unsigned char i = 0; i < n->info->GetEdgeCount(); i++) {
                CAICellEdge *const pEdge = n->info->GetEdge(i);
                if (!pEdge->_pOtherCell || pEdge->IsClosed())
                    continue;
                ZeroVector3 vFacing;
                pSoldier->GetCurrFacing(&vFacing);
                const ZeroVector3 vNormal = pEdge->GetNormal();
                if (vNormal.y * vFacing.y + vNormal.z * vFacing.z + vFacing.x * vNormal.x < 0.0f) {
                    pOtherRoom = CAIRoomManager::Get().FindOtherRoom(pEdge);
                    break;
                }
            }
        }
    }
    if (bGrenade) {
        CAISoldierGrenadeAction *const pGrenade = pSoldier->GetSoldierGrenadePtr();
        if (!pGrenade || !pGrenade->_bGrenadeOut)
            return;
        CAICellEdge *pCurEdge = nullptr, *pPortalEdge = nullptr;
        if (!CAICellmap::Get().GetEdgeDataNearPoint(pSoldier->GetFeetPos(), nullptr, nullptr, nullptr, nullptr,
                    &pPortalEdge, nullptr, &pCurEdge, nullptr, nullptr, nullptr) ||
                !pCurEdge)
            return;
        if (!pCurEdge->IsPortal())
            pCurEdge = pPortalEdge;
        if (!pCurEdge || !pCurEdge->IsPortal())
            return;
        // Across the sill
        CAICellEdge *const pFarEdge =
                pCurEdge->_pOtherCell->GetEdge(static_cast<unsigned char>((pCurEdge->_OtherEdgeIndex + 2) % 4));
        pPortalRoom = CAIRoomManager::Get().FindRoom(pFarEdge);
        pOtherRoom = CAIRoomManager::Get().FindOtherRoom(pFarEdge);
    }
    if (pOtherRoom && pPortalRoom)
        StartBreach(pSoldier, pPortalRoom, pOtherRoom, false);
}

CAIBreach *CAIBreachManager::StartBreach(CAISoldier *pAttacker, CAIRoom *pStartRoom, CAIRoom *pEndRoom, bool bHold) {
    if (CAIBreach *const pBreach = FindBreach(pEndRoom)) {
        pBreach->AddAttacker(pAttacker->_pCore);
        pBreach->_bHold = false;
        return pBreach;
    }
    CAIBreach kBreach(pEndRoom);
    kBreach._pEntryPortal = CAIRoomManager::Get().FindPortal(pStartRoom, pEndRoom);
    if (pAttacker)
        kBreach.AddAttacker(pAttacker->_pCore);
    kBreach._pFromRoom = pStartRoom;
    kBreach._bHold = bHold;
    if (bHold)
        kBreach._pBreacherCore = pAttacker->_pCore;
    kBreach.ScanForDefenders(pAttacker);
    _Breaches.Append(kBreach);
    return FindBreach(pEndRoom);
}

void CAIBreachManager::ResolveGrenade(const ZeroVector3 &vExplosionPos) {
    CAIRoom *const pRoom = CAIRoomManager::Get().FindRoom(vExplosionPos);
    if (CAIBreach *const pBreach = pRoom ? FindBreach(pRoom) : nullptr)
        pBreach->ResolveGrenade();
}

CAIBreach *CAIBreachManager::FindBreach(CAIRoom *pRoom) {
    for (auto *n = _Breaches.GetFirst(); n; n = n->next)
        if (n->info._pRoom == pRoom)
            return &n->info;
    return nullptr;
}

CAIBreach::CAIBreach(const CAIBreach &kCopyFrom) = default;

CAIBreachPosition *CAIBreach::FindPosition(CAICellEdge *pEdge, int iIndex) {
    for (auto *n = _Positions.GetFirst(); n; n = n->next)
        if (n->info._pPosition == pEdge && n->info._Index == iIndex)
            return &n->info;
    return nullptr;
}

bool CAIBreach::RegisterDefender(CAISoldier *pSoldier, const ZeroVector3 &vDefendPos, bool bFuture) {
    ZeroList<CAICellEdge *> kPositions;
    _pRoom->GetWindowsAndPortals(kPositions);
    float fClosest = 1.0e20f;
    CAICellEdge *pClosest = nullptr;
    for (auto *n = kPositions.GetFirst(); n; n = n->next) {
        ZeroVector3 ip;
        ZeroPointRayDistance({vDefendPos.x, n->info->GetPlane(), vDefendPos.z}, n->info->_v1, n->info->_v2, ip);
        const float dx = ip.x - vDefendPos.x, dz = ip.z - vDefendPos.z;
        const float d = Zero_sqrt(dx * dx + dz * dz);
        if (d < fClosest && d < 2.0f) {
            fClosest = d;
            pClosest = n->info;
        }
    }
    CAIRoomPosition *const pRoomPosition = pClosest ? _pRoom->FindPosition(pClosest) : nullptr;
    if (!pRoomPosition)
        return false;
    fClosest = 1.0e20f;
    int iClosest = -1, i = 0;
    for (auto *n = pRoomPosition->_Pos.GetFirst(); n; n = n->next, i++) {
        const CAIBreachPosition *const pTaken = FindPosition(pClosest, i);
        CAISoldier *const pTaker = pTaken ? SoldierOf(pTaken->_pSoldierCore) : nullptr;
        if (pTaker && pTaker != pSoldier && !pTaker->IsHostileTo(*pSoldier))
            continue;
        const ZeroVector3 v = n->info - vDefendPos;
        const float d = Zero_sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (d < fClosest) {
            fClosest = d;
            iClosest = i;
        }
    }
    SetDefender(pSoldier->_pCore, pClosest, iClosest, false, bFuture);
    pSoldier->_RulesHelper._bBreaching = false;
    return true;
}

void CAIBreach::ScanForDefenders(CAISoldier *pAttacker) {
    ZeroList<CCore *> kActors;
    CAIManager::Get().GetHumanTargetList(kActors);
    CAIManager::Get().GetVehicleTargetList(kActors);
    for (auto *n = kActors.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (!pSoldier || (pAttacker && !pSoldier->IsHostileTo(*pAttacker)) || !pSoldier->_pCell ||
                CAIRoomManager::Get().FindRoom(pSoldier->_pCell) != _pRoom)
            continue;
        if (pSoldier->_pSoldier->IsMoving())
            SetDefender(n->info, nullptr, 0, false, false);
        else
            RegisterDefender(pSoldier, pSoldier->GetFeetPos(), false);
    }
}

bool CAIBreach::Update(float dt) {
    for (auto it = _Attackers.GetHead(); it;) {
        if (SoldierOf(*it))
            ++it;
        else
            it = _Attackers.Remove(it);
    }
    for (auto it = _Defenders.GetHead(); it;) {
        if (SoldierOf(*it)) {
            ++it;
        } else {
            SetDefender(*it, nullptr, 0, true, false);
            it = _Defenders.Remove(it);
        }
    }
    if (_Defenders.GetCount() == 0 && _Attackers.GetCount() == 0 && !_bHold)
        return true;
    if (_Attackers.GetCount() == 0)
        _pBreacherCore = nullptr;
    if (!_pOwnerCore || (_Attackers.GetCount() > 0 && OwnsRoom(SoldierOf(_Attackers.GetFirst()->info)))) {
        // Nobody holds the room, or the attackers do: whoever stands still in it becomes a defender.
        for (auto it = _Attackers.GetHead(); it;) {
            CAISoldier *const pSoldier = SoldierOf(*it);
            if (pSoldier && !pSoldier->_pSoldier->IsMoving() && RoomOf(pSoldier) == _pRoom &&
                    RegisterDefender(pSoldier, pSoldier->GetFeetPos(), false))
                it = _Attackers.Remove(it);
            else
                ++it;
        }
        return false;
    }
    _KillTime -= dt;
    if (_KillTime > 0.0f)
        return false;
    if (_Attackers.GetCount() > 0) {
        CCore *const pAttackerCore = _Attackers.GetFirst()->info;
        CAISoldier *const pAttacker = SoldierOf(pAttackerCore);
        // A defender at the door they come through gets the first of them.
        for (auto *n = _Positions.GetFirst(); n; n = n->next) {
            if (!_Defenders.Find(n->info._pSoldierCore) || n->info._pPosition != _pEntryPortal)
                continue;
            if (_pRoom->ContainsPoint(pAttacker->GetFeetPos()) ||
                    (_pFromRoom && _pFromRoom->ContainsPoint(pAttacker->GetFeetPos()))) {
                // The original names the victim himself as the shooter.
                pAttacker->SetDamageState(CRulesManager::Get().ChooseWound(pAttacker, SoldierOf(n->info._pSoldierCore)),
                        pAttackerCore, false, DAMAGE_ST_BULLET);
                _Attackers.RemoveFirst();
                _KillTime = BREACH_KILLTIME;
                return false;
            }
        }
        if (_pRoom->ContainsPoint(pAttacker->GetFeetPos())) {
            for (auto *n = _Defenders.GetFirst(); n; n = n->next) {
                CAISoldier *const pDefender = SoldierOf(n->info);
                CWeapon *const pWeapon = pAttacker->GetWeapon();
                if (!pDefender || !pWeapon)
                    continue;
                const ZeroVector3 vGunPos = pWeapon->GetMuzzlePos();
                if (pAttacker->HaveLOS(pDefender->GetWorldPos(), &vGunPos, false, false, false, false)) {
                    pDefender->SetDamageState(CRulesManager::Get().ChooseWound(pDefender, pAttacker), pAttackerCore,
                            false, DAMAGE_ST_BULLET);
                    _Defenders.Remove(n);
                    _KillTime = BREACH_KILLTIME;
                    break;
                }
            }
        }
    }
    for (auto it = _Defenders.GetHead(); it;) {
        CAISoldier *const pSoldier = SoldierOf(*it);
        if (pSoldier && RoomOf(pSoldier) == _pRoom) {
            ++it;
        } else {
            SetDefender(*it, nullptr, 0, true, false);
            it = _Defenders.Remove(it);
        }
    }
    if (_Defenders.GetCount() == 0)
        _pOwnerCore = nullptr;
    return false;
}

void CAIBreach::AddAttacker(CCore *pSoldier) {
    _Attackers.Append(pSoldier);
    SoldierOf(pSoldier)->_RulesHelper._bBreaching = true;
    _pBreacherCore = pSoldier;
}

void CAIBreach::SetDefender(CCore *pSoldier, CAICellEdge *pLocation, int iIndex, bool bRemoveFromBreach,
        bool bFuture) {
    if (!bFuture && !_Defenders.Find(pSoldier)) {
        if (CAISoldier *const pAI = SoldierOf(pSoldier))
            pAI->_RulesHelper._bBreaching = true;
        _Defenders.Append(pSoldier);
        _pOwnerCore = pSoldier;
    }
    for (auto *n = _Positions.GetFirst(); n; n = n->next) {
        if (n->info._pSoldierCore != pSoldier)
            continue;
        if (pLocation) {
            n->info._pPosition = pLocation;
            n->info._Index = iIndex;
            _pOwnerCore = pSoldier;
            return;
        }
        _Positions.Remove(n);
        if (CAISoldier *const pAI = bRemoveFromBreach ? SoldierOf(pSoldier) : nullptr)
            pAI->_RulesHelper._bBreaching = false;
        return;
    }
    if (pLocation) {
        CAIBreachPosition kNewBreachPos;
        kNewBreachPos._pSoldierCore = pSoldier;
        kNewBreachPos._pPosition = pLocation;
        kNewBreachPos._Index = iIndex;
        _Positions.Append(kNewBreachPos);
    }
}

void CAIBreach::ResolveGrenade() {
    for (auto *n = _Defenders.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = SoldierOf(n->info);
        if (pSoldier && !pSoldier->IsOut())
            pSoldier->Stun(true);
    }
    _Positions.RemoveAll();
}

void CAIBreach::GetOccupancy(CAICellEdge *pEdge, CAISoldier *pRep, ZeroList<CAIBreachPosition> &outOccupants) {
    for (auto *n = _Positions.GetFirst(); n; n = n->next) {
        CAISoldier *const pSoldier = n->info._pPosition == pEdge ? SoldierOf(n->info._pSoldierCore) : nullptr;
        if (pSoldier && !(pRep && pSoldier->IsHostileTo(*pRep)))
            outOccupants.Append(n->info);
    }
}

bool CAIBreach::ShouldStand(CAISoldier *pSoldier, CAICellEdge *pEdge, int iIndex) {
    if (!pEdge->IsPortal())
        return true;
    ZeroList<CAIBreachPosition> kOccupants;
    GetOccupancy(pEdge, pSoldier, kOccupants);
    for (auto *n = kOccupants.GetFirst(); n; n = n->next)
        if (SoldierOf(n->info._pSoldierCore) != pSoldier)
            return iIndex == 1 || iIndex == 3;
    return false;
}

bool CAIBreach::OwnsRoom(CAISoldier *pSoldier) {
    CAISoldier *const pOwner = SoldierOf(_pOwnerCore);
    return pOwner && !pOwner->IsHostileTo(*pSoldier);
}

bool CAIBreach::BreachingRoom(CAISoldier *pSoldier) {
    CAISoldier *const pBreacher = SoldierOf(_pBreacherCore);
    return pBreacher && !pBreacher->IsHostileTo(*pSoldier);
}

CAIBreachPosition *CAIBreach::FindDefender(CCore *pSoldier) {
    for (auto *n = _Positions.GetFirst(); n; n = n->next)
        if (n->info._pSoldierCore == pSoldier)
            return &n->info;
    return nullptr;
}

CAIBreachPosition *CAIBreach::FindDefender(const ZeroVector3 &vPos) {
    int iIndex = 0;
    CAIRoomPosition *const pPosition = _pRoom->FindPosition(vPos, &iIndex);
    return pPosition ? FindPosition(pPosition->_pEdge, iIndex) : nullptr;
}

CAIBreachManager &CAIBreachManager::Get() {
    static CAIBreachManager s_gAIBreachManager;
    return s_gAIBreachManager;
}

void CAIBreachManager::Setup() {}

void CAIBreachManager::Cleanup() {}

void CAIBreachManager::AddBreach(CAIBreach &kBreach) {
    _Breaches.Append(kBreach);  // inlined
}

CAIBreach::CAIBreach(CAIRoom *pRoom)  // inlined
    : _pRoom(pRoom), _pFromRoom(nullptr), _pEntryPortal(nullptr), _KillTime(0.0f), _pOwnerCore(nullptr),
      _pBreacherCore(nullptr), _bHold(false) {}

CAIRoom *CAIBreach::GetRoom() {
    return _pRoom;  // inlined
}

void CAIBreach::RemoveAttacker(CCore *) {
    UNPORTED("CAIBreach::RemoveAttacker");  // inlined
}

void CAIBreach::SetEntryPortal(CAICellEdge *value) {
    _pEntryPortal = value;  // inlined
}

void CAIBreach::SetFromRoom(CAIRoom *value) {
    _pFromRoom = value;  // inlined
}

void CAIBreach::SetHold(bool value) {
    _bHold = value;  // inlined
}

void CAIBreach::SetBreacher(CCore *pSoldier) {
    _pBreacherCore = pSoldier;  // inlined
}

CAIBreachPosition::CAIBreachPosition() : _pSoldierCore(nullptr), _pPosition(nullptr), _Index(0) {}  // inlined

CAIBreach::~CAIBreach() = default;

CAIBreachManager::~CAIBreachManager() = default;

CAIBreachManager::CAIBreachManager() = default;

}  // namespace fswth

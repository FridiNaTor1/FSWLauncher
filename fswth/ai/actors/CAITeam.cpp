#include "fswth/ai/actors/CAITeam.h"

#include <utility>

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITeamAvoider.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAITeamCoverPortalAction.h"
#include "fswth/ai/actions/CAITeamCoverWindowAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actions/CAITeamGetLOSAction.h"
#include "fswth/ai/actions/CAITeamHaltAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actions/CAITeamPickupAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOReportmanager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_misc/HUDTeamDataManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static CAISoldier *SoldierOf(CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

// Every soldier directly in the team; the function may not change the list
template <class F>
static void ForSoldiers(CAITeam *pTeam, F f) {
    for (auto *pNode = pTeam->_Soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const pSoldier = SoldierOf(pNode->info))
            f(pSoldier);
}

template <class F>
static bool AnySoldier(CAITeam *pTeam, F f) {
    for (auto *pNode = pTeam->_Soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const pSoldier = SoldierOf(pNode->info))
            if (f(pSoldier))
                return true;
    return false;
}

template <class F>
static bool AnyBuddyTeam(CAITeam *pTeam, F f) {
    return (pTeam->_pBuddyTeams[0] && f(pTeam->_pBuddyTeams[0])) || (pTeam->_pBuddyTeams[1] && f(pTeam->_pBuddyTeams[1]));
}

template <class F>
static void ForBuddyTeams(CAITeam *pTeam, F f) {
    for (CAIBuddyTeam *pBuddies : pTeam->_pBuddyTeams)
        if (pBuddies)
            f(pBuddies);
}

// The rank a soldier's core was made with, else the one he has
static int StartingRole(CAISoldier *pSoldier) {
    const int role = pSoldier->_pCore->_eType == CCore::CT_SOLDIER ? static_cast<CSoldierCore *>(pSoldier->_pCore)->_iRole : 0;
    return role ? role : pSoldier->_Role;
}

static bool AnimIsMoving(const CHuman::CAnim *pAnim) {
    return pAnim && (pAnim->_Mode == CHuman::MODE_MOVE || pAnim->_Mode == CHuman::MODE_START ||
            pAnim->_Mode == CHuman::MODE_STOP || pAnim->_Mode == CHuman::MODE_ADJUST);
}

static bool IsCarryingBody(CAISoldier *pSoldier) {
    CSoldier *const pMan = pSoldier->_pSoldier->GetSoldier();
    return pMan && pMan->_pCarriedBody;
}

// The first action of a kind in the team's queues that is not finished
template <class A>
static A *FindTeamAction(CAITeam *pTeam, A *(CAIAction::*pGet)()) {
    for (auto &kQueue : pTeam->_ActionQueues)
        for (auto *pNode = kQueue.first; pNode; pNode = pNode->next)
            if (CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(pNode->info))
                if (A *const pFound = (pAction->*pGet)(); pFound && !pAction->_bFinished)
                    return pFound;
    return nullptr;
}

template <class A>
static void FindActions(CAITeam *pTeam, A *(CAIAction::*pGet)(), ZeroList<CAIActionHandle> &outList) {
    for (auto &kQueue : pTeam->_ActionQueues)
        for (auto *pNode = kQueue.first; pNode; pNode = pNode->next)
            if (CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(pNode->info))
                if ((pAction->*pGet)() && !pAction->_bFinished)
                    outList.Append(pNode->info);
}

// Whether the team is the one its leader's faction has under a name
static bool IsFactionTeam(CAITeam *pTeam, CRC CFaction::*pGroup) {
    CAISoldier *const pLeader = pTeam->GetLeader();
    CFaction *const pFaction = pLeader ? CFactionManager::Get().GetFaction(pLeader->_pCore->_cFaction) : nullptr;
    return pFaction && pTeam->GetRoot()->_Label == pFaction->*pGroup;
}

static ZeroVector3 Negative(const ZeroVector3 &v) { return ZeroVector3(0.0f - v.x, 0.0f - v.y, 0.0f - v.z); }

static float Dot(const ZeroVector3 &a, const ZeroVector3 &b) { return a.z * b.z + a.y * b.y + a.x * b.x; }

static float SpanSq(const ZeroVector3 &a, const ZeroVector3 &b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return z * z + y * y + x * x;
}

[[maybe_unused]] static const float DEFAULTFRONTFIREARC = 0.6f;
[[maybe_unused]] static const float VOCHECKTIME = 2.0f;
[[maybe_unused]] static const float GREETDISTSQ = 100.0f;
[[maybe_unused]] static const float FIRETEAMGREETTIME = 60.0f;
[[maybe_unused]] static const float CUDDLETIME = 2.0f;
[[maybe_unused]] static const float TWOMIDDLEDOWNRANGECUTOFF = 0.6f;

CAITeam::CAITeam(const char *sLabel) : CAITeam(CRC(sLabel)) {

}

CAITeam::CAITeam(CRC Label) : CAIActor(Label) {
    _pSquad = nullptr;
    _pPriorityTarget = nullptr;
    _pInventory = nullptr;
    _pHUDTeamData = nullptr;
    _pLeaderAI = nullptr;
    _pBuddyTeams[0] = _pBuddyTeams[1] = nullptr;
    _Flags = 0;
}

CAITeam::~CAITeam() {
    if (_pHUDTeamData) {
        _pHUDTeamData->Cleanup();
        delete _pHUDTeamData;
        _pHUDTeamData = nullptr;
    }
    if (_bOwnInventory)
        delete _pInventory;
}

void CAITeam::Setup(unsigned short TeamNum) {
    CAIActor::Setup(TeamNum);
    _Flags = (_Flags & 0xffffeb83) | 0x381;  // synced, peeking, fire orders and orders allowed; the rest off
    _LastFormationTarget = ZeroVector3(0.0f, 0.0f, 0.0f);
    _LastFormationDir = ZeroVector3(1.0f, 0.0f, 0.0f);
    _LastFormationType = CAIFormationManager::NONE;
    _CuddleTime = -1.0f;
    _pLeaderAI = nullptr;
    _pBuddyTeams[0] = _pBuddyTeams[1] = nullptr;
    _SyncIdle = IDLE_KNL;
    _MoveActionDepth = 0;
    _SlowDesyncTimeLeft = 0.0f;
    _ThreatPool.Setup(FindHandle());
    g_HUDTeamDataManager.RegisterTeam(this);
    _TimeAwayFromAlpha = _TimeAwayFromBravo = _TimeAwayFromCharlie = _TimeAwayFromDelta = 0.0f;
    _VOCheckTime = 2.0f;
}

void CAITeam::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CAIActor::LoadSave(pStream, pass);
    for (CFireSectorCone &kCone : _FireSectorCones)
        kCone.LoadSave(pStream, pass);
    LoadSave_VectorList(_CuddleSpots, pStream, pass);
    const int kCountBits = 3, kFormationBits = 4;  // what 5 soldiers and 10 formation types need
    switch (pass) {
    case LSP_LINK_SAVE: {
        CLoadSave::SavePtr(pStream, GetLeader());
        for (int i = 0; i < 6; i++)
            pStream->WriteBits(_pHUDTeamData ? _pHUDTeamData->_bStartingRoles[i] : 0, 1);
        const bool bFallback = _pHUDTeamData && _pHUDTeamData->_FallbackAvailable;
        pStream->WriteBit(bFallback);
        if (bFallback)
            pStream->WriteVector3(_pHUDTeamData->_FallbackPosition);
        pStream->WriteBits(static_cast<uint32_t>(_Soldiers.GetCount()), kCountBits);
        for (auto *pNode = _Soldiers.last; pNode; pNode = pNode->prev)
            CLoadSave::SavePtr(pStream, pNode->info);
        CLoadSave::SavePtr(pStream, _pBuddyTeams[0]);
        CLoadSave::SavePtr(pStream, _pBuddyTeams[1]);
        CLoadSave::SavePtr(pStream, _pSquad);
        pStream->WriteBits(static_cast<uint32_t>(_TeamsGreeted.GetCount()), 32);
        for (auto *pNode = _TeamsGreeted.first; pNode; pNode = pNode->next)
            pNode->info.Save(pStream);
        break;
    }
    case LSP_LINK_LOAD: {
        for (int i = _Soldiers.GetCount(); i > 0; i--) {
            CCore *const pCore = _Soldiers.first->info;
            CAIManager::Get()._MiscActors.Prepend(pCore);
            RemoveSoldier(SoldierOf(pCore), false, true, true);
        }
        _pLeaderAI = nullptr;
        CAISoldier *const pLeader = static_cast<CAISoldier *>(CLoadSave::LoadPtr(pStream));
        for (int i = 0; i < 6; i++) {
            const bool b = pStream->ReadBits(1) != 0;
            if (_pHUDTeamData)
                _pHUDTeamData->_bStartingRoles[i] = b;
        }
        if (pStream->ReadBit()) {
            const ZeroVector3 vFallback = pStream->ReadVector3();
            if (_pHUDTeamData) {
                _pHUDTeamData->_FallbackAvailable = true;
                _pHUDTeamData->_FallbackPosition = vFallback;
            }
        }
        for (int i = static_cast<int>(pStream->ReadBits(kCountBits)); i > 0; i--) {
            CCore *const pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
            CAISoldier *const pSoldier = SoldierOf(pCore);
            AddSoldier(*pSoldier, pSoldier == pLeader);
            CAIManager::Get()._MiscActors.Remove(pCore);
        }
        if (!_pLeaderAI)
            _pLeaderAI = pLeader ? pLeader->_pCore : nullptr;
        _pBuddyTeams[0] = static_cast<CAIBuddyTeam *>(CLoadSave::LoadPtr(pStream));
        _pBuddyTeams[1] = static_cast<CAIBuddyTeam *>(CLoadSave::LoadPtr(pStream));
        _pSquad = static_cast<CAISquad *>(CLoadSave::LoadPtr(pStream));
        _TeamsGreeted.RemoveAll();
        for (int i = static_cast<int>(pStream->ReadBits(32)); i > 0; i--) {
            CAITeamHandle kHandle;
            kHandle.Load(pStream);
            _TeamsGreeted.Append(kHandle);
        }
        break;
    }
    case LSP_SAVE:
        pStream->WriteBits(static_cast<uint32_t>(_MoveActionDepth), 32);
        pStream->WriteF32(_SlowDesyncTimeLeft);
        pStream->WriteF32(_CuddleTime);
        pStream->WriteVector3(_LastFormationTarget);
        pStream->WriteVector3(_LastFormationDir);
        pStream->WriteBits(_LastFormationType, kFormationBits);
        pStream->WriteF32(_TimeAwayFromAlpha);
        pStream->WriteF32(_TimeAwayFromBravo);
        pStream->WriteF32(_TimeAwayFromCharlie);
        pStream->WriteF32(_TimeAwayFromDelta);
        pStream->WriteF32(_VOCheckTime);
        pStream->WriteBits(_Flags, 32);
        if (GetRoot() == this) {
            if (_bFullySplit) {
                _pBuddyTeams[0]->_pInventory->Save(pStream);
                _pBuddyTeams[1]->_pInventory->Save(pStream);
            } else {
                _pInventory->Save(pStream);
            }
        }
        break;
    case LSP_LOAD:
        _MoveActionDepth = static_cast<int>(pStream->ReadBits(32));
        _SlowDesyncTimeLeft = pStream->ReadF32();
        _CuddleTime = pStream->ReadF32();
        _LastFormationTarget = pStream->ReadVector3();
        _LastFormationDir = pStream->ReadVector3();
        _LastFormationType = static_cast<CAIFormationManager::TFormationType>(pStream->ReadBits(kFormationBits));
        _TimeAwayFromAlpha = pStream->ReadF32();
        _TimeAwayFromBravo = pStream->ReadF32();
        _TimeAwayFromCharlie = pStream->ReadF32();
        _TimeAwayFromDelta = pStream->ReadF32();
        _VOCheckTime = pStream->ReadF32();
        _Flags = pStream->ReadBits(32);
        if (GetRoot() == this) {
            if (_bFullySplit) {
                for (CAIBuddyTeam *pBuddies : _pBuddyTeams) {
                    pBuddies->_pInventory = new CInventory;
                    pBuddies->_bOwnInventory = 1;
                    pBuddies->_pInventory->Load(pStream);
                }
                ZeroList<CCore *> soldiers;
                GetSoldiersDeep(soldiers, false);
                for (auto *pNode = soldiers.first; pNode; pNode = pNode->next)
                    if (CSoldier *const pSoldier = pNode->info->GetSoldier(); pSoldier && pSoldier->_pPrimaryWeapon)
                        pSoldier->_pPrimaryWeapon->_pInventory = pSoldier->GetInventory();
            } else {
                _pInventory->Load(pStream);
            }
        }
        break;
    default:
        break;
    }
}

CLoadSave::TSaveLoadError CAITeam::IsReadyToSave() {
    return eSuccess;
}

void CAITeam::SetLeader(CAISoldier *pLeader) {
    _pLeaderAI = pLeader ? pLeader->_pCore : nullptr;
}

CAISoldier *CAITeam::GetLeader() {
    return SoldierOf(_pLeaderAI);
}

void CAITeam::DeltaMoveActionDepth(int d) {
    _MoveActionDepth += d;
}

void CAITeam::SetMoveActionDepth(int s) {
    (GetRoot() != this ? GetParent() : this)->_MoveActionDepth = s;
}

ZeroVector3 CAITeam::FindTarget(CAISoldier *pSoldier) {
    CAISoldier *pClosest = nullptr;
    float closestD = 9.9999996e35f;
    ForSoldiers(this, [&](CAISoldier *pOther) {
        if (pOther == pSoldier)
            return;
        const float d = Zero_sqrt(SpanSq(pOther->GetFeetPos(), pSoldier->GetFeetPos()));
        if (Zero_sqrt(SpanSq(pOther->GetFeetPos(), GetLeader()->GetFeetPos())) < 4.0f && d < closestD) {
            closestD = d;
            pClosest = pOther;
        }
    });
    ZeroVector3 target = pClosest->GetFeetPos();
    return pSoldier->FindTarget(target, 1.0f, false, nullptr);
}

void CAITeam::ResetFormationPositions() {
    static const CAISoldier::TRole kUsageOrder[5] = {CAISoldier::ROLE_TEAMLEADER, CAISoldier::ROLE_AUTORIFLEMAN,
            CAISoldier::ROLE_GRENADIER, CAISoldier::ROLE_RIFLEMAN, CAISoldier::ROLE_SQUADLEADER};
    const CAISoldier::TRole *pRole = kUsageOrder;
    for (CAISoldier::TRole role : kUsageOrder)
        if (CAISoldier *const pSoldier = FindSoldierByRole(role, false))
            pSoldier->_FormationPos = static_cast<unsigned short>(*pRole++ - 1);
}

bool CAITeam::KillActions(bool bRespectAtomic, CAIAction *pSkipAction, bool bRespectLateKill, bool bAllowSP,
        TActionEndReason eAER) {
    CAIVOReportManager::Get()._bPlayingReport = false;
    local_players::ForEach([&] {
        for (auto &kFlash : CHUDCmd::Get()._RadioFlash) {
            kFlash._DurationCDTimer = 0.0f;
            kFlash._bOn = false;
        }
    });
    if (!CAIActor::KillActions(bRespectAtomic, pSkipAction, bRespectLateKill, bAllowSP, eAER))
        return false;
    if (bRespectAtomic) {
        if (IsBusyAtomic(true))
            return false;
        if (GetRoot() != this && GetParent()->IsBusyAtomic(false))
            return false;
    }
    if (AnyBuddyTeam(this, [&](CAITeam *pTeam) {
                return !pTeam->KillActions(bRespectAtomic, pSkipAction, bRespectLateKill, bAllowSP, eAER);
            }))
        return false;
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next) {
        CAISoldier *const pSoldier = SoldierOf(pNode->info);
        if (!pSoldier)
            continue;
        if (CHumanScript *const pScript = pNode->info->GetHumanScript())
            KillAllScriptActions(pScript);
        if (!pSoldier->KillActions(bRespectAtomic, pSkipAction, bRespectLateKill, bAllowSP, eAER))
            return false;
        pSoldier->_bAllowSelfPreservation = bAllowSP;
    }
    SetWeaponsFreeDeep(false);
    return true;
}

void CAITeam::SetPorcupineFacings() {
    ZeroVector3 facings[5];
    int count = 5;
    ChooseFacing(facings, count, nullptr, nullptr, nullptr);
    for (int i = 0; i < count; i++)
        if (CAISoldier *const pSoldier = FindSoldierByFormationPos(static_cast<unsigned short>(i)))
            pSoldier->SetStopFacing(facings[i]);
}

CAITeam *CAITeam::GetOtherTeam() {
    CAISoldier *const pLeader = GetLeader();
    CFaction *const pFaction = pLeader ? CFactionManager::Get().GetFaction(pLeader->_pCore->_cFaction) : nullptr;
    if (_Label == pFaction->_alphaGroup)
        return CAIManager::Get().GetTeamByCRC(pFaction->_bravoGroup, true);
    if (_Label == pFaction->_bravoGroup)
        return CAIManager::Get().GetTeamByCRC(pFaction->_alphaGroup, true);
    return nullptr;
}

void CAITeam::AddSoldier(CAISoldier &Soldier, bool bMakeLeader) {
    _Soldiers.Prepend(Soldier._pCore);
    if (bMakeLeader)
        _pLeaderAI = Soldier._pCore;
    Soldier._bDominant = bMakeLeader;
    if (Soldier._pCore)
        Soldier._pCore->_LastRootTeam = GetRoot()->FindHandle();
    Soldier.SetTeam(FindHandle());
    ResetFormationPositions();
    _Side = Soldier._Side;
    _ThreatPool._ThreatMap.Insert(nullptr, Soldier.GetSoldierPtr()->_Role);
    if (_pHUDTeamData)
        _pHUDTeamData->_bStartingRoles[StartingRole(&Soldier)] = true;
}

void CAITeam::SwapSoldiers(CAITeam *pTeamA, CAITeam *pTeamB, CAISoldier *pSoldierA, CAISoldier *pSoldierB) {
    pTeamA->_Soldiers.Remove(pSoldierA->_pCore);
    pTeamB->_Soldiers.Remove(pSoldierB->_pCore);
    std::swap(pSoldierA->_Role, pSoldierB->_Role);
    pTeamA->_Soldiers.Prepend(pSoldierB->_pCore);
    pTeamB->_Soldiers.Prepend(pSoldierA->_pCore);
    if (pSoldierB->_Role == CAISoldier::ROLE_TEAMLEADER)
        pTeamA->_pLeaderAI = pSoldierB->_pCore;
    if (pSoldierA->_Role == CAISoldier::ROLE_TEAMLEADER)
        pTeamB->_pLeaderAI = pSoldierA->_pCore;
}

void CAITeam::CalcDirAtPos(ZeroVector3 &outExternalDir, ZeroVector3 &outInternalDir, ZeroVector3 Target, CAICellmap::TPosCode *pPosCode, CAICellEdge *pForceEdge, CAICellmap::TPosCode *pOutPosCode) {
    CAICellmap::TPosCode posCode;
    CAICellEdge *pEdge = nullptr;
    ZeroVector3 *corner = nullptr;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(Target, nullptr, nullptr, nullptr, &corner, nullptr, nullptr, &pEdge,
                &posCode, nullptr, nullptr))
        return;
    if (pPosCode)
        posCode = *pPosCode;
    CalcDirAtLoc(outExternalDir, outInternalDir, corner, pForceEdge ? pForceEdge : pEdge, posCode, Target);
    if (pOutPosCode)
        *pOutPosCode = posCode;
}

void CAITeam::CalcDirAtLoc(ZeroVector3 &outExternalDir, ZeroVector3 &outInternalDir, ZeroVector3 *pNearestCorner, CAICellEdge *pEdge, CAICellmap::TPosCode posCode, ZeroVector3 target) {
    switch (posCode) {
    case CAICellmap::POS_WALL:
    case CAICellmap::POS_WINDOW:
    case CAICellmap::POS_CUBBY:
        if (pEdge->IsLowerCover()) {
            outExternalDir = Negative(pEdge->GetNormal());
            outInternalDir = Negative(pEdge->GetNormal());
            return;
        }
        outExternalDir = pEdge->GetNormal();
        break;
    case CAICellmap::POS_CORNER:
        outExternalDir = pNearestCorner->NearlyEquals(pEdge->_v1, 0.01f) ? Negative(pEdge->GetEdgeVector())
                                                                         : pEdge->GetEdgeVector();
        break;
    case CAICellmap::POS_OPEN:
        outExternalDir = (target - GetLeader()->GetFeetPos()).GetNormalizeXZ();
        if (outExternalDir.GetLength() < 0.1f)
            outExternalDir = GetLeader()->GetStopFacing();
        break;
    case CAICellmap::POS_DOOR:
        outExternalDir = pNearestCorner->NearlyEquals(pEdge->_v1, 0.01f) ? pEdge->GetEdgeVector()
                                                                         : Negative(pEdge->GetEdgeVector());
        break;
    case CAICellmap::POS_STAIRS:
        outExternalDir = Negative(pEdge->GetNormal());
        break;
    default:
        break;
    }
    outInternalDir = outExternalDir;
}

CAISoldier *CAITeam::InvalidDefaultFacing(CAISoldier *pSoldier, ZeroVector3 &facing) {
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next) {
        CAISoldier *const pOther = SoldierOf(pNode->info);
        if (!pOther || pOther == pSoldier)
            continue;
        const ZeroVector3 toThem = pOther->_Pos - pSoldier->_Pos;
        const float l = Zero_sqrt(toThem.z * toThem.z + toThem.x * toThem.x + toThem.y * toThem.y);
        const float s = l == 0.0f ? 0.0f : 1.0f / l;
        if (toThem.z * s * facing.z + s * toThem.y * facing.y + s * toThem.x * facing.x > 0.6f)
            return pOther;
    }
    return nullptr;
}

int CAITeam::GetTeamIndex() {
    return IsAlpha() ? 0 : IsBravo() ? 1 : IsCharlie() ? 2 : IsDelta() ? 3 : 4;
}

bool CAITeam::IsAlpha() {
    return IsFactionTeam(this, &CFaction::_alphaGroup);
}

bool CAITeam::IsBravo() {
    return IsFactionTeam(this, &CFaction::_bravoGroup);
}

bool CAITeam::IsCharlie() {
    return IsFactionTeam(this, &CFaction::_charlieGroup);
}

bool CAITeam::IsDelta() {
    return IsFactionTeam(this, &CFaction::_deltaGroup);
}

void CAITeam::ChooseFacing(ZeroVector3 *outFacingArray, int &ioArrayLen, ZeroVector3 *, CAICellmap::TPosCode *pPosCode, CAICellEdge *pDestEdge) {
    ZeroVector3 centroid(0.0f, 0.0f, 0.0f);
    float count = 0.0f;
    ForSoldiers(this, [&](CAISoldier *pSoldier) {
        centroid.x = pSoldier->_Pos.x + centroid.x;
        centroid.y = pSoldier->_Pos.y + centroid.y;
        centroid.z = pSoldier->_Pos.z + centroid.z;
        count += 1.0f;
    });
    const float s = 1.0f / count;
    centroid = ZeroVector3(centroid.x * s, centroid.y * s, centroid.z * s);
    int n = 0;
    for (; n < _Soldiers.GetCount(); n++) {
        CAISoldier *const pSoldier = FindSoldierByFormationPos(static_cast<unsigned short>(n));
        if (!pSoldier)
            continue;
        if (pPosCode && *pPosCode == CAICellmap::POS_DOOR) {
            const ZeroVector3 &a = pDestEdge->_v1, &b = pDestEdge->_v2;
            const ZeroVector3 v((b.x + a.x) * 0.5f - pSoldier->_Pos.x, (b.y + a.y) * 0.5f - pSoldier->_Pos.y,
                    (b.z + a.z) * 0.5f - pSoldier->_Pos.z);
            const float l = v.GetLength(), t = l == 0.0f ? 0.0f : 1.0f / l;
            outFacingArray[n] = ZeroVector3(t * v.x, v.y * t, v.z * t);
            continue;
        }
        if (pPosCode && *pPosCode == CAICellmap::POS_STAIRS && n < 2) {
            outFacingArray[n] = Negative(pDestEdge->GetNormal());
            continue;
        }
        ZeroVector3 base;
        bool bAtWall = false;
        if (pSoldier->_pCellEdge && CAITuning::Get().SCANNING_MINDISTANCETOSCANAWAY > pSoldier->_EdgeDistance) {
            base = pSoldier->_pCellEdge->GetNormal();
            bAtWall = true;
        } else if (pSoldier->_bVirtual) {
            base = pSoldier->_VirtualFacing;
        } else {
            const float dir = pSoldier->_pSoldier->_RequestedDir;
            base = ZeroVector3(Zero_sin(dir), 0.0f, Zero_cos(dir));
        }
        ZeroVector3 facing = pSoldier->_Pos - centroid;
        if (static_cast<double>(facing.GetLengthSq()) <= 0.04) {
            outFacingArray[n] = base;
            continue;
        }
        // Away from the others, unless one of them stands that way
        const float l = facing.GetLength(), t = l == 0.0f ? 0.0f : 1.0f / l;
        facing = ZeroVector3(t * facing.x, facing.y * t, facing.z * t);
        if (InvalidDefaultFacing(pSoldier, facing))
            facing = bAtWall ? Normalize(ZeroVector3(base.x + facing.x + base.x, base.y + facing.y + base.y,
                                       base.z + facing.z + base.z))
                             : base;
        outFacingArray[n] = facing;
    }
    ioArrayLen = n;
}

void CAITeam::ValidateFacings(CAICellmap::TPosCode *pPosCode) {
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next) {
        CAISoldier *const pSoldier = SoldierOf(pNode->info);
        if (!pSoldier || pSoldier->IsBusy())
            continue;
        const ZeroVector3 pos = pSoldier->GetWorldPos();
        ZeroVector3 facing = pSoldier->_VirtualFacing;
        if (!pSoldier->_bVirtual) {
            const float dir = pSoldier->_pSoldier->_RequestedDir;
            facing = ZeroVector3(Zero_sin(dir), 0.0f, Zero_cos(dir));
        }
        float dToEdge;
        CAICellEdge *pEdge = nullptr;
        if (!CAICellmap::Get().GetEdgeDataNearPoint(pos, nullptr, nullptr, nullptr, nullptr, nullptr, &dToEdge, &pEdge,
                    nullptr, nullptr, nullptr))
            continue;
        if (_LastFormationType == CAIFormationManager::BODY &&
                (pSoldier->_Role == CAISoldier::ROLE_AUTORIFLEMAN || pSoldier->_Role == CAISoldier::ROLE_TEAMLEADER))
            continue;
        if (!pEdge || pEdge->IsLowerCoverOrWindow() || !(CAITuning::Get().SCANNING_MINDISTANCETOSCANAWAY > dToEdge) ||
                !(Dot(pEdge->GetNormal(), facing) < -0.2f))
            continue;
        // He looks into the wall: along it, or what the place asks for
        const ZeroVector3 edge = pEdge->GetEdgeVector();
        facing = Dot(edge, facing) < 0.0f ? Negative(edge) : edge;
        CalcDirAtPos(facing, facing, pos, pPosCode, nullptr, nullptr);
        pSoldier->SetStopFacing(facing);
    }
}

int CAITeam::ComputeBuddyTeamSize(int kBuddyTeam) {
    if (_bSplit)
        return _pBuddyTeams[kBuddyTeam]->_Soldiers.GetCount();
    const int count = _Soldiers.GetCount();
    if (count < 3)
        return 0;
    const int first = count > 3 ? 2 : 1;
    return kBuddyTeam == 0 ? first : count - first;
}

bool CAITeam::Split(bool bPseudo) {
    if (_Soldiers.GetCount() < 3 || !_pBuddyTeams[0] || !_pBuddyTeams[1] || _bSplit)
        return false;
    _pBuddyTeams[0]->Setup(0, this, _pBuddyTeams[1]);
    _pBuddyTeams[1]->Setup(0, this, _pBuddyTeams[0]);
    _pBuddyTeams[0]->_bAllowPeeking = _bAllowPeeking;
    _pBuddyTeams[1]->_bAllowPeeking = _bAllowPeeking;
    static const struct {
        CAISoldier::TRole role;
        int buddies;
    } kOrder[5] = {{CAISoldier::ROLE_TEAMLEADER, 0}, {CAISoldier::ROLE_AUTORIFLEMAN, 0}, {CAISoldier::ROLE_GRENADIER, 1},
            {CAISoldier::ROLE_RIFLEMAN, 1}, {CAISoldier::ROLE_SQUADLEADER, 1}};
    for (const auto &k : kOrder)
        if (CAISoldier *const pSoldier =
                        bPseudo ? FindSoldierByRole(k.role, false) : FindSoldierByStartingRole(k.role, false))
            _pBuddyTeams[k.buddies]->AddSoldier(*pSoldier, !_pBuddyTeams[k.buddies]->GetLeader());
    _Soldiers.RemoveAll();
    _bSplit = 1;
    _ThreatPool.Resync();
    _pBuddyTeams[0]->_ThreatPool.Resync();
    _pBuddyTeams[1]->_ThreatPool.Resync();
    return true;
}

void CAITeam::Regroup() {
    if (!_bSplit)
        return;
    for (CAIBuddyTeam *pBuddies : _pBuddyTeams) {
        for (auto *pNode = pBuddies->_Soldiers.first; pNode;) {
            CCore *const pCore = pNode->info;
            pNode = pNode->next;
            CAISoldier *const pSoldier = SoldierOf(pCore);
            if (!pSoldier)
                continue;
            pBuddies->_Soldiers.Remove(pCore);
            if (!pSoldier->IsOut())
                AddSoldier(*pSoldier, pSoldier == GetLeader());
        }
        pBuddies->_pLeaderAI = nullptr;
    }
    ResetFormationPositions();
    _bSplit = 0;
    _ThreatPool.Resync();
    _pBuddyTeams[0]->_ThreatPool.Resync();
    _pBuddyTeams[1]->_ThreatPool.Resync();
    UpdateFullySplit();
}

TCoverage CAITeam::GetLowestCoverage(ZeroVector3 *pAttackerPos) {
    TCoverage lowest = COVERAGE_FULL;
    ForSoldiers(this, [&](CAISoldier *pSoldier) {
        const TCoverage kCoverage = pAttackerPos
                ? CRulesManager::Get().GetCoverageByPos(pSoldier->GetFeetPos(), *pAttackerPos, pSoldier, nullptr, false, false)
                : CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, nullptr, false);
        if (kCoverage < lowest)
            lowest = kCoverage;
    });
    return lowest;
}

bool CAITeam::HasFireSectorConeDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->HasFireSectorConeDeep(); }) ||
            AnySoldier(this, [](CAISoldier *p) { return p->_FireSectorCone._bActive; });
}

void CAITeam::GatherFireSectorCones() {
    for (CFireSectorCone &kCone : _FireSectorCones)
        kCone._bActive = 0;
    CAITeam *const pRoot = GetRoot();
    CAITeam *const pTeam = pRoot->_bSplit && pRoot != this && !pRoot->_bBuddiesMoved ? pRoot : this;
    CCore *lplpCores[128];
    const int numCores = pTeam->GetSoldiersDeep(lplpCores, 128, 0);
    for (int i = 0; i < numCores; i++)
        if (CAISoldier *const pSoldier = SoldierOf(lplpCores[i]))
            _FireSectorCones[0] = pSoldier->_FireSectorCone;        // the original's mistake: every man's into the first, the last one stays
}

void CAITeam::BeginFrame() {
    CAIActor::BeginFrame();
    ForSoldiers(this, [](CAISoldier *p) { p->BeginFrame(); });
}

void CAITeam::EndFrame() {
    CAIActor::EndFrame();
    ForSoldiers(this, [](CAISoldier *p) { p->EndFrame(); });
}

float CAITeam::CalculateFirepower() {
    float fFirepower = 0.0f;
    ForSoldiers(this, [&](CAISoldier *p) { fFirepower += p->CalculateFirepower(); });
    return fFirepower;
}

void CAITeam::Update(float dt) {
    CAIActor::Update(dt);
    for (auto *pNode = _Soldiers.first; pNode;) {
        CCore *const pCore = pNode->info;
        pNode = pNode->next;
        if (CAISoldier *const pSoldier = SoldierOf(pCore))
            pSoldier->Update(dt);
    }
    GatherFireSectorCones();
    if (_SlowDesyncTimeLeft > 0.0f)
        _SlowDesyncTimeLeft -= dt;
    if (_bSyncing) {
        bool bWaiting = false;
        int i = 0;
        for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next, i++) {
            CAISoldier *const pSoldier = SoldierOf(pNode->info);
            if (!pSoldier || _bMoved[i])
                continue;
            const CHuman::CAnim *const pAnim = pSoldier->_pSoldier->_pAnim;
            if (AnimIsMoving(pAnim) || pAnim->_Mode == CHuman::MODE_IDLE)
                _bMoved[i] = true;
            else
                bWaiting = true;
        }
        if (!bWaiting)
            _bSyncing = 0;
    }
    _ThreatPool.Dirty();
    _ThreatPool.Update(dt);
    UpdateVO(dt);
    UpdateCuddle(dt);
    UpdateFullySplit();
}

void CAITeam::GetSoldiersDeep(ZeroList<CCore *> &outList, bool bAppend) {
    if (!bAppend)
        outList.RemoveAll();
    const auto Add = [&](CAITeam *pTeam) {
        for (auto *pNode = pTeam->_Soldiers.first; pNode; pNode = pNode->next)
            if (SoldierOf(pNode->info))
                outList.Prepend(pNode->info);
    };
    Add(this);
    ForBuddyTeams(this, Add);
}

int CAITeam::GetSoldiersDeep(CCore **lplpOutList, int bufSize, int startIndex) {
    if (bufSize <= 0)
        return 0;
    int count = 0;
    const auto Add = [&](CAITeam *pTeam) {
        for (auto *pNode = pTeam->_Soldiers.first; pNode && startIndex + count < bufSize; pNode = pNode->next)
            if (SoldierOf(pNode->info))
                lplpOutList[startIndex + count++] = pNode->info;
    };
    Add(this);
    ForBuddyTeams(this, Add);
    return count;
}

int CAITeam::GetSoldierCount(bool bDeep) {
    int count = _Soldiers.GetCount();
    if (bDeep)
        ForBuddyTeams(this, [&](CAITeam *p) { count += p->GetSoldierCount(false); });
    return count;
}

CAISoldier *CAITeam::GetNeighbour(CAISoldier *pSoldier, float &outDistance) {
    return nullptr;
}

CAISoldier *CAITeam::FindSoldierByFormationPos(unsigned short inFormationPos) {
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const pSoldier = SoldierOf(pNode->info); pSoldier && pSoldier->_FormationPos == inFormationPos)
            return pSoldier;
    return nullptr;
}

CAISoldier *CAITeam::FindSoldierByRole(CAISoldier::TRole Role, bool bDeep) {
    CAISoldier *pFound = nullptr;
    const auto Is = [&](CAISoldier *p) { return p->_Role == Role && (pFound = p); };
    if (!AnySoldier(this, Is) && bDeep && GetRoot() == this && _pBuddyTeams[0] && _pBuddyTeams[1])
        AnySoldier(_pBuddyTeams[0], Is) || AnySoldier(_pBuddyTeams[1], Is);
    return pFound;
}

CAISoldier *CAITeam::FindSoldierByStartingRole(CAISoldier::TRole Role, bool bDeep) {
    CAISoldier *pFound = nullptr;
    const auto Is = [&](CAISoldier *p) { return StartingRole(p) == Role && (pFound = p); };
    if (!AnySoldier(this, Is) && bDeep && GetRoot() == this && _pBuddyTeams[0] && _pBuddyTeams[1])
        AnySoldier(_pBuddyTeams[0], Is) || AnySoldier(_pBuddyTeams[1], Is);
    return pFound;
}

CAISoldier *CAITeam::RayIntersect(ZeroVector3 *pPoint, ZeroVector3 *pRay, CAISoldier *pSkipSoldier) {
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const p = SoldierOf(pNode->info); p && p != pSkipSoldier && p->RayIntersect(pPoint, pRay))
            return p;
    return nullptr;
}

CAISoldier *CAITeam::SphereIntersect(ZeroVector3 *pSphereCenter, float radius, ZeroVector3 *pSphereVector,
        CAISoldier *pSkipSoldier) {
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const p = SoldierOf(pNode->info);
                p && p != pSkipSoldier && !p->_bNoCollision && p->SphereIntersect(pSphereCenter, radius, pSphereVector))
            return p;
    return nullptr;
}

CAISoldier *CAITeam::HotdogIntersect(ZeroVector3 *pStart, ZeroVector3 *pEnd, float radius, CAISoldier *pSkipSoldier) {
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const p = SoldierOf(pNode->info);
                p && p != pSkipSoldier && !p->_bNoCollision && p->HotdogIntersect(pStart, pEnd, radius))
            return p;
    return nullptr;
}

bool CAITeam::IsTalking(float comparePriority) {
    if (CAISoldier *const pSquadLeader = GetSquad()->_pLeader; pSquadLeader && pSquadLeader->_Orator.Busy(comparePriority))
        return true;
    ZeroList<CCore *> soldiers;
    GetParent()->GetSoldiersDeep(soldiers, false);
    for (auto *pNode = soldiers.first; pNode; pNode = pNode->next)
        if (CAISoldier *const pSoldier = SoldierOf(pNode->info); pSoldier && pSoldier->_Orator.Busy(comparePriority))
            return true;
    return false;
}

void CAITeam::ChooseLeader() {
    CAISoldier *pRankingSoldier = nullptr;
    ForSoldiers(this, [&](CAISoldier *p) {
        if ((pRankingSoldier ? pRankingSoldier->_Role : CAISoldier::ROLE_NONE) < p->_Role && p->_Role != CAISoldier::ROLE_SQUADLEADER)
            pRankingSoldier = p;
    });
    if (GetLeader() == GetRoot()->GetLeader() && GetRoot() != this) {
        if (!GetLeader()->IsOut()) {
            GetRoot()->_pLeaderAI = pRankingSoldier ? pRankingSoldier->_pCore : nullptr;
        } else {
            // The leader of the whole team is down: the highest rank left in it
            ZeroList<CCore *> soldiers;
            GetRoot()->GetSoldiersDeep(soldiers, false);
            CAISoldier *pBest = nullptr;
            for (auto *pNode = soldiers.first; pNode; pNode = pNode->next) {
                CAISoldier *const p = SoldierOf(pNode->info);
                if (p && !p->IsOut() && (pBest ? pBest->_Role : CAISoldier::ROLE_NONE) < p->_Role &&
                        p->_Role != CAISoldier::ROLE_SQUADLEADER)
                    pBest = p;
            }
            if (pBest)
                GetRoot()->_pLeaderAI = pBest->_pCore;
        }
    }
    _pLeaderAI = pRankingSoldier ? pRankingSoldier->_pCore : nullptr;
}

CAISoldier::TRole CAITeam::LowestRank(CAISoldier::TRole CheckFrom) {
    for (int role = CheckFrom; role <= CAISoldier::ROLE_TEAMLEADER; role++)
        if (FindSoldierByRole(static_cast<CAISoldier::TRole>(role), false))
            return static_cast<CAISoldier::TRole>(role);
    return CAISoldier::ROLE_NONE;
}

CAISoldier::TRole CAITeam::HighestRank(CAISoldier::TRole CheckFrom) {
    for (int role = CheckFrom; role >= CAISoldier::ROLE_RIFLEMAN; role--)
        if (FindSoldierByRole(static_cast<CAISoldier::TRole>(role), false))
            return static_cast<CAISoldier::TRole>(role);
    return CAISoldier::ROLE_NONE;
}

void CAITeam::RemoveSoldier(CAISoldier *pSoldier, bool bPromote, bool, bool bRestructuring) {
    CAISoldier *const pTL = GetLeader();
    pSoldier->_ThreatTracker.Die();
    _ThreatPool._ThreatMap.Remove(pSoldier->GetSoldierPtr()->_Role);
    if (bPromote && pSoldier->GetTeam() && pSoldier == pSoldier->GetTeam()->GetSquad()->_pLeader)
        _pLeaderAI = nullptr;
    bool bMoved = false;
    if (pSoldier->GetTeam() == this && _Soldiers.Remove(pSoldier->_pCore) && !bRestructuring) {
        CAIManager::Get().AddSoldier(pSoldier, CRC(), true, false, false, false);
        bMoved = true;
    }
    if (bPromote && bMoved) {
        // Everybody below him takes the rank of the next one above
        CAISoldier::TRole kRole = pSoldier->_Role;
        for (int role = kRole - 1; role > 0; role--) {
            CAISoldier *const p = GetRoot()->FindSoldierByRole(static_cast<CAISoldier::TRole>(role), true);
            if (!p || p->IsOut())
                continue;
            const bool bSquadLeader = kRole == CAISoldier::ROLE_SQUADLEADER;
            std::swap(kRole, p->_Role);
            if (bSquadLeader)
                GetSquad()->_pLeader = p;
        }
    }
    if (!bRestructuring && (!pTL || pTL == pSoldier))
        ChooseLeader();
    ResetFormationPositions();
    if (!_Soldiers.GetCount())
        KillActions(false, nullptr, false, false, AER_ABORTED);
}

bool CAITeam::IsSingleFile(const ZeroVector3 &Ray, const CAIFormation *pFormation) {
    const auto Place = [&](CAISoldier *pSoldier) {
        if (!pFormation)
            return pSoldier->GetFeetPos();
        const ZeroVector3 &v = pFormation->_Offsets[pSoldier->_FormationPos], &o = pFormation->_Origin;
        return ZeroVector3(o.x + v.x, v.y + o.y, v.z + o.z);
    };
    const ZeroVector3 p = Place(GetLeader());
    const ZeroVector3 ray(Ray.x * 10000.0f, Ray.y * 10000.0f, Ray.z * 10000.0f);
    ZeroVector3 op(ray.x + p.x, p.y + ray.y, p.z + ray.z), o(p.x - ray.x, p.y - ray.y, p.z - ray.z);
    return !AnySoldier(this, [&](CAISoldier *pSoldier) {
        ZeroVector3 v = Place(pSoldier), ip;
        ZeroPointRayDistance(v, o, op, ip);
        return Zero_sqrt(SpanSq(v, ip)) > 0.5f;
    });
}

bool CAITeam::InFormation(CAIFormationManager::TFormationType type) {
    if (type < CAIFormationManager::FILE_LEADERMIDDLE || type > CAIFormationManager::FILE_WINDOW)
        return true;
    const CAICellEdge *const pEdge = GetLeader()->_pCellEdge;
    return pEdge && IsSingleFile(Normalize(pEdge->_v2 - pEdge->_v1), nullptr);
}

void CAITeam::SyncForMove(TMovePosture) {
    _bSynced = 0;
    _bSyncing = 1;
    for (bool &bMoved : _bMoved)
        bMoved = false;
    _SyncIdle = AnySoldier(this, [](CAISoldier *p) { return p->IsStanding(); }) ? IDLE_STD : IDLE_KNL;
    ForSoldiers(this, [&](CAISoldier *p) {
        const TIdlePosture kIdle = IsCarryingBody(p) ? IDLE_KNL_CARRY : _SyncIdle;
        p->_PrePosture = p->_pSoldier->_IdleReq;
        p->_pSoldier->SetIdlePosture(kIdle);
    });
}

bool CAITeam::IsSyncedForMove() {
    if (_bSynced)
        return true;
    if (AnySoldier(this, [&](CAISoldier *p) {
                const CHuman::CAnim *const pAnim = p->_pSoldier->_pAnim;
                return pAnim && (pAnim->_Mode != CHuman::MODE_IDLE || pAnim->_Idle != _SyncIdle);
            }))
        return false;
    _bSynced = 1;
    return true;
}

bool CAITeam::IsBusyAtomic(bool bRecursive) {
    return CAIActor::IsBusyAtomic(bRecursive) ||
            (bRecursive && AnyBuddyTeam(this, [](CAITeam *p) { return p->IsBusyAtomic(true); })) ||
            AnySoldier(this, [&](CAISoldier *p) { return p->IsBusyAtomic(bRecursive); });
}

bool CAITeam::IsBusyDeep() {
    return IsBusy() || AnyBuddyTeam(this, [](CAITeam *p) { return p->IsBusyDeep(); }) ||
            AnySoldier(this, [](CAISoldier *p) { return p->IsBusy(); });
}

bool CAITeam::IsBusySpawnActionsDeep() {
    if (AnyBuddyTeam(this, [](CAITeam *p) { return p->IsBusySpawnActionsDeep(); }))
        return true;
    for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next)
        if (CGroupMemberScript *const pScript = pNode->info->GetGroupMemberScript())
            if (pScript->IsSpawning() || pScript->IsDespawning())
                return true;
    return false;
}

bool CAITeam::IsIdleDeep() {
    return !AnyBuddyTeam(this, [](CAITeam *p) { return !p->IsIdleDeep(); }) &&
            !AnySoldier(this, [](CAISoldier *p) { return p->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE; });
}

void CAITeam::AddThreatRefDeep(CAIThreat &threat) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->_ThreatPool.AddThreatRef(threat); });
    _ThreatPool.AddThreatRef(threat);
}

bool CAITeam::IsSelfPreservingDeep() {
    return !AnyBuddyTeam(this, [](CAITeam *p) { return !p->IsSelfPreservingDeep(); }) &&
            !AnySoldier(this, [](CAISoldier *p) { return !p->GetSelfPreservationPtr() && p->IsBusy(); });
}

bool CAITeam::IsHoldingFireDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->IsHoldingFireDeep(); }) || AnySoldier(this, [](CAISoldier *p) {
        CAISoldierFireAction *const pFire = p->GetSoldierFireActionPtr();
        return !pFire || pFire->_Data._bHoldFire;
    });
}

bool CAITeam::IsAllHoldingFireDeep() {
    // With a buddy team that has one man holding fire the rest does not count, as in the original
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->IsHoldingFireDeep(); }) || !AnySoldier(this, [](CAISoldier *p) {
        CAISoldierFireAction *const pFire = p->GetSoldierFireActionPtr();
        return pFire && !pFire->_Data._bHoldFire;
    });
}

bool CAITeam::IsDefensiveSuppressingDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->IsDefensiveSuppressingDeep(); }) ||
            AnySoldier(this, [](CAISoldier *p) {
                CAISoldierSelfPreservationAction *const pAction = p->GetSelfPreservationPtr();
                return pAction && pAction->_Data._bOpenThreatsOnly &&
                        pAction->_State == CAISoldierSelfPreservationAction::STATE_FIRING &&
                        pAction->_Data._bAllowDefensiveSuppression;
            });
}

bool CAITeam::IsInCoverDeep(bool bAllowPartial) {
    return !AnyBuddyTeam(this, [&](CAITeam *p) { return !p->IsInCoverDeep(bAllowPartial); }) &&
            !AnySoldier(this, [&](CAISoldier *p) {
                const TCoverage kCoverage = CRulesManager::Get().GetTotalCoverage(p, nullptr, nullptr, false);
                return (!bAllowPartial && kCoverage == COVERAGE_PARTIAL) || kCoverage == COVERAGE_NONE ||
                        kCoverage == COVERAGE_PRONE;
            });
}

bool CAITeam::IsInPostureDeep(TIdlePosture posture) {
    return !AnyBuddyTeam(this, [&](CAITeam *p) { return !p->IsInPostureDeep(posture); }) &&
            !AnySoldier(this, [&](CAISoldier *p) { return p->_pSoldier->_IdleReq != posture; });
}

CAITeamFireAction *CAITeam::GetFireActionPtr() {
    return FindTeamAction(this, &CAIAction::GetTeamFirePtr);
}

CAITeamMoveFormationAction *CAITeam::GetMoveFormationActionPtr() {
    return FindTeamAction(this, &CAIAction::GetTeamMoveFormationPtr);
}

CAITeamPickupAction *CAITeam::GetPickupActionPtr() {
    return FindTeamAction(this, &CAIAction::GetTeamPickupPtr);
}

CAITeamGetLOSAction *CAITeam::GetGetLOSActionPtr() {
    return FindTeamAction(this, &CAIAction::GetTeamGetLOSPtr);
}

CAITeamHaltAction *CAITeam::GetHaltActionPtr() {
    return FindTeamAction(this, &CAIAction::GetHaltActionPtr);
}

CAITeamCoverPortalAction *CAITeam::GetCoverPortalActionPtr() {
    return FindTeamAction(this, &CAIAction::GetCoverPortalPtr);
}

void CAITeam::GetAllCoverPortalActions(ZeroList<CAIActionHandle> &outList) {
    FindActions(this, &CAIAction::GetCoverPortalPtr, outList);
}

void CAITeam::GetAllCoverWindowActions(ZeroList<CAIActionHandle> &outList) {
    FindActions(this, &CAIAction::GetCoverWindowPtr, outList);
}

bool CAITeam::IsOut() {
    return !AnyBuddyTeam(this, [](CAITeam *p) { return !p->IsOut(); }) &&
            !AnySoldier(this, [](CAISoldier *p) { return !p->IsOut(); });
}

bool CAITeam::IsUnderFireDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->IsUnderFireDeep(); }) ||
            AnySoldier(this, [](CAISoldier *p) { return p->_RulesHelper.IsUnderFire(); });
}

bool CAITeam::HaveFavouredArc(bool bDeep) {
    return (bDeep && AnyBuddyTeam(this, [](CAITeam *p) { return p->HaveFavouredArc(false); })) ||
            AnySoldier(this, [](CAISoldier *p) { return p->_ThreatTracker._bUseFavouredArc; });
}

bool CAITeam::IsSuppressedDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->IsSuppressedDeep(); }) ||
            AnySoldier(this, [](CAISoldier *p) { return p->_RulesHelper._State == CAIRulesHelper::STATE_SUPPRESSED; });
}

bool CAITeam::IsSuppressing() {
    CAITeamFireAction *const pFire = GetFireActionPtr();
    return pFire && pFire->_Data._bSuppression;
}

bool CAITeam::IsFiringDeep(bool *pbOutSuppressing) {
    if (AnyBuddyTeam(this, [&](CAITeam *p) { return p->IsFiringDeep(pbOutSuppressing); }))
        return true;
    return AnySoldier(this, [&](CAISoldier *p) {
        const CWeapon *const pWeapon = p->_pSoldier->_pCurrentWeapon;
        if (!pWeapon || !(pWeapon->_BurstDelay < pWeapon->_BurstTime))
            return false;
        if (pbOutSuppressing)
            *pbOutSuppressing = p->GetWeapon()->_FiringMode == 1;
        return true;
    });
}

bool CAITeam::HasFiringActionDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->HasFiringActionDeep(); }) ||
            AnySoldier(this, [](CAISoldier *p) { return p->GetFirePtr(false) != nullptr; });
}

bool CAITeam::IsFinishedDeep(CAIAction *pSkip, TAIActionQueueType queue) {
    return !AnyBuddyTeam(this, [&](CAITeam *p) { return !p->IsFinishedDeep(pSkip, queue); }) &&
            !AnySoldier(this, [&](CAISoldier *p) { return !p->IsFinished(pSkip, queue); });
}

bool CAITeam::IsMovingDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->IsMovingDeep(); }) ||
            AnySoldier(this, [](CAISoldier *p) { return AnimIsMoving(p->_pSoldier->_pAnim); });
}

bool CAITeam::AllCarryingDeep() {
    return !AnyBuddyTeam(this, [](CAITeam *p) { return !p->AllCarryingDeep(); }) &&
            !AnySoldier(this, [](CAISoldier *p) { return !IsCarryingBody(p); });
}

bool CAITeam::IsCarryingDeep() {
    return AnyBuddyTeam(this, [](CAITeam *p) { return p->IsCarryingDeep(); }) || AnySoldier(this, IsCarryingBody);
}

bool CAITeam::IsOutOfAmmoDeep() {
    return !AnyBuddyTeam(this, [](CAITeam *p) { return !p->IsOutOfAmmoDeep(); }) &&
            !AnySoldier(this, [](CAISoldier *p) { return !p->_pSoldier->IsOutOfAmmo(); });
}

bool CAITeam::IsFireZoneActiveDeep() {
    return !AnyBuddyTeam(this, [](CAITeam *p) { return !p->IsFireZoneActiveDeep(); }) &&
            !AnySoldier(this, [](CAISoldier *p) { return !p->_bFireZoneActive; });
}

void CAITeam::SetStopFacingDeep(ZeroVector3 &dir) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->SetStopFacingDeep(dir); });
    ForSoldiers(this, [&](CAISoldier *p) { p->SetStopFacing(dir); });
}

void CAITeam::SetTempInvincibleDeep(bool bTemp) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->SetTempInvincibleDeep(bTemp); });
    ForSoldiers(this, [&](CAISoldier *p) { p->_bTempInvincible = bTemp; });
}

void CAITeam::SetWeaponsFreeDeep(bool bWF) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->SetWeaponsFreeDeep(bWF); });
    ForSoldiers(this, [&](CAISoldier *p) { p->_bWeaponsFree = bWF; });
}

void CAITeam::SetAllowLDRDeep(bool bLDR) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->SetAllowLDRDeep(bLDR); });
    ForSoldiers(this, [&](CAISoldier *p) { p->_bAllowLDR = bLDR; });
}

void CAITeam::SetFOVDotDeep(float fFOVDot) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->SetFOVDotDeep(fFOVDot); });
    ForSoldiers(this, [&](CAISoldier *p) { p->_CurFOVDot = fFOVDot; });
}

void CAITeam::AddVOStressDeep(float deltaStress) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->AddVOStressDeep(deltaStress); });
    ForSoldiers(this, [&](CAISoldier *p) { p->AddVOStress(deltaStress); });
}

void CAITeam::SetSelfPreservationLockoutDeep(bool bLockout) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->SetSelfPreservationLockoutDeep(bLockout); });
    ForSoldiers(this, [&](CAISoldier *p) { p->_bSelfPreservationLockout = bLockout; });
}

void CAITeam::SetSelfPreservationDeep(bool bAllow) {
    ForBuddyTeams(this, [&](CAITeam *p) { p->SetSelfPreservationDeep(bAllow); });
    ForSoldiers(this, [&](CAISoldier *p) { p->_bAllowSelfPreservation = bAllow; });
}

void CAITeam::SetScanPermission(bool p) {
    ForSoldiers(this, [&](CAISoldier *pSoldier) { pSoldier->_bScanPermission = p; });
}

ZeroVector3 CAITeam::GetCentroid() {
    ZeroVector3 mean(0.0f, 0.0f, 0.0f);
    float count = 0.0f;
    ForSoldiers(this, [&](CAISoldier *p) {
        const ZeroVector3 v = p->GetFeetPos();
        mean = ZeroVector3(v.x + mean.x, v.y + mean.y, v.z + mean.z);
        count += 1.0f;
    });
    const float s = 1.0f / count;
    return ZeroVector3(s * mean.x, s * mean.y, mean.z * s);
}

void CAITeam::Render(ZeroCamera *pCamera) {
    CAIActor::Render(pCamera);
    ForSoldiers(this, [&](CAISoldier *p) { p->Render(pCamera); });
}

CAISoldier *CAITeam::RandomMember(ZeroList<CCore *> *pExcludeList) {
    const int count = _Soldiers.GetCount();
    if (!count)
        return nullptr;
    const int first = static_cast<int>(CRandomManager::Get()._aiRand.GetRand(static_cast<unsigned int>(count)));
    int i = first;
    do {
        auto *pNode = _Soldiers.first;
        for (int n = i; pNode && n > 0; n--)
            pNode = pNode->next;
        if (!pExcludeList || !pExcludeList->Find(pNode->info))
            return SoldierOf(pNode->info);
        i = i + 1 == count ? 0 : i + 1;
    } while (i != first);
    return nullptr;
}

bool CAITeam::PopFormation(CAIFormation &outFormation) {
    return true;
}

bool CAITeam::HaveImmobile() {
    ZeroList<CCore *> list;
    GetSoldiersDeep(list, false);
    return list.GetCount() < (GetRoot() != this ? 2 : 4);
}

bool CAITeam::ChooseDownrange(const ZeroVector3 &vDir, const ZeroVector3 &vOrigin, const CAIFormation *pFormation,
        int iNumShootersDesired, ZeroList<CCore *> &outDownRange, ZeroList<CCore *> &outDefensive, bool *pOutCorner,
        ZeroVector3 *pOutCornerTarget, ZeroVector3 *pOutCornerOrigin) {
    if (pOutCorner)
        *pOutCorner = false;
    CAISoldier *const pLeader = SoldierOf(_pLeaderAI);
    CFireSectorCone kRefCone;
    kRefCone._Origin = vOrigin;
    kRefCone._CenterV = vDir;
    kRefCone._pCore = !pFormation && pLeader ? pLeader->_pCore : nullptr;
    kRefCone._Flags = 0;
    kRefCone._bActive = true;
    kRefCone._bRayOkay = true;
    CAICellEdge *pLeaderEdge = nullptr;
    const bool bCorner = CAITeamFireAction::IsCornerFire(nullptr, kRefCone, false, &pLeaderEdge, nullptr, nullptr,
            nullptr, pOutCornerTarget, nullptr, false, pOutCornerOrigin, false, 100.0f, pFormation != nullptr);
    if (pOutCorner)
        *pOutCorner = bCorner;
    const auto PosOf = [&](CAISoldier *pSoldier) {
        return pFormation ? pFormation->_Offsets[pSoldier->_FormationPos] + pFormation->_Origin
                          : pSoldier->GetFeetPos();
    };
    const ZeroVector3 vLeaderPos = PosOf(pLeader);
    if ((pFormation || !pLeaderEdge) &&
            !CAICellmap::Get().GetEdgeDataNearPoint(vLeaderPos, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                    &pLeaderEdge, nullptr, nullptr, nullptr))
        return false;

    // The member not yet downrange that stands closest to a point
    const auto Closest = [&](const ZeroVector3 &vPoint, bool bInVehicle) {
        CCore *pClosest = nullptr;
        float fClosestD = 1.0e36f;
        for (auto *n = _Soldiers.GetFirst(); n; n = n->next) {
            CAISoldier *const pSoldier = SoldierOf(n->info);
            if (!pSoldier || outDownRange.Find(n->info))
                continue;
            if (bInVehicle && !(pSoldier->_pVehicle && pSoldier->_pSoldier->_pCurrentWeapon &&
                                      pSoldier->_pSoldier->_pCurrentWeapon->IsMounted()))
                continue;
            const float d = (vPoint - PosOf(pSoldier)).GetLength();
            if (fClosestD > d) {
                pClosest = n->info;
                fClosestD = d;
            }
        }
        return pClosest;
    };
    const auto ChooseShooters = [&]() {
        if (bCorner) {
            if (pFormation) {
                if (pFormation->_bCornerFireFail)
                    return true;
            } else if (pOutCornerOrigin &&
                       !GetLeader()->PointReachable(vLeaderPos, GetLeader()->GetFeetPos(), false, nullptr, nullptr,
                               CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE, true, true, true,
                               CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true)) {
                return true;
            }
        }
        if (iNumShootersDesired < 3 && bCorner) {
            // Round a corner: by rank.
            CAISoldier *const pFirst = FindSoldierByRole(HighestRank(CAISoldier::ROLE_TEAMLEADER), false);
            if (pFirst)
                outDownRange.Append(pFirst->_pCore);
            if (iNumShootersDesired == 2 && pFirst) {
                CAISoldier *const pSecond =
                        FindSoldierByRole(HighestRank(static_cast<CAISoldier::TRole>(pFirst->_Role - 1)), false);
                if (pSecond && pSecond != pFirst)
                    outDownRange.Append(pSecond->_pCore);
            }
            return true;
        }
        if (pLeaderEdge) {
            const ZeroVector3 normal = pLeaderEdge->GetNormal();
            if (0.6f < Zero_abs(normal.z * vDir.z + normal.y * vDir.y + normal.x * vDir.x) &&
                    IsSingleFile(pLeaderEdge->GetEdgeVector(), pFormation)) {
                // In a row along the wall: from the middle outwards.
                const ZeroVector3 vCentroid = pFormation ? pFormation->GetCentroid() : GetCentroid();
                for (int i = 0; i < iNumShootersDesired; i++) {
                    CCore *const pClosest = Closest(vCentroid, false);
                    if (!pClosest)
                        break;
                    outDownRange.Append(pClosest);
                }
                return true;
            }
        }
        bool bSuccess = false;
        const ZeroVector3 vTarget =
                CAITeamFireAction::GenerateTargetPointFromRay(vOrigin, vDir, &bSuccess, true, false, 100.0f);
        if (!bSuccess)
            return false;
        const bool bInVehicle = pLeader->_pVehicle != nullptr;
        const int count = static_cast<int>(_Soldiers.GetCount());
        for (int i = count < iNumShootersDesired ? count : iNumShootersDesired; i > 0; i--) {
            CCore *const pClosest = Closest(vTarget, bInVehicle);
            if (!pClosest)
                break;
            outDownRange.Append(pClosest);
        }
        return true;
    };
    if (!ChooseShooters())
        return false;
    for (auto *n = _Soldiers.GetFirst(); n; n = n->next)
        if (SoldierOf(n->info) && !outDownRange.Find(n->info))
            outDefensive.Append(n->info);
    return true;
}

void CAITeam::ForceDuck() {
    ForSoldiers(this, [](CAISoldier *p) {
        if (CAISoldierFireAction *const pFire = p->GetSoldierFireActionPtr())
            pFire->_State = CAISoldierFireAction::STATE_BEGINLEANIN;
    });
}

bool CAITeam::HasSAW(bool bDeep) {
    if (AnySoldier(this, [](CAISoldier *p) { return p->GetWeapon() && p->GetWeapon()->_pParams->bCanSuppress; }))
        return true;
    // The first buddy team is asked twice, as in the original
    return bDeep && _bSplit && ((_pBuddyTeams[0] && _pBuddyTeams[0]->HasSAW(false)) ||
                                       (_pBuddyTeams[1] && _pBuddyTeams[0]->HasSAW(false)));
}

void CAITeam::SetBuddiesMoved(bool b) {
    _bBuddiesMoved = b;
}

void CAITeam::UpdateFullySplit() {
    if (GetRoot() != this)
        return;
    if (_bSplit && _bBuddiesMoved) {
        if (_bFullySplit)
            return;
        _pInventory->Split(_pBuddyTeams[0], _pBuddyTeams[1]);
        _bFullySplit = 1;
    } else {
        if (!_bFullySplit)
            return;
        CAISoldier *const pLeader = GetLeader();
        if (!pLeader)
            return;
        const ZeroVector3 pos = pLeader->GetFeetPos();
        for (auto *pNode = _Soldiers.first; pNode; pNode = pNode->next) {
            const ZeroVector3 &v = pNode->info->GetSoldier()->_CurPos;
            const float x = v.x - pos.x, z = v.z - pos.z;
            if (x * x + z * z > 100.0f)
                return;
        }
        _pInventory->Combine(_pBuddyTeams[0], _pBuddyTeams[1]);
        for (CAIBuddyTeam *pBuddies : _pBuddyTeams) {
            delete pBuddies->_pInventory;
            pBuddies->_pInventory = _pInventory;
            pBuddies->_bOwnInventory = 0;
        }
        _bFullySplit = 0;
    }
    ZeroList<CCore *> soldiers;
    GetSoldiersDeep(soldiers, false);
    for (auto *pNode = soldiers.first; pNode; pNode = pNode->next)
        if (CSoldier *const pSoldier = pNode->info->GetSoldier())
            pSoldier->_pPrimaryWeapon->_pInventory = pSoldier->GetInventory();
}

CAITeamAvoider *CAITeam::GetTeamAvoider(bool &bOutReady) {
    CAITeamAvoider *pAvoider = nullptr;
    if (CAITeamGetLOSAction *const pGetLOS = GetGetLOSActionPtr())
        pAvoider = &pGetLOS->_TeamAvoider;
    else if (CAITeamMoveFormationAction *const pMove = GetMoveFormationActionPtr())
        pAvoider = &pMove->_TeamAvoider;
    bOutReady = pAvoider ? pAvoider->_bReady : true;
    return pAvoider;
}

void CAITeam::UpdateVO(float dt) {
    CAISoldier *const pLeader = GetLeader();
    if (!_pLeaderAI)
        return;
    _VOCheckTime -= dt;                                             // also while the leader has no soldier
    if (!pLeader || _VOCheckTime > 0.0f)
        return;
    _VOCheckTime = 2.0f;
    const auto Say = [&](TVOMacroEventType kType) {
        MVOMacroEvent vo;
        vo._Type = kType;
        vo._TeamHandle = FindHandle();
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    };
    ZeroList<CAITeamHandle> kTeams;
    CAIManager::Get().GetTeamList(kTeams);
    for (auto *pNode = kTeams.first; pNode; pNode = pNode->next) {
        CAITeam *const pTeam = pNode->info.GetAITeam();
        if (!pTeam || pTeam == this)
            continue;
        CAISoldier *const pOther = pTeam->GetLeader();
        if (!pOther || pOther->IsHostileTo(*pLeader) || _TeamsGreeted.Find(pNode->info))
            continue;
        const ZeroVector3 a = pOther->GetFeetPos(), b = pLeader->GetFeetPos();
        const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
        if (x * x + y * y + z * z <= 100.0f && pOther->_pCore->_pControllingPlayer != _pLeaderAI->_pControllingPlayer) {
            Say(VOMACROEVENT_GREETOTHERPLAYER);
            _TeamsGreeted.Append(pNode->info);
        }
    }
    // Back together with a team it was away from for a minute
    const auto Greet = [&](CRC CFaction::*pGroup, float &fTimeAway, TVOMacroEventType kType) {
        CFactionManager &kFactions = CFactionManager::Get();
        CFaction *pFaction = kFactions.GetFaction(kFactions._crcSinglePlayerFaction);
        if (!pFaction)
            pFaction = kFactions.GetFaction(CRC("FirstFaction"));
        CAITeam *const pTeam = CAIManager::Get().GetTeamByCRC(pFaction->*pGroup, true);
        CAISoldier *const pOther = pTeam ? pTeam->GetLeader() : nullptr;
        if (pOther) {
            const ZeroVector3 a = pOther->GetFeetPos(), b = pLeader->GetFeetPos();
            const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
            if (x * x + y * y + z * z < 100.0f) {
                if (fTimeAway > 60.0f)
                    Say(kType);
                fTimeAway = 0.0f;
                return;
            }
        }
        fTimeAway += 2.0f;
    };
    if (!IsAlpha())
        Greet(&CFaction::_alphaGroup, _TimeAwayFromAlpha, VOMACROEVENT_GREETALPHA);
    if (!IsBravo())
        Greet(&CFaction::_bravoGroup, _TimeAwayFromBravo, VOMACROEVENT_GREETBRAVO);
    if (!IsCharlie())
        Greet(&CFaction::_charlieGroup, _TimeAwayFromCharlie, VOMACROEVENT_GREETCHARLIE);
    if (!IsDelta())
        Greet(&CFaction::_deltaGroup, _TimeAwayFromDelta, VOMACROEVENT_GREETDELTA);
}

bool CAITeam::FinishingMove() {
    ZeroVector3 kTarget;
    bool bFiring = false;
    if (CAITeamMoveFormationAction *const pMove = GetMoveFormationActionPtr()) {
        kTarget = pMove->_Data._ActionData.Target;
    } else {
        CAITeamFireAction *const pFire = GetFireActionPtr();
        if (!pFire || !pFire->_Data._bUseFromPoint)
            return false;
        kTarget = pFire->_Data._FromPoint;
        bFiring = true;
    }
    return AnySoldier(this, [&](CAISoldier *p) {
        return !p->IsOut() && (bFiring ? AnimIsMoving(p->_pSoldier->_pAnim)
                                       : CAISoldier::CloseToPoint(p->GetFeetPos(), kTarget, 2.0f));
    });
}

bool CAITeam::IsSplit() {
    return _bSplit;
}

bool CAITeam::IsPseudoSplit() {
    return _bSplit && !_bBuddiesMoved;
}

bool CAITeam::IsFullySplit() {
    return _bSplit && _bBuddiesMoved;
}

bool CAITeam::HaveRoomForFullTeamFire(const ZeroVector3 &vConeOrigin, const ZeroVector3 &vConeDir) {
    CAISoldier *const pLeader = SoldierOf(_pLeaderAI);
    if (!pLeader)
        return false;
    CFireSectorCone kFakeCone;
    kFakeCone._Origin = vConeOrigin;
    kFakeCone._CenterV = vConeDir;
    kFakeCone._pCore = _pLeaderAI;
    kFakeCone._Flags = 0;
    kFakeCone._bActive = true;
    kFakeCone._bRayOkay = true;
    if (CAITeamFireAction::IsCornerFire(pLeader, kFakeCone, false, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                true, nullptr, false, 100.0f, false))
        return false;
    if (GetRoot()->_bSplit && GetRoot()->_bBuddiesMoved)
        return true;
    CAITeam *const pRoot = GetRoot();
    int count = static_cast<int>(pRoot->_Soldiers.GetCount());
    for (CAIBuddyTeam *pBuddies : pRoot->_pBuddyTeams)
        if (pBuddies)
            count += pBuddies->GetSoldierCount(false);
    CAICellEdge *pEdge = nullptr;
    float fDistance = 0.0f;
    CCoverZone *const pZone = CRulesManager::Get().GetCoverZoneFromPoint(pLeader->GetFeetPos(), &fDistance, &pEdge);
    if (!pZone || !pEdge || !(fDistance < 2.0f))
        return true;
    const ZeroVector3 normal = pEdge->GetNormal();
    if (!((0.0f - normal.z) * vConeDir.z + (0.0f - normal.y) * vConeDir.y + (0.0f - normal.x) * vConeDir.x > 0.0f))
        return true;
    return !(static_cast<float>(count) * CAITuning::Get().FORMATION_LINEFORMATIONSPACING > pZone->GetLength());
}

void CAITeam::UpdateCuddle(float dt) {
    if (!(_CuddleTime > 0.0f))
        return;
    _CuddleTime -= dt;
    if (_CuddleTime > 0.0f)
        return;
    _CuddleTime = -1.0f;
    ZeroList<CCore *> kSoldiers, kRejects;
    GetRoot()->GetSoldiersDeep(kSoldiers, false);
    const ZeroVector3 vCuddlePos = _CuddleSpots.first->info;
    for (;;) {
        CAISoldier *pClosest = nullptr;
        float fClosest = 1e20f;
        for (auto *pNode = kSoldiers.first; pNode; pNode = pNode->next) {
            CAISoldier *const pSoldier = SoldierOf(pNode->info);
            if (kRejects.Find(pNode->info) || !pSoldier || pSoldier->IsOut())
                continue;
            const ZeroVector3 v = pSoldier->GetFeetPos();
            const float x = v.x - vCuddlePos.x, y = v.y - vCuddlePos.y, z = v.z - vCuddlePos.z;
            const float d = Zero_sqrt(x * x + y * y + z * z);
            if (d < fClosest) {
                fClosest = d;
                pClosest = pSoldier;
            }
        }
        if (!pClosest || pClosest->Cuddle(vCuddlePos))
            break;
        kRejects.Append(pClosest->_pCore);
    }
    auto it = _CuddleSpots.GetHead();
    _CuddleSpots.Remove(it);
    if (_CuddleSpots.GetCount() > 0)
        _CuddleTime = 0.25f;
}

void CAITeam::CuddleCheck(const ZeroList<ZeroVector3> &kPositions) {
    _CuddleTime = 2.0f;
    for (auto *pNode = kPositions.first; pNode; pNode = pNode->next)
        _CuddleSpots.Append(pNode->info);
}

CAITeam *CAITeam::GetTeamPtr() {
    return this;
}

bool CAITeam::Threat(CAIThreat &ioThreat) {
    return false;
}

bool CAITeam::IsHostileTo(CAIActor &Actor) {
    return false;
}

void CAITeam::SpecifyBuddyTeams(CAIBuddyTeam *pBuddyTeam0, CAIBuddyTeam *pBuddyTeam1) {
    _pBuddyTeams[0] = pBuddyTeam0;  // inlined
    _pBuddyTeams[1] = pBuddyTeam1;
}

ZeroList<CCore *> &CAITeam::GetSoldiers() {
    return _Soldiers;  // inlined
}

CAITeam *CAITeam::GetParent() {
    return this;
}

CAIBuddyTeam *CAITeam::GetBuddyTeam(int i) {
    return _pBuddyTeams[i];  // inlined
}

void CAITeam::SetLastFormationType(CAIFormationManager::TFormationType value) {
    _LastFormationType = value;  // inlined
}

CAIFormationManager::TFormationType CAITeam::GetLastFormationType() {
    return _LastFormationType;  // inlined
}

void CAITeam::SetLastFormationTarget(ZeroVector3 value) {
    _LastFormationTarget = value;  // inlined
}

ZeroVector3 CAITeam::GetLastFormationTarget() {
    return _LastFormationTarget;  // inlined
}

void CAITeam::SetLastFormationDir(ZeroVector3 value) {
    _LastFormationDir = value;  // inlined
}

ZeroVector3 CAITeam::GetLastFormationDir() {
    return _LastFormationDir;  // inlined
}

CAIThreatPool *CAITeam::GetThreatPool() {
    return &_ThreatPool;  // inlined
}

bool CAITeam::IsAllowedFireOrders() {
    return _bAllowFireOrders;  // inlined
}

void CAITeam::SetAllowedFireOrders(bool b) {
    _bAllowFireOrders = b;  // inlined
}

bool CAITeam::IsAllowedOrders() {
    return _bAllowOrders;  // inlined
}

void CAITeam::SetAllowedOrders(bool b) {
    _bAllowOrders = b;  // inlined
}

CFireSectorCone *CAITeam::GetFireSectorCones(int &iCount) {
    iCount = 5;  // inlined
    return _FireSectorCones;
}

CAITeam *CAITeam::GetRoot() {
    return this;
}

void CAITeam::SetPriorityTarget(CAIActor *value) {
    _pPriorityTarget = value;  // inlined
}

CAIActor *CAITeam::GetPriorityTarget() {
    return _pPriorityTarget;  // inlined
}

bool CAITeam::IsInventoryFullySplit() {
    return _bFullySplit;  // inlined
}

bool CAITeam::IsStandGround() {
    return _bStandGround != 0;  // inlined
}

void CAITeam::StandGround() {
    _bStandGround = 1;  // inlined
}

void CAITeam::DontStandGround() {
    _bStandGround = 0;  // inlined
}

void CAITeam::PushFormation(CAIFormation &formation) {}

void CAITeam::HoldFire() {
    _bHoldFire = 1;  // inlined
}

bool CAITeam::IsHoldFire() {
    return _bHoldFire != 0;  // inlined
}

void CAITeam::NoFreeFire() {
    _bNoFreeFire = 1;  // inlined
}

bool CAITeam::TookCoverRecently() {
    return _bTookCover;  // inlined
}

void CAITeam::TakingCover() {
    _bTookCover = 1;  // inlined
}

void CAITeam::NotTakingCover() {
    _bTookCover = 0;  // inlined
}

void CAITeam::SetPeeking(bool b) {
    _bAllowPeeking = b;  // inlined
}

bool CAITeam::AllowPeeking() {
    return _bAllowPeeking;  // inlined
}

bool CAITeam::IsSlowDesynced() {
    return _SlowDesyncTimeLeft > 0.0f;  // inlined
}

void CAITeam::SlowSync(float fTime) {
    _SlowDesyncTimeLeft = fTime;  // inlined
}

CInventory *CAITeam::GetInventory() {
    return _pInventory;  // inlined
}

void CAITeam::SetInventory(CInventory *pInventory, bool bOwn) {
    _pInventory = pInventory;  // inlined
    _bOwnInventory = bOwn;
}

void CAITeam::SetHUDTeamData(HUDTeamData *value) {
    _pHUDTeamData = value;  // inlined
}

HUDTeamData *CAITeam::GetHUDTeamData() const {
    return _pHUDTeamData;  // inlined
}

bool CAITeam::HaveBuddiesMoved() {
    return _bBuddiesMoved;  // inlined
}

bool CAITeam::IsSyncing() {
    return _bSyncing != 0;  // inlined
}

bool CAITeam::IsEnRoute() {
    return _MoveActionDepth > 0;  // inlined
}

void CAITeam::SanityCheck() {}

bool CAITeam::IsIgnoringVehicles() {
    return _bIgnoreVehicles;  // inlined
}

void CAITeam::SetIgnoringVehicles(bool b) {
    _bIgnoreVehicles = b;  // inlined
}

const char *CAITeam::GetDebugName() const {
    return "CAITeam";
}

CAITeamHandle CAITeam::FindHandle() {
    return CAIManager::Get()._teamHandleManager.FindAITeamHandle(this);
}

CAISquad *CAITeam::GetSquad() {
    return _pSquad;
}

void CAITeam::SetSquad(CAISquad *pSquad) {
    _pSquad = pSquad;
}

bool CAITeam::IsBuddyTeam() {
    return GetRoot() != this;
}

void CAITeam::FreeFire() {
    if (!_bNoFreeFire)
        _bHoldFire = 0;
}

}  // namespace fswth

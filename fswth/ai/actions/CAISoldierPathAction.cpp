#include "fswth/ai/actions/CAISoldierPathAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierMoveAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/props/CAnimGate.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierPathAction::CreateNewInstance, "CAISoldierPathAction");
CRC CAISoldierPathAction::_TypeName;

float CostToNode_Safer(unsigned short pA, unsigned short pB, unsigned short pL, void *pUnused) {
    CAIResourceManager &kManager = CAIResourceManager::Get();
    const CAILocalNode &kNodeA = *kManager._LocalNodePool.GetBlock(kManager._GraphNodePool.GetBlock(pA)->_NodeData);
    const CAILocalNode &kNodeB = *kManager._LocalNodePool.GetBlock(kManager._GraphNodePool.GetBlock(pB)->_NodeData);
    const float d = Distance(kNodeA._Point, kNodeB._Point);
    return kNodeB._pEdge->GetParentCell(nullptr)->IsVisited() ? d : d * 100.0f;
}

void CAISoldierPathAction::AvoidOtherSoldiers() {
    CAISoldier *pSoldier = GetSoldier();
    ZeroList<CCore *> coreList;
    if (CAISquad *pSquad = CAIManager::Get().GetSquad(pSoldier->_pCore->_cFaction))
        pSquad->GetCoreList(coreList);
    for (auto *n = coreList.GetFirst(); n; n = n->next) {
        CAISoldier *pOther = n->info->_pActor ? n->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pOther || pOther == pSoldier)
            continue;
        if (!pOther->_bLateMover) {
            if (!_Data._bAvoidTeammates && pOther->GetTeam() == pSoldier->GetTeam())
                continue;
            if (pOther->_pSoldier->IsMoving())
                continue;
        }
        if (pOther->IsFireZoneActive() && pOther->_pFireZone) {
            const CAIObstacle &kZone = *pOther->_pFireZone;
            CAIObstacle ob;
            ob._Type = CAIObstacle::DEATHZONE;
            ob._Pos = kZone._Pos;
            ob._Dir = kZone._Dir;
            ob._Radius = kZone._Radius;
            ob._pSourceCore = pOther->_pCore;
            AddPotentialObstacle(ob);
        }
        ZeroVector3 pos = pOther->GetFeetPos();
        ZeroVector3 facing;
        if (pOther->_bVirtual)
            facing = pOther->_VirtualFacing;
        else
            facing = ZeroVector3(Zero_sin(pOther->_pSoldier->_RequestedDir), 0.0f,
                    Zero_cos(pOther->_pSoldier->_RequestedDir));
        CAIObstacle ob(CAIObstacle::CIRCLE, pos, 0.7f, -facing, pOther->_pCore);
        AddPotentialObstacle(ob);
    }
    ConnectSiblings();
}

bool CAISoldierPathAction::Init(CAISoldierPathActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _State = STATE_INIT;
    _bAvoidPerformed = 0;
    _StuckTime = 0.0f;
    _StuckRetries = 0;
    _StairDepth = 0;
    _pMyLastStair = nullptr;
    CAISoldier *pSoldier = GetSoldier();
    if (CAISquad *pSquad = pSoldier->GetSquad())
        pSquad->AddDestination(pSoldier, _Data._Target);
    _Data._bCrossThresholds = 1;
    return true;
}

bool CAISoldierPathAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    _bTouchedStairs = 0;
    CAICell *pFrom = pSoldier->_pCell;
    CAICell *pTo = CAICellmap::Get().GetCell(_Data._Target, nullptr, 2.0f);
    if (pFrom && pTo && fabsf(pFrom->GetPlane() - pTo->GetPlane()) > 2.0f) {
        CHuman *pHuman = pSoldier->_pSoldier;
        pHuman->_StairsDir = pFrom->GetPlane() > pTo->GetPlane() ? CHuman::STAIRS_DOWN : CHuman::STAIRS_UP;
        pHuman->_StairsStart = pFrom->GetPlane() - 0.1f;
        pHuman->_StairsEnd = pTo->GetPlane() - 0.1f;
    }
    return true;
}

bool CAISoldierPathAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    if (_State == STATE_INIT) {
        if (pSoldier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            return true;
        CAIAction *pTeamAction = _Data._TeamAction.GetPtr();
        if (pTeamAction && !pTeamAction->ClearToMove(pSoldier) && _StuckRetries == 0)
            return true;
        if (_Data._StartDelay > 0.0f) {
            _Data._StartDelay -= dt;
            return true;
        }
        FindPath();
        _State = STATE_PATHFOLLOW;
        if (!_bFinished && _Path.TraversesStairs(_StairEdges))
            _CurStairEdge = _StairEdges.GetHead();
        return true;
    }
    if (_State != STATE_PATHFOLLOW)
        return true;

    const TWaypointStatus kStatus = CanReachNextWaypoint();
    if (!_Data._bHavePointList && kStatus != TWAYPOINT_CLEAR) {
        _StuckTime += dt;
        if (_StuckTime > 0.5f) {
            pSoldier->_pSoldier->StopMoving();
            _StuckRetries++;
            if (_StuckRetries < 10 && kStatus == TWAYPOINT_BLOCKED)
                _State = STATE_INIT;
            else
                End(AER_COMPLETED);
            return true;
        }
    } else {
        _StuckTime = 0.0f;
    }

    // The whole team climbs stairs without a stop
    bool bAnyTouchingStairs = false, bAnyCloseToStairs = false;
    CAITeam *pTeam = pSoldier->GetTeam();
    if (!pTeam)
        return true;
    ZeroList<CCore *> kSoldiers;
    pTeam->GetSoldiersDeep(kSoldiers, false);
    for (auto *n = kSoldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pOther = n->info->_pActor ? n->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pOther || pOther->IsOut() || !pOther->_pCell)
            continue;
        if (pOther->_pCell->IsStairs()) {
            bAnyTouchingStairs = true;
            break;
        }
        if (_StairEdges.GetCount() > 0 && _CurStairEdge.ptr) {
            CAICellEdge *pEdge = _CurStairEdge.ptr->info;
            if (pEdge->Distance(pOther->GetFeetPos(), nullptr) < 5.0f) {
                if (pOther == pSoldier && pEdge != _pMyLastStair) {
                    _StairDepth++;
                    _pMyLastStair = pEdge;
                }
                bAnyCloseToStairs = true;
            }
        }
    }
    if (pSoldier->_pCell && !pSoldier->_pCell->IsStairs() && _pMyLastStair) {
        _pMyLastStair = nullptr;
        _StairDepth--;
    }
    if (!_bTouchedStairs) {
        if (bAnyTouchingStairs)
            _bTouchedStairs = 1;
        if (bAnyCloseToStairs) {
            _bAtomic = 1;
            if (_CurStairEdge.ptr)
                _CurStairEdge.ptr = _CurStairEdge.ptr->next;
        }
    }
    int depth = 0;
    for (auto *n = kSoldiers.GetFirst(); n; n = n->next) {
        CAISoldier *pOther = n->info->_pActor ? n->info->_pActor->GetSoldierPtr() : nullptr;
        if (pOther && !pOther->IsOut())
            depth += pOther->GetStairDepth();
    }
    if (_bTouchedStairs && !bAnyTouchingStairs && !_Data._ActionData.bHotMove && depth == 0) {
        _bAtomic = 0;
        _bTouchedStairs = 0;
    }
    return true;
}

bool CAISoldierPathAction::End(TActionEndReason kReason) {
    CAISoldier *pSoldier = GetSoldier();
    pSoldier->_bAutoDoors = 0;
    CHuman *pHuman = pSoldier->_pSoldier;
    pHuman->_StairsStart = -0.1f;
    pHuman->_StairsEnd = -0.1f;
    pHuman->_StairsDir = CHuman::STAIRS_NONE;
    if (CAISquad *pSquad = pSoldier->GetSquad())
        pSquad->RemoveDestination(pSoldier);
    CAIAction::End(kReason);
    return true;
}

void CAISoldierPathAction::FindPath() {
    CAISoldier *pSoldier = GetSoldier();
    ZeroVector3 src = pSoldier->GetFeetPos();

    // The room behind the door next to the place the player pointed at is the only one the path may enter
    CRC kPortalLock;
    CAICell *pCell = CAICellmap::Get().GetCell(_Data._ActionData.Target, nullptr, 2.0f);
    if (pCell && pCell->_EdgeArray._Count) {
        const ZeroVector3 kTarget = _Data._ActionData.Target;
        CAICellEdge *pNearest = nullptr;
        float fNearest = 9.9999996e35f;
        ZeroList<CAICellEdge *> &kEdges = pCell->GetFullEdgeList();
        for (auto *n = kEdges.GetFirst(); n; n = n->next) {
            CAICellEdge *pEdge = n->info;
            if (pEdge->_pOtherCell && (pEdge->IsDoor() || !pEdge->_typeBits))
                continue;
            if (pEdge->IsDynamic() && !pEdge->GetParentCell(nullptr)->IsActive())
                continue;
            ZeroVector3 pointOnEdge;
            const float d = pEdge->Distance(kTarget, &pointOnEdge);
            if (d < fNearest) {
                fNearest = d;
                pNearest = pEdge;
            }
        }
        if (pNearest && pNearest->IsStairs())
            kPortalLock = pNearest->_pOtherCell->GetName();
    }

    const bool bShort = !_Data._bForcePath;
    auto *pCost = _Data._bSaferRoute ? &CostToNode_Safer : nullptr;
    CAIPathfinder &kFinder = CAIPathfinder::Get();
    if (!_Data._bHavePointList) {
        if (kFinder.Pathfind(&src, &_Data._Target, &_Path, _pCore, bShort, _Data._bCrossThresholds, pCost, nullptr,
                    nullptr, 0.0f, GRAPH_PEOPLE, true, &kPortalLock) == CAIAStar<unsigned short>::SEARCH_FAILURE) {
            End(AER_COMPLETED);
            return;
        }
    } else if (_Data._bPathThroughPoints) {
        for (auto *n = _Data._PointList.GetFirst(); n; n = n->next) {
            ZeroVector3 dest = n->info;
            CAIPath segment;
            if (kFinder.Pathfind(&src, &dest, &segment, _pCore, bShort, _Data._bCrossThresholds, pCost, nullptr,
                        nullptr, 0.0f, GRAPH_PEOPLE, true, &kPortalLock) ==
                    CAIAStar<unsigned short>::SEARCH_FAILURE) {
                End(AER_COMPLETED);
                return;
            }
            src = dest;
            _Path.Append(&segment);
        }
    } else if (_Data._bAutoTighten) {
        CAIPath pointPath;
        pointPath.BuildFromVectorList(pSoldier, &_Data._PointList);
        kFinder.Tighten(&pointPath, &_Path, true, _Data._bUseTightenAngle ? &_Data._TightenDot : nullptr);
    } else {
        _Path.BuildFromVectorList(pSoldier, &_Data._PointList);
    }

    if (!_bAvoidPerformed && g_bFormationAvoid) {
        AvoidOtherSoldiers();
        _bAvoidPerformed = 1;
    }
    kFinder.AdjustPathForObstacles(_Path, _PotentialObstacles);
    ZeroList<ZeroVector3> path;
    _Path.GetPointPath(path);
    if (_Data._Posture == MOVE_TELEPORT)
        _Data._Posture = pSoldier->ChooseMovePosture(&_Data._ActionData);
    CAISoldierMoveActionSetup setup(*pSoldier, path, _Data._FinalDir, _Data._Posture, _Data._FinalPosture,
            &_Data._TeamAction, false);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierMoveAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, AQT_ANYMOVE, this, false);
}

void CAISoldierPathAction::AddPotentialObstacle(CAIObstacle &Obstacle) {
    _PotentialObstacles.Prepend(Obstacle);
}

void CAISoldierPathAction::ConnectSiblings() {
    // The man and his fire zone are two obstacles of one actor
    for (auto *n = _PotentialObstacles.GetFirst(); n; n = n->next) {
        for (auto *o = _PotentialObstacles.GetFirst(); o; o = o->next) {
            if (n == o || !n->info._pSourceCore || !n->info._pSourceCore->_pActor || !o->info._pSourceCore ||
                    n->info._pSourceCore->_pActor != o->info._pSourceCore->_pActor)
                continue;
            n->info._pSibling = &o->info;
            o->info._pSibling = &n->info;
            break;
        }
    }
}

TWaypointStatus CAISoldierPathAction::CanReachNextWaypoint() {
    if (_Data._bSkipStuckCheck)
        return TWAYPOINT_CLEAR;
    CAISoldier *pSoldier = GetSoldier();
    CHuman *pHuman = pSoldier->_pSoldier;
    ZeroVector3 curWaypoint = pHuman->_CurWaypoint.ptr ? pHuman->_CurWaypoint.ptr->info._Pos : pHuman->_CurPos;
    curWaypoint.y += 0.5f;
    const ZeroVector3 feetPos = pSoldier->GetFeetPos();
    CAICellmap &kMap = CAICellmap::Get();
    CAICell *pCell = kMap.GetCell(feetPos, nullptr, 2.0f);
    CAICellEdge *pHitEdge = nullptr;
    if (!pCell || !kMap.LineCellCollides(pCell, &feetPos, &curWaypoint, nullptr, nullptr, &pHitEdge, true, nullptr,
                          nullptr, _pCore, false))
        return TWAYPOINT_CLEAR;
    if (pHitEdge->GetParentCell(nullptr)->IsDynamic()) {
        ZeroObject *pObject = static_cast<CAIDynamicCell *>(pHitEdge->GetParentCell(nullptr))->_pObject;
        if (pObject && pObject->GetTypeID() == CAnimGate::GetRttiTypeID())
            return TWAYPOINT_GATE;
    }
    return TWAYPOINT_BLOCKED;
}

void CAISoldierPathActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_VectorList(_PointList, pStream, pass);
    LoadSave_Values(pStream, pass, _TeamAction, _Target, _FinalDir, _Posture, _FinalPosture, _TightenDot, _StartDelay,
            _Flags);
}

void CAISoldierPathAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _Path.LoadSave(pStream, pass);
    LoadSave_List(_PotentialObstacles, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    LoadSave_EdgeList(_StairEdges, pStream, pass);
    LoadSave_Values(pStream, pass, _State, _StuckTime, _StuckRetries, _StairDepth, _pMyLastStair, _Flags);
    if (pass == LSP_SAVE) {
        int index = -1;
        if (_CurStairEdge.ptr) {
            index = 0;
            for (auto *n = _StairEdges.GetFirst(); n && n->info != _CurStairEdge.ptr->info; n = n->next)
                index++;
            if (index >= _StairEdges.GetCount())
                index = -1;
        }
        pStream->WriteBits(index, 32);
    } else if (pass == LSP_LOAD) {
        // The original compares with 1 instead of -1: a man at his second stair edge loses his place
        const int index = pStream->ReadBits(32);
        auto *n = _StairEdges.GetFirst();
        if (index != 1) {
            for (int i = index; i > 0 && n; i--)
                n = n->next;
            if (n)
                _CurStairEdge.ptr = n;
        }
    }
    ConnectSiblings();
}

CAISoldierPathAction *CAISoldierPathAction::GetSoldierPathPtr() {
    return this;
}

CAIPath &CAISoldierPathAction::GetPath() {
    return _Path;  // inlined
}

const ZeroVector3 &CAISoldierPathAction::GetDestination() {
    return _Data._Target;  // inlined
}

const ZeroVector3 &CAISoldierPathAction::GetDirection() {
    return _Data._FinalDir;  // inlined
}

bool CAISoldierPathAction::HavePath() {
    return _State == STATE_PATHFOLLOW;  // inlined
}

int CAISoldierPathAction::GetStairDepth() {
    return _StairDepth;  // inlined
}

CAISoldierPathActionSetup::CAISoldierPathActionSetup() {}

CAISoldierPathActionSetup::CAISoldierPathActionSetup(CAISoldier &SoldierAI, const ZeroVector3 &Target,
        const ZeroVector3 &FinalDir, TMovePosture Posture, TIdlePosture FinalPosture, bool bForcePath,
        CAIActionHandle *pTeamAction, ZeroList<ZeroVector3> *pKnownPath, bool bAvoidTeammates,
        bool bCrossThresholds, bool bSaferRoute, bool bPathThroughPoints, bool bSkipStuckCheck, bool bAutoTighten,
        float *pTightenDot, float startDelay)
    : CAIActionSetup(&SoldierAI) {
    _Target = Target;
    _FinalDir = FinalDir;
    _Posture = Posture;
    _FinalPosture = FinalPosture;
    _StartDelay = startDelay;
    _bForcePath = bForcePath;
    _bAvoidTeammates = bAvoidTeammates;
    _bCrossThresholds = bCrossThresholds;
    _bSaferRoute = bSaferRoute;
    _bPathThroughPoints = bPathThroughPoints;
    _bSkipStuckCheck = bSkipStuckCheck;
    _bAutoTighten = bAutoTighten;
    if (pTeamAction)
        _TeamAction = *pTeamAction;
    if (pTightenDot) {
        _bUseTightenAngle = 1;
        _TightenDot = *pTightenDot;
    }
    if (pKnownPath) {
        _bHavePointList = 1;
        for (auto *n = pKnownPath->GetFirst(); n; n = n->next)
            _PointList.Append(n->info);
    }
}

CRC CAISoldierPathAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierPathAction::GetDebugName() const {
    return "CAISoldierPathAction";
}

CAIAction *CAISoldierPathAction::CreateNewInstance() {
    return new CAISoldierPathAction;
}

}  // namespace fswth

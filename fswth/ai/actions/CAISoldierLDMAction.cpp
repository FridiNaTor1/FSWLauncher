#include "fswth/ai/actions/CAISoldierLDMAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierPeekAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierUseCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/script/CGroupMemberScript.h"

namespace fswth {

static ZeroVector3 PointAt(const ZeroList<ZeroVector3> &list, int n) {
    auto *node = list.GetFirst();
    for (; node && n > 0; n--)
        node = node->next;
    return node ? node->info : ZeroVector3();
}

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierLDMAction::CreateNewInstance, "CAISoldierLDMAction");
CRC CAISoldierLDMAction::_TypeName;

bool CAISoldierLDMAction::Init(CAISoldierLDMActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Path.Append(GetSoldier()->GetWorldPos());
    _Facings.Append(ZeroVector3(1.0f, 0.0f, 0.0f));
    _iCurrentDestNode = 1;
    _State = STATE_BEGINMOVE;
    return true;
}

bool CAISoldierLDMAction::Begin() {
    CAIAction::Begin();
    CAIPath path;
    ZeroList<ZeroVector3> tempPath;
    ZeroVector3 vSource = GetSoldier()->GetWorldPos();
    if (_Data._bHavePointList) {
        ZeroVector3 src = GetSoldier()->GetFeetPos();
        for (auto *n = _Data._PointList.GetFirst(); n; n = n->next) {
            ZeroVector3 dest = n->info;
            CAIPath segment;
            if (CAIPathfinder::Get().Pathfind(&src, &dest, &segment, _pCore, true, false, nullptr, nullptr, nullptr,
                        0.0f, GRAPH_PEOPLE, false, nullptr) == CAIAStar<unsigned short>::SEARCH_FAILURE)
                break;
            src = dest;
            path.Append(&segment);
        }
    } else {
        CAIPathfinder::Get().Pathfind(&vSource, &_Data._vDestination, &path, _pCore, true, false, nullptr, nullptr,
                nullptr, 0.0f, GRAPH_PEOPLE, false, nullptr);
    }
    for (auto *n = path._Path.GetFirst(); n; n = n->next)
        tempPath.Append(n->info._Point);
    CAICellmap::TPosCode positionCode = CAICellmap::POS_NOORDER;
    for (auto *n = tempPath.GetFirst(); n; n = n->next) {
        bool bHighVertex = false;
        CAICellEdge *pEdge = nullptr;
        CAICellmap::Get().GetEdgeDataNearPoint(n->info, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge,
                &positionCode, &bHighVertex, nullptr);
        if (positionCode != CAICellmap::POS_CORNER || !pEdge)
            continue;
        ZeroVector3 vFacing = (pEdge->_v2 - pEdge->_v1).GetNormalize();
        if (!bHighVertex)
            vFacing *= -1.0f;
        _Path.Append(n->info);
        _Facings.Append(vFacing);
    }
    if (!_Path.GetCount()) {
        End(AER_ABORTED);
        return true;
    }
    _Path.Append(_Data._vDestination);
    _Facings.Append(ZeroVector3(1.0f, 0.0f, 0.0f));
    return true;
}

bool CAISoldierLDMAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pSoldier = GetSoldier();
    bool bTooDangerous = false;
    switch (_State) {
    case STATE_BEGINMOVE: {
        if ((pSoldier->GetFeetPos() - PointAt(_Path, _iCurrentDestNode)).GetLength() < 6.0f)
            _iCurrentDestNode++;
        if (_iCurrentDestNode >= _Path.GetCount()) {
            End(AER_COMPLETED);
            return true;
        }
        const ZeroVector3 vDestination = PointAt(_Path, _iCurrentDestNode);
        if (_Data._fMaxGuts >= 0.0f) {
            if (pSoldier->CalcGuts(pSoldier->GetWorldPos(), vDestination) > _Data._fMaxGuts) {
                bTooDangerous = true;
                break;
            }
            if (CGroupMemberScript *pScript = pSoldier->_pCore->GetGroupMemberScript())
                if (!pScript->PositionClear(vDestination))
                    return true;
        }
        CAISoldierPathActionSetup setupMove(*pSoldier, vDestination, PointAt(_Facings, _iCurrentDestNode), MOVE_RUN,
                IDLE_KNL, false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
        _hAction = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setupMove);
        const TAIActionQueueType queueType = pSoldier->QueueAction(_hAction, AQT_DEFAULT, nullptr, false);
        if (_iCurrentDestNode != _Path.GetCount() - 1) {
            ZeroVector3 vPeek = vDestination;
            CAISoldierPeekActionSetup setupPeek(pSoldier, vPeek);
            _hAction =
                    CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPeekAction *>(nullptr), &setupPeek);
            pSoldier->QueueAction(_hAction, queueType, nullptr, false);
        }
        _State = STATE_MOVING;
        break;
    }
    case STATE_ENGAGE: {
        if (pSoldier->CalcGuts(pSoldier->GetWorldPos(), PointAt(_Path, _iCurrentDestNode)) <= _Data._fMaxGuts) {
            _State = STATE_BEGINMOVE;
            if (CAIAction *pAction = _hAction.GetPtr())
                pAction->End(AER_COMPLETED);
            return true;
        }
        if (_hAction.GetPtr())
            return true;
        CAIThreat *const pThreat = pSoldier->_ThreatTracker.ChooseThreat();
        if (!pThreat)  // the original reads through the null pointer here
            return true;
        ZeroVector3 vThreatPos = pThreat->_Pos;
        CAISoldierUseCoverActionSetup setup(pSoldier, COVER_EITHER, false, false, true, &vThreatPos, false, false,
                false, -1);
        _hAction = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierUseCoverAction *>(nullptr), &setup);
        pSoldier->QueueAction(_hAction, AQT_DEFAULT, nullptr, false);
        break;
    }
    case STATE_MOVING: {
        CAIAction *const pAction = _hAction.GetPtr();
        if (!pAction || pAction->_bFinished) {
            _State = STATE_BEGINMOVE;
            return true;
        }
        if (_Data._fMaxGuts < 0.0f || !pSoldier->_ThreatTracker.ChooseThreat())
            return true;
        bTooDangerous =
                pSoldier->CalcGuts(pSoldier->GetFeetPos(), PointAt(_Path, _iCurrentDestNode)) > _Data._fMaxGuts;
        break;
    }
    }
    if (bTooDangerous) {
        if (_Data._bAllowEngagement) {
            _State = STATE_ENGAGE;
            _hAction._ID = 0;
        } else {
            End(AER_ABORTED);
        }
    }
    return true;
}

bool CAISoldierLDMAction::End(TActionEndReason reason) {
    if (CAIAction *pAction = _hAction.GetPtr())
        pAction->End(AER_COMPLETED);
    return CAIAction::End(reason);
}

void CAISoldierLDMActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_VectorList(_PointList, pStream, pass);
    LoadSave_Values(pStream, pass, _vDestination, _fMaxGuts, _bAllowEngagement, _bHavePointList);
}

void CAISoldierLDMAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_VectorList(_Path, pStream, pass);
    LoadSave_VectorList(_Facings, pStream, pass);
    LoadSave_Values(pStream, pass, _hAction, _State, _iCurrentDestNode);
}

TAIActionQueueType CAISoldierLDMAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierLDMActionSetup::CAISoldierLDMActionSetup(CAISoldier *pSoldier, ZeroVector3 vDestination, float fMaxGuts,
        bool bAllowEngagement, ZeroList<ZeroVector3> *pPointList)
    : CAIActionSetup(pSoldier), _vDestination(vDestination), _fMaxGuts(fMaxGuts), _bAllowEngagement(bAllowEngagement),
      _bHavePointList(pPointList != nullptr) {  // inlined
    if (pPointList)
        for (auto *n = pPointList->GetFirst(); n; n = n->next)
            _PointList.Append(n->info);
}

CAISoldierLDMActionSetup::CAISoldierLDMActionSetup() {}

CRC CAISoldierLDMAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierLDMAction::GetDebugName() const {
    return "CAISoldierLDMAction";
}

CAIAction *CAISoldierLDMAction::CreateNewInstance() {
    return new CAISoldierLDMAction;
}

}  // namespace fswth

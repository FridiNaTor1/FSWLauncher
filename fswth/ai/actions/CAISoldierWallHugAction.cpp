#include "fswth/ai/actions/CAISoldierWallHugAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/LoadSaveValue.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierWallHugAction::CreateNewInstance, "CAISoldierWallHugAction");
CRC CAISoldierWallHugAction::_TypeName;

bool CAISoldierWallHugAction::Init(CAISoldierWallHugActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    return true;
}

TMovePosture CAISoldierWallHugAction::ChoosePorcupineRush(bool bHiV) {
    CAISoldier *pSoldier = GetSoldier();
    CAICellEdge *pEdge = _Data._pDestEdge ? _Data._pDestEdge : pSoldier->_pCellEdge;
    const ZeroVector3 along = pEdge->GetEdgeVector().GetNormalize();
    bool bHigh = bHiV;
    return pSoldier->ChooseSpecialRush(_Data._FinalDir, bHiV ? along : -along, &bHigh, false);
}

bool CAISoldierWallHugAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    CAICellEdge *pSourceEdge = _Data._pStartEdge ? _Data._pStartEdge : pSoldier->_pCellEdge;
    ZeroVector3 startPos = pSoldier->GetFeetPos();
    bool bHiV = _Data._bForceDir;
    // The original also gathers the prefix points here, but walks without them.
    if (!_Data._bUseForceDir &&
            !CAICellmap::Get().TraceWall(pSourceEdge, &startPos, _Data._pDestEdge, &_Data._Target, 9.9999996e35f, true,
                    true, &bHiV, false)) {
        End(AER_COMPLETED);
        return true;
    }
    const TMovePosture Posture = _Data._bUsePorcupineRush ? ChoosePorcupineRush(bHiV) : _Data._Posture;
    CAISoldierPathActionSetup setup(*pSoldier, _Data._Target, _Data._FinalDir, Posture, _Data._FinalPosture, false,
            &_Data._TeamAction, nullptr, _Data._bAutoShift, false, false, false, false, true, nullptr, 0.0f);
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
    return true;
}

void CAISoldierWallHugActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_VectorList(_PrefixList, pStream, pass);
    LoadSave_Values(pStream, pass, _TeamAction, _Target, _FinalDir, _pStartEdge, _pDestEdge, _HugDistance, _Posture,
            _FinalPosture, _bForceDir, _Flags);
}

void CAISoldierWallHugAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
}

CAISoldierWallHugActionSetup::CAISoldierWallHugActionSetup() {}

CAISoldierWallHugActionSetup::CAISoldierWallHugActionSetup(CAISoldier &SoldierAI, ZeroVector3 &Target,
        ZeroVector3 &FinalDir, CAICellEdge *pDestEdge, float HugDistance, TMovePosture Posture,
        TIdlePosture FinalPosture, ZeroList<ZeroVector3> *pPrefixList, CAIActionHandle *pTeamAction,
        CAICellEdge *pStartEdge, bool bForceAllEdges, bool bAutoShift, bool *pForceDir, bool bUsePorcupineRush)
    : CAIActionSetup(&SoldierAI) {
    _Target = Target;
    _FinalDir = FinalDir;
    _pStartEdge = pStartEdge;
    _pDestEdge = pDestEdge;
    _HugDistance = HugDistance;
    _Posture = Posture;
    _FinalPosture = FinalPosture;
    _bForceAllEdges = bForceAllEdges;
    _bAutoShift = bAutoShift;
    _bUsePorcupineRush = bUsePorcupineRush;
    if (pTeamAction)
        _TeamAction = *pTeamAction;
    if (pForceDir) {
        _bUseForceDir = 1;
        _bForceDir = *pForceDir;
    }
    if (pPrefixList) {
        _bUsePrefixList = 1;
        for (auto *n = pPrefixList->GetFirst(); n; n = n->next)
            _PrefixList.Append(n->info);
    }
}

CRC CAISoldierWallHugAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierWallHugAction::GetDebugName() const {
    return "CAISoldierWallHugAction";
}

CAIAction *CAISoldierWallHugAction::CreateNewInstance() {
    return new CAISoldierWallHugAction;
}

}  // namespace fswth

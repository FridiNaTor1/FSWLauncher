#include "fswth/script/behaviors/scriptbehaviors/CActivateCellEdge.h"

#include <cstdio>

#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateCellEdge> g_CActivateCellEdge("[CActivateCellEdgeDescriptor]");
ZeroList<CActivateCellEdge *> CActivateCellEdge::_ActiveBlocks;

void CActivateCellEdge::Cleanup() {
    _ActiveBlocks.RemoveAll();
}

CActivateCellEdge::CActivateCellEdge() {
    _bGhost = false;
    _bHumans = false;
    // Unset in the original
    _Edge = 0;
}

void CActivateCellEdge::SetEdgeStates() {
    // The last block of an edge counts.
    for (auto *node = _ActiveBlocks.GetFirst(); node;) {
        CActivateCellEdge *pBlock = node->info;
        node = node->next;
        if (pBlock->_crcCell == _crcCell && pBlock->_Edge == _Edge)
            _ActiveBlocks.Remove(pBlock);
    }
    _ActiveBlocks.Append(this);
    char szEdge[256];
    std::snprintf(szEdge, sizeof(szEdge), "_%d", _Edge);
    CRC crcEdge = _crcCell;
    crcEdge.Append(szEdge);
    if (_crcGroup.GetCRC() == 0 && !_bHumans)
        CAICellmap::Get().BlockEdge(crcEdge, CRC(), _bGhost, false);
    else
        CAICellmap::Get().BlockEdge(crcEdge, _crcGroup, false, _bHumans);
}

bool CActivateCellEdge::IsBlocking() {
    return _ActiveBlocks.Find(this) != nullptr;
}

void CActivateCellEdge::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    SetEdgeStates();
}

void CActivateCellEdge::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBit(IsBlocking());
    } else if (pass == LSP_LOAD) {
        if (pStream->ReadBit())
            SetEdgeStates();
    }
}

void CActivateCellEdge::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Cell", sToken)) {
        _crcCell = GetCRC(buf);
    } else if (!str::CompareNoCase("Edge", sToken)) {
        _Edge = GetInt(buf);
    } else if (!str::CompareNoCase("Group", sToken)) {
        _crcGroup = GetCRC(buf);
        if (_crcGroup == CRC("<None>"))
            _crcGroup = CRC();
        if (_crcGroup == CRC("none"))
            _crcGroup = CRC();
    } else if (!str::CompareNoCase("Ghost", sToken)) {
        _bGhost = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("HumansOnly", sToken)) {
        _bHumans = GetInt(buf) == 1;
    }
}

CScriptAction *CActivateCellEdge::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateCellEdge::GetDebugName() const {
    return "CActivateCellEdge";
}

}  // namespace fswth

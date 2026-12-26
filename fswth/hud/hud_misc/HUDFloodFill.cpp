#include "fswth/hud/hud_misc/HUDFloodFill.h"

#include <iterator>

#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Settings.h"
#include "fswth/objects/props/CAnimGate.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

local_players::PerPlayer<HUDFloodFill> g_HUDFloodFill;

// The only level where the PC version's mouse minds the gates: alone, and with other players
static bool IsArtsCenter() {
    const CSettings &settings = CSettings::Get();
    const CCampaign &campaign = CCampaignManager::Get().GetCampaign(settings._currentCampaign);
    const CRC name = campaign.GetLevel(settings._currentLevel).displayName;
    return name == CRC(int(0x865398ec)) || name == CRC(int(0x756b2d18));
}

void HUDFloodFill::PrepareForFill(CAICell *pInitialCell, const ZeroVector3 &Origin, float Radius, bool bPointer) {
    Reset();
    _pInitialCell = pInitialCell;
    _bPointer = bPointer;
    _bGates = !bPointer || IsArtsCenter();
    _Origin = Origin;
    _RadiusSq = Radius * Radius;
    ClearCellCursorFlags();
    if (pInitialCell && (bPointer || !DoesCellTouchGate(pInitialCell))) {
        pInitialCell->_Flags |= AICell::CURSOROK;
        Push(pInitialCell);
    }
}

void HUDFloodFill::ProcessNextCell() {
    if (!_Count)
        return;
    CAICell *pCell = _pCell[_Begin];
    Pop();
    const bool bGates = _bGates && (!_bPointer || DoesCellTouchGate(pCell));
    for (int i = 0; i < pCell->GetEdgeCount(); i++) {
        const CAICellEdge *pEdge = pCell->GetEdge(static_cast<unsigned char>(i));
        CAICell *pOther = pEdge ? pEdge->_pOtherCell : nullptr;
        if (!pOther)
            continue;
        // Only through doors and edges without anything on them
        const bool bStairs = _bPointer && (pEdge->_typeBits & AICellEdge::STAIRS);
        if (pEdge->_typeBits && !(pEdge->_typeBits & AICellEdge::DOOR_MASK) && !bStairs)
            continue;
        if ((pOther->_Flags & AICell::CURSOROK) || (bGates && DoesCellTouchGate(pOther)))
            continue;
        if (!(_bPointer && pCell == _pInitialCell) && !IsCellCloseEnough(pOther))
            continue;
        pOther->_Flags |= AICell::CURSOROK;
        if (!bStairs)
            Push(pOther);
    }
}

void HUDFloodFill::ClearCellCursorFlags() {
    if (ZeroList<CAICell *> *pCells = CAICellmap::Get()._CellList)
        for (auto iter = pCells->GetHead(); iter; ++iter)
            (*iter)->_Flags &= ~AICell::CURSOROK;
}

void HUDFloodFill::Push(CAICell *pCell) {
    if (_Count < std::size(_pCell))
        _pCell[(_Begin + _Count++) % std::size(_pCell)] = pCell;
}

void HUDFloodFill::Pop() {
    if (_Count) {
        _Begin = (_Begin + 1) % std::size(_pCell);
        --_Count;
    }
}

bool HUDFloodFill::IsCellCloseEnough(CAICell *pCell) const {
    for (int i = 0; i < pCell->GetEdgeCount(); i++) {
        const CAICellEdge *pEdge = pCell->GetEdge(static_cast<unsigned char>(i));
        if (!pEdge)
            continue;
        const float dx = pEdge->_v1.x - _Origin.x;
        const float dz = pEdge->_v1.z - _Origin.z;
        if (dx * dx + dz * dz < _RadiusSq)
            return true;
    }
    return false;
}

bool HUDFloodFill::DoesCellTouchGate(CAICell *pAICell) {
    for (auto iter = pAICell->GetDynamicCellList().GetHead(); iter; ++iter) {
        const CAIDynamicCell *pDynamic = *iter;
        if (pDynamic && pDynamic->_pObject && pDynamic->_pObject->IsTypeID(CAnimGate::GetRttiTypeID()))
            return true;
    }
    return false;
}

HUDFloodFill::HUDFloodFill() : _pCell{}, _Begin(0), _Count(0), _RadiusSq(0.0f), _pInitialCell(nullptr), _bPointer(false),
        _bGates(true) {}

void HUDFloodFill::Reset() {
    _Begin = 0;
    _Count = 0;
    _Origin = ZeroVector3(0.0f, 0.0f, 0.0f);
    _RadiusSq = 0.0f;
    _pInitialCell = nullptr;
}

bool HUDFloodFill::IsDone() const {
    return _Count == 0;
}

}  // namespace fswth

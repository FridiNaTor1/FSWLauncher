#include "fswth/ai/actions/CAISoldierClearAreaAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierClearAreaAction::CreateNewInstance, "CAISoldierClearAreaAction");
CRC CAISoldierClearAreaAction::_TypeName;

bool CAISoldierClearAreaAction::Init(CAISoldierClearAreaActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAISoldier *const pSoldier = _pCore->GetAISoldier();
    if (_Data._bUsePreferredDir) {
        // The side he already stands on or looks to
        const ZeroVector3 v = pSoldier->GetFeetPos() - _Data._Matrix.posit___;
        const float fSide = _Data._PreferredDir.z * v.z + _Data._PreferredDir.x * v.x;
        const ZeroVector3 vFacing = pSoldier->GetStopFacing();
        if ((_Data._PreferredDir.z * vFacing.z + vFacing.x * _Data._PreferredDir.x) * 1.5f + fSide < 0.0f)
            _Data._PreferredDir = -_Data._PreferredDir;
    }
    _StartDelay = pSoldier->CalcDesyncTime();
    ZeroVector3 feetPos = pSoldier->GetFeetPos();
    if (PointIsClear(feetPos)) {
        _ClearPos = feetPos;
        End(AER_COMPLETED);
        return true;
    }
    if (!FindClearPos(nullptr, _ClearPos))
        return false;
    const ZeroVector3 finalDir = (_ClearPos - feetPos).GetNormalizeXZ();
    CAISoldierPathActionSetup setup(*pSoldier, _ClearPos, finalDir, MOVE_RUN, pSoldier->IsStanding() ? IDLE_STD : IDLE_KNL,
            false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
    return true;
}

bool CAISoldierClearAreaAction::ClearPosAvailable(ZeroVector3 &pos) {
    CAISoldier *const pSoldier = _pCore->GetAISoldier();
    CAITeam *const pTeam = pSoldier->GetTeam();
    CAISquad *const pSquad = pTeam ? pTeam->GetRoot()->GetSquad() : nullptr;
    return !pSquad || (!pSquad->LocationTaken(pSoldier, pos) && !pSquad->DestinationTaken(pSoldier, pos, -1.0f));
}

bool CAISoldierClearAreaAction::PointIsClear(ZeroVector3 &point) {
    CAICell *const pCell = _pCore->GetAISoldier()->_pCell;
    if (pCell && pCell->IsIndoor())
        return true;
    const ZeroVector3 v = _Data._Matrix.UnrotateVector(ZeroVector3(point.x - _Data._Matrix.posit___.x, 0.0f, point.z - _Data._Matrix.posit___.z));
    return std::abs(v.x) > _Data._Extents.x || std::abs(v.z) > _Data._Extents.z;
}

bool CAISoldierClearAreaAction::FindClearPos(ZeroList<ZeroVector3> *pTakenList, ZeroVector3 &outP) {
    const ZeroVector3 &kExtents = _Data._Extents;
    const ZeroMatrix &kArea = _Data._Matrix;
    const ZeroVector3 starts[4] = {{-kExtents.x, 0.0f, -kExtents.z}, {kExtents.x, 0.0f, -kExtents.z},
            {kExtents.x, 0.0f, kExtents.z}, {-kExtents.x, 0.0f, kExtents.z}};
    const ZeroVector3 edges[4] = {{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}};
    const ZeroVector3 normals[4] = {{0.0f, 0.0f, -1.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}};
    CAISoldier *const pSoldier = _pCore->GetAISoldier();
    const ZeroVector3 feetPos = pSoldier->GetFeetPos();
    int remap[4] = {0, 1, 2, 3};
    if (_Data._bUsePreferredDir) {
        // The preferred side first, then the one across from it
        const ZeroVector3 dir = kArea.UnrotateVector(_Data._PreferredDir);
        int best = -1;
        float bestDot = -1e36f;
        for (int i = 0; i < 4; i++) {
            const float dot = normals[i].Dot(dir);
            if (dot > bestDot) {
                bestDot = dot;
                best = i;
            }
        }
        remap[0] = best;
        remap[1] = (best + 2) % 4;
        remap[2] = (best + 1) % 4;
        remap[3] = (best + 3) % 4;
    }
    const float snap = CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE;
    const float spacing = CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
    const ZeroVector3 local = kArea.UnrotateVector(feetPos - kArea.posit___);
    for (const int side : remap) {
        const ZeroVector3 &start = starts[side], &edge = edges[side], &normal = normals[side];
        const float roomLeft = Distance(start, starts[(side + 1) % 4]) - spacing;
        float shift = (local.z - start.z) * edge.z + edge.x * (local.x - start.x);
        float fAdd = 0.1f, fSign = 1.0f;
        bool bLower = false, bHigher = false;
        // To and fro along the side, starting where he is, until both ends are passed
        while (!bLower || !bHigher) {
            const bool bBelow = shift < 0.0f, bAbove = shift > roomLeft;
            bLower |= bBelow;
            bHigher |= bAbove;
            if (!bBelow && !bAbove) {
                ZeroVector3 tryPos = kArea.TransformVector(start + edge * (spacing * 0.5f) + normal * snap + edge * shift);
                if (PointIsClear(tryPos) && ClearPosAvailable(tryPos) &&
                        pSoldier->PointReachable(tryPos, feetPos, false, nullptr, nullptr, snap, true, true, false, spacing, true)) {
                    outP = tryPos;
                    return true;
                }
            }
            shift += fSign * fAdd;
            fAdd += 0.1f;
            fSign = -fSign;
        }
    }
    return false;
}

bool CAISoldierClearAreaAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    if (_StartDelay > 0.0f) {
        _StartDelay -= dt;
        if (!(_StartDelay < 0.0f))
            return true;
        _StartDelay = 0.0f;
    }
    if (!_Dependencies.first)
        End(AER_COMPLETED);
    return true;
}

void CAISoldierClearAreaActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Matrix, _Extents, _PreferredDir, _bUsePreferredDir);
}

void CAISoldierClearAreaAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _StartDelay, _ClearPos);
}

CAISoldierClearAreaActionSetup::CAISoldierClearAreaActionSetup() {}

ZeroVector3 &CAISoldierClearAreaAction::GetClearPos() {
    return _ClearPos;  // inlined
}

CAIAction *CAISoldierClearAreaAction::GetClearActionPtr() {
    return this;
}

TAIActionQueueType CAISoldierClearAreaAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierClearAreaActionSetup::CAISoldierClearAreaActionSetup(CAISoldier *pSoldier, const ZeroVector3 &areaExtents,
        const ZeroMatrix &areaMatrix, ZeroVector3 *pPreferredDir)
    : CAIActionSetup(pSoldier) {
    _pType = nullptr;
    _Extents = areaExtents;
    _Matrix = areaMatrix;
    _bUsePreferredDir = pPreferredDir != nullptr;
    if (pPreferredDir)
        _PreferredDir = *pPreferredDir;
}

CRC CAISoldierClearAreaAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierClearAreaAction::GetDebugName() const {
    return "CAISoldierClearAreaAction";
}

CAIAction *CAISoldierClearAreaAction::CreateNewInstance() {
    return new CAISoldierClearAreaAction;
}

}  // namespace fswth

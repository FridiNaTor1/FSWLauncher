#include "fswth/ai/CAIFormationManager.h"

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/cellmap/CAICellmap.h"

namespace fswth {

void CAIFormationManager::Setup() {
    static const ZeroVector3 offsetPatterns[FORMATIONCOUNT][5] = {
            {},
            {{2.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {}, {-2.0f, 0.0f, 0.0f}},
            {{0.0f, 0.0f, -3.0f}, {0.0f, 0.0f, -2.0f}, {0.0f, 0.0f, -1.0f}, {}, {0.0f, 0.0f, -4.0f}},
            {{2.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {}, {-2.0f, 0.0f, 0.0f}},
            {{-2.0f, 0.0f, -2.0f}, {-1.0f, 0.0f, -1.0f}, {1.0f, 0.0f, -1.0f}, {}, {0.0f, 0.0f, -3.0f}},
            {{-0.4f, 0.0f, 0.4f}, {0.4f, 0.0f, 0.4f}, {-0.4f, 0.0f, -0.4f}, {0.4f, 0.0f, -0.4f}, {}},
            {{0.0f, 0.0f, -4.0f}, {0.0f, 0.0f, -3.0f}, {-1.0f, 0.0f, 0.0f}, {}, {0.0f, 0.0f, -5.0f}},
            {{0.0f, 0.0f, 0.8f}, {0.0f, 0.0f, -0.8f}, {0.8f, 0.0f, 0.0f}, {-0.8f, 0.0f, 0.0f}, {-0.8f, 0.0f, -0.8f}},
            {},
            {},
    };
    for (int i = 0; i < FORMATIONCOUNT; ++i) {
        for (int k = 0; k < 5; ++k)
            _offsetPatterns[i][k] = offsetPatterns[i][k];
        _Flags[i] = FLAGS_NONE;
    }
    cacheFitToPoint.Reset();
    cacheFitToCorner.Reset();
    cacheFitToWindow.Reset();
    cacheFitToTerrain.Reset();
    cacheFitToBody.Reset();
}

void CAIFormationManager::GetStandardOffset(ZeroVector3 &outVector, int type, unsigned short positionIndex,
        const ZeroVector3 &dir, bool bFlipped) {
    const ZeroVector3 &localOffset = _offsetPatterns[type][positionIndex];
    const float fSide = bFlipped ? 0.0f - localOffset.x : localOffset.x;
    outVector.x = localOffset.z * dir.x + fSide * dir.z;
    outVector.y = 0.0f;
    outVector.z = localOffset.z * dir.z - fSide * dir.x;
}

CAIFormationManager::TFormationType CAIFormationManager::ChooseFormationType(CAICellmap::TPosCode posCode) {
    switch (posCode) {
    case CAICellmap::POS_WALL:
    case CAICellmap::POS_CUBBY:
        return FILE_LEADERMIDDLE;
    case CAICellmap::POS_CORNER:
    case CAICellmap::POS_STAIRS:
        return FILE_LEADERFRONT;
    case CAICellmap::POS_WINDOW:
        return FILE_WINDOW;
    default:
        return VEE;
    }
}

CAIFormationManager &CAIFormationManager::Get() {
    static CAIFormationManager manager;
    return manager;
}

bool CAIFormationManager::ComputeFormation(CAIManager::ActionData *pActionData, CAITeam *pTeam,
        CAIFormation &outFormation) {
    CAITeamMoveFormationActionSetup setup(*pTeam, pActionData, ChooseFormationType(pActionData->PosCode), false, false,
            false, nullptr, true, false, false, false, nullptr, true, nullptr, false, true, false, 0.0f, true, false,
            IDLE_NONE, false, false);
    setup._bComputeFormationOnly = true;
    CAIActionHandle actionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
    CAIAction *pAction = actionH.GetPtr();
    if (!pAction)
        return false;
    outFormation = *pAction->GetTargetFormation();
    outFormation._Included[4] = false;
    return true;
}

void CAIFormationManager::Cleanup() {}

}  // namespace fswth

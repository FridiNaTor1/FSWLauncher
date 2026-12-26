#include "fswth/script/feats/CReprimands.h"

#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

// More than three within a minute of the first, or more than ten in all
void CCivKiller::SearchForFeat(CScoreTarget *pTarget) {
    if (!pTarget)
        return;
    int all = 0, row = 0;
    float first = 0.0f;
    ZeroList<CScoreAction *> &actions = CScoreManager::Get()._scoreActionList;
    for (auto it = actions.GetHead(); it.GetNode(); ++it) {
        CScoreAction &action = **it;
        if ((action._type != CScoreAction::KILL && action._type != CScoreAction::INCAPACITATION) ||
                action.GetDestType() != CCore::CT_CIVILIAN || !pTarget->IsEquivalentTo(action._pSource))
            continue;
        all++;
        if (row && action._fTime - first < 60.0f) {
            row++;
            continue;
        }
        if (row > 3)
            break;
        row = 1;
        first = action._fTime;
    }
    if (all > 10 || row > 3)
        RecordFeat(pTarget);
}

void CTeamKiller::SearchForFeat(CScoreTarget *pTarget) {
    if (!pTarget)
        return;
    ZeroList<CScoreAction *> &actions = CScoreManager::Get()._scoreActionList;
    for (auto it = actions.GetHead(); it.GetNode(); ++it) {
        CScoreAction &action = **it;
        const CCore *pDest = action.GetDestCore();
        if (action._pSource && pDest && pTarget->IsEquivalentTo(action._pSource) &&
                action._pSource->_cFaction == pDest->_cFaction &&
                (action._type == CScoreAction::KILL || action._type == CScoreAction::INCAPACITATION) &&
                pDest->_eType != CCore::CT_CIVILIAN)
            RecordFeat(pTarget);
    }
}

void CPwned::SearchForFeat(CScoreTarget *pTarget) {
    CScoreManager &scores = CScoreManager::Get();
    if (CScriptManager::Get()._bGameOver && scores._cWinningFaction != pTarget->_cFaction && !scores.GetKills(pTarget))
        RecordFeat(pTarget);
}

CCivKiller::CCivKiller() {
    _featType = FEAT_CIV_OVERKILL;
}

CTeamKiller::CTeamKiller() {
    _featType = FEAT_TEAMKILL;
}

CPwned::CPwned() {
    _featType = FEAT_LEVEL_LOST_NO_KILLS;
}

CCivKiller::~CCivKiller() = default;
CTeamKiller::~CTeamKiller() = default;
CPwned::~CPwned() = default;

}  // namespace fswth

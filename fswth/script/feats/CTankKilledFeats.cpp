#include "fswth/script/feats/CTankKilledFeats.h"

#include "fswth/managers/CScoreManager.h"

namespace fswth {

void CTankKilledFeat::SearchForFeat(CScoreTarget *pTarget) {
    ZeroList<CScoreAction *> &actions = CScoreManager::Get()._scoreActionList;
    for (auto it = actions.GetHead(); it.GetNode(); ++it) {
        CScoreAction &action = **it;
        const CCore *pDest = action.GetDestCore();
        if (action._type == CScoreAction::KILL && pDest && pTarget->IsEquivalentTo(action._pSource) &&
                action._pSource->_cFaction != pDest->_cFaction && action.GetDamageScoreType() == _eDamageScoreType &&
                pDest->_eType == CCore::CT_VEHICLE)
            RecordFeat(pTarget);
    }
}

CTankKilledFeat::CTankKilledFeat(DAMAGE_SCORE_TYPE eDamageScoreType) : _eDamageScoreType(eDamageScoreType) {}

CTankKilledFeat::~CTankKilledFeat() = default;

}  // namespace fswth

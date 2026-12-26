#include "fswth/script/feats/CMultikillFeat.h"

#include "fswth/managers/CScoreManager.h"

namespace fswth {

CMultikillFeat::CMultikillFeat() : _iMinKills(4), _iMaxKills(7) {}

CMultikillFeat::~CMultikillFeat() = default;

bool CMultikillFeat::DamageIsExplosive(DAMAGE_SCORE_TYPE damageType) {
    return damageType == DAMAGE_ST_RPG || damageType == DAMAGE_ST_TANKSHELL || damageType == DAMAGE_ST_GRENADE;
}

// Kills by one blast: within a fifth of a second of the first
void CMultikillFeat::SearchForFeat(CScoreTarget *pTarget) {
    float first = 0.0f;
    int kills = 0;
    const auto ended = [&] {
        if (kills >= _iMinKills && kills <= _iMaxKills)
            RecordFeat(pTarget);
    };
    ZeroList<CScoreAction *> &actions = CScoreManager::Get()._scoreActionList;
    for (auto it = actions.GetHead(); it.GetNode(); ++it) {
        CScoreAction &action = **it;
        if (!DamageIsExplosive(action.GetDamageScoreType()) ||
                (action._type != CScoreAction::KILL && action._type != CScoreAction::INCAPACITATION) ||
                !pTarget->IsEquivalentTo(action._pSource) || pTarget->IsEquivalentTo(action._pDestination))
            continue;
        if (kills && action._fTime - first <= 0.2f) {
            kills++;
            continue;
        }
        if (kills)
            ended();
        kills = 1;
        first = action._fTime;
    }
    ended();
}

void CMultikillFeat::SetMinKills(int iKills) {
    _iMinKills = iKills;
}

void CMultikillFeat::SetMaxKills(int iKills) {
    _iMaxKills = iKills;
}

}  // namespace fswth

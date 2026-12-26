#include "fswth/script/feats/CGameFinishedFeats.h"

#include <algorithm>

#include "fswth/ai/CAIActor.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

static bool LevelWon(const CScoreTarget &target) {
    return CScoreManager::Get()._cWinningFaction == target._cFaction && CScriptManager::Get()._bGameOver;
}

static bool WonWithoutLosses(CScoreTarget *pTarget, TDifficulty difficulty) {
    return LevelWon(*pTarget) && CRulesManager::Get()._Difficulty == difficulty &&
            CScoreManager::Get().GetDeaths(pTarget) == 0 && !CCampaignManager::Get().IsVSMultiplayer();
}

void CLvlWonNoLossesAuthenticFeat::SearchForFeat(CScoreTarget *pTarget) {
    if (WonWithoutLosses(pTarget, DIFFICULTY_IRON))
        RecordFeat(pTarget);
}

void CLvlWonHalfCoresNeverFiredFeat::SearchForFeat(CScoreTarget *pTarget) {
    int used = 0, fired = 0;
    if (pTarget->_type == CScoreTarget::PLAYER && LevelWon(*pTarget))
        if (CPlayer *pPlayer = CPlayerManager::Get().GetPlayer(pTarget->GetNetUserID()))
            for (auto it = pPlayer->_controlledCoreList.GetHead(); it.GetNode(); ++it) {
                used += (*it)->_coreStats._fTimeAlive > 0.0f;
                fired += (*it)->_coreStats._fTimeEngaging > 0.0f;
            }
    if (fired < used / 2)
        RecordFeat(pTarget);
}

void CPwnage::SearchForFeat(CScoreTarget *pTarget) {
    CScoreManager &scores = CScoreManager::Get();
    if (!CCampaignManager::Get().IsVSMultiplayer() || !CScriptManager::Get()._bGameOver || scores.GetDeaths(pTarget))
        return;
    int best = 0;
    ZeroList<CPlayer *> &players = CPlayerManager::Get()._PlayerList;
    for (auto it = players.GetHead(); it.GetNode(); ++it) {
        const CScoreTarget *pOther = scores.FindPlayerScoreTarget((*it)->_playerID);
        if (pOther && pOther->GetNetUserID()._UniqueID != pTarget->GetNetUserID()._UniqueID)
            best = std::max(best, scores.GetKills(pOther));
    }
    if (best < scores.GetKills(pTarget))
        RecordFeat(pTarget);
}

void CLvlWonNoLoadsSgtMajor::SearchForFeat(CScoreTarget *pTarget) {
    if (WonWithoutLosses(pTarget, DIFFICULTY_HARD))
        RecordFeat(pTarget);
}

void CLvlWonOneCharacterLeftFeat::SearchForFeat(CScoreTarget *pTarget) {
    if (!LevelWon(*pTarget))
        return;
    const CPlayer *pPlayer = CPlayerManager::Get().GetPlayer(pTarget->GetNetUserID());
    if (!pPlayer)
        return;
    int left = 0;
    ZeroList<CAIActor *> &actors = CSpawnManager::Get()._aiActorList;
    for (auto it = actors.GetHead(); it.GetNode(); ++it)
        left += !(*it)->IsOut() && (*it)->_pCore->_pControllingPlayer == pPlayer;
    if (left == 1)
        RecordFeat(pTarget);
}

CLvlWonNoLossesAuthenticFeat::CLvlWonNoLossesAuthenticFeat() {
    _featType = FEAT_LEVEL_WON_AUTHENTIC_NO_LOSSES;
}

CLvlWonHalfCoresNeverFiredFeat::CLvlWonHalfCoresNeverFiredFeat() {
    _featType = FEAT_HALF_CHARACTERS_NEVER_FIRE;
}

CPwnage::CPwnage() {
    _featType = FEAT_MULTIPLAYER_OWNAGE;
}

CLvlWonNoLoadsSgtMajor::CLvlWonNoLoadsSgtMajor() {
    _featType = FEAT_FINISH_SGTMAJOR;
}

CLvlWonOneCharacterLeftFeat::CLvlWonOneCharacterLeftFeat() {
    _featType = FEAT_LEVEL_WON_SINGLE_SURVIVOR;
}

CLvlWonNoLossesAuthenticFeat::~CLvlWonNoLossesAuthenticFeat() = default;
CLvlWonHalfCoresNeverFiredFeat::~CLvlWonHalfCoresNeverFiredFeat() = default;
CPwnage::~CPwnage() = default;
CLvlWonNoLoadsSgtMajor::~CLvlWonNoLoadsSgtMajor() = default;
CLvlWonOneCharacterLeftFeat::~CLvlWonOneCharacterLeftFeat() = default;

}  // namespace fswth

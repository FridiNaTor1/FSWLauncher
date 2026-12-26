#include "fswth/script/feats/CKillStreakFeat.h"

#include "fswth/managers/CScoreManager.h"

namespace fswth {

CKillStreakFeat::CKillStreakFeat() : _fMinStreakTime(2.0f), _fMaxStreakTime(7.0f), _fMaxDownTime(30.0f) {}

CKillStreakFeat::~CKillStreakFeat() = default;

// Kills that follow each other without a break: how long the row lasts decides
void CKillStreakFeat::SearchForFeat(CScoreTarget *pTarget) {
    float first = 0.0f, last = 0.0f;
    bool running = false;
    const auto ended = [&](float end) {
        if (end - first < _fMaxStreakTime && end - first >= _fMinStreakTime)
            RecordFeat(pTarget);
    };
    ZeroList<CScoreAction *> &actions = CScoreManager::Get()._scoreActionList;
    for (auto it = actions.GetHead(); it.GetNode(); ++it) {
        const CScoreAction &action = **it;
        if ((action._type != CScoreAction::KILL && action._type != CScoreAction::INCAPACITATION) ||
                !pTarget->IsEquivalentTo(action._pSource) || pTarget->IsEquivalentTo(action._pDestination))
            continue;
        if (!running || action._fTime - last > _fMaxDownTime) {
            // (a row that broke off counts up to the kill after the break)
            if (running)
                ended(action._fTime);
            running = true;
            first = action._fTime;
        }
        last = action._fTime;
    }
    ended(last);
}

void CKillStreakFeat::SetMinStreakTime(float fTime) {
    _fMinStreakTime = fTime;
}

void CKillStreakFeat::SetMaxStreakTime(float fTime) {
    _fMaxStreakTime = fTime;
}

void CKillStreakFeat::SetMaxDownTime(float fTime) {
    _fMaxDownTime = fTime;
}

}  // namespace fswth

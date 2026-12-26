#include "fswth/script/feats/CFeat.h"

#include "fswth/managers/CScoreManager.h"

namespace fswth {

CFeat::CFeat() : _featType(FEAT_UNKNOWN) {}

CFeat::~CFeat() = default;

void CFeat::RecordFeat(CScoreTarget *pScoreTarget) {
    if (pScoreTarget)
        pScoreTarget->RecordFeat(static_cast<unsigned char>(_featType));
}

void CFeat::SearchForFeat(CScoreTarget *) {}

void CFeat::SetFeatIndex(CFeat::TFeatType featType) {
    _featType = featType;
}

}  // namespace fswth

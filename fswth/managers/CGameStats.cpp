#include "fswth/managers/CGameStats.h"

#include "fswth/runtime/unported.h"

namespace fswth {

CAveragedStat::CAveragedStat() {
    _fAverage = 0.0f;
    _iNum = 0;
    _fMin = 0.0f;
    _fMax = 0.0f;
}

void CAveragedStat::ClearData() {
    _fAverage = 0.0f;
    _iNum = 0;
    _fMin = 0.0f;
    _fMax = 0.0f;
}

void CAveragedStat::SetValue(float fNewValue) {
    _fAverage = fNewValue;
    _iNum = 1;
    _fMin = fNewValue;
    _fMax = fNewValue;
}

void CAveragedStat::Merge(const CAveragedStat &other) {
    UNPORTED("CAveragedStat::Merge");  // no caller in the original
}

void CAveragedStat::SetID(const char *pID) {
    UNPORTED("CAveragedStat::SetID");  // no caller in the original
}

void CAveragedStat::Save(ZeroFile &file) {
    UNPORTED("CAveragedStat::Save");  // no caller in the original
}

void CAveragedStat::Load(char *buffer) {
    UNPORTED("CAveragedStat::Load");  // no caller in the original
}

const char *CAveragedStat::GetID() {
    UNPORTED_RETURN("CAveragedStat::GetID", const char *);  // no caller in the original
}

}  // namespace fswth

#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CAveragedStat {
public:
    CAveragedStat();
    void ClearData();
    void SetValue(float fNewValue);
    void Merge(const CAveragedStat &other);
    void SetID(const char *pID);
    const char *GetID();
    void Save(ZeroFile &file);
    void Load(char *buffer);

    char _ID[12];
    float _fAverage;
    int _iNum;
    float _fMin;
    float _fMax;
};

}  // namespace fswth

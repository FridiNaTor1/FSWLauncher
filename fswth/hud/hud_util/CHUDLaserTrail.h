#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CHUDLaserTrail {
public:
    struct CLine {
        ZeroVector3 _P_[2];
        ZeroColor _Color[2];
    };

    CHUDLaserTrail(const CHUDLaserTrail &) = default;
    CHUDLaserTrail();
    ~CHUDLaserTrail() = default;
    void Clear();
    void Submit(ZeroCamera *pCam);
    void MoveTo(const ZeroVector3 &, ZeroColor);
    void LineTo(const ZeroVector3 &Pos, ZeroColor);
    void LineToClean(const ZeroVector3 &Pos, ZeroColor);
    void Reset();
    void AddBreak();
    void MoveToIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor, ZeroColor);
    void LineToIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor, ZeroColor);
    void LineToCleanIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor, ZeroColor);
    static void CalcIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor, ZeroColor, ZeroVector3 &,
            ZeroColor &);
    void SetAlpha(float);
    float GetAlpha() const;
    void SetDecayRatio(float);
    float GetDecayRatio() const;
    void SetCleanThresh(float);
    float GetCleanThresh() const;
    unsigned int GetLineCount() const;
    static void Cleanup();
    static unsigned int GetNext(unsigned int);
    static unsigned int GetPrev(unsigned int);
    void UpdateMaxLen();
    CHUDLaserTrail &operator=(const CHUDLaserTrail &) = default;

    CHUDLaserTrail::CLine _Lines[256];
    unsigned int _HeadIdx;
    unsigned int _TailIdx;
    unsigned int _MaxLen;
    float _Alpha;
    float _DecayRatio;
    float _CleanThresh;
    ZeroVector3 _LastPos;
    ZeroVector3 _LastLastPos;
    ZeroColor _LastColor;
    bool _bBreak;
    static const unsigned int LINE_ARRAY_SIZE_LOG2;
    static const unsigned int LINE_ARRAY_SIZE;
    static const unsigned int LINE_ARRAY_MASK;
};

}  // namespace fswth

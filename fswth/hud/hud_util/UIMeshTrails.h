#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"

namespace fswth {

class CUIMeshTrails {
public:
    enum : int {
        MAX_TRAILS = 8,
    };
    struct CTrailItem {
        CTrailItem();
        ~CTrailItem();

        ZeroMatrix _Mat;
        float _Alpha;
    };

    CUIMeshTrails(const CUIMeshTrails &) = default;
    CUIMeshTrails();
    ~CUIMeshTrails();
    void RecordTrail(const CUIMesh &);
    void RecordTrail(const ZeroMatrix &Mat, float Alpha);
    void ClearTrails();
    void Update(float dt);
    void Submit(ZeroCamera *pCam, CUIMesh &RenderMesh);
    void SetDecayFactor(float);
    float GetDecayFactor();
    void SetTrailLimit(int);
    int GetTrailLimit();
    CUIMeshTrails &operator=(const CUIMeshTrails &) = default;

    CUIMeshTrails::CTrailItem _Trails[8];
    float DecayFactor;
    int TrailCount;
    int TrailLimit;
    float _SinceRecord;
};

}  // namespace fswth

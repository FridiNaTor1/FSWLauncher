#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/sound/CAmbientSound.h"

namespace fswth {

struct WLD3DSound {
    ZeroMatrix matrix;
    CRC cue;
    float minDist;
    float maxDist;
    float frequency;
    float frequencyModifier;
    float distance;
    bool volumeControl;
    bool timeTrigger;
    bool distanceTrigger;
    bool once;
    bool complex;
};

class CPositionedAmbientSound : public CAmbientSound {
public:
    static bool ParseAndCreate(WLD3DSound *desc);
    static CPositionedAmbientSound *AddSound(CRC, const ZeroMatrix &, bool);
    virtual void Pause(bool bPause) override;
    CPositionedAmbientSound(const CPositionedAmbientSound &) = default;
    CPositionedAmbientSound(CRC, const ZeroMatrix &, bool);
    virtual ~CPositionedAmbientSound();
    virtual bool Update(float fDelta) override;
    void SetFake3D(float, float, bool);
    void SetDistanceTrigger(float);
    float CalcVolume(float fDistance);
    CPositionedAmbientSound &operator=(const CPositionedAmbientSound &) = default;

    bool _bFake3D;
    bool _bComplex;
    float _fInnerRadius;
    float _fOuterRadius;
    bool _bDistanceTrigger;
    float _fDistance;
    const ZeroMatrix _kMatrix;
    CSoundController *_pController;
    CSoundSource *_pSource;
};

}  // namespace fswth

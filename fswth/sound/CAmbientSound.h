#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

struct WLD2DSound {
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
};

class CAmbientSound {
public:
    static bool ParseAndCreate(WLD2DSound *desc);
    static void UpdateAll(float fTime);
    static void Cleanup();
    static CAmbientSound *AddSound(CRC, bool);
    static CAmbientSound *FindSound(CRC);
    virtual void Pause(bool bPause);
    static float GetRandom();
    CAmbientSound(const CAmbientSound &) = default;
    CAmbientSound(CRC, bool);
    virtual ~CAmbientSound();
    virtual bool Update(float fDelta);
    void SetTimeTrigger(float, float);
    CAmbientSound &operator=(const CAmbientSound &) = default;

    const CRC _crcName;
    float _fTime;
    bool _bTimeTrigger;
    float _fDelay;
    float _fDelayVariance;
    bool _bPaused;
    const bool _bSingleTrigger;
    static ZeroList<CAmbientSound *> _kSounds;
};

}  // namespace fswth

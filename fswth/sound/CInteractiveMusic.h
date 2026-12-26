#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CInteractiveMusic {
public:
    static CInteractiveMusic &Get();
    bool Init(const char *pszMusic);
    bool Play(CRC, bool);
    void Stop(bool bImmediatly);
    bool SetLevel(float fLevel);
    void SetMaxIntensity(int lMaxIntensity);
    void SetMinIntensity(int lMinIntensity);
    int GetIntesity() const;
    CRC GetInitMusic() const;
    bool Update(float fDelta);
    void Cleanup();
    CInteractiveMusic(const CInteractiveMusic &) = default;
    CInteractiveMusic();
    ~CInteractiveMusic();
    void Reset();
    CInteractiveMusic &operator=(const CInteractiveMusic &) = default;

    CRC _crcInitMusic;
    CRC _crcActionMusic;
    CRC _crcAmbientMusic;
    CSoundController *_pActionController;
    CSoundController *_pAmbientController;
    float _fIdleTime;
    float _fAmbientDelay;
    float _fAmbientVolume;
    int _lIntensity;
    int _lMaxIntensity;
    int _lMinIntensity;
    bool _bPlaying;
    bool _bPaused;
    bool _bIdle;
};

}  // namespace fswth

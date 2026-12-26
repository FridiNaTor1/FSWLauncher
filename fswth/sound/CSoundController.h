#pragma once
#include "fswth/fwd.h"
#include "fswth/sound/CSoundUnknown.h"

namespace fswth {

class CSoundController : public CSoundUnknown {
public:
    bool Play();
    bool Stop(bool bImmediatly);
    float GetLength() const;
    int GetSoundIndex() const;
    bool SetParameter(const char *pszParameter, float fValue);
    void SetLength(float fLength);
    CSoundController(const CSoundController &) = default;
    CSoundController(CSoundBank *pBank, CSoundSource *pSource, CSoundCue *pCue, int lCueIndex);
    CSoundController(CSoundBank *pBank, CSoundCue *pCue, int lCueIndex);
    virtual ~CSoundController();
    void ReplaceCue(CSoundCue *pCue);
    CSoundCue *GetCue() const;
    bool IsDead() const;
    bool Update(float fDelta);
    CSoundController &operator=(const CSoundController &) = default;

    CSoundBank *_pSoundBank;
    int _lCueIndex;
    int _lSoundIndex;
    float _fSoundLength;
    CSoundSource *_pSource;
    CSoundCue *_pCue;
};

}  // namespace fswth

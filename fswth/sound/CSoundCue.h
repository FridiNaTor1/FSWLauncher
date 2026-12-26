#pragma once
#include "fswth/fwd.h"
#include "fswth/sound/CSoundUnknown.h"

namespace fswth {

class CSoundCue : public CSoundUnknown {
public:
    CSoundCue(const CSoundCue &) = default;
    CSoundCue(CSoundBank *pSoundBank, int lCueIndex);
    CSoundBank *GetSoundBank() const;
    int GetCueIndex() const;
    int GetSoundIndex() const;
    float GetLength() const;
    virtual bool IsDone() const = 0;
    virtual bool SetParameter(const char *, float) = 0;
    virtual bool Play(CSoundSource *) = 0;
    virtual void Stop(bool) = 0;
    virtual void DebugRender(ZeroCamera *pCamera, CUIFont *pFont);
    virtual ~CSoundCue();
    CSoundCue &operator=(const CSoundCue &) = default;

    CSoundBank *_pSoundBank;
    int _lCueIndex;
    int _lSoundIndex;
    float _fLength;
};

}  // namespace fswth

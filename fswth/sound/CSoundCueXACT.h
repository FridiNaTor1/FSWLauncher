#pragma once
#include "fswth/fwd.h"
#include "fswth/sound/CSoundCue.h"

namespace fswth {

class CSoundCueXACT : public CSoundCue {
public:
    CSoundCueXACT(const CSoundCueXACT &) = default;
    CSoundCueXACT(CSoundBank *pSoundBank, int lCueIndex, IXACTSoundCue *pXACTSoundCue);
    virtual bool IsDone() const override;
    virtual bool SetParameter(const char *pszParameter, float fValue) override;
    virtual bool Prepare();
    virtual bool Play(CSoundSource *pSoundSource) override;
    virtual void Stop(bool bImmediatly) override;
    virtual void DebugRender(ZeroCamera *pCamera, CUIFont *pFont) override;
    IXACTSoundCue *GetXACTSoundCue() const;
    virtual ~CSoundCueXACT();
    CSoundCueXACT &operator=(const CSoundCueXACT &) = default;

    IXACTSoundCue *_pXACTSoundCue;
};

}  // namespace fswth

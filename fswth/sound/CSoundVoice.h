#pragma once
#include "fswth/fwd.h"
#include "fswth/sound/CSoundUnknown.h"

namespace fswth {

class CSoundVoice : public CSoundUnknown {
public:
    enum MODE3D : int {
        MODE3D_DISABLED, MODE3D_RELATIVE, MODE3D_NORMAL,
    };

    CSoundVoice(const CSoundVoice &) = default;
    CSoundVoice(SOUNDSOURCETYPE eType);
    virtual ~CSoundVoice();
    virtual bool Setup() = 0;
    virtual void Shutdown() = 0;
    SOUNDSOURCETYPE GetType() const;
    virtual bool Set3DMode(CSoundVoice::MODE3D, bool) = 0;
    virtual bool SetMixBin(int) = 0;
    virtual bool SetFilter(float) = 0;
    virtual bool SetVolume(int) = 0;
    virtual bool SetRadius(float, bool) = 0;
    virtual bool SetPosition(const ZeroVector3 &, bool) = 0;
    virtual bool SetVelocity(const ZeroVector3 &, bool) = 0;
    virtual bool SetPitch(float) = 0;
    virtual void DebugRender(ZeroCamera *pCamera, CUIFont *pFont);
    CSoundVoice &operator=(const CSoundVoice &) = default;

    CSoundVoice::MODE3D _eMode;
    const SOUNDSOURCETYPE _eType;
};

}  // namespace fswth

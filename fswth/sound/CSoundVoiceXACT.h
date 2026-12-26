#pragma once
#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/sound/CSoundVoice.h"

namespace fswth {

class CSoundVoiceXACT : public CSoundVoice {
public:
    CSoundVoiceXACT(const CSoundVoiceXACT &) = default;
    CSoundVoiceXACT(SOUNDSOURCETYPE eType);
    virtual ~CSoundVoiceXACT();
    virtual bool Setup() override;
    virtual void Shutdown() override;
    bool IsIdle();
    virtual bool Set3DMode(CSoundVoice::MODE3D eMode, bool bImmediate) override;
    virtual bool SetMixBin(int iMixBin) override;
    virtual bool SetFilter(float fFilter) override;
    virtual bool SetVolume(int lVolume) override;
    virtual bool SetRadius(float fRadius, bool bImmediate) override;
    virtual bool SetPosition(const ZeroVector3 &kPosition, bool bImmediate) override;
    virtual bool SetVelocity(const ZeroVector3 &kVelocity, bool bImmediate) override;
    virtual bool SetPitch(float fPitch) override;
    IXACTSoundSource *GetXACTSoundSource() const;
    CSoundVoiceXACT &operator=(const CSoundVoiceXACT &) = default;

    _DSI3DL2BUFFER _kI3DL2Source;
    _DSVOICEPROPS _kDefaultProperties;
    IXACTSoundSource *_pXACTSoundSource;
    int _iMixBin;
};

}  // namespace fswth

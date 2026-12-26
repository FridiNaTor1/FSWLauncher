#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CSoundSource : public ZeroObject {
public:
    bool Play(CRC);
    CSoundController *PlayControlled(CRC);
    CSoundController *PrepareControlled(CRC);
    virtual bool IsIdle() = 0;
    bool IsUnreferenced() const;
    bool IsWaiting() const;
    bool Is3d() const;
    bool IsEmpty() const;
    bool IsTemp() const;
    SOUNDSOURCEPRIORITY GetPriority() const;
    SOUNDSOURCETYPE GetType() const;
    float GetIdleTime() const;
    void EnableTimescale(bool);
    void MarkAsTemp();
    virtual bool AttachToCamera(bool bAttach);
    void SetPhysical(bool);
    virtual void SetVelocity(const ZeroVector3 &kVelocity);
    const ZeroVector3 &GetVelocity() const;
    const ZeroVector3 &GetVirtualPosition() const;
    void SetVolume(float fVolume);
    float GetVolume() const;
    bool SetMixBin(int iMixBin);
    int GetMixBin() const;
    CSoundSource(const CSoundSource &) = default;
    CSoundSource(SOUNDSOURCETYPE eType);
    virtual ~CSoundSource();
    bool AquireVoice(CSoundVoice *pVoice);
    CSoundVoice *GetVoice() const;
    CSoundVoice *ReleaseVoice();
    void Invalidate();
    virtual void Reset(SOUNDSOURCEPRIORITY ePriority);
    virtual bool Update(float fDelta);
    bool UpdateOcclusion(float fDelta);
    void UpdatePitch();
    float CalcFilter();
    CSoundSource &operator=(const CSoundSource &) = default;

    CSoundVoice *_pSoundVoice;
    CSoundRoom *_pRoom;
    ZeroVector3 _kVirtualPosition;
    ZeroVector3 _kLastVirtualPosition;
    ZeroVector3 _kLastPosition;
    bool _bVelocity;
    ZeroVector3 _kVelocity;
    int _iListener = 0;  // the player's who hears it, with several at this machine
    bool _bVolume;
    float _fVolume;
    float _fFrequencyScale;
    bool _bTimescalePitch;
    float _fFilter;
    float _fReqFilter;
    float _fRadius;
    float _fReqRadius;
    int _lMixBin;
    SOUNDSOURCEPRIORITY _ePriority;
    bool _bAttachedToCamera;
    bool _bPhysical;
    bool _bTemp;
    const SOUNDSOURCETYPE _eType;
    float _fIdleTime;
};

}  // namespace fswth

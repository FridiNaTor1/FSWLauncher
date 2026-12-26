#pragma once
#include <memory>

#include "engine/media/movie.h"
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/ui/video/BinkTextures.h"
#include "fswth/ui/video/Decoder.h"

namespace fswth {

// A .bik movie. In place of Bink's own clock: the frames' (runtime/frame.h), so a run with a fixed step is always the same.
class CBinkDecoder : public CDecoder {
public:
    CBinkDecoder(const ZeroStrT<64> &pszFileName, const bool bLoop);
    virtual ~CBinkDecoder();
    virtual void Pause(bool bPause) override;
    virtual void Update() override;
    virtual bool SetVolume(float fVolume) override;
    virtual int GetCurrTime() override;
    virtual bool SetCurrFrame(uint32_t framenum) override;
    virtual uint32_t GetCurrFrame() override;
    virtual void Render(ZeroMaterial *pMaterial, const ZeroColor) override;
    bool LoadFile();
    virtual void Destroy() override;
    bool InitMovieSurface();
    // How late the frame FrameNum is, in ms; negative: not yet
    double Lateness() const;
    void NextFrame();
    void QueueSound();

    std::unique_ptr<fsw::media::Movie> _pBink;  // or the PS2's film of the same name
    uint32_t _FrameNum;    // the next frame, from 1
    uint32_t _Frames;
    double _StartTime;     // of frame 1 on the frames' clock; negative: not yet
    double _PauseTime;
    size_t _SoundQueued;   // samples
    BinkTextureSet _BinkTextureSet;
    float _Volume;
    int _binkwait;
};

}  // namespace fswth

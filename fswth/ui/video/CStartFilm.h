#pragma once
#include <memory>

#include "engine/intro/reel.h"
#include "engine/intro/start_film.h"
#include "fswth/runtime/settings.h"
#include "fswth/ui/video/Decoder.h"

namespace fswth {

// The port's own film before the title (engine/intro/film.h), in place of the logos. Not a file: the display draws it, at its own
// rate and over the whole picture, and any key, button, click or tap ends it.
class CStartFilm : public CDecoder {
public:
    static constexpr char NAME[] = "StartFilm";
    // What is shown before the title; the original's logos for a run without settings (routes count their frames)
    static fsw::StartFilm Choice() { return settings::Current().startFilm; }
    static void Prepare();  // early in the program's start, on other threads

    CStartFilm(const ZeroStrT<64> &pszFileName, const bool bLoop);
    virtual ~CStartFilm();
    virtual void Update() override;
    virtual void Render(ZeroMaterial *pMaterial, const ZeroColor) override;
    virtual void Pause(bool bPause) override;
    virtual int GetCurrTime() override;

private:
    double GetSeconds(float fraction) const;  // of the film, for a picture on the way to this step

    std::shared_ptr<const fsw::intro::Reel> _pReel;
    std::unique_ptr<fsw::intro::Show> _pShow;
    double _StartTime = 0.0, _PauseTime = 0.0;
    uint64_t _SoundTime = 0;  // when it began
    size_t _SoundQueued = 0;
    int _nSteps = 0;
    bool _bReleased = false;
    static CStartFilm *_pNow;
};

}  // namespace fswth

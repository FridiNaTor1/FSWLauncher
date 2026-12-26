#include "fswth/ui/video/CStartFilm.h"

#include <algorithm>

#include "engine/render/gpu.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/gamepad.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/ui/video/VideoManager.h"
#include "platform/input_frame.h"
#ifdef __vita__
#include "platform/vita_controls.h"
#include "platform/vita_platform.h"
#endif

namespace fswth {

CStartFilm *CStartFilm::_pNow;

void CStartFilm::Prepare() {
    if (Choice() == fsw::StartFilm::New)
        fsw::intro::PrepareReel();
}

CStartFilm::CStartFilm(const ZeroStrT<64> &pszFileName, const bool bLoop) : CDecoder(pszFileName, bLoop), _pReel(fsw::intro::TakeReel()) {
    if (_pReel)
        _pShow = std::make_unique<fsw::intro::Show>(fsw::gpu::Get(), *_pReel);
    _bEOF = !_pShow || !_pShow->IsReady();
    if (_bEOF)
        return;
    _pNow = this;
    display::SetFilm([](float fraction, int width, int height) {
        const double time = _pNow->GetSeconds(fraction);
        _pNow->_pShow->Record(time > 0.0 ? time + fsw::intro::kSeenLater : 0.0, width, height);
    });
}

CStartFilm::~CStartFilm() {
    if (_pNow != this)
        return;
    display::SetFilm(nullptr);
    sound_output::ClearMovie();
    _pNow = nullptr;
}

double CStartFilm::GetSeconds(float fraction) const {
    const double now = _bPaused ? _PauseTime : static_cast<double>(frame::ShownMs());
    return _nSteps < 2 ? 0.0 : std::max(0.0, now - _StartTime + (_bPaused ? 0.0 : (fraction - 1.0) * frame::StepMs())) * 0.001;
}

static bool IsAnythingDown() {
    for (int port = 0; port < gamepad::PORTS; port++) {
        const gamepad::State &pad = gamepad::Get(port);
        if (pad.buttons || std::ranges::any_of(pad.analog, [](uint8_t pressed) { return pressed > 0x40; }))
            return true;
    }
#ifdef __vita__
    if (fsw::vita::touches().front.count)
        return true;
#endif
    return frame::GetKeys().any();
}

void CStartFilm::Update() {
    if (_bEOF)
        return;
    const double now = static_cast<double>(frame::ShownMs());
    // The first picture is black and takes its time: everything the film draws with is made then
    if (++_nSteps <= 2) {
        _StartTime = now;
        _SoundTime = frame::TimeMs();
    } else if (!frame::FixedStep() && !_bPaused && now - _StartTime < 160.0) {
        // The sound goes by the real time, and the steps make up for what that first picture took: before there is anything
        // to be seen
        _StartTime = now - static_cast<double>(frame::TimeMs() - _SoundTime);
    }
    if (!IsAnythingDown())
        _bReleased = true;
    else if (_bReleased)
        _bEOF = true;
    _bEOF |= GetSeconds(1.0f) >= fsw::intro::kLength;
    if (_bEOF)
        sound_output::ClearMovie();
    if (_bEOF || _bPaused || _nSteps < 2)
        return;
    sound_output::SetMovieVolume(std::clamp(CVideoManager::Get()._SoundVolume, 0.0f, 2.0f));
    // A quarter of a second ahead of the picture, like the other films
    const size_t end = std::min(static_cast<size_t>((now - _StartTime + 250.0) * 48.0), _pReel->Samples());
    if (end > _SoundQueued)
        sound_output::QueueMovie(_pReel->sound.data() + 2 * _SoundQueued, end - _SoundQueued);
    _SoundQueued = std::max(_SoundQueued, end);
}

// The game's own picture behind it
void CStartFilm::Render(ZeroMaterial *pMaterial, const ZeroColor color) {
    ZeroVideo::GetVideo()->BlitFill(ZeroColor(0xff000000));
}

void CStartFilm::Pause(bool bPause) {
    if (_bPaused == bPause)
        return;
    const double now = static_cast<double>(frame::ShownMs());
    if (bPause) {
        _PauseTime = now;
        _SoundQueued -= sound_output::ClearMovie();
    } else {
        _StartTime += now - _PauseTime;
    }
    _bPaused = bPause;
}

int CStartFilm::GetCurrTime() {
    return static_cast<int>(GetSeconds(1.0f) * 1000.0);
}

}  // namespace fswth

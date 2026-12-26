#include "fswth/ui/video/CBinkDecoder.h"

#include <algorithm>
#include <vector>

#include "engine/media/bink.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CacheManager.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/video/VideoManager.h"
#include "fswth/utility/LocationStrings.h"
#include "fswth/utility/OS.h"

namespace fswth {

static void ClearBuffers() {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->BlitFill(ZeroColor(0xff000000));
}

CBinkDecoder::CBinkDecoder(const ZeroStrT<64> &pszFileName, const bool bLoop)
    : CDecoder(pszFileName, bLoop), _FrameNum(0), _Frames(0), _StartTime(-1.0), _PauseTime(0.0), _SoundQueued(0) {
    _bEOF = true;
    _Volume = -1.0f;
    _binkwait = -1;
    _bEOF = !LoadFile();
}

CBinkDecoder::~CBinkDecoder() {
    CSoundEngine &sound = CSoundEngine::Get();
    sound.SetCategoryVolume(CSoundEngine::CATEGORY_MUSIC, 0.0f, 0.0f);
    sound.Update(0.0f);
    sound.Resume(CSoundEngine::CATEGORY_MUSIC);
    sound.SetCategoryVolume(CSoundEngine::CATEGORY_MUSIC, g_UIAudioSettings._audioOptions._musicVolume, 1.0f);
    CBinkDecoder::Destroy();
    CCacheManager::Get().Pause(false);
}

void CBinkDecoder::Destroy() {
    CBinkDecoder::SetVolume(0.0f);
    ClearBuffers();
    _BinkTextureSet.Release();
    if (_pBink)
        sound_output::ClearMovie();
    _pBink = nullptr;
    CDecoder::Destroy();
}

// The original also lent Bink the texture pool and the cache of the animations as its memory.
bool CBinkDecoder::LoadFile() {
    CCacheManager::Get().Pause(true);
    CSoundEngine::Get().SetCategoryVolume(CSoundEngine::CATEGORY_MUSIC, 0.0f, 0.5f);
    const bool clean = !g_UIAudioSettings._audioOptions._bProfanity;
    static constexpr char aLetters[LANGUAGE_COUNT] = {'1', '1', 'J', 'G', 'F', 'S', 'I', '1', '1', '1'};
#ifdef __vita__
    _pBink = files::OpenPreparedMovie(_filename, clean, aLetters[LocationCurrLanguage()]);
#else
    // Without a folder it is a file of the loaded level: the logos. The PC has them with the other movies.
    std::vector<uint8_t> embedded;
    ZeroStrT<64> name = _filename;
    if (!_filename.Contains("\\")) {
        ZeroFile file(_filename, "r");
        const auto *data = reinterpret_cast<const uint8_t *>(file.GetBuffer());
        if (file.Size() > 0)
            embedded.assign(data, data + file.Size());
        else
            name.Printf("%sVideo\\%s", g_DataPath, _filename.GetString());
    }
    if (embedded.empty())
        _pBink = files::OpenDiscMovie(name, clean, aLetters[LocationCurrLanguage()]);
    if (!_pBink) {
        auto bink = std::make_unique<fsw::media::Bink>();
        if (clean)
            bink->centreTrack = 4;
        if (bink->open(files::Resolve(name), embedded))
            _pBink = std::move(bink);
    }
#endif
    _bPs2 = files::IsPs2();
    if (!_pBink || _pBink->fps <= 0.0 || _pBink->frames <= 0) {
        _pBink = nullptr;
        return false;
    }
    _Width = static_cast<uint32_t>(_pBink->width);
    _Height = static_cast<uint32_t>(_pBink->height);
    _Frames = static_cast<uint32_t>(_pBink->frames);
    _FrameNum = 1;
    return InitMovieSurface();
}

bool CBinkDecoder::InitMovieSurface() {
    return _BinkTextureSet.Create(_Width, _Height);
}

void CBinkDecoder::Pause(bool bPause) {
    if (!_pBink || _bPaused == bPause)
        return;
    const double now = static_cast<double>(frame::ShownMs());
    if (bPause) {
        _PauseTime = now;
        _SoundQueued -= sound_output::ClearMovie();
    } else if (_StartTime >= 0.0) {
        _StartTime += now - _PauseTime;
    }
    _bPaused = bPause;
}

bool CBinkDecoder::SetCurrFrame(uint32_t framenum) {
    if (!_pBink)
        return false;
    framenum = std::clamp(framenum, 1u, _Frames);
    if (framenum < _FrameNum) {
        if (!_pBink->rewind())
            return false;
        _FrameNum = 1;
    }
    while (_FrameNum < framenum && _pBink->next())
        _FrameNum++;
    const double period = 1000.0 / _pBink->fps;
    _StartTime = (_bPaused ? _PauseTime : static_cast<double>(frame::ShownMs())) - (_FrameNum - 1) * period;
    sound_output::ClearMovie();
    _SoundQueued = std::min(static_cast<size_t>((_FrameNum - 1) * period * 48.0), _pBink->samples());
    return true;
}

uint32_t CBinkDecoder::GetCurrFrame() {
    return _pBink ? _FrameNum : 0;
}

// The sound fades with the last fifteen frames; the music stops once the movie has started.
void CBinkDecoder::Update() {
    if (!_pBink)
        return;
    float volume = CVideoManager::Get()._SoundVolume;
    if (_Frames - _FrameNum < 15)
        volume *= static_cast<float>(_Frames - _FrameNum) * 0.06666667f;
    if (_FrameNum > 15)
        CSoundEngine::Get().Pause(CSoundEngine::CATEGORY_MUSIC);
    if (volume != _Volume)
        SetVolume(volume);
    QueueSound();
}

double CBinkDecoder::Lateness() const {
    if (_StartTime < 0.0)
        return 0.0;
    return static_cast<double>(frame::ShownMs()) - (_StartTime + (_FrameNum - 1) * 1000.0 / _pBink->fps);
}

void CBinkDecoder::NextFrame() {
    if (_FrameNum < _Frames) {
        _FrameNum++;
    } else if (_bLoop) {
        _pBink->rewind();
        _StartTime += _Frames * 1000.0 / _pBink->fps;
        _SoundQueued = 0;
        _FrameNum = 1;
    }
}

// A quarter of a second ahead of the picture
void CBinkDecoder::QueueSound() {
    if (_StartTime < 0.0 || _bPaused)
        return;
    const double ahead = static_cast<double>(frame::ShownMs()) - _StartTime + 250.0;
    const size_t end = std::min(static_cast<size_t>(std::max(ahead, 0.0) * 48.0), _pBink->samples());
    if (end > _SoundQueued) {
        sound_output::QueueMovie(_pBink->soundAt(_SoundQueued, end - _SoundQueued), end - _SoundQueued);
        _SoundQueued = end;
    }
}

void CBinkDecoder::Render(ZeroMaterial *pMaterial, const ZeroColor color) {
    if (!_pBink)
        return;
    if (!_bPaused && Lateness() >= 0.0) {
        if (_binkwait > 1) {
            if (_StartTime < 0.0)
                _StartTime = static_cast<double>(frame::ShownMs());
            // a frame that is over already is not shown
            for (bool late = true; late;) {
                if (!_pBink->next() || (_FrameNum == _Frames && !_bLoop)) {
                    _bEOF = true;
                    return;
                }
                NextFrame();
                late = Lateness() >= 1000.0 / _pBink->fps;
            }
            if (const uint8_t *planes = _pBink->planes())
                _BinkTextureSet.SetPlanes(planes);
            else
                _BinkTextureSet.SetPicture(_pBink->pixels.data());
        }
        _binkwait++;
    }
    ClearBuffers();
    if (_FrameNum > 1)
        _BinkTextureSet.DrawTextures(static_cast<uint32_t>(_Rect.right - _Rect.left),
                static_cast<uint32_t>(_Rect.bottom - _Rect.top), static_cast<float>(_Rect.left),
                static_cast<float>(_Rect.top), 1.0f, 1.0f);
    CDecoder::Render(pMaterial, color);
}

// 2 is twice as loud as recorded
bool CBinkDecoder::SetVolume(float fVolume) {
    _Volume = std::clamp(fVolume, 0.0f, 2.0f);
    sound_output::SetMovieVolume(_Volume);
    return true;
}

int CBinkDecoder::GetCurrTime() {
    if (!_pBink)
        return 1;
    return static_cast<int>(_FrameNum * 1000.0 / _pBink->fps + 0.5);
}

}  // namespace fswth

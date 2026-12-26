#include "fswth/ui/video/Decoder.h"

#include <string>

#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/runtime/menu_text.h"
#include "fswth/ui/video/CBinkDecoder.h"
#include "fswth/ui/video/CStartFilm.h"
#include "fswth/ui/video/VideoManager.h"
#include "fswth/ui/video/film_plate.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static void ClearSubtitles() {
    g_TopMovieSubtitleManager.Clear();
    g_BottomMovieSubtitleManager.Clear();
}

// The name of a movie without its folder and its extension
static std::string BaseName(const char *name) {
    std::string base(name);
    base.erase(0, base.find_last_of("\\/") + 1);
    return base.substr(0, base.find_last_of('.'));
}

// The original does not keep bLoop: every movie ends.
CDecoder::CDecoder(const ZeroStrT<64> &pszFileName, const bool bLoop)
    : _filename(pszFileName), _pFile(nullptr), _bEOF(false), _Rect{0, 0, 640, 480}, _bLoop(false), _Width(0), _Height(0),
      _Subtitles(CVideoManager::Get().FindSubtitleSet(CRC(BaseName(pszFileName).c_str()))), _SubtitleTime(0),
      _bPaused(false) {
    ClearSubtitles();
}

CDecoder::~CDecoder() {
    CDecoder::Destroy();
}

void CDecoder::Destroy() {
    delete _pFile;
    _pFile = nullptr;
    _bEOF = true;
}

CDecoder *CDecoder::Create(const ZeroStrT<64> &pszFileName, const bool bLoop) {
    if (pszFileName.CompareCaseInsensitive(CStartFilm::NAME))
        return new CStartFilm(pszFileName, bLoop);
    return new CBinkDecoder(pszFileName, bLoop);
}

void CDecoder::Render(ZeroMaterial *pMaterial, const ZeroColor) {
    film_plate::Draw(*this);
    if (!_Subtitles)
        return;
    const int time = GetCurrTime();
    int count;
    const SubtitleLine *line = _Subtitles->FindFirstLine(_SubtitleTime, time, count);
    for (; count > 0; count--, line++) {
        if (line->clear)
            ClearSubtitles();
        (line->top ? g_TopMovieSubtitleManager : g_BottomMovieSubtitleManager)
                .AddMovieSubtitle(menu_text::ChangeFilms(line->text, LocationCurrLanguage()));
    }
    const float step = static_cast<float>(time - _SubtitleTime) * 0.001f;
    g_TopMovieSubtitleManager.Update(step);
    g_BottomMovieSubtitleManager.Update(step);
    _SubtitleTime = time;
    g_TopMovieSubtitleManager.Submit();
    g_BottomMovieSubtitleManager.Submit();
}

const CRect &CDecoder::GetRenderRect() {
    return _Rect;  // inlined
}

const ZeroStrT<64> &CDecoder::GetFilename() {
    return _filename;  // inlined
}

bool CDecoder::IsEOF() const {
    return _bEOF;  // inlined
}

bool CDecoder::SetVolume(float fVolume) {
    return false;
}

bool CDecoder::SetCurrFrame(uint32_t framenum) {
    return false;
}

int CDecoder::GetCurrTime() {
    return 0;
}

uint32_t CDecoder::GetCurrFrame() {
    return 0;
}

void CDecoder::Pause(bool bPause) {
    _bPaused = bPause;
}

bool CDecoder::IsPaused() {
    return _bPaused;
}

void CDecoder::SetRenderRect(const CRect &rect) {
    _Rect = rect;
}

}  // namespace fswth

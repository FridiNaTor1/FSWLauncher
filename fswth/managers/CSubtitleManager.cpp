#include "fswth/managers/CSubtitleManager.h"

#include <cstdio>

#include "fswth/libraries/zero/ZeroID.h"

namespace fswth {

static int s_displayDelayCounter;

CSubtitleManager::CSubtitleManager() : _zID(ZeroID::Create()) {}

CSubtitleManager::~CSubtitleManager() {}

bool CSubtitleManager::Setup() {
    return true;
}

void CSubtitleManager::CreateSubtitle(char *pSubtitle, ZeroColor *pColor, float time, CAIActor *pSpeaker,
        bool bError) {
    ZeroColor colour(0xffffffff);
    if (pColor)
        colour = *pColor;
    _Subtitles.Prepend(CSubtitle(pSubtitle, colour, time, pSpeaker, bError));
}

void CSubtitleManager::Cleanup() {
    s_displayDelayCounter = 0;
    _Subtitles.RemoveAll();
}

void CSubtitleManager::Update(float dt) {
    for (auto it = _Subtitles.GetHead(); it;) {
        if ((*it)._bDie || !(*it).Update(dt))
            it = _Subtitles.Remove(it);
        else
            it++;
    }
    if (_Subtitles.GetCount() <= 10)
        return;
    // Too many: the one with the least time left goes at the next update.
    CSubtitle *pShortest = nullptr;
    for (auto it = _Subtitles.GetHead(); it; it++)
        if (!pShortest || (*it)._TimeLeft < pShortest->_TimeLeft)
            pShortest = &*it;
    pShortest->_bDie = 1;
}

CSubtitleManager &CSubtitleManager::Get() {
    static CSubtitleManager manager;
    return manager;
}

bool CSubtitleManager::IsOn() {
    return false;
}

bool CSubtitle::Update(float dt) {
    _TimeLeft -= dt;
    return _TimeLeft > 0.0f;
}

CSubtitle::CSubtitle(char *pString, ZeroColor &colour, float time, CAIActor *pSpeaker, bool bError)
    : _Colour(colour), _TimeLeft(time), _pSpeaker(pSpeaker), _bError(bError), _bDie(0) {
    std::snprintf(_String, sizeof _String, "%s", pString);  // inlined
}

CSubtitle::CSubtitle() : _String(), _TimeLeft(0.0f), _pSpeaker(nullptr), _bError(0), _bDie(0) {}  // inlined

void CSubtitleManager::Render(ZeroCamera *pCamera) {}

void CSubtitleManager::CreateError(char *pFormat, ...) {}

ZeroID CSubtitleManager::GetID() {
    return _zID;  // inlined
}

}  // namespace fswth

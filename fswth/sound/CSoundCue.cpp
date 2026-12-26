#include "fswth/sound/CSoundCue.h"

#include "fswth/debug/DebugDraw.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/sound/CSoundBank.h"

#include <cstdio>

namespace fswth {

CSoundCue::CSoundCue(CSoundBank *pSoundBank, int lCueIndex)
    : _pSoundBank(pSoundBank), _lCueIndex(lCueIndex), _lSoundIndex(-1), _fLength(0.0f) {
    if (_pSoundBank)
        _pSoundBank->AddRef();
}

CSoundCue::~CSoundCue() {
    if (_pSoundBank)
        _pSoundBank->Release();
}

void CSoundCue::DebugRender(ZeroCamera *pCamera, CUIFont *pFont) {
    char text[256];
    const char *name = _pSoundBank->GetXACTCueName(_lCueIndex);
    if (_fLength <= 1000.0f)
        std::snprintf(text, sizeof text, "Cue[%s] %.2f", name, _fLength);
    else
        std::snprintf(text, sizeof text, "Cue[%s] Infinite", name);
    Debug::Printf(ZeroColor::WHITE, text);
}

CSoundBank *CSoundCue::GetSoundBank() const {
    return _pSoundBank;
}

int CSoundCue::GetCueIndex() const {
    return _lCueIndex;
}

int CSoundCue::GetSoundIndex() const {
    return _lSoundIndex;
}

float CSoundCue::GetLength() const {
    return _fLength;
}

}  // namespace fswth

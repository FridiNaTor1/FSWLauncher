#include "fswth/options/COptions.h"

namespace fswth {

CGameOptions::CGameOptions() {
    _SoundVolume = 1.0f;
    _MusicVolume = 1.0f;
    _SpeechVolume = 1.0f;
    _Gamma = 0xfa;
    _bRumble = 1;
    _bInvertCameraVertical = 0;
    _bInvertCameraHorizontal = 0;
    _bSubTitles = 0;
    _Width = 800;
    _Height = 600;
    _fAspectRatio = 1.3333334f;
}

uint32_t CGameOptions::GetWidth() const {
    return _Width;  // inlined
}

uint32_t CGameOptions::GetHeight() const {
    return _Height;  // inlined
}

float CGameOptions::GetAspectRatio() const {
    return _fAspectRatio;  // inlined
}

}  // namespace fswth

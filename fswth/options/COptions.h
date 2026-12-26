#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CGameOptions {
public:
    CGameOptions();
    uint32_t GetWidth() const;
    uint32_t GetHeight() const;
    float GetAspectRatio() const;

    float _SoundVolume;
    float _MusicVolume;
    float _SpeechVolume;
    int _Gamma;
    int _bRumble;
    int _bInvertCameraVertical;
    int _bInvertCameraHorizontal;
    int _bSubTitles;
    uint32_t _Width;
    uint32_t _Height;
    float _fAspectRatio;
};

}  // namespace fswth

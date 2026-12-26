#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CSubtitle {
public:
    CSubtitle(char *, ZeroColor &, float, CAIActor *, bool);
    CSubtitle();
    ~CSubtitle() = default;
    bool Update(float dt);

    char _String[128];
    ZeroColor _Colour;
    float _TimeLeft;
    CAIActor *_pSpeaker;
    unsigned int _bError : 1;
    unsigned int _bDie : 1;
};

class CSubtitleManager {
public:
    ~CSubtitleManager();
    CSubtitleManager(const CSubtitleManager &) = default;
    CSubtitleManager();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Render(ZeroCamera *pCamera);
    void CreateSubtitle(char *pSubtitle, ZeroColor *pColor, float time, CAIActor *pSpeaker, bool bError);
    void CreateError(char *pFormat, ...);
    static CSubtitleManager &Get();
    ZeroID GetID();
    static bool IsOn();
    CSubtitleManager &operator=(const CSubtitleManager &) = default;

    ZeroID _zID;
    ZeroList<CSubtitle> _Subtitles;
};

}  // namespace fswth

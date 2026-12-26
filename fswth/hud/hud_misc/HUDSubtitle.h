#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

struct SubtitlePart {
    int index;
    int len;
    float time;
    float duration;
};

struct HUDSubtitleLine {
    float _Timer;
    float _Duration;
    float _Alpha;
    int _X_;
    const wchar *_Text;
    int _Len;
    CHUDSubtitle *_Data;
};

struct CHUDSubtitle {
    CHUDSubtitle(const CHUDSubtitle &) = default;
    CHUDSubtitle();
    ~CHUDSubtitle();
    CHUDSubtitle &operator=(const CHUDSubtitle &) = default;

    float time;
    wchar *text;
    ZeroList<SubtitlePart> parts;
};

class HUDSubtitleManager {
public:
    enum : int {
        SUBTITLE_NOSCALE = 1, SUBTITLE_TOP,
    };

    HUDSubtitleManager(const HUDSubtitleManager &) = default;
    HUDSubtitleManager(int left, int right, int top, int bottom, ZeroColor, ZeroColor, ZeroColor, int);
    ~HUDSubtitleManager();
    void Setup();
    void Cleanup();
    void Clear();
    void SetRectangle(int left, int right, int top, int bottom, bool immediate);
    void SetColors(ZeroColor, ZeroColor, ZeroColor);
    void SetFlags(int flags);
    static void SetVisible(bool bVisible);
    static bool GetVisible();
    void Update(float dt);
    void Submit();
    void AddSubtitle(const wchar *text, int len, float duration, CHUDSubtitle *data);
    void AddSubtitle(CRC, const VOLine *, float, CFaction *);
    void AddMovieSubtitle(const wchar *line);
    void AddTextLine(const wchar *text, int len, int x, float duration, CHUDSubtitle *data);
    HUDSubtitleManager &operator=(const HUDSubtitleManager &) = default;

    int _DesiredLeft;
    int _DesiredRight;
    int _DesiredTop;
    int _DesiredBottom;
    int _Left;
    int _Right;
    int _Top;
    int _Bottom;
    ZeroColor _Color;
    ZeroColor _Shadow;
    ZeroColor _Background;
    int _Flags;
    unsigned int _HeadLine;
    unsigned int _LineCount;
    CUIFont *_pFont;
    HUDSubtitleLine _Line[16];
    ZeroMaterial *_pMaterial;
    ZeroList<CHUDSubtitle> _Queue;
    static bool s_bVisible;
};

void HUDSubtitle(CRC, const VOLine *, float, CFaction *);

extern HUDSubtitleManager g_HUDSubtitleManager;
extern HUDSubtitleManager g_TopMovieSubtitleManager;
extern HUDSubtitleManager g_BottomMovieSubtitleManager;
extern HUDSubtitleManager g_BriefingSubtitleManager;

}  // namespace fswth

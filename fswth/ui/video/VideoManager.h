#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"

namespace fswth {

struct SubtitleLine {
    int time;
    const wchar *text;
    bool top;
    bool clear;
};

class SubtitleSet {
public:
    const SubtitleLine *FindFirstLine(int time1, int time2, int &count) const;

    CRC _Name;
    const SubtitleLine *_Lines;
    int _Count;
};

// The subtitles of all movies. Was the pak's table in place, with the texts behind it.
class CMovieTable {
public:
    void Init(wchar *data, int size);
    void Free();
    const SubtitleSet *FindSet(CRC);

    std::vector<SubtitleSet> _Sets;
    std::vector<SubtitleLine> _Lines;
    std::vector<wchar> _Text;
};

class CVideoManager {
public:
    static CVideoManager &Get();
    CDecoder *Create(ZeroStrT<64> &filename, bool bStopAtEnd);
    void Remove(ZeroStrT<64> &filename);
    void RemoveAll();
    void Cleanup();
    int GetNumDecoders();
    void PauseAll(bool bPause);
    void SetSoundVolume(float volume);
    float GetSoundVolume();
    const SubtitleSet *FindSubtitleSet(CRC);
    CVideoManager(const CVideoManager &) = default;
    CVideoManager();
    ~CVideoManager();
    void Initialise();
    CDecoder *FindDecoder(ZeroStrT<64> &Filename);
    CVideoManager &operator=(const CVideoManager &) = default;

    ZeroList<CDecoder *> _kDecoders;
    float _SoundVolume;
};

void MovieSetup(char *table);

extern bool g_bMovieDecoderFailed;

}  // namespace fswth

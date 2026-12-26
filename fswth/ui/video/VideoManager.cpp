#include "fswth/ui/video/VideoManager.h"

#include <cstdio>
#include <cstring>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/ui/video/Decoder.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static CMovieTable *g_MovieTable;
bool g_bMovieDecoderFailed;

const SubtitleLine *SubtitleSet::FindFirstLine(int time1, int time2, int &count) const {
    count = 0;
    int first = 0;
    while (first < _Count && (_Lines[first].time < time1 || _Lines[first].time >= time2))
        first++;
    if (first == _Count)
        return nullptr;
    while (first + count < _Count && _Lines[first + count].time >= time1 && _Lines[first + count].time < time2)
        count++;
    return _Lines + first;
}

// data: the text of every line, one after the other, size in bytes; without one the lines stay empty
void CMovieTable::Init(wchar *data, int size) {
    static const wchar EMPTY[] = u"";
    _Text.assign(data, data + size / 2);
    _Text.push_back(0);
    size_t pos = 0;
    for (SubtitleLine &line : _Lines) {
        line.text = pos < _Text.size() ? &_Text[pos] : EMPTY;
        pos += static_cast<size_t>(str::Len(line.text)) + 1;
    }
}

void CMovieTable::Free() {
    _Text.clear();
}

const SubtitleSet *CMovieTable::FindSet(CRC name) {
    for (const SubtitleSet &set : _Sets)
        if (set._Name == name)
            return &set;
    return nullptr;
}

void MovieSetup(char *table) {
    char name[128];
    std::snprintf(name, sizeof name, "%s.mov", LocationGetLanguageName(LocationCurrLanguage()));
    if (!TMPFileExists(CRC(name)))
        std::snprintf(name, sizeof name, "English.mov");
    static CMovieTable movieTable;
    movieTable = {};
    g_MovieTable = &movieTable;
    // {count, 0}, {movie, first line, lines} x count, {time, 0, top, clear} x lines
    const auto word = [](const char *p) {
        int32_t v;
        std::memcpy(&v, p, 4);
        return v;
    };
    const int count = word(table);
    const char *sets = table + 8, *lines = sets + count * 12;
    int total = 0;
    for (int i = 0; i < count; i++)
        total += word(sets + i * 12 + 8);
    movieTable._Lines.resize(static_cast<size_t>(total));
    for (int i = 0; i < total; i++)
        movieTable._Lines[static_cast<size_t>(i)] = {word(lines + i * 12), nullptr, lines[i * 12 + 8] != 0, lines[i * 12 + 9] != 0};
    movieTable._Sets.resize(static_cast<size_t>(count));
    for (int i = 0; i < count; i++) {
        SubtitleSet &set = movieTable._Sets[static_cast<size_t>(i)];
        set._Name.crc = static_cast<uint32_t>(word(sets + i * 12));
        set._Lines = movieTable._Lines.data() + word(sets + i * 12 + 4);
        set._Count = word(sets + i * 12 + 8);
    }
    ZeroFile file(name, "rb");
    movieTable.Init(reinterpret_cast<wchar *>(file.GetBuffer()), file.Size());
}

const SubtitleSet *CVideoManager::FindSubtitleSet(CRC name) {
    return g_MovieTable ? g_MovieTable->FindSet(name) : nullptr;
}

CVideoManager &CVideoManager::Get() {
    static CVideoManager singleton;
    return singleton;
}

CDecoder *CVideoManager::Create(ZeroStrT<64> &filename, bool bStopAtEnd) {
    if (CDecoder *pDecoder = FindDecoder(filename))
        return pDecoder;
    CDecoder *pDecoder = CDecoder::Create(filename, !bStopAtEnd);
    if (pDecoder->IsEOF()) {
        delete pDecoder;
        return nullptr;
    }
    const ZeroSurface *pScreen = ZeroVideo::GetVideo()->GetBackbuffer();
    pDecoder->SetRenderRect({0, 0, pScreen->widthInPixels, pScreen->heightInPixels});
    _kDecoders.Append(pDecoder);
    return pDecoder;
}

void CVideoManager::Remove(ZeroStrT<64> &filename) {
    if (CDecoder *pDecoder = FindDecoder(filename)) {
        _kDecoders.Remove(pDecoder);
        delete pDecoder;
    }
}

void CVideoManager::RemoveAll() {
    _kDecoders.DeleteAll();
}

CVideoManager::CVideoManager() {
    _SoundVolume = 0.5f;
}

CVideoManager::~CVideoManager() {
    Cleanup();
}

void CVideoManager::Initialise() {
    _SoundVolume = 0.5f;
}

void CVideoManager::Cleanup() {
    _kDecoders.DeleteAll();
    if (g_MovieTable)
        g_MovieTable->Free();
    g_MovieTable = nullptr;
}

CDecoder *CVideoManager::FindDecoder(ZeroStrT<64> &Filename) {
    for (auto *node = _kDecoders.first; node; node = node->next)
        if (node->info->GetFilename().CompareCaseInsensitive(Filename))
            return node->info;
    return nullptr;
}

void CVideoManager::PauseAll(bool bPause) {
    for (auto *node = _kDecoders.first; node; node = node->next)
        node->info->Pause(bPause);
}

void CVideoManager::SetSoundVolume(float volume) {
    _SoundVolume = volume;
}

float CVideoManager::GetSoundVolume() {
    return _SoundVolume;
}

int CVideoManager::GetNumDecoders() {
    return _kDecoders.GetCount();  // inlined
}

}  // namespace fswth

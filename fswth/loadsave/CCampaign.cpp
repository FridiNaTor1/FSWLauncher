#include "fswth/loadsave/CCampaign.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDirectFile.h"
#include "fswth/import/campaign.h"
#include "fswth/import/records.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/strings.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

// What CamData's pointers point into: the file's lists with 64 bit pointers in them, and the texts.
struct CamStorage {
    std::vector<unsigned char> file;  // up to the pictures; the lip data stays in use
    std::vector<CamChapter> chapters;
    std::vector<CamLevel> levels;
    std::vector<CamParam> params;
    std::vector<CamFaction> factions;
    std::vector<CamSlot> slots;
    std::vector<CamData::UILine> uiLines;
    std::vector<VOLine> voLines;
    std::vector<std::u16string> texts;
    int imageSize = 0;

    void Attach(CamData &data) {
        data._Data = this;
        data._Chapters = chapters.data();
        data._Levels = levels.data();
        data._Params = params.data();
        data._Factions = factions.data();
        data._Slots = slots.data();
        data._UILines = uiLines.data();
        data._VOLines = voLines.data();
    }
};

// Known once the first pictures are read
static int ImageSize(const CamData *pData) {
    return static_cast<const CamStorage *>(pData->_Data)->imageSize;
}

// Part of the campaign's file with the CRC it must have; null when it does not
static char *ReadPart(const CamData *pData, int offset, int64_t size, int crc) {
    if (offset < 0 || size < 0)
        return nullptr;
    auto part = files::ReadPart(pData->_Filename, static_cast<uint64_t>(offset), static_cast<uint64_t>(size));
    return part && static_cast<int>(CalcCRC(part.get(), static_cast<size_t>(size))) == crc ? part.release() : nullptr;
}

// All before the pictures: some 70 KB of the 11 MB that the longest campaign has
static bool ReadFront(ZeroDirectFile &file, std::vector<unsigned char> &front) {
    const uint32_t size = file.GetSize();
    for (uint64_t bytes = 0x18000; front.size() < std::min<uint64_t>(bytes, size); bytes = import::CampaignFile::frontBytes(front)) {
        const uint32_t have = static_cast<uint32_t>(front.size()), more = static_cast<uint32_t>(std::min<uint64_t>(bytes, size)) - have;
        front.resize(have + more);
        if (file.Seek(have) != have || file.Read(front.data() + have, more) != more)
            return false;
    }
    if (const uint64_t end = import::CampaignFile::frontBytes(front); end < front.size())
        std::vector<unsigned char>(front.begin(), front.begin() + static_cast<ptrdiff_t>(end)).swap(front);
    return true;
}

// The lines are sorted by key in the file; the key is the first member of both kinds.
static int CmpUILines(const void *line1, const void *line2) {
    const unsigned int a = static_cast<const CRC *>(line1)->GetCRC();
    const unsigned int b = static_cast<const CRC *>(line2)->GetCRC();
    return a < b ? -1 : a > b;
}

template <typename T>
static const T *FindLine(const T *lines, int count, CRC key) {
    return static_cast<const T *>(std::bsearch(&key, lines, static_cast<size_t>(count), sizeof(T), CmpUILines));
}

template <int N>
static void CopyKeys(CRC (&to)[N], const uint32_t (&from)[N]) {
    for (int i = 0; i < N; i++)
        to[i] = CRC(static_cast<int>(from[i]));
}

static CRC Key(uint32_t crc) {
    return CRC(static_cast<int>(crc));
}

static const char *CopyPath(const char *path) {
    if (!path)
        return nullptr;
    const int size = str::Len(path) + 1;
    char *copy = new char[size];
    str::Copy(copy, path, size);
    return copy;
}

// The slot of this name in any of the level's factions
static const CamSlot *FindSlot(const CamLevel &level, CRC name, const CamFaction **ppFaction = nullptr) {
    for (int i = 0; i < level.count; i++) {
        for (int k = 0; k < level.factions[i].count; k++) {
            if (level.factions[i].slots[k].name == name) {
                if (ppFaction)
                    *ppFaction = &level.factions[i];
                return &level.factions[i].slots[k];
            }
        }
    }
    return nullptr;
}

CCampaign::CCampaign() {
    _Data = nullptr;
    _FirstImages = nullptr;
    _BriefingData = nullptr;
    _CurLevel = -1;
    _pStream = nullptr;
    _DLPath = nullptr;
}

CCampaign::~CCampaign() {
    Free();
}

void CCampaign::Free() {
    FreeBriefing();
    FreeFirstImages();
    if (_Data)
        _Data->Release();
    _Data = nullptr;
    delete[] _DLPath;
    _DLPath = nullptr;
}

const CamChapter &CCampaign::GetChapterFromLevel(CRC levelName) const {
    for (int i = 0; i < _ChapterCount; i++)
        for (int k = 0; k < _Chapters[i].levelCount; k++)
            if (_Chapters[i].levels[k].displayName == levelName)
                return _Chapters[i];
    return _Chapters[0];
}

bool CCampaign::LoadFirstImages() {
    FreeFirstImages();
    const CamCampaign &campaign = _Data->_Campaign;
    static bool bPalette;  // as the last ones were
    for (int i = 0; i < 2 && !_FirstImages; i++) {
        bPalette ^= i != 0;
        const size_t size = import::CampaignFile::pictureBytes(campaign.imageWidth, campaign.imageHeight, bPalette);
        static_cast<CamStorage *>(_Data->_Data)->imageSize = static_cast<int>(size);
        _FirstImages = ReadPart(_Data, campaign.firstImages, static_cast<int64_t>(size) * campaign.levelCount, campaign.crcImages);
    }
    return _FirstImages != nullptr;
}

void CCampaign::FreeFirstImages() {
    delete[] _FirstImages;
    _FirstImages = nullptr;
}

// The original read it in the background (_pStream); FinalizeBriefing waited for it.
bool CCampaign::LoadBriefing(int level) {
    const CamLevel &record = _Levels[level];
    _BriefingData = ReadPart(_Data, record.offset, record.size, record.crc);
    if (!_BriefingData)
        return false;
    _CurLevel = level;
    return true;
}

bool CCampaign::IsBriefingLoaded() {
    return true;
}

bool CCampaign::FinalizeBriefing() {
    if (!_BriefingData) {
        FreeBriefing();
        return false;
    }
    const CamLevel &level = _Levels[_CurLevel];
    if (level.soundSize > 0) {
        char *banks = _BriefingData + (level.imageCount - 1) * ImageSize(_Data);
        CSoundEngine::Get().RegisterWaveBank("campaign", banks, static_cast<uint32_t>(level.waveSize));
        CSoundEngine::Get().RegisterSoundBank(banks + level.waveSize, static_cast<uint32_t>(level.soundSize));
    }
    return true;
}

void CCampaign::FreeBriefing() {
    if (_CurLevel >= 0 && _Levels[_CurLevel].soundSize > 0) {
        CSoundEngine::Get().FreeSoundBank(CRC("campaign"));
        CSoundEngine::Get().FreeWaveBank("campaign");
    }
    delete[] _BriefingData;
    _BriefingData = nullptr;
    _CurLevel = -1;
}

void *CCampaign::GetBriefingAnimation() {
    const CamLevel &level = _Levels[_CurLevel];
    return _BriefingData + ImageSize(_Data) * (level.imageCount - 1) + level.soundSize + level.waveSize;
}

int CCampaign::GetNumImages(int level) {
    return _Levels[level].imageCount;
}

void *CCampaign::GetImage(int level, int idx) {
    const int size = ImageSize(_Data);
    if (idx == 0)
        return _FirstImages ? _FirstImages + size * level : nullptr;
    return _BriefingData ? _BriefingData + size * (idx - 1) : nullptr;
}

CamData::CamData() {
    _RefCount = 1;
    _Data = nullptr;
    _LngData = nullptr;
}

CamData::~CamData() {
    delete static_cast<CamStorage *>(_Data);
}

void CamData::AddRef() {
    _RefCount++;
}

void CamData::Release() {
    if (--_RefCount == 0)
        delete this;
}

const CamData::UILine *CamData::FindUILine(CRC key) const {
    return FindLine(_UILines, _Campaign.uiKeyCount, key);
}

const VOLine *CamData::FindVOLine(CRC key) const {
    return FindLine(_VOLines, _Campaign.voKeyCount, key);
}

const wchar *CamData::GetString(CRC key) const {
    const UILine *line = FindUILine(key);
    return line && line->text ? line->text : u"";
}

bool CamData::Load(ZeroDirectFile &file, const char *fname) {
    str::Copy(_Filename, fname, static_cast<int>(sizeof _Filename));
    auto *storage = new CamStorage;
    _Data = storage;
    import::CampaignFile campaign;
    std::string error;
    if (!ReadFront(file, storage->file) || !campaign.readFront(storage->file, &error)) {
        std::fprintf(stderr, "%s: %s\n", fname, error.c_str());
        return false;
    }
    const import::CamCampaign &header = campaign.header;
    static_assert(sizeof(CamCampaign) == sizeof(import::CamCampaign));
    std::memcpy(static_cast<void *>(&_Campaign), &header, sizeof _Campaign);
    storage->slots.resize(campaign.slots.size());
    for (size_t i = 0; i < campaign.slots.size(); i++) {
        const import::CamSlot &from = campaign.slots[i];
        storage->slots[i] = {Key(from.name), Key(from.displayName), Key(from.image), from.optional != 0};
    }
    storage->factions.resize(campaign.factions.size());
    for (size_t i = 0; i < campaign.factions.size(); i++) {
        const import::CamFaction &from = campaign.factions[i];
        storage->factions[i] = {Key(from.name), Key(from.displayName), Key(from.image), Key(from.nativeKey), Key(from.briefingKey),
                Key(from.briefingImage), from.color, storage->slots.data() + from.slots, from.count};
    }
    storage->params.resize(campaign.params.size());
    for (size_t i = 0; i < campaign.params.size(); i++) {
        const import::CamParam &from = campaign.params[i];
        storage->params[i].displayName = Key(from.displayName);
        storage->params[i].count = from.count;
        CopyKeys(storage->params[i].triggers, from.triggers);
        CopyKeys(storage->params[i].keys, from.keys);
    }
    storage->levels.resize(campaign.levels.size());
    for (size_t i = 0; i < campaign.levels.size(); i++) {
        const import::CamLevel &from = campaign.levels[i];
        CamLevel &to = storage->levels[i];
        to.displayName = Key(from.displayName);
        to.spFaction = Key(from.spFaction);
        std::memcpy(to.file, from.file, sizeof to.file);
        std::memcpy(to.intro, from.intro, sizeof to.intro);
        std::memcpy(to.outro, from.outro, sizeof to.outro);
        to.vochapter = from.vochapter;
        to.leaderboard = from.leaderboard;
        CopyKeys(to.objectives, from.objectives);
        to.factions = storage->factions.data() + from.factions;
        to.count = from.count;
        to.offset = from.offset;
        to.size = from.size;
        to.crc = from.crc;
        to.imageCount = from.imageCount;
        to.flags = from.flags;
        to.waveSize = from.waveSize;
        to.soundSize = from.soundSize;
    }
    storage->chapters.resize(campaign.chapters.size());
    for (size_t i = 0; i < campaign.chapters.size(); i++) {
        const import::CamChapter &from = campaign.chapters[i];
        CamChapter &to = storage->chapters[i];
        to.displayName = Key(from.displayName);
        to.levels = storage->levels.data() + from.levels;
        to.levelCount = from.levelCount;
        to.params = storage->params.data() + from.params;
        to.paramCount = from.paramCount;
        for (int k = 0; k < 8; k++)
            CopyKeys(to.replacements[k], from.replacements[k]);
    }
    import::UIText ui;
    import::VOText voice;
    const char *language = LocationGetLanguageName(LocationCurrLanguage());
    if (!campaign.texts(language ? language : "English", ui, voice, &error)) {
        std::fprintf(stderr, "%s: %s\n", fname, error.c_str());
        return false;
    }
    storage->texts.reserve(campaign.uiKeys.size() + voice.lines.size());
    for (uint32_t key : campaign.uiKeys) {
        const auto line = ui.lines.find(key);
        storage->texts.push_back(line != ui.lines.end() ? line->second : u"");
        storage->uiLines.push_back({Key(key), storage->texts.back().c_str()});
    }
    for (const auto &line : voice.lines) {
        storage->texts.push_back(line.text);
        storage->voLines.push_back({Key(line.key), line.lip.data(), storage->texts.back().c_str()});
    }
    storage->Attach(*this);
    // The pictures and briefings are read, and checked, when a menu shows them.
    return true;
}

// A campaign of one level, for a level that no campaign has (the command line)
void CamData::CreateNew(const char *fname) {
    auto *storage = new CamStorage;
    const CRC name(fname);
    _Campaign = {};
    _Campaign.displayName = name;
    str::Copy(_Campaign.saveName, fname, static_cast<int>(sizeof _Campaign.saveName));
    _Campaign.uiKeyCount = 1;
    _Campaign.chapterCount = 1;
    _Campaign.levelCount = 1;
    _Campaign.factionCount = 1;
    _Campaign.slotCount = 1;
    storage->slots.resize(1);
    storage->slots[0].name = CRC("FirstSlot");
    storage->slots[0].displayName = name;
    storage->factions.resize(1);
    storage->factions[0].name = CRC("FirstFaction");
    storage->factions[0].displayName = name;
    storage->factions[0].slots = storage->slots.data();
    storage->factions[0].count = 1;
    storage->levels.resize(1);
    CamLevel &level = storage->levels[0];
    level.displayName = name;
    level.spFaction = CRC("FirstFaction");
    str::Copy(level.file, fname, static_cast<int>(sizeof level.file));
    level.factions = storage->factions.data();
    level.count = 1;
    storage->chapters.resize(1);
    storage->chapters[0].displayName = name;
    storage->chapters[0].levels = storage->levels.data();
    storage->chapters[0].levelCount = 1;
    storage->texts.emplace_back(fname, fname + str::Len(fname));
    storage->uiLines.push_back({name, storage->texts[0].c_str()});
    storage->Attach(*this);
}

// A file's single player chapters are one campaign, each of its multiplayer chapters is one of its own.
int CCampaign::ReadCampaign(ZeroDirectFile &file, const char *fname, CCampaign *campaigns, int max, const char *dlpath) {
    if (max == 0)
        return 0;
    auto *data = new CamData;
    if (!data->Load(file, fname)) {
        data->Release();
        return 0;
    }
    const CamCampaign &header = data->_Campaign;
    int count = 0;
    auto take = [&]() -> CCampaign & {
        CCampaign &campaign = campaigns[count++];
        campaign.Free();
        campaign._Data = data;
        data->AddRef();
        campaign._DLPath = CopyPath(dlpath);
        return campaign;
    };
    if (header.mpchapters < header.chapterCount) {
        CCampaign &campaign = take();
        campaign._DisplayName = header.displayName;
        campaign._LevelCount = header.splevels;
        campaign._ChapterCount = header.chapterCount - header.mpchapters;
        campaign._Chapters = data->_Chapters;
        campaign._Levels = data->_Levels;
        campaign._bMultiplayer = false;
        // Only the player's own faction is left in its levels.
        for (int i = 0; i < campaign._ChapterCount; i++) {
            for (int k = 0; k < campaign._Chapters[i].levelCount; k++) {
                CamLevel &level = campaign._Chapters[i].levels[k];
                for (int f = 0; f < level.count; f++) {
                    if (level.factions[f].name == level.spFaction) {
                        level.factions += f;
                        level.count = 1;
                        break;
                    }
                }
            }
        }
    }
    for (int i = header.chapterCount - header.mpchapters; i < header.chapterCount && count < max; i++) {
        CCampaign &campaign = take();
        campaign._ChapterCount = 1;
        campaign._Chapters = data->_Chapters + i;
        campaign._DisplayName = campaign._Chapters->displayName;
        campaign._LevelCount = campaign._Chapters->levelCount;
        campaign._Levels = campaign._Chapters->levels;
        campaign._DisplayName = campaign._Levels->displayName;
        campaign._bMultiplayer = true;
    }
    data->Release();
    return count;
}

const CamLevel &CCampaign::GetLevel(CRC name) const {
    return _Levels[GetLevelIndex(name)];
}

int CCampaign::GetLevelIndex(CRC name) const {
    for (int i = 0; i < _LevelCount; i++)
        if (_Levels[i].displayName == name)
            return i;
    return 0;
}

int CamFaction::GetRequiredSlots() const {
    int required = 0;
    for (int i = 0; i < count; i++)
        required += !slots[i].optional;
    return required;
}

CRC CamLevel::GetFactionNameFromSlotName(CRC slot) const {
    const CamFaction *pFaction = nullptr;
    return FindSlot(*this, slot, &pFaction) ? pFaction->name : CRC();
}

bool CamLevel::IsOptional(CRC slot) const {
    const CamSlot *pSlot = FindSlot(*this, slot);
    return pSlot && pSlot->optional;
}

int CamLevel::GetRequiredSlots() const {
    int required = 0;
    for (int i = 0; i < count; i++)
        required += factions[i].GetRequiredSlots();
    return required;
}

const CamFaction &CamLevel::GetSinglePlayerFaction() const {
    return GetFaction(spFaction);
}

const CamFaction &CamLevel::GetFaction(CRC factionname) const {
    return factions[std::max(GetFactionIndex(factionname), 0)];
}

int CamLevel::GetFactionIndex(CRC factionname) const {
    for (int i = 0; i < count; i++)
        if (factions[i].name == factionname)
            return i;
    return -1;
}

CRC CamLevel::GetSlotDisplayName(CRC slotName) const {
    const CamSlot *pSlot = FindSlot(*this, slotName);
    return pSlot ? pSlot->displayName : factions->slots->displayName;
}

CRC CamLevel::GetSlotImage(CRC slotName) const {
    const CamSlot *pSlot = FindSlot(*this, slotName);
    return pSlot ? pSlot->image : factions->slots->image;
}

bool CamLevel::IsCoopPlayable() const {
    return !(flags & FLAG_NOCOOP);
}

int CamLevel::GetMaxPlayers() const {
    int players = 0;
    for (int i = 0; i < count; i++)
        players += factions[i].count;
    return std::min(players, 8);
}

void CCampaign::CreateNew(const char *fname) {
    Free();
    _Data = new CamData;
    _Data->CreateNew(fname);
    _DisplayName = _Data->_Campaign.displayName;
    _LevelCount = _Data->_Campaign.levelCount;
    _ChapterCount = _Data->_Campaign.chapterCount;
    _Chapters = _Data->_Chapters;
    _Levels = _Data->_Levels;
    _bMultiplayer = false;
}

const VOLine *CCampaign::FindVOLine(CRC key) const {
    return _Data->FindVOLine(key);
}

CamData *CCampaign::GetData() const {
    return _Data;  // inlined
}

CRC CCampaign::GetName() const {
    return _DisplayName;
}

const char *CCampaign::GetSaveName() const {
    return _Data->_Campaign.saveName;
}

const char *CCampaign::GetFileName() const {
    return _Data->_Filename;
}

bool CCampaign::IsMultiplayer() const {
    return _bMultiplayer;  // inlined
}

const CamLevel &CCampaign::GetLevel(int index) const {
    return _Levels[index];
}

int CCampaign::GetCurLevel() const {
    return _CurLevel;  // inlined
}

const wchar *CCampaign::GetDisplayName() const {
    return _Data->GetString(_DisplayName);
}

int CCampaign::GetLevelCount() const {
    return _LevelCount;  // inlined
}

int CCampaign::GetChapterCount() const {
    return _ChapterCount;  // inlined
}

const CamChapter &CCampaign::GetChapter(int index) const {
    return _Chapters[index];
}

const char *CCampaign::GetDLPath() const {
    return _DLPath;  // inlined
}

int CCampaign::GetImageSize() {
    return ImageSize(_Data);
}

int CCampaign::GetImageWidth() {
    return _Data->_Campaign.imageWidth;
}

int CCampaign::GetImageHeight() {
    return _Data->_Campaign.imageHeight;
}

const char *CamData::GetFileName() const {
    return _Filename;
}

int VOLine::GetTagCount() const {
    return lipData ? *static_cast<const signed char *>(lipData) : 0;
}

const LipTag *VOLine::GetTags() const {
    return reinterpret_cast<const LipTag *>(static_cast<const char *>(lipData) + 1);
}

const wchar *CCampaign::GetString(CRC key) const {
    return _Data->GetString(key);
}

}  // namespace fswth

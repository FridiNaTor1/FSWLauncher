#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

struct VOLine {
    int GetTagCount() const;
    const LipTag *GetTags() const;

    CRC key;
    const void *lipData;
    const wchar *text;
};

struct CamChapter {
    enum REPLACEMENT_INDEX : int {
        RI_ATL, RI_AAR, RI_AG, RI_AR, RI_BTL, RI_BAR, RI_BG, RI_BR,
    };

    CRC displayName;
    CamLevel *levels;
    int levelCount;
    CamParam *params;
    int paramCount;
    CRC replacements[8][10];
};

struct CamSlot {
    CRC name;
    CRC displayName;
    CRC image;
    bool optional;
};

#pragma pack(push, 1)  // (behind one byte: at an odd address)
struct LipTag {
    unsigned short type : 3;
    unsigned short time : 13;
};
#pragma pack(pop)

struct CamParam {
    CRC displayName;
    int count;
    CRC triggers[6];
    CRC keys[6];
};

struct CamCampaign {
    int version;
    int size;
    int crcHeader;
    int crcData;
    CRC displayName;
    char saveName[32];
    char repName[32];
    int strings;
    int language;
    int lngCount;
    int crcLngTOC;
    int uiKeyCount;
    int voKeyCount;
    int voTagSize;
    int crcKeys;
    int chapterCount;
    int levelCount;
    int paramCount;
    int factionCount;
    int slotCount;
    int splevels;
    int mpchapters;
    int imageWidth;
    int imageHeight;
    int firstImages;
    int crcImages;
};

class CCampaign {
public:
    CCampaign(const CCampaign &) = default;
    CCampaign();
    ~CCampaign();
    void CreateNew(const char *fname);
    void Free();
    const wchar *GetString(CRC) const;
    const VOLine *FindVOLine(CRC) const;
    CamData *GetData() const;
    CRC GetName() const;
    const char *GetSaveName() const;
    const char *GetFileName() const;
    bool IsMultiplayer() const;
    const CamLevel &GetLevel(int) const;
    const CamLevel &GetLevel(CRC) const;
    int GetLevelIndex(CRC) const;
    int GetCurLevel() const;
    const wchar *GetDisplayName() const;
    int GetLevelCount() const;
    int GetChapterCount() const;
    const CamChapter &GetChapter(int) const;
    const CamChapter &GetChapterFromLevel(CRC) const;
    const char *GetDLPath() const;
    bool LoadFirstImages();
    bool LoadBriefing(int level);
    bool IsBriefingLoaded();
    bool FinalizeBriefing();
    int GetNumImages(int level);
    int GetImageWidth();
    int GetImageHeight();
    void *GetImage(int level, int idx);
    int GetImageSize();
    void *GetBriefingAnimation();
    void FreeFirstImages();
    void FreeBriefing();
    static int ReadCampaign(ZeroDirectFile &file, const char *fname, CCampaign *campaigns, int max,
            const char *dlpath);
    CCampaign &operator=(const CCampaign &) = default;

    CamData *_Data;
    CRC _DisplayName;
    int _LevelCount;
    int _ChapterCount;
    CamChapter *_Chapters;
    CamLevel *_Levels;
    bool _bMultiplayer;
    const char *_DLPath;
    int _CurLevel;
    char *_FirstImages;
    char *_BriefingData;
    ZeroDirectStream *_pStream;
};

class CamData {
public:
    struct UILine {
        CRC key;
        const wchar *text;
    };

    CamData(const CamData &) = default;
    CamData();
    ~CamData();
    void AddRef();
    void Release();
    bool Load(ZeroDirectFile &file, const char *fname);
    const char *GetFileName() const;
    void CreateNew(const char *fname);
    const wchar *GetString(CRC) const;
    const VOLine *FindVOLine(CRC) const;
    const CamData::UILine *FindUILine(CRC) const;
    CamData &operator=(const CamData &) = default;

    CamCampaign _Campaign;
    CamChapter *_Chapters;
    CamLevel *_Levels;
    int _RefCount;
    void *_Data;
    CamParam *_Params;
    CamFaction *_Factions;
    CamSlot *_Slots;
    CamData::UILine *_UILines;
    VOLine *_VOLines;
    void *_LngData;
    char _Filename[260];
};

struct CamFaction {
    int GetRequiredSlots() const;

    CRC name;
    CRC displayName;
    CRC image;
    CRC nativeKey;
    CRC briefingKey;
    CRC briefingImage;
    int color;
    CamSlot *slots;
    int count;
};

struct CamLevel {
    enum : int {
        FLAG_NOCOOP = 1, FLAG_CHAPTERVO, FLAG_CAMPAIGNVO = 4,
    };

    CRC GetFactionNameFromSlotName(CRC) const;
    bool IsOptional(CRC) const;
    int GetRequiredSlots() const;
    const CamFaction &GetSinglePlayerFaction() const;
    const CamFaction &GetFaction(CRC) const;
    int GetFactionIndex(CRC) const;
    CRC GetSlotDisplayName(CRC) const;
    CRC GetSlotImage(CRC) const;
    bool IsCoopPlayable() const;
    int GetMaxPlayers() const;

    CRC displayName;
    CRC spFaction;
    char file[64];
    char intro[32];
    char outro[32];
    int vochapter;
    int leaderboard;
    CRC objectives[8];
    CamFaction *factions;
    int count;
    int offset;
    int size;
    int crc;
    int imageCount;
    int flags;
    int waveSize;
    int soundSize;
};

}  // namespace fswth

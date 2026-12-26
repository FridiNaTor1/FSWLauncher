#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/loadsave/CCampaign.h"

namespace fswth {

class CCampaignManager {
public:
    static CCampaignManager &Get();
    static void Init(bool shell);
    static void Cleanup();
    bool ReadCampaigns(CRC);
    bool EnumDownloadedCampaigns(CRC);
    CCampaign &GetCampaign(CRC);
    CCampaign &GetCampaign(int index);
    const CCampaign &GetCoopCampaign(int index);
    const int GetCoopCampaignIndex(CRC);
    const CCampaign &GetVersusCampaign(int index);
    const int GetVersusCampaignIndex(CRC);
    int GetSinglePlayerCampaignCount();
    int GetMultiplayerCampaignCount();
    int GetCount();
    CRC GetCampaignFromLevel(CRC);
    void AddCampaign(const char *fname);
    bool GetLevelLoadingFlag();
    void SetLevelLoadingFlag(bool flag);
    bool GetCampaignLoadingFlag();
    void SetCampaignLoadingFlag(bool flag);
    void SetCurrentDLPath(const char *path);
    void SetCurrentPakName(const char *pakName);
    bool ResolvePakName(const char *pakName, CRC &levelName, CRC &campaignName);
    CRC GetSlotImage(CRC);
    bool CampaignExists(CRC);
    bool CampaignExistsFromLevel(CRC);
    CRC GetDefaultCampaign();
    CRC GetDefaultLevel();
    void InitLevelAnimations(CCampaign *pCampaign, int levelIdx, bool lobby);
    void UpdateLevelAnimations();
    CCampaign *GetLastCampaign();
    static const char *GetCurrentPakName();
    static const char *GetCurrentDLPath();
    static void SetCampaignPath(CRC);
    bool IsVSMultiplayer();
    int GetLeaderBoardID(CRC);
    static bool IsInited();
    ZeroWideStrT<1024> *GetDLError();
    CCampaignManager(const CCampaignManager &) = default;
    CCampaignManager();
    ~CCampaignManager();
    CCampaignManager &operator=(const CCampaignManager &) = default;

    float _MBKTime;
    CCampaign _campaigns[16];
    int _campaignCount;
    bool _bLevelLoadingFlag;
    bool _bCampaignLoadingFlag;
    bool _bLoadingAnims;
    bool _bDLErrorInited;
    CCampaign *_lastCampaign;
    ZeroWideStrT<1024> *_DLError;
    static char _pakName[64];
    static char _DLPath[260];
    static CRC _CamPath;
    static CCampaignManager *_pCampaignManager;
    static bool _bInited;
};

}  // namespace fswth

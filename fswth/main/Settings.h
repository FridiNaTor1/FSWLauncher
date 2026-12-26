#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroWideStr.h"

namespace fswth {

class CSettings {
public:
    static CSettings &Get();
    static void Init();
    static void Cleanup();
    void Update();
    void LoadShell();
    void LoadLevel();
    void SetLevel(const char *filename);
    bool LoadReplay(const ZeroWideStrT<64> &replayName);
    bool LoadSave(bool bDelSaveStream);
    bool LoadReplaySave();
    bool LoadSaveStream(CBitStream *pSaveStream);
    void Save(bool bImmediate, bool bFake);
    bool SaveSaveStream(CBitStream *pSaveStream);
    void SetIsInShellFlag(bool);
    bool IsInShell();
    bool GetLoadShellFlag();
    void SetLoadShellFlag(bool flag);
    const ZeroStrT<64> &GetPakFilePath();
    const ZeroStrT<64> &GetShellPakFilePath();
    bool IsLoadingReplay();
    const ZeroWideStrT<64> &GetReplayName();
    bool IsLoadingSavedGame();
    CBitStream *GetSaveStream(unsigned int);
    void SetCurrentCampaign(CRC);
    void SetCurrentLevel(CRC);
    CRC GetCurrentCampaign();
    CRC GetCurrentLevel();
    void SetLevelDone(bool flag);
    bool GetLevelDoneFlag();
    bool IsGotoPlayMenu();
    void SetGotoPlayMenu(bool flag);
    void SetCommandLineLevel(const ZeroStrT<64> &level);
    const ZeroStrT<64> &GetCommandLineLevel() const;
    bool WasCommandLineUsed() const;
    void ApplyOptionSettings() const;
    bool GetShownExcessProfileMsg();
    void SetShownExcessProfileMsg(bool);
    CSettings(const CSettings &) = default;
    CSettings();
    ~CSettings();
    CSettings &operator=(const CSettings &) = default;

    bool _bShownExcessProfilesMsg;
    ZeroStrT<64> _path;
    bool _bLoadingReplay;
    bool _bReplayGore;  // ours: the option as the replay was recorded, in place of the profile's
    ZeroWideStrT<64> _replayName;
    bool _bLoadingSave;
    bool _bSavingQueued;
    bool _bSavingQueuedFake;
    int _SavingDelay;
    bool _bIsInShell;
    bool _bLoadShell;
    CRC _currentCampaign;
    CRC _currentLevel;
    bool _bLevelFinished;
    ZeroStrT<64> _commandLevel;
    bool _bGotoPlayMenu;
    static CBitStream *_pSaveStream;
    static CSettings *_pSettings;
};

extern ZeroStrT<64> g_NotCommandLine;

}  // namespace fswth

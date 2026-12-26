#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroWideStr.h"

namespace fswth {

class CReplaySaveManager {
public:
    static CReplaySaveManager &Get();
    static void Init();
    static void Cleanup();
    int GetCount();
    bool AddReplay(CBitStream *data);
    CRC GetLevelName(const ZeroWideStrT<64> &name);
    bool ReadReplay(CBitStream *pStream, const ZeroWideStrT<64> &kReplayName);
    bool ReadReplay(CBitStream *pStream, const int index);
    bool RemoveReplay(int index);
    bool RemoveReplay(const ZeroWideStrT<64> &replayName);
    const wchar *GetReplayName(unsigned int index) const;
    TProfileDifficulty GetReplayDifficulty(const ZeroWideStrT<64> &name);
    void SetReplayToBeDeleted(int);
    int GetReplayToBeDeleted();
    bool ReplayExists();
    bool GetSaveReplayFlag();
    void SetSaveReplayFlag(bool);
    bool ReplaySavedSuccessfully();
    bool ReplaySavingDone();
    void SetReplaySavedSuccessfully(bool flag);
    void SetReplaySavingDone(bool flag);
    void Save(bool flag);
    void InitReplayName();
    static wchar *GetNewReplayName();
    void SetNewReplayName(const wchar *name);
    bool CanSave();
    void Update(uint32_t dt);
    void ResetReplayTimer();
    CReplaySaveManager();
    ~CReplaySaveManager();

    bool _bReplaySavingFlag;
    int _replayTobeDeleted;
    uint32_t _replayTimer;
    static CReplaySaveManager *s_pReplayManager;
    static wchar _szreplayName[261];
};

}  // namespace fswth

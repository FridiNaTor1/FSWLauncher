#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/network/CNetHandshake.h"

#include <string>

namespace fswth {

class CReplayData {
public:
    CReplayData(const CReplayData &) = default;
    CReplayData();
    bool HasShellVariables();
    unsigned char *GetShellVariables();
    void SetShellVariables(unsigned char *data);
    bool HasReplacementData();
    unsigned char *GetReplacementData();
    void SetReplacementData(unsigned char *data);
    CReplayData &operator=(const CReplayData &) = default;

    CRC _levelName;
    int _lPlaybackStart;
    int _lPlaybackTime;
    bool _bhasShellVariables;
    bool _bhasReplacement;
    unsigned char _shellVariablesData[256];
    CNetGameHelper _NetGameHelper;
    // Ours: behind the recording lies what it asked about the spoken lines (sound/speech_lengths.h). Another copy, or the
    // host's in a session, has other lengths, and with them the men would do something else.
    uint32_t _linesAt, _linesSize;
    // Ours: whether men are torn apart, which some copies don't know (the German ones) and each profile can switch off. It
    // is part of what happens: where there is a body in one there are pieces, or nothing, in the other.
    uint32_t _bGore : 1;
    // Ours: the recording is of a session of several players. Some things are another way there, also when it is played back.
    uint32_t _bSession : 1;
    uint32_t : 30;
};

// Lies at the start of a recording's data, byte for byte
class CReplayHeader {
public:
    CReplayHeader(const CReplayHeader &) = default;
    CReplayHeader();
    void Sign();
    bool Verify() const;
    CReplayHeader &operator=(const CReplayHeader &) = default;

    unsigned short _lID;
    unsigned short _lVersion;
    uint32_t _lHash;
    CReplayData _kData;
};

extern uint32_t g_ReplaySize;  // of a recording, which ends when it is full (about 17 minutes); more only in the net tests

class CReplayManager {
public:
    static CReplayManager &Get();
    bool Init();
    void Cleanup();
    bool StartRecording(const bool bLoadSaveLog = false, const char *pszFileName = nullptr);
    bool LoadPlayback(const ZeroWideStrT<64> &kReplayName);
    bool StartPlayback();
    bool CanEnterLevel();
    CReplayHeader *GetPlayBackReplayHeader();
    // What plays back is a session's recording
    bool IsSession() const;
    CReplayHeader *GetRecordingReplayHeader();
    void MarkStartOffset();
    bool Stop(bool bImmidiate);
    void Abort();
    // What there is of the recording up to now, as Save keeps it; the caller's
    CBitStream *Finish();
    bool SaveAs(const wchar *pszName, bool bSafe);
    bool Save(bool bSafe);
    void BeginFrame();
    void EndFrame();
    void LockFramerate(float fFps);
    bool IsFramerateLocked() const;
    bool IsEnteredGameFromReplay();
    void SetEnteredGameFromReplay(bool);
    bool SkipPlaybackTo(unsigned int lNewTime);
    bool SetPlaybackSpeed(int lSpeedMultiplier);
    void Pause(bool bPause);
    void Lock(bool bLocked);
    bool IsPaused() const;
    bool IsIdle() const;
    bool ShouldUpdate() const;
    bool ShouldRender();
    bool ShouldSwap();
    int GetPlaybackSpeed() const;
    int GetPlaybackTime() const;
    int GetPlaybackStart() const;
    int GetFrameCount() const;
    int GetPrevStepMs() const;
    float GetPrevStep() const;
    CBitStream *GetRecordStream() const;
    CBitStream *GetPlaybackStream() const;
    bool RestoreCommand(CNetCommandSet &kCommand);
    bool StoreCommand(CNetCommandSet &kCommand);
    void EnableDisplay(bool);
    bool IsDisplayed() const;
    void LoadSave(CBitStream *pStream, TLoadSavePass ePass);
    CReplayManager(const CReplayManager &) = default;
    CReplayManager();
    ~CReplayManager();
    void UpdateState();
    void UpdateFrame();
    bool UpdatePlayback();
    bool UpdateRecord();
    bool UpdateSinglePlayer();
    bool UpdateMultiplayer();
    CReplayManager &operator=(const CReplayManager &) = default;

    CBitStream *_pRecordData;
    CBitStream *_pPlaybackData;
    std::string _lines;  // of the playback, for speech_lengths::UseKept
    ZeroWideStrT<64> _kName;
    float _fLockedFramerate;
    unsigned int _lLastTimeStep;
    unsigned int _lPrevTimeStep;
    unsigned int _lPlaybackTime;
    unsigned int _lPlaybackStart;
    int _lPlaybackSpeed;
    unsigned int _lPlaybackStartTime;
    int _nPlaybackFrameSkips;
    bool _bSkipNextSwap;
    bool _bPlaybackFailed;
    bool _bJumpedInReplay;
    bool _bSnapshot;
    bool _bIdle;
    bool _bLocked;
    bool _bWasPaused;
    bool _bPaused;
    bool _bInFrame;
    bool _bEnteredGameFromReplay;
    unsigned int _lFrameOffset;
    unsigned int _lFrameDataOffset;
    unsigned int _lEndOffset;
    bool _bDisplayEnabled;
    bool _bStopOnFrame;
    bool _bSaveOnFrame;
    unsigned int _nFrames;
    unsigned int _lLastStateTime;
    CReplayHeader *_pPlayBackHeader;
    CReplayHeader *_pRecordingHeader;
};

}  // namespace fswth

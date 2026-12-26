#include "fswth/managers/CReplayManager.h"

#include "engine/once.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/CReplaySaveManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/network/CNetCommandSet.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/CNetSyncHash.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/hash_log.h"
#include "fswth/runtime/local_players.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/spawning/CReplacementTracker.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static constexpr unsigned short REPLAY_ID = 0x5052;  // "RP"
static constexpr unsigned short REPLAY_VERSION = 0x69;  // the original's has 0x67, no lines, no gore and nothing of what one player saw
static constexpr uint32_t LINES_SIZE = 0x40000;  // at most
uint32_t g_ReplaySize = 0x80000;

static void DeleteStream(CBitStream *&pStream) {
    delete pStream;
    pStream = nullptr;
}

// What a recording compares every second
static uint32_t StateHash() {
    const CNetSyncHash ragdoll = CNetSyncHash::GetHavokHash(), script = CNetSyncHash::GetScriptHash(),
                       projectile = CNetSyncHash::GetProjectileHash(), ai = CNetSyncHash::GetSoldierHash();
    CNetSyncHash hash = CNetSyncHash::GetRandomHash();
    hash ^= ragdoll;
    hash ^= script;
    hash ^= projectile;
    hash ^= ai;
    hash_log::Write(ragdoll._hash, script._hash, projectile._hash, ai._hash, hash._hash);
    return hash.GetFourByteHash();
}

CReplayData::CReplayData()
    : _lPlaybackStart(0),
      _lPlaybackTime(0),
      _bhasShellVariables(false),
      _bhasReplacement(false),
      _shellVariablesData(),
      _NetGameHelper(),
      _linesAt(0),
      _linesSize(0),
      _bGore(false),
      _bSession(false) {}

bool CReplayData::HasShellVariables() {
    return _bhasShellVariables;
}

unsigned char *CReplayData::GetShellVariables() {
    return _bhasShellVariables ? _shellVariablesData : nullptr;
}

void CReplayData::SetShellVariables(unsigned char *data) {
    _bhasShellVariables = data != nullptr;
    if (data)
        std::memcpy(_shellVariablesData, data, CUIGameSettings::Get().GetShellVariablesSize());
}

bool CReplayData::HasReplacementData() {
    return _bhasReplacement;
}

unsigned char *CReplayData::GetReplacementData() {
    return _bhasReplacement ? _shellVariablesData : nullptr;
}

void CReplayData::SetReplacementData(unsigned char *data) {
    static_assert(sizeof(CReplacementNetworkPacket) <= sizeof(_shellVariablesData));
    static_assert(sizeof(CShellVariable) <= sizeof(_shellVariablesData));
    _bhasReplacement = data != nullptr;
    if (data)
        std::memcpy(_shellVariablesData, data, sizeof(CReplacementNetworkPacket));
}

CReplayManager &CReplayManager::Get() {
    return fsw::Once([]() -> auto & {
        static CReplayManager kManager;
        return kManager;
    });
}

bool CReplayManager::Init() {
    _bJumpedInReplay = false;
    _pRecordData = nullptr;
    _pPlaybackData = nullptr;
    _pRecordingHeader = nullptr;
    _pPlayBackHeader = nullptr;
    _fLockedFramerate = -1.0f;
    _lLastTimeStep = 0;
    _lPrevTimeStep = 33;
    _lPlaybackStart = 0;
    _lPlaybackTime = 0;
    _lPlaybackSpeed = 1;
    _lPlaybackStartTime = 0;
    _nPlaybackFrameSkips = 0;
    _bSkipNextSwap = false;
    _bPlaybackFailed = false;
    _bIdle = false;
    _bLocked = false;
    _bWasPaused = false;
    _bPaused = false;
    _bInFrame = false;
    _bDisplayEnabled = true;
    _bStopOnFrame = false;
    _bSaveOnFrame = false;
    _nFrames = 0;
    _lLastStateTime = 0;
    _kName.Set("");
    _bEnteredGameFromReplay = false;
    return true;
}

// Whether the player may go on from a replay: not in a match, and only in a chapter that is open
bool CReplayManager::CanEnterLevel() {
    if (CCampaignManager::_pCampaignManager->IsVSMultiplayer())
        return false;
    return CProfileManager::_pProfileManager->IsChapterUnlocked(CSettings::_pSettings->_currentLevel) ||
            CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eUnlockMission);
}

CReplayHeader *CReplayManager::GetPlayBackReplayHeader() {
    if (!_pPlaybackData)
        return nullptr;
    return _pPlayBackHeader = static_cast<CReplayHeader *>(_pPlaybackData->GetBuffer());
}

bool CReplayManager::IsSession() const {
    return _pPlaybackData && static_cast<const CReplayHeader *>(_pPlaybackData->GetBuffer())->_kData._bSession;
}

CReplayHeader *CReplayManager::GetRecordingReplayHeader() {
    if (!_pRecordData)
        return nullptr;
    return _pRecordingHeader = static_cast<CReplayHeader *>(_pRecordData->GetBuffer());
}

void CReplayManager::Cleanup() {
    DeleteStream(_pPlaybackData);
    DeleteStream(_pRecordData);
    Init();
    ZeroTime::GetSimTime().Pause(false);
}

void CReplayManager::LoadSave(CBitStream *pStream, TLoadSavePass ePass) {
    ZeroTime &time = ZeroTime::GetSimTime();
    if (ePass == LSP_SAVE) {
        pStream->WriteI32(_lLastTimeStep);
        pStream->WriteI32(_lPrevTimeStep);
        pStream->WriteI32(_nFrames);
        pStream->WriteI32(time.GetTimeMs());
        pStream->WriteI8((unsigned char)time.GetStepMs());
    } else if (ePass == LSP_LOAD) {
        _lLastTimeStep = pStream->ReadI32();
        _lPrevTimeStep = pStream->ReadI32();
        _nFrames = pStream->ReadI32();
        const uint32_t now = pStream->ReadI32();
        const uint32_t step = pStream->ReadI8();
        time.Reset(now - step);
        time.Update(step);
    }
}

void CReplayManager::LockFramerate(float fFps) {
    _fLockedFramerate = fFps;
}

// From a replay that is playing the recording goes on where the playback is.
bool CReplayManager::StartRecording(const bool bLoadSaveLog, const char *pszFileName) {
    if (_pRecordData)
        return false;
    _pRecordData = new CBitStream(g_ReplaySize);
    if (_pPlaybackData) {
        const uint32_t bits = _pPlaybackData->TellBit();
        const uint32_t bytes = (bits + 7) / 8;
        if (bytes >= g_ReplaySize)
            return false;
        std::memcpy(_pRecordData->GetBuffer(), _pPlaybackData->GetBuffer(), bytes);
        _pRecordData->SeekBit(bits);
        DeleteStream(_pPlaybackData);
    } else {
        CReplayHeader header;
        header._kData._levelName = CSettings::_pSettings->_currentLevel;
        header._kData._bGore = CGameWorld::_bGoreOption;
        header._kData._bSession = CNetState::Get().IsMultiplayer();
        header._kData._lPlaybackTime = 0;
        header._kData._lPlaybackStart = ZeroTime::GetSimTime().GetTimeMs();
        header.Sign();
        _pRecordData->WriteData(&header, sizeof(header));
        CRandomManager::Get().Write(_pRecordData);
    }
    local_players::ForEach([] {
        g_HUDStateMachine->_bSystemLocked = false;
        g_HUDStateMachine->SetDefaultState();
    });
    return true;
}

bool CReplayManager::LoadPlayback(const ZeroWideStrT<64> &kReplayName) {
    DeleteStream(_pPlaybackData);
    _pPlaybackData = new CBitStream(g_ReplaySize + LINES_SIZE);
    CProfileManager *pProfiles = CProfileManager::_pProfileManager;
    // One that is damaged or of another version is refused here: it would go its own way after a while
    if (pProfiles->GetStream(_pPlaybackData, kReplayName.GetString(), pProfiles->_currentProfile) && GetPlayBackReplayHeader()->Verify())
        return true;
    DeleteStream(_pPlaybackData);
    return false;
}

bool CReplayManager::StartPlayback() {
    _bJumpedInReplay = true;
    if (_pRecordData || !_pPlaybackData)
        return false;
    CReplayHeader header;
    _pPlaybackData->ReadData(&header, sizeof(header));
    if (header.Verify()) {
        _lPlaybackTime = header._kData._lPlaybackTime;
        _lPlaybackStart = header._kData._lPlaybackStart;
        CRandomManager::Get().Read(_pPlaybackData);
        const uint32_t at = header._kData._linesAt, size = header._kData._linesSize;
        _lines.clear();
        if (at <= _pPlaybackData->GetByteSize() && size <= _pPlaybackData->GetByteSize() - at)
            _lines.assign(static_cast<const char *>(_pPlaybackData->GetBuffer()) + at, size);
        return true;
    }
    DeleteStream(_pPlaybackData);
    return false;
}

// The playback is over: the player takes over, or it is back to the menus
static void LeavePlayback(CReplayManager &manager) {
    if (!manager.CanEnterLevel())
        CReplayDisplay::Get().Quit(true, false);
    else if (!CCampaignManager::_pCampaignManager->IsVSMultiplayer())
        CPlayerManager::Get().ReassignCoopSlots();
}

bool CReplayManager::Stop(bool bImmidiate) {
    if (_pPlaybackData)
        LeavePlayback(*this);
    if (!bImmidiate) {
        _bStopOnFrame = true;
        return true;
    }
    if (_pRecordData)
        _lPlaybackTime = ZeroTime::GetSimTime().GetTimeMs();
    return _pPlaybackData ? StartRecording() : true;
}

void CReplayManager::Abort() {
    if (_pPlaybackData)
        LeavePlayback(*this);
    else if (!CCampaignManager::_pCampaignManager->IsVSMultiplayer())
        CPlayerManager::Get().ReassignCoopSlots();
    DeleteStream(_pPlaybackData);
    DeleteStream(_pRecordData);
    local_players::ForEach([] {
        g_HUDStateMachine->_bSystemLocked = false;
        CCore *pViewed = CHUDCmd::Get()._pViewedCore;
        if (pViewed && pViewed->_pActor && pViewed->_pActor->GetVehiclePtr())
            g_HUDStateMachine->SetDefaultVehicleState();
        else
            g_HUDStateMachine->SetDefaultTeamState();
    });
}

bool CReplayManager::SaveAs(const wchar *pszName, bool bSafe) {
    if (str::Len(pszName) > 31)
        return false;
    if (pszName != _kName.GetString())
        _kName.Set(pszName);
    return Save(bSafe);
}

bool CReplayManager::Save(bool bSafe) {
    if (!_pRecordData)
        return false;
    if (CScoreManager::Get()._bDebugUsed) {  // ours: a replay has the input only, not what was done in the debug menu
        // The page that waits for the end of the saving
        CProfileManager::Get()._bSavedSuccessfully = false;
        CProfileManager::Get()._bSavingDone = true;
        return false;
    }
    if (bSafe) {
        _bSaveOnFrame = true;
        return true;
    }
    _lPlaybackTime = ZeroTime::GetSimTime().GetTimeMs();
    CBitStream *pStream = Finish();
    const bool bSaved = CReplaySaveManager::s_pReplayManager->AddReplay(pStream);
    delete pStream;
    return bSaved;
}

CBitStream *CReplayManager::Finish() {
    const uint32_t end = _pRecordData->TellBit();
    _pRecordData->WriteStreamCommand(SC_END);
    _pRecordData->AlignByte();
    const uint32_t size = _pRecordData->TellByte();
    _pRecordData->SeekBit(end);
    const std::string lines = speech_lengths::Asked();
    auto *pStream = new CBitStream(size + static_cast<uint32_t>(lines.size()) + 0x40);  // and the signature
    pStream->WriteData(_pRecordData->GetBuffer(), size);
    pStream->WriteData(lines.data(), static_cast<uint32_t>(lines.size()));
    auto *pHeader = static_cast<CReplayHeader *>(pStream->GetBuffer());
    pHeader->_kData._lPlaybackTime = static_cast<int>(ZeroTime::GetSimTime().GetTimeMs());
    pHeader->_kData._linesAt = size;
    pHeader->_kData._linesSize = static_cast<uint32_t>(lines.size());
    pHeader->Sign();
    return pStream;
}

void CReplayManager::BeginFrame() {
    UpdateState();
    UpdateFrame();
    _bInFrame = true;
    if (UpdatePlayback() || UpdateRecord())
        return;
    if (CNetState::Get().IsMultiplayer())
        UpdateMultiplayer();
    else
        UpdateSinglePlayer();
    // The recording is full, the log goes on
    if (_pRecordData && hash_log::IsOpen() && (_lLastStateTime += ZeroTime::GetSimTime().GetStepMs()) > 1000) {
        _lLastStateTime -= 1000;
        StateHash();
    }
}

void CReplayManager::EndFrame() {
    _lPrevTimeStep = _lLastTimeStep;
    _bInFrame = false;
    if (!_bWasPaused && !_bLocked)
        _nFrames++;
}

bool CReplayManager::SkipPlaybackTo(unsigned int lNewTime) {
    if (!_pPlaybackData || ZeroTime::GetSimTime().GetTimeMs() >= lNewTime)
        return false;
    _lPlaybackStartTime = lNewTime;
    return true;
}

bool CReplayManager::SetPlaybackSpeed(int lSpeedMultiplier) {
    if (!_pPlaybackData || lSpeedMultiplier < 1 || lSpeedMultiplier > 8)
        return false;
    if (_lPlaybackSpeed != lSpeedMultiplier) {
        _lPlaybackSpeed = lSpeedMultiplier;
        _nPlaybackFrameSkips = 0;
        _bSkipNextSwap = true;
    }
    return true;
}

void CReplayManager::Pause(bool bPause) {
    _bPaused = bPause;
}

void CReplayManager::Lock(bool bLocked) {
    _bLocked = bLocked;
    ZeroTime::GetSimTime().Pause(_bWasPaused || bLocked);
}

bool CReplayManager::ShouldUpdate() const {
    return !_pPlaybackData || (!_bWasPaused && !_bLocked);
}

bool CReplayManager::ShouldRender() {
    return !_pPlaybackData || _nPlaybackFrameSkips == 0;
}

// Asked at the end of the step that drew the picture. (The original asked in the next one, whose count had gone on: there
// it was _lPlaybackSpeed - 1.)
bool CReplayManager::ShouldSwap() {
    if (!_pPlaybackData)
        return true;
    if (_bSkipNextSwap) {
        _bSkipNextSwap = false;
        return false;
    }
    return _nPlaybackFrameSkips == 0;
}

CReplayManager::CReplayManager() {
    Init();
}

// (The original also leaves a replay here; at the end of the program the managers it needs are gone.)
CReplayManager::~CReplayManager() {
    DeleteStream(_pPlaybackData);
    DeleteStream(_pRecordData);
}

void CReplayManager::UpdateState() {
    if (_bWasPaused != _bPaused) {
        _bWasPaused = _bPaused;
        ZeroTime::GetSimTime().Pause(_bPaused || _bLocked);
    }
    if (_bSaveOnFrame) {
        Save(false);
        _bSaveOnFrame = false;
    }
    if (_bStopOnFrame) {
        Stop(true);
        _bStopOnFrame = false;
    }
}

void CReplayManager::UpdateFrame() {
    if (_lPlaybackStartTime) {
        _nPlaybackFrameSkips = ZeroTime::GetSimTime().GetTimeMs() < _lPlaybackStartTime;
        if (!_nPlaybackFrameSkips)
            _lPlaybackStartTime = 0;
    } else if (--_nPlaybackFrameSkips < 0) {
        _nPlaybackFrameSkips = _lPlaybackSpeed - 1;
    }
}

bool CReplayManager::UpdatePlayback() {
    if (!_pPlaybackData)
        return false;
    ZeroTime &time = ZeroTime::GetSimTime();
    if (_bWasPaused || _bLocked)
        return UpdateSinglePlayer();
    player_view::Skip(true);
    const uint32_t start = _pPlaybackData->TellBit();
    switch (_pPlaybackData->ReadStreamCommand()) {
    case SC_END:
        _pPlaybackData->SeekBit(start);
        LeavePlayback(*this);
        if (!CanEnterLevel() || StartRecording())
            return false;
        Abort();
        break;
    case SC_DELTATIME:
        _lLastTimeStep = _pPlaybackData->ReadBits(CBitStream::CalcBitSize(100));
        time.Update(_lLastTimeStep);
        break;
    case SC_LASTTIME:
        time.Update(_lLastTimeStep);
        break;
    default:
        Abort();
        break;
    }
    if (!_pPlaybackData)
        return false;
    if (!_pPlaybackData->ReadBit())
        return true;
    const uint32_t frames = _pPlaybackData->ReadI8();
    const uint32_t ms = _pPlaybackData->ReadI8();
    if (frames == (_nFrames & 0xff) && ms == (time.GetTimeMs() & 0xff) && _pPlaybackData->ReadI32() == StateHash())
        return true;
    return Stop(true);
}

bool CReplayManager::UpdateRecord() {
    if (!_pRecordData)
        return false;
    if (_pRecordData->GetBitSize() - _pRecordData->TellBit() < 0x2000) {
        Stop(true);
        return false;
    }
    if (CNetState::Get().IsMultiplayer())
        UpdateMultiplayer();
    else
        UpdateSinglePlayer();
    if (_bWasPaused || _bLocked)
        return true;
    ZeroTime &time = ZeroTime::GetSimTime();
    _lLastStateTime += _lLastTimeStep;
    if (time.GetStepMs() == _lLastTimeStep) {
        _pRecordData->WriteStreamCommand(SC_LASTTIME);
    } else {
        _pRecordData->WriteStreamCommand(SC_DELTATIME);
        _pRecordData->WriteBits(time.GetStepMs(), CBitStream::CalcBitSize(100));
        _lLastTimeStep = time.GetStepMs();
    }
    const bool bState = _lLastStateTime > 1000;
    _pRecordData->WriteBit(bState);
    if (bState) {
        _lLastStateTime -= 1000;
        _pRecordData->WriteI8((unsigned char)_nFrames);
        _pRecordData->WriteI8((unsigned char)time.GetTimeMs());
        _pRecordData->WriteI32(StateHash());
    }
    return true;
}

// The original takes the real time of the last frame, which on the console is 33 ms at its steady 30 frames per
// second. Here the step is always that one: the same input then gives the same mission on every machine. Only the first
// is 30 ms, what ZeroTime makes of the more than a second that loading takes there (frame::FirstStep, for comparing).
bool CReplayManager::UpdateSinglePlayer() {
    ZeroTime &time = ZeroTime::GetSimTime();
    if (_fLockedFramerate >= 0.0f)
        time.Update((uint32_t)(1000.0f / _fLockedFramerate));
    else if (MissionHandler::Get()._nFrames == 0)
        time.Update(frame::FirstStep());
    else
        time.Update(frame::StepMs() * time._lScale / 1000);
    return true;
}

bool CReplayManager::UpdateMultiplayer() {
    ZeroTime::GetSimTime().Update(33);
    return true;
}

bool CReplayManager::RestoreCommand(CNetCommandSet &kCommand) {
    if (!_pPlaybackData || _pPlaybackData->PeekCommand() != SC_COMMAND)
        return false;
    kCommand.Read(_pPlaybackData);
    return true;
}

bool CReplayManager::StoreCommand(CNetCommandSet &kCommand) {
    if (!_pRecordData)
        return false;
    kCommand.Write(_pRecordData);
    return true;
}

void CReplayManager::MarkStartOffset() {}

bool CReplayManager::IsFramerateLocked() const {
    return _fLockedFramerate >= 0.0f;
}

bool CReplayManager::IsEnteredGameFromReplay() {
    return _bEnteredGameFromReplay;  // inlined
}

void CReplayManager::SetEnteredGameFromReplay(bool value) {
    _bEnteredGameFromReplay = value;  // inlined
}

bool CReplayManager::IsIdle() const {
    return _bIdle;  // inlined
}

int CReplayManager::GetPlaybackSpeed() const {
    return _lPlaybackSpeed;  // inlined
}

int CReplayManager::GetPlaybackTime() const {
    return _lPlaybackTime;
}

int CReplayManager::GetPlaybackStart() const {
    return _lPlaybackStart;
}

int CReplayManager::GetFrameCount() const {
    return _nFrames;
}

int CReplayManager::GetPrevStepMs() const {
    return _lPrevTimeStep;
}

float CReplayManager::GetPrevStep() const {
    return _lPrevTimeStep * 0.001f;
}

CBitStream *CReplayManager::GetRecordStream() const {
    return _pRecordData;
}

CBitStream *CReplayManager::GetPlaybackStream() const {
    return _pPlaybackData;
}

void CReplayManager::EnableDisplay(bool bEnabled) {
    _bDisplayEnabled = bEnabled;
}

bool CReplayManager::IsDisplayed() const {
    return _bDisplayEnabled;
}

bool CReplayHeader::Verify() const {
    return _lID == REPLAY_ID && _lVersion == REPLAY_VERSION && _lHash == CalcCRC(&_kData, sizeof(_kData));
}

CReplayHeader::CReplayHeader()
    : _lID(REPLAY_ID),
      _lVersion(REPLAY_VERSION),
      _lHash(0) {}

void CReplayHeader::Sign() {
    _lHash = CalcCRC(&_kData, sizeof(_kData));
}

bool CReplayManager::IsPaused() const {
    return _bWasPaused || _bLocked;  // inlined
}

}  // namespace fswth

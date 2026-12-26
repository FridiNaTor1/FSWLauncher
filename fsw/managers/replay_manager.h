#pragma once

#include "game/input_map.h"
#include "ui/profile.h"
#include "network/command_packet.h"

class CRandomManager;

// Version 20 stream. Input events share the bit cursor between frame headers. The port's version 21 is the same for a
// mission whose falling men took one step a tick (game::CRagdoll::longFalls): it plays back with these on every platform.
class CReplayManager {
public:
    enum class Result { Frame, End, Invalid };
    void StartRecording(const CRandomManager& random, bool onlineHost = false, bool longFalls = false);
    bool LongFalls() const { return m_longFalls; }
    bool NextFrameSolo();
    bool Multiplayer() const { return m_multiplayer; }
    bool RecordRemote(const fsw::coop::CommandSet& set);
    bool ReadRemote(std::vector<fsw::coop::CommandSet>& sets);
    using Input = fsw::game::CInputMapManager::ReplayInput;
    bool Playing() const { return m_mode == Mode::Playback; }
    bool Recording() const { return m_mode == Mode::Recording; }
    void Freeze();
    void Thaw();
    uint32_t ResumeStep() const { return Recording() && m_resume ? m_step : 0; }
    bool RecordInput(Input input, bool cameraH, bool cameraV);
    bool ContinueRecording();
    void Abort() { *this = {}; }  // 0x1971e8, release the stream and return to idle
    bool StartPlayback(const std::vector<uint8_t>& bytes, CRandomManager& random);
    bool UpdateRecord(uint32_t step, uint32_t time, const CRandomManager& random, bool forceStep = false);
    // The clock advances after a valid step, even on a subsequent sync failure.
    Result UpdatePlayback(uint32_t previousTime, const CRandomManager& random, uint32_t* elapsed = nullptr);
    // Consume timing and input together. Invalid frames can be retried.
    Result ReadFrame(uint32_t previousTime, const CRandomManager& random, uint32_t* elapsed = nullptr);
    const Input& PlaybackInput() const { return m_previous; }
    uint32_t Step() const { return m_step; }
    uint32_t EndTime() const { return m_endTime; }
    CBitStream& Stream() { return m_stream; }
    std::vector<uint8_t> Save(uint32_t time) const;

private:
    static constexpr size_t kCapacity = CLoadSaveFile::kReplayCapacity;
    CBitStream m_stream{0};
    Input m_previous{};
    bool m_frozen = false, m_resume = false, m_multiplayer = false;
    bool m_hostStream = false, m_switchToSolo = false, m_longFalls = false;
    size_t m_frameStart = 0, m_inputStart = 0;
    uint32_t m_step = 0, m_frame = 0, m_sinceSync = 0, m_endTime = 0;
    enum class Mode { Idle, Recording, Playback } m_mode = Mode::Idle;
};

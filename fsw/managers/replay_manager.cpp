#include "managers/replay_manager.h"

#include "managers/random_manager.h"
#include "mmi/system.h"

namespace {
constexpr uint32_t kVersion = 20, kVersionLongFalls = 21;
constexpr size_t kEndTimeBit = 33;  // version, multiplayer bit
}  // namespace

// StartRecording 0x196e10, MarkStartOffset 0x197018.
void CReplayManager::StartRecording(const CRandomManager& random, bool onlineHost, bool longFalls) {
    *this = {};
    m_mode = Mode::Recording;
    m_longFalls = longFalls;
    m_stream = CBitStream(kCapacity);
    m_stream.WriteBits(longFalls ? kVersionLongFalls : kVersion, 32);
    m_hostStream = m_multiplayer = onlineHost;
    m_stream.WriteBit(onlineHost);
    if (onlineHost) m_stream.WriteBit(true); // GetLocalFireTeam == Alpha
    m_stream.WriteBits(0, 32);
    random.Write(m_stream);
    m_frameStart = m_stream.Position();
}

// FreezeStart 0x197dc0 after BeginFrame or EndFrame. A blocking menu
// stops recording entirely, so the live cursor is also the thaw offset.
void CReplayManager::Freeze() {
    if (!Recording()) return;
    m_frameStart = m_stream.Position();
    m_frozen = true;
}

void CReplayManager::Thaw() {
    if (!m_frozen) return;
    m_frozen = false;
    m_resume = true;
}

bool CReplayManager::RecordInput(Input input, bool cameraH, bool cameraV) {
    if (!Recording() || m_frozen) return false;
    if (!fsw::game::CInputMapManager::Write(m_stream, input, m_previous, cameraH, cameraV)) {
        m_mode = Mode::Idle;
        return false;
    }
    m_previous = input;
    return true;
}

// StartPlayback 0x197040. Reject unsupported headers before changing live seeds.
bool CReplayManager::StartPlayback(const std::vector<uint8_t>& bytes, CRandomManager& random) {
    if (bytes.size() > kCapacity) return false;
    CBitStream bits(0);
    bits.Data() = bytes;
    const auto version = bits.Read32Bits();
    if (version != kVersion && version != kVersionLongFalls) return false;
    const bool multiplayer = bits.ReadBit();
    // Only Alpha writes checkpoints. Do not treat a Bravo stream as Alpha.
    if (multiplayer && !bits.ReadBit()) return false;
    const auto endTime = bits.Read32Bits();
    if (bits.Remaining() < 8 * 32 + 6 || !random.Read(bits)) return false;
    *this = {};
    m_mode = Mode::Playback;
    m_longFalls = version == kVersionLongFalls;
    m_hostStream = m_multiplayer = multiplayer;
    m_stream = std::move(bits);
    m_endTime = endTime;
    return true;
}

// ProcessInGamePackets 0x22bef0 records unique remote commands only.
// CNetCommandSet::Write 0x227ee8 and WriteBuffer each store a length.
bool CReplayManager::RecordRemote(const fsw::coop::CommandSet& set) {
    if (!Recording() || !m_multiplayer || set.orders.empty() || !set.orders.front() ||
        set.orders.size() > 632 || set.merged) return false;
    const auto bytes = set.encode();
    if (m_stream.Remaining() < 67 + 8 * bytes.size() + 6) {
        Abort();
        return false;
    }
    m_stream.WriteBits(7, 3);
    m_stream.WriteBits(uint32_t(bytes.size()), 32);
    m_stream.WriteBuffer(reinterpret_cast<const uint8_t*>(bytes.data()), uint32_t(bytes.size()));
    return true;
}

// Read 0x227f58. Check both sizes before consuming the embedded bytes.
bool CReplayManager::ReadRemote(std::vector<fsw::coop::CommandSet>& sets) {
    if (!Playing() || !m_multiplayer) return false;
    const auto start = m_stream.Position();
    std::vector<fsw::coop::CommandSet> group;
    while (m_stream.Remaining() >= 3) {
        const auto pos = m_stream.Position();
        if (m_stream.ReadBits(3) != 7) {
            m_stream.SeekBit(pos);
            sets = std::move(group);
            return true;
        }
        if (m_stream.Remaining() < 64) break;
        const auto size = m_stream.Read32Bits();
        if (size <= 0x14 || size > 0x28c || size != m_stream.Read32Bits() ||
            m_stream.Remaining() < 8 * size) break;
        std::string raw(size, 0);
        for (auto& c : raw) c = char(m_stream.ReadBits(8));
        auto set = fsw::coop::CommandSet::decode(raw);
        if (!set || set->merged || !set->orders.front() || !set->sent ||
            set->command <= fsw::coop::leadTurns || set->command != set->sent + fsw::coop::leadTurns) break;
        group.push_back(std::move(*set));
    }
    m_stream.SeekBit(start);
    return false;
}

// StartRecording 0x196e10, playback branch. Keep the prefix, including
// the last pad state and frame counters. The first live tick overwrites
// the end marker, even when the stream ends partway through a byte.
bool CReplayManager::ContinueRecording() {
    const auto prefix = (m_stream.Position() + 7) / 8;
    if (!Playing() || prefix >= kCapacity) return false;
    // Discard future frames before growing the buffer. Otherwise their
    // bits can survive in the padding after a shorter recording's end tags.
    m_stream.Data().resize(prefix);
    m_stream.Data().resize(kCapacity);
    m_frameStart = m_stream.Position();
    m_switchToSolo = m_multiplayer;
    m_multiplayer = false;
    m_mode = Mode::Recording;
    return true;
}

// UpdateRecord 0x197a78. BeginFrame and EndFrame advance the counters
// after the sync test. A resumed frame can force an explicit step.
bool CReplayManager::UpdateRecord(uint32_t step, uint32_t time, const CRandomManager& random, bool forceStep) {
    if (!Recording() || m_frozen || !step || step > 100) return false;
    if (m_stream.Remaining() < 0x400) {
        m_mode = Mode::Idle;
        return false;
    }
    m_frameStart = m_stream.Position();
    // +0x14a and +0x14b differ on the first live frame after jump-in.
    if (m_switchToSolo) {
        m_stream.WriteBits(6, 3);
        m_stream.WriteBit(false);
        m_switchToSolo = false;
    }
    if (forceStep || m_resume || step != m_step) {
        m_stream.WriteBits(1, 3);
        m_stream.WriteBits(step, 7);
    } else {
        m_stream.WriteBits(2, 3);
    }
    m_stream.WriteBit(m_sinceSync > 1000);
    if (m_sinceSync > 1000) {
        m_sinceSync -= 1000;
        m_stream.WriteBits(m_frame, 8);
        m_stream.WriteBits(time, 8);
        m_stream.WriteBits(random.HashState(), 32);
    }
    m_resume = false;
    m_step = step;
    m_sinceSync += step;
    ++m_frame;
    return true;
}

bool CReplayManager::NextFrameSolo() {
    if (!Playing() || !m_multiplayer || m_stream.Remaining() < 4) return false;
    const auto pos = m_stream.Position();
    const bool transition = m_stream.ReadBits(3) == 6 && !m_stream.ReadBit();
    m_stream.SeekBit(pos);
    return transition;
}

// UpdatePlayback 0x197830. Leave the cursor on the end tag for jump-in.
CReplayManager::Result CReplayManager::UpdatePlayback(uint32_t previousTime, const CRandomManager& random, uint32_t* elapsed) {
    if (elapsed) *elapsed = 0;
    if (m_mode != Mode::Playback || m_stream.Remaining() < 3) return Result::Invalid;
    m_frameStart = m_stream.Position();
    const bool transition = NextFrameSolo();
    if (transition) {
        if (m_stream.Remaining() < 7) return Result::Invalid;
        m_stream.ReadBits(4);
    }
    const auto tag = m_stream.ReadBits(3);
    if (transition && !tag) return Result::Invalid;
    if (!tag) {
        // Save writes two zero tags. With no pad changes Read consumes
        // just the first one. A changed group has its own terminator.
        const bool complete = m_frameStart == m_inputStart + 3 ||
                              (m_stream.Remaining() >= 3 && m_stream.ReadBits(3) == 0);
        m_stream.SeekBit(m_frameStart);
        return complete ? Result::End : Result::Invalid;
    }
    if (tag > 2 || m_stream.Remaining() < (tag == 1 ? 8u : 1u)) return Result::Invalid;
    const auto step = tag == 1 ? m_stream.ReadBits(7) : m_step;
    if (!step || step > 100) return Result::Invalid;
    if (elapsed) *elapsed = step;
    if (m_stream.ReadBit()) {
        if (m_stream.Remaining() < 48) return Result::Invalid;
        const auto frame = m_stream.ReadBits(8);
        const auto time = m_stream.ReadBits(8);
        const auto hash = m_stream.Read32Bits();
        const auto now = previousTime + step;
        if (frame != uint8_t(m_frame) || time != uint8_t(now) || hash != random.HashState()) {
            MMI::BootLog("Replay sync at bit %zu: recorded frame byte %u, time byte %u, hash %08x, "
                         "live frame %u (%u), time %u ms (%u), hash %08x",
                         m_frameStart, frame, time, hash, m_frame, m_frame & 255u, now, now & 255u, random.HashState());
            return Result::Invalid;
        }
    }
    // Keep the writer's millisecond remainder for a later jump-in.
    if (m_sinceSync > 1000) m_sinceSync -= 1000;
    if (transition) m_multiplayer = false;
    m_inputStart = m_stream.Position();
    m_step = step;
    m_sinceSync += step;
    ++m_frame;
    return Result::Frame;
}

CReplayManager::Result CReplayManager::ReadFrame(uint32_t previousTime, const CRandomManager& random, uint32_t* elapsed) {
    const auto start = m_stream.Position();
    const auto step = m_step;
    const auto inputStart = m_inputStart;
    const auto sinceSync = m_sinceSync;
    const auto multiplayer = m_multiplayer;
    const auto result = UpdatePlayback(previousTime, random, elapsed);
    if (result == Result::End) return result;
    if (result == Result::Frame) {
        // Read applies deltas only after the entire input group succeeds.
        if (fsw::game::CInputMapManager::Read(m_stream, m_previous, m_multiplayer)) return result;
        --m_frame;
        m_sinceSync = sinceSync;
        m_step = step;
        m_inputStart = inputStart;
        m_multiplayer = multiplayer;
    }
    m_stream.SeekBit(start);
    return Result::Invalid;
}

// Save 0x1971f8 cuts back to the start of the unfinished frame. Work
// on a copy so writing the two end tags cannot disturb live recording.
std::vector<uint8_t> CReplayManager::Save(uint32_t time) const {
    if (m_mode != Mode::Recording) return {};
    auto bits = m_stream;
    bits.SeekBit(kEndTimeBit + m_hostStream);
    bits.WriteBits(time, 32);
    // A frozen frame can leave less room than the two end tags.
    // WriteBits silently stops at capacity, so reject a partial trailer.
    constexpr int endBits = 6;
    if (!bits.SeekBit(m_frameStart) || bits.Remaining() < endBits) return {};
    bits.WriteBits(0, endBits);
    bits.Data().resize((bits.Position() + 7) / 8);
    return std::move(bits.Data());
}

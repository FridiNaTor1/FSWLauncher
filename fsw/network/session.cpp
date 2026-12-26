#include "network/session.h"
#include "dev_switch.h"
#include "main/cycle.h"
#include <utility>
#include <set>
#include <cmath>
#include <cstdlib>
#include "managers/replay_manager.h"
#include "network/handshake.h"
#include "network/compat.h"
#include "mmi/controller.h"
#include "network/turns.h"
#include "network/trade.h"
#include "network/voice.h"
#include "network/presence.h"
#include "render/stereo.h"
#include "ui/audio_menu.h"
#include "network/team_order.h"
#include "game/players.h"
#include "mmi/system.h"
#include "ui/shell.h"
#include "ui/live_menu.h"
#include "ui/multiplayer.h"
#include "interface/crc.h"
#include "main/settings.h"
#include "game/ai.h"
#include "game/pc_options.h"
#include "script/script.h"

namespace fsw::coop {
namespace {
using Phase = Handshake::Phase;
using Clock = Handshake::Clock;
struct Session {
    int difficulty;
    Handshake handshake;
    Turns turns;
    std::u16string teammate;
    Trade trade;
    Voice voice;
    StepClock steps;
    Presence local{};
    PoseBuffer remote{};
    Clock::time_point nextPose{};
    uint16_t sequence = 0;
    int ownRate = 0;      // this machine's VBlank rate before the session (given back by Finish)
    int appliedRate = 0;  // the session rate in use (Handshake::sessionRate, from the final Start)
    bool restarting = false;
    bool restored = false;
    bool desynced = false;
    bool rebootForSaves = false;  // CNetManager +0x470
};
std::unique_ptr<Session> match;
// The last session's load-barrier refusal as a port text key (shown by the lobby: TakeRefusal).
const char* refusalNotice = nullptr;

// The host's announced rate for the session (network/compat.h): every machine runs it from the final Start on.
// The simulation steps 66 ms either way (StepClock); the rate is how often this machine polls and draws.
void ApplySessionRate() {
    const int rate = match->handshake.sessionRate();
    if (!rate || rate == match->appliedRate) return;
    match->appliedRate = rate;
    if (rate != MMI::VBlankRate()) MMI::SetVBlankRate(rate);
    MMI::BootLog("Co-op session tick rate %d Hz (%s; this machine needs %d, own rate %d)", rate,
                 match->handshake.host() ? "announced to the guest" : "the host's announcement", PlatformTickRate(),
                 match->ownRate);
}

// This machine's own rate again when the session ends. A platform that needs a rate (the Vita) keeps it: its
// RunLevel picks the shell's or a solo mission's rate at the next level boundary.
void RestoreOwnRate() {
    if (!match->appliedRate || PlatformTickRate() || !match->ownRate || MMI::VBlankRate() == match->ownRate) return;
    MMI::SetVBlankRate(match->ownRate);
    MMI::BootLog("Co-op session over: tick rate %d Hz again", match->ownRate);
}

// CNetManager's packet loop gives every packet to CNetTrade::Process
// before the handshake sees it.
bool Other(warriorspy::Socket& socket, std::string_view packet, Clock::time_point now);
void Route(warriorspy::Socket& socket, std::string_view packet, Clock::time_point now) {
    if (!Other(socket, packet, now)) match->handshake.receive(socket, packet, now);
}

// Offline UpdateSinglePlayer 0x22a668. The recorded pad generates
// Alpha's queue. Only Bravo's network commands come from the stream.
struct Playback {
    uint32_t turn = 0;
    std::deque<std::string> pending;
    std::map<uint32_t, Turns::Orders> history;
};
std::optional<Playback> playback;
}

void Start(Launch launch, Handshake handshake, std::u16string teammate) {
    const bool host = launch.hosting;
    match.reset(new Session{launch.difficulty, std::move(handshake), Turns(std::move(launch)), std::move(teammate), {}, {}, {}});
    match->ownRate = MMI::VBlankRate();
    match->handshake.tickRates(match->ownRate, PlatformTickRate());
    refusalNotice = nullptr;
    Configure(Mode::Online, host ? Player::One : Player::Two);
    // Dev: FSW_DEV_VOICE_TONE=<Hz> sends a tone instead of the microphone and
    // keeps the partner's decoded voice for the log at the end.
    if (const char* tone = fsw::DevSwitch("FSW_DEV_VOICE_TONE")) {
        auto& in = match->voice.testInput;
        for (int i = 0; i < 48000; ++i) in.push_back(.2f * std::sin(6.2831853f * float(std::atoi(tone)) * float(i) / 48000));
        static std::vector<float> heard;
        heard.clear();
        match->voice.testOutput = &heard;
    }
    // CUIGameManager adds the partner when the game starts.
    ui::live::AddRecentPlayer(match->teammate);
}

const char16_t* Teammate() { return match->teammate.c_str(); }
bool Active() { return bool(match); }
int Difficulty() { return match->difficulty; }
bool Hosting() { return match->handshake.host(); }
int SessionRate() { return match ? match->appliedRate : 0; }
const char* TakeRefusal() { return std::exchange(refusalNotice, nullptr); }

// CNetFacade 0x21d4d8, 0x21d500
void SendSkipCinematic() try {
    if (match) match->handshake.skipCinematic(match->turns.connection(), Clock::now());
} catch (const std::runtime_error& err) {
    MMI::BootLog("Co-op movie skip: %s", err.what());
}

bool TakeCinematicSkip() {
    return match && match->handshake.takeCinematicSkip();
}

// ProcessSavepoints 0x174340. Both peers have stopped simulation at the
// same script action. Only the host chooses whether to write the save.
bool SyncSavepoint(bool saved) try {
    using namespace std::chrono_literals;
    auto& control = match->handshake;
    auto& socket = match->turns.connection();
    const auto start = Clock::now();
    // SavingScreenCallback 0x175200 sends MMI_SaveReplays, not the
    // local file write status. Both scripts consume the checkpoint.
    match->rebootForSaves = Hosting() && saved && CSettings::Get()->saveReplays;
    if (Hosting()) control.saved(socket, match->rebootForSaves, start);
    auto result = control.takeSavepoint();
    if (result && !Hosting()) match->rebootForSaves = *result;
    while (control.phase() == Phase::Running && !RebootPending()) {
        const auto now = Clock::now();
        if (Hosting() && !control.waitingForAck()) return true;
        if (!Hosting() && result && now - start >= 3s) return true;
        if (!Hosting() && !result && now - start >= 30s) break;
        control.update(socket, now);
        // The host can send Redeploy as soon as we ACK Savepoint,
        // while the guest is still in the three-second saving screen.
        // Leave the data chunks for Advance, which finishes the transfer
        // and calls Restart.
        for (unsigned i = 0; i < 64 && socket.ready(0); ++i) {
            Route(socket, socket.read(), now);
            if (!Hosting() && control.phase() == Phase::Transferring) {
                match->rebootForSaves = true;
                return true;
            }
        }
        if (!result) result = control.takeSavepoint();
        if (result && !Hosting()) match->rebootForSaves = *result;
        if (Hosting()) socket.ready(10);
        else MMI_ProcessMenu(1);
    }
    ExitOnlineMission();
    return false;
} catch (const std::runtime_error& err) {
    MMI::BootLog("Co-op checkpoint: %s", err.what());
    ExitOnlineMission();
    return false;
}

bool TakeRebootForSaves() {
    if (!match) return false;
    return std::exchange(match->rebootForSaves, false);
}

const std::string& Snapshot() { return match->handshake.checkpoint(); }
void Restored() { match->restored = true; }

void Redeploy(uint32_t mission, std::string save, bool failed) try {
    if (Hosting() && ui::OnlineMissionAvailable(mission))
        match->handshake.redeploy(match->turns.connection(), mission, Clock::now(), std::move(save), failed);
} catch (const std::runtime_error& err) {
    MMI::BootLog("Co-op redeploy: %s", err.what());
    ExitOnlineMission();
}

static Frame Restart() {
    const auto mission = match->handshake.takeMission();
    if (!mission || !ui::OnlineMissionAvailable(*mission)) return Frame::End;
    if (!Hosting()) {
        UIMessageBox(0, CalcStrCRC("menu.InGame.saving.HostRedeploying"), 0x100);
        MMI_ProcessMenu(3);
        UIMessageBoxClose();
    }
    match->turns.reset(*mission, Difficulty());
    match->steps.reset();
    match->restored = false;
    match->desynced = false;
    match->trade.reset();
    match->restarting = true;
    cycle::retryOrders = cycle::scriptedOrders && match->handshake.retryAfterLoss();
    DeployOnlineMission(*mission);
    return Frame::Wait;
}

void Loaded(uint64_t contentVersion) {
    if (!Snapshot().empty() && !match->restored) {
        MMI::BootLog("Co-op checkpoint rejected during load");
        return ExitOnlineMission();
    }
    match->remote = {};
    match->local = {};
    match->handshake.localVR = stereo::enabled;
    match->handshake.loaded(Clock::now(), contentVersion);
}
bool WaitingForStart() { return match && match->handshake.phase() == Phase::Loading; }
bool CanCancelLoad() { return match && match->handshake.canCancelLoad(Clock::now()); }
bool Cooperative() { return Split() || Active(); }

bool QueuedOrders() { return Cooperative() || playback.has_value(); }

void BeginReplay() {
    playback.emplace();
    Configure(Mode::Replay);
}

void EndReplay() {
    if (!playback) return;
    playback.reset();
    Configure(Mode::Solo);
}

bool AdvanceReplay(uint32_t gameMs, CReplayManager& reader) {
    if (!playback) return false;
    auto& state = *playback;
    const auto turn = gameMs / turnMs;
    std::vector<CommandSet> received;
    if (!reader.ReadRemote(received)) return false;
    if (reader.NextFrameSolo()) return true;  // discard pending orders on jump-in
    for (auto& set : received) {
        if (set.command <= state.turn || set.command > turn + 2 * leadTurns) return false;
        auto& order = state.history[set.command][1];
        if (!order.empty()) return false;
        order = std::move(set.orders);
    }
    if (turn == state.turn) return true;
    if (turn != state.turn + 1) return false;
    state.turn = turn;
    if (!state.pending.empty()) {
        state.history[turn + leadTurns][0] = std::move(state.pending.front());
        state.pending.pop_front();
    }
    auto due = state.history.extract(turn);
    if (due.empty()) return true;
    for (unsigned i = 0; i < 2; ++i) {
        if (due.mapped()[i].empty()) continue;
        PlayerScope scope(i == 0 ? Player::One : Player::Two);
        if (!Dispatch(due.mapped()[i])) return false;
    }
    return true;
}

void Queue(std::string order) {
    // Local input already arrives in host then guest order on the simulation thread.
    if (playback) playback->pending.push_back(std::move(order));
    else if (Split()) Dispatch(order);
    else match->turns.enqueue(std::move(order));
}

Frame Advance(uint32_t gameMs, uint32_t hash, CReplayManager* recorder) try {
    const auto now = Clock::now();
    auto& control = match->handshake;
    auto& socket = match->turns.connection();
    control.update(socket, now);
    match->trade.update(socket, now);
    match->voice.update(socket, now, Voice::Mode(ui::AudioOptions().voice));
    if (control.phase()==Phase::Running && control.peerPoses && control.localVR && stereo::enabled &&
        match->local.mask && now>=match->nextPose) {
        match->nextPose=now+std::chrono::milliseconds(40);
        const auto msg=PoseBuffer::encode(match->local,++match->sequence,now);
        if (!msg.empty()) socket.writeOptional(msg);
    }
    auto restarting = [&] {
        return control.phase() == Phase::Redeploying || control.phase() == Phase::Transferring;
    };
    if (restarting()) {
        for (int n = 0; n < 64 && restarting() && socket.ready(0); ++n)
            Route(socket, socket.read(), now);
        if (restarting()) return Frame::Wait;
        if (control.phase() == Phase::Loading) return Restart();
    }
    for (int n = 0; n < 64 && control.phase() == Phase::Loading && socket.ready(0); ++n)
        Route(socket, socket.read(), now);
    if (control.phase() == Phase::Loading) return Frame::Wait;
    if (control.phase() != Phase::Running) {
        if (control.refusal() != Handshake::Refusal::None) {
            const bool content = control.refusal() == Handshake::Refusal::Content;
            MMI::BootLog("Co-op refused at the load barrier: %s", content ? "other mission content or gameplay options"
                                                                          : "another game version");
            refusalNotice = content ? "menu.port.online.Content" : "menu.port.online.Version";
        }
        return Frame::End;
    }
    ApplySessionRate();
    // FrameLock_End 0x229930 selects one VBlank during movies. IPU playback advances
    // one VBlank per menu update while the blocking menu freezes ZeroTime.
    const bool movie = script::CScript::IsMoviePlaying();
    if (!movie && !match->steps.due(now)) return Frame::Wait;
    Turns::Orders due;
    std::vector<CommandSet> received;
    const auto result = match->turns.poll(gameMs, hash, due, now, &control,
                                          recorder && recorder->Recording() && recorder->Multiplayer() ? &received : nullptr,
                                          [&](std::string_view packet) { return Other(socket, packet, now); });
    for (const auto& set : received) recorder->RecordRemote(set);
    // UpdateGameSync 0x22a428 runs every frame outside a script movie.
    if (!movie && !match->turns.synced()) {
        const auto& sync = match->turns.syncHistory();
        if (!match->desynced) MMI::BootLog("Co-op hash mismatch at turn %u (last agreed %u), game %u ms",
                                           sync.mismatchTime(), sync.lastAgreed(), gameMs);
        match->desynced = true;
        game::CAIManager::Get()->Resync();
    }
    if (restarting()) return Frame::Wait;
    if (control.phase() == Phase::Loading) return Restart();
    if (control.partnerLeft()) return Frame::PartnerLeft;
    if (control.phase() != Phase::Running) return Frame::End;
    if (!control.updateMovie(socket, now, movie)) return Frame::MovieTimeout;
    // MissionHandler::Process 0x172d80 still updates the blocking movie
    // menu under frame lock. Keep the next simulation deadline unchanged.
    // UpdateDropPlayer 0x22c780 starts the UI countdown after 20 s. A mission that stands still for that long without a
    // word looks broken: outside movies the box is there after 5 s, with a longer countdown (mission_handler.cpp), so
    // the partner has the same time to come back. Keep polling the turn queue so the connection can recover.
    if (result == Turns::Result::Waiting)
        return movie ? Frame::Advance : match->turns.stalled(now) >= std::chrono::seconds(5) ? Frame::PartnerWait : Frame::Wait;
    if (result == Turns::Result::Timeout) return Frame::PartnerWait;
    for (unsigned i = 0; i < 2; ++i) {
        if (due[i].empty()) continue;
        PlayerScope scope(i == 0 ? Player::One : Player::Two);
        if (!Dispatch(due[i])) return Frame::End;
    }
    if (movie) return Frame::Advance;
    // UpdateMultiplayer 0x197cf8 advances 66 ms per simulation step.
    match->steps.advance(now);
    return Frame::Advance;
} catch (const std::runtime_error& err) {
    MMI::BootLog("Co-op disconnected: %s", err.what());
    return Frame::End;
}

Trade* CurrentTrade() { return match ? &match->trade : nullptr; }

bool InitiateTrade(std::string data, std::string_view name) try {
    return match && match->trade.initiate(match->turns.connection(), std::move(data), name, Clock::now());
} catch (const std::runtime_error& err) {
    MMI::BootLog("Co-op trade: %s", err.what());
    return false;
}

bool AcceptTrade() try {
    return match && match->trade.accept(match->turns.connection(), Clock::now());
} catch (const std::runtime_error& err) {
    MMI::BootLog("Co-op trade: %s", err.what());
    return false;
}

void CancelTrade() try {
    if (!match) return;
    auto& trade = match->trade;
    if (trade.sending()) trade.cancel(match->turns.connection(), Clock::now());
    else if (trade.offerPending()) trade.decline(match->turns.connection(), Clock::now());
    else trade.reset();
} catch (const std::runtime_error& err) {
    MMI::BootLog("Co-op trade: %s", err.what());
}

namespace {
std::set<std::u16string> muteList;

// The voice and trade packets before the handshake's.
bool Other(warriorspy::Socket& socket, std::string_view packet, Clock::time_point now) {
    if ((packet.size()==46 && packet.substr(0,4)=="XRP1") ||
        (packet.size()==65 && packet.substr(0,4)=="XRP2" && PartnerArms()) ||
        (packet.size()==96 && packet.substr(0,4)=="XRP3" && PartnerFingers())) {
        if (PartnerVR() && match->handshake.phase()==Phase::Running) match->remote.receive(packet,now);
        return true;
    }
    return match->voice.receive(packet, now, Muted(match->teammate)) || match->trade.receive(socket, packet, now);
}
}

// PAL's CLiveMuteList::FindPlayer 0x2243a0 compares no XUID and always
// answers -1, so IsMuted is always false there. The port's list works.
bool Muted(const std::u16string& player) { return muteList.contains(player); }

void SetMuted(const std::u16string& player, bool muted) {
    if (muted) muteList.insert(player);
    else muteList.erase(player);
}

bool PartnerVR() { return match && match->handshake.peerVR; }
bool PartnerRifle() { return match && match->handshake.peerRifle; }
bool PartnerFingers() { return match && match->handshake.peerFingers; }
bool PartnerArms() { return match && match->handshake.peerArms; }
void LocalPose(const Presence& pose) { if (match) match->local=pose; }
Presence PartnerPose() { return PartnerVR() ? match->remote.sample(Clock::now()) : Presence{}; }
bool PeerTalking() {
    return match && !Muted(match->teammate) && match->voice.peerTalking(Clock::now());
}

int PartnerVoice() {
    if (!match || !match->voice.peerHasVoice(Clock::now())) return 0;
    return Muted(match->teammate) ? 2 : 1;
}

static void VoiceReport() {
    const auto& v = match->voice;
    if (!v.framesSent && !v.framesReceived) return;
    float sum = 0;
    unsigned crossings = 0;
    if (const auto* heard = v.testOutput) {
        for (size_t i = 0; i < heard->size(); ++i) {
            sum += (*heard)[i] * (*heard)[i];
            if (i && ((*heard)[i - 1] < 0) != ((*heard)[i] < 0)) ++crossings;
        }
        const float seconds = float(heard->size()) / 48000;
        MMI::BootLog("Co-op voice: decoded %.2f s, rms %.3f, %.0f Hz", seconds,
                     heard->empty() ? 0.f : std::sqrt(sum / float(heard->size())),
                     seconds > 0 ? float(crossings) / 2 / seconds : 0.f);
    }
    MMI::BootLog("Co-op voice: sent %u frames, received %u, concealed %u", v.framesSent, v.framesReceived,
                 v.framesConcealed);
}

void ContinueSolo() {
    if (match) VoiceReport();  // (the partner left: the session ends here, not in Finish)
    if (match) RestoreOwnRate();  // (the mission goes on alone at this machine's own rate)
    match.reset();
    Configure(Mode::Continuation, current);
}

// Restore local preferences after a session with the room's gameplay options.
static void RestoreGameplay() {
    if (!game::HostGameplayActive()) return;
    game::RestoreOwnGameplay();
    MMI::BootLog("Co-op: own gameplay options back (go=%u)", game::EncodeGameplay(game::Gameplay(game::Options())));
}

void Finish() {
    EndReplay();
    if (ContinuingSolo()) Configure(Mode::Solo);
    if (!match) {
        RestoreGameplay();  // (a guest that went on alone after the host left)
        return;
    }
    if (match->restarting) {
        match->restarting = false;
        return;
    }
    auto& control = match->handshake;
    auto& socket = match->turns.connection();
    try {
        control.leave(socket, Clock::now());
        while (control.phase() == Phase::Leaving) {
            if (socket.ready(10)) control.receive(socket, socket.read(), Clock::now());
            control.update(socket, Clock::now());
        }
    } catch (const std::runtime_error& err) {
        MMI::BootLog("Co-op departure: %s", err.what());
    }
    VoiceReport();
    RestoreOwnRate();
    match.reset();
    RestoreGameplay();  // ui::TakeRoomGameplay
    Configure(Mode::Solo);
}
}

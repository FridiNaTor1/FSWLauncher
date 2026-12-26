#pragma once

#include "network/control_history.h"
#include "network/file_window.h"
#include <optional>
#include <vector>

namespace fsw::coop {
// CNetHandshake, CNetRetransmitSocket. The negotiated socket carries both
// the fixed-size handshakes and the independently framed turn packets.
// Keep pending sends by purpose on this two-player link in place of
// the PAL socket's 200-entry outgoing list (0x22e298). The load
// barrier checks content before ACK, so a remembered message type
// alone (0x22e3f0) cannot start a game.
class Handshake {
public:
    enum Message : uint8_t { Ack = 1, Redeploy = 7, Kick = 8, Leave = 9, Loaded = 10, KeepAlive = 11,
                             Start = 12, SkipCinematic = 13, Savepoint = 14,
                             Ready = 21, Chunk = 22, Sent = 23, Received = 24 };
    using Clock = warriorspy::Clock;
    using Time = Clock::time_point;
    enum class Phase { Staging, Redeploying, Transferring, Loading, Running, Leaving, Closed, TimedOut };
    explicit Handshake(bool host) : hosting(host) {}
    bool retryAfterLoss() const { return failedMission; }
    bool partnerLeft() const { return leftDuringPlay; }
    Phase phase() const { return state; }
    void begin(warriorspy::Socket& socket, Time now, std::string save = {});
    void loaded(Time now, uint64_t contentVersion);
    // The session tick rate (network/compat.h): this machine's own VBlank rate and the rate it needs (0: none).
    // The guest sends its need with Loaded; the host answers with the session's rate in the final Start.
    void tickRates(int own, int needed) { ownRate = own, neededRate = needed; }
    // The rate both machines use from the final Start on (0 before it).
    // Optional cosmetics follow the versioned content tag and rate, in old zero padding.
    bool localVR = false, peerVR = false, peerPoses = false, peerArms = false, peerFingers = false;
    bool peerRifle = false;
    int sessionRate() const { return agreedRate; }
    // Why the load barrier refused the partner: another protocol version (an older or newer build, including a
    // legacy packet without a tag) or the same version with other mission content / gameplay options.
    enum class Refusal { None, Version, Content, TickRate };
    Refusal refusal() const { return refused; }
    void redeploy(warriorspy::Socket& socket, uint32_t mission, Time now, std::string save = {}, bool failed = false);
    const std::string& checkpoint() const { return snapshot; }
    std::optional<uint32_t> takeMission();
    void saved(warriorspy::Socket& socket, bool saveReplay, Time now);
    bool canCancelLoad(Time now) const { return state == Phase::Loading && now > cancelAfter; }
    bool waitingForAck() const { return !pending.empty(); }
    std::optional<bool> takeSavepoint();
    void skipCinematic(warriorspy::Socket& socket, Time now);
    bool takeCinematicSkip();
    bool updateMovie(warriorspy::Socket& socket, Time now, bool playing);
    bool host() const { return hosting; }
    // reason: the load barrier's Refusal (sent in Leave's value; 0 = none, as older builds send)
    void leave(warriorspy::Socket& socket, Time now, uint32_t reason = 0);
    void update(warriorspy::Socket& socket, Time now);
    bool receive(warriorspy::Socket& socket, std::string_view packet, Time now);

private:
    std::string snapshot;
    uint32_t transferId = 0;
    size_t offset = 0;
    ControlHistory controls;
    FileWindow window;
    std::vector<bool> received;
    void startTransfer(warriorspy::Socket& socket, Time now);
    void fillWindow(warriorspy::Socket& socket, Time now);
    bool filePacket(warriorspy::Socket& socket, std::string_view packet, Time now);
    bool failedMission = false;
    bool leftDuringPlay = false;
    bool hosting;
    std::string contentTag;
    int ownRate = 60, neededRate = 0, agreedRate = 0;  // (coop::Start sets the machine's own)
    Refusal refused = Refusal::None;
    void refuse(warriorspy::Socket& socket, std::string_view packet, Time now);
    uint16_t sequence = 0;
    Phase state = Phase::Staging;
    Time cancelAfter = Time::max();
    Time retry{}, deadline = Time::max(), sendLoaded = Time::max();
    bool skipping = false;
    Time skipRetry{}, nextKeepAlive{}, movieDeadline = Time::max();
    std::string pendingKeepAlive;
    std::string pendingSkip;
    std::optional<bool> saveResult;
    std::optional<uint32_t> nextMission;
    std::string pending;
    void send(warriorspy::Socket& socket, Message type, Time now, uint32_t value = 0);
};
}

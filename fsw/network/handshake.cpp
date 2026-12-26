#include "network/handshake.h"
#include "interface/crc.h"
#include "network/compat.h"

namespace fsw::coop {
using namespace std::chrono_literals;

namespace {
constexpr size_t chunkSize = 246;
constexpr size_t maxSnapshot = 65536; // CProfileManager::ReadCheckpoint

void put(std::string& packet, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) packet[offset+i] = char(value >> (8*i));
}
uint32_t word(std::string_view packet, size_t offset) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= uint32_t(uint8_t(packet[offset+i])) << (8*i);
    return value;
}
}

// TransferSavepointData 0x22cdf8. The negotiated socket also carries
// file traffic here. Tag it with the deployment sequence so delayed
// packets from an earlier restore cannot enter the next one.
void Handshake::startTransfer(warriorspy::Socket& socket, Time now) {
    skipping = false;
    pendingSkip.clear();
    movieDeadline = Time::max();
    pendingKeepAlive.clear();
    if (snapshot.empty()) {
        state = Phase::Loading;
        return;
    }
    state = Phase::Transferring;
    deadline = now + 60s;
    offset = 0;
    window.clear();
    if (!hosting) {
        received.assign((snapshot.size() + chunkSize - 1) / chunkSize, false);
        send(socket, Ready, now, uint32_t(snapshot.size()));
    }
}

// SendDataChunk 0x21e448 leaves one of eight history entries free.
void Handshake::fillWindow(warriorspy::Socket& socket, Time now) {
    while (window.size() < 7 && offset < snapshot.size()) {
        std::string data(492, 0);
        const auto n = std::min(chunkSize, snapshot.size() - offset);
        data[0] = Chunk;
        put(data, 4, (++sequence) | (Chunk << 16));
        put(data, 8, uint32_t(offset / chunkSize));
        data[12] = char(n);
        data.replace(14, n, snapshot, offset, n);
        put(data, 260, CalcCRC(data.data()+8, 252));
        put(data, 264, transferId);
        socket.write(data);
        window.push_back({sequence, std::move(data), now});
        offset += n;
    }
    if (window.empty() && pending.empty())
        send(socket, Sent, now, CalcCRC(snapshot.data(), snapshot.size()));
}

// RecvDataChunk 0x21df68, UpdateDoneSending 0x21e370. Validate before
// acknowledging. A damaged datagram will be resent with its original id.
bool Handshake::filePacket(warriorspy::Socket& socket, std::string_view packet, Time now) {
    if (word(packet, 264) != transferId || !transferId) return false;
    const auto type = packet[0];
    if (state != Phase::Transferring)
        return state == Phase::Loading && hosting && type == Received;
    if (hosting) {
        if (type == Ready && word(packet, 8) == snapshot.size()) {
            if (!offset) fillWindow(socket, now);
            return true;
        }
        if (type != Received || offset != snapshot.size() || !window.empty()) return false;
    } else if (type == Chunk) {
        const auto index = word(packet, 8);
        if (index >= received.size() || word(packet, 260) != CalcCRC(packet.data()+8, 252)) return false;
        const size_t pos = index * chunkSize;
        const size_t n = std::min(chunkSize, snapshot.size() - pos);
        if (uint8_t(packet[12]) != n || packet[13]) return false;
        if (!received[index]) {
            snapshot.replace(pos, n, packet.substr(14, n));
            received[index] = true;
            offset += n;
        }
        return true;
    } else if (type != Sent || offset != snapshot.size()) return false;
    const auto crc = CalcCRC(snapshot.data(), snapshot.size());
    if (word(packet, 8) != crc) {
        leave(socket, now);
        return false;
    }
    if (hosting) {
        pending.clear();
        state = Phase::Loading;
        deadline = Time::max();
    } else if (pending.empty() || pending[0] != Received) {
        send(socket, Received, now, crc);
    }
    return true;
}

void Handshake::send(warriorspy::Socket& socket, Message type, Time now, uint32_t value) {
    // 0x228688: sequence is type << 16 | (counter & 0xffff).
    pending.assign(0x1ec, 0);
    ++sequence;
    pending[0] = pending[6] = char(type);
    pending[4] = char(sequence & 255);
    pending[5] = char(sequence >> 8);
    for (unsigned i = 0; i < 4; ++i) pending[8+i] = char(value >> (8*i));
    if (type == Loaded || (type == Start && state == Phase::Loading)) {
        pending.replace(8, contentTag.size(), contentTag);
        // after the 12-byte tag: the guest's needed tick rate, the host's announced session rate
        put(pending, 20, uint32_t(type == Loaded ? neededRate : agreedRate));
        pending.replace(24,4,localVR ? "XRP1" : "XRP0");
        pending.replace(28,4,"XRP2");
        pending.replace(32,4,"XRP3");
        pending.replace(36,4,"XRF2");  // (1: a pull was one of the squad's bursts)
    }
    if (type == Redeploy || (type == Start && state == Phase::Staging)) {
        transferId = word(pending, 4);
        put(pending, 12, !snapshot.empty());
        if (type == Redeploy) put(pending, 16, failedMission);
        put(pending, 20, uint32_t(snapshot.size()));
    }
    if (type >= Ready) put(pending, 264, transferId);
    if (type == Start && state == Phase::Loading) cancelAfter = now + 8s;
    socket.write(pending);
    retry = now + (type >= Ready ? fileRetry : 120ms);
}

// The load barrier's refusal (before the clock starts): the tag's first three bytes and protocol byte tell another
// build from other content.
void Handshake::refuse(warriorspy::Socket& socket, std::string_view packet, Time now) {
    const auto tag = packet.substr(8, 4);
    refused = tag.substr(0, 3) == "FSW" && !contentTag.empty() && tag[3] == contentTag[3] ? Refusal::Content
                                                                                          : Refusal::Version;
    leave(socket, now, uint32_t(refused));
}

void Handshake::begin(warriorspy::Socket& socket, Time now, std::string save) {
    if (!hosting || state != Phase::Staging || !pending.empty()) return;
    if (save.size() > maxSnapshot) throw std::runtime_error("Checkpoint too large");
    snapshot = std::move(save);
    send(socket, Start, now);
    deadline = now + 4s; // BeginInternetGame 0x229ca0, timeout reason 2
}

// Redeploy 0x22a048. Keep the sequence across the level change.
void Handshake::redeploy(warriorspy::Socket& socket, uint32_t mission, Time now, std::string save, bool failed) {
    if (!hosting || state != Phase::Running || !pending.empty()) return;
    if (save.size() > maxSnapshot) throw std::runtime_error("Checkpoint too large");
    snapshot = std::move(save);
    failedMission = failed;
    send(socket, Redeploy, now, mission);
    contentTag.clear();
    nextMission = mission;
    state = Phase::Redeploying;
    deadline = now + 10s;
}

std::optional<uint32_t> Handshake::takeMission() {
    if (state != Phase::Loading) return {};
    auto result = nextMission;
    nextMission.reset();
    return result;
}

void Handshake::loaded(Time now, uint64_t contentVersion) {
    if (state != Phase::Loading) return;
    // Native extension in the unused payload of Loaded and the final Start.
    // A zero-filled legacy packet must fail even for a zero fingerprint.
    // Byte 3 is the protocol version (protocol 1 and 2 sent "FSW1").
    contentTag = "FSW";
    contentTag.push_back(char(protocolVersion));
    for (unsigned i = 0; i < 8; ++i) contentTag.push_back(char(contentVersion >> (8*i)));
    // UpdateTimeSync 0x22b3a8: the client waits four seconds after load.
    if (!hosting) sendLoaded = now + 4s;
    // FeedbackPanel::SetIsWaitingForPeer and UpdateAndRender (0x15b150,
    // 0x15b190). The guest's four-second lead-in precedes the peer wait.
    cancelAfter = (hosting ? now : sendLoaded) + 8s;
    deadline = (hosting ? now : sendLoaded) + 60s;
}

// UpdateFMV 0x22ab78, UpdateKeepAlive 0x22aa80 and SendKeepAlive 0x22c5d0.
// The turn clock is frozen. Use real time for the independent 1 s / 20 s
// timers from CNetManager 0x22a570. Repeat the same sequence until ACKed.
bool Handshake::updateMovie(warriorspy::Socket& socket, Time now, bool playing) {
    if (!playing || state != Phase::Running) {
        movieDeadline = Time::max();
        pendingKeepAlive.clear();
        return true;
    }
    if (movieDeadline == Time::max()) {
        movieDeadline = now + 20s;
        nextKeepAlive = now + 1s;
    }
    if (now >= nextKeepAlive) {
        if (pendingKeepAlive.empty()) {
            pendingKeepAlive.assign(0x1ec, 0);
            pendingKeepAlive[0] = KeepAlive;
            put(pendingKeepAlive, 4, (++sequence) | (KeepAlive << 16));
        }
        socket.write(pendingKeepAlive);
        nextKeepAlive = now + 1s;
    }
    return now < movieDeadline;
}

// SendSkipCinematic 0x22a480. Keep its retransmission independent so a
// dropped ACK cannot prevent the host from redeploying after the movie.
void Handshake::skipCinematic(warriorspy::Socket& socket, Time now) {
    if (!hosting || state != Phase::Running || skipping || !pendingSkip.empty()) return;
    pendingSkip.assign(0x1ec, 0);
    pendingSkip[0] = SkipCinematic;
    put(pendingSkip, 4, (++sequence) | (SkipCinematic << 16));
    skipRetry = now + 120ms;
    socket.write(pendingSkip);
    skipping = true;
}

// IsSkipping 0x22a518 consumes the flag on either peer.
bool Handshake::takeCinematicSkip() {
    const bool result = skipping;
    skipping = false;
    return result;
}

void Handshake::saved(warriorspy::Socket& socket, bool saveReplay, Time now) {
    if (!hosting || state != Phase::Running) return;
    send(socket, Savepoint, now, saveReplay);
    deadline = now + 15s; // ContinueFromSavepointHandling 0x22d1c0
}

std::optional<bool> Handshake::takeSavepoint() {
    auto result = saveResult;
    saveResult.reset();
    return result;
}

void Handshake::leave(warriorspy::Socket& socket, Time now, uint32_t reason) {
    if (state == Phase::Closed || state == Phase::Leaving) return;
    state = Phase::Leaving;
    sendLoaded = Time::max();
    send(socket, Leave, now, reason);
    deadline = now + 5s;
}

void Handshake::update(warriorspy::Socket& socket, Time now) {
    if (now >= deadline) {
        state = Phase::TimedOut;
        pending.clear();
        return;
    }
    if (state == Phase::Transferring) {
        if (const auto* chunk = retryChunk(window, now)) socket.write(*chunk);
    }
    if (state == Phase::Running && !pendingSkip.empty() && now >= skipRetry) {
        socket.write(pendingSkip);
        skipRetry = now + 120ms;
    }
    if (now >= sendLoaded) {
        sendLoaded = Time::max();
        send(socket, Loaded, now);
    } else if (!pending.empty() && now >= retry) {
        socket.write(pending);
        retry = now + (pending[0] >= Ready ? fileRetry : 120ms);
    }
}

bool Handshake::receive(warriorspy::Socket& socket, std::string_view packet, Time now) {
    if (packet.size() != 0x1ec) return false;
    if (packet[0] == Ack) {
        if (!pendingKeepAlive.empty() && packet.substr(4,4) == std::string_view(pendingKeepAlive).substr(4,4)) {
            pendingKeepAlive.clear();
            return true;
        }
        if (!pendingSkip.empty() && packet.substr(4,4) == std::string_view(pendingSkip).substr(4,4)) {
            pendingSkip.clear();
            return true;
        }
        if (hosting && state == Phase::Transferring && packet[6] == Chunk && !packet[7]) {
            if (acknowledge(window, uint16_t(word(packet, 4)))) fillWindow(socket, now);
            return true;
        }
        if (pending.empty() || packet.substr(4,4) != std::string_view(pending).substr(4,4)) return true;
        const auto type = pending[0];
        pending.clear();
        if (type == Ready || type == Sent) return true;
        deadline = Time::max();
        if (type == Received) state = Phase::Loading;
        if (type == Redeploy || (type == Start && state == Phase::Staging)) {
            startTransfer(socket, now);
            return true;
        }
        if (type == Leave) state = Phase::Closed;
        if (type == Loaded) {
            cancelAfter = now + 8s;  // waiting for Start after the Loaded ACK
            deadline = now + 60s;
        }
        if (type == Start) state = Phase::Running;
        return true;
    }
    if (packet[6] != packet[0] || packet[7]) return true;
    const bool file = packet[0] >= Ready && packet[0] <= Received;
    if (file && !filePacket(socket, packet, now)) return true;
    if (!file && packet[0] != Start && packet[0] != Leave && packet[0] != Kick && packet[0] != Loaded &&
        packet[0] != Redeploy && packet[0] != KeepAlive && packet[0] != SkipCinematic && packet[0] != Savepoint) return true;
    if (packet[0] == Start && (state == Phase::Leaving || state == Phase::Closed)) return true;
    const uint32_t id = word(packet, 4);
    auto acknowledge = [&] {
        // Ack 0x22e2a8 echoes the original sequence, including on retries.
        std::string ack(0x1ec, 0);
        ack[0] = Ack;
        ack.replace(4,4,packet.substr(4,4));
        socket.write(ack);
    };
    if (!file && controls.contains(id)) {
        acknowledge();
        return true;
    }
    // Never acknowledge a mismatched final Start. The host would begin
    // simulation on that ACK. A retry of the staging Start has no tag.
    if (state == Phase::Loading &&
        ((hosting && packet[0] == Loaded && pending.empty()) ||
         (!hosting && packet[0] == Start)) &&
        (contentTag.empty() || packet.substr(8, contentTag.size()) != contentTag)) {
        refuse(socket, packet, now);
        return true;
    }
    if (state == Phase::Loading && ((hosting && packet[0]==Loaded && pending.empty()) ||
                                   (!hosting && packet[0]==Start))) {
        peerVR = packet.substr(24,4)=="XRP1";
        peerPoses = peerVR || packet.substr(24,4)=="XRP0";
        peerArms = peerPoses && packet.substr(28,4)=="XRP2";
        peerFingers = peerArms && packet.substr(32,4)=="XRP3";
        peerRifle = packet.substr(36,4)=="XRF2";
    }
    if (state == Phase::Loading && !hosting && packet[0] == Start) {
        agreedRate = int(word(packet, 20));
        if (!validTickRate(unsigned(agreedRate))) {
            agreedRate = 0;
            refused = Refusal::TickRate;
            leave(socket, now, uint32_t(refused));
            return true;
        }
    }
    if (!hosting && ((packet[0] == Start && state == Phase::Staging) ||
        (packet[0] == Redeploy && state == Phase::Running))) {
        const auto size = word(packet, 20);
        if (size > maxSnapshot || word(packet, 12) != unsigned(size != 0)) {
            leave(socket, now);
            return true;
        }
        snapshot.assign(size, 0);
        transferId = word(packet, 4);
    }
    acknowledge();
    if (!file) controls.remember(id);
    if (packet[0] == Redeploy && !hosting && state == Phase::Running) {
        failedMission = word(packet, 16) != 0;
        uint32_t mission = 0;
        for (unsigned i = 0; i < 4; ++i) mission |= uint32_t(uint8_t(packet[8+i])) << (8*i);
        contentTag.clear();
        nextMission = mission;
        startTransfer(socket, now);
        saveResult.reset();
    }
    // ProcessMessages 0x22bd38, case 11. Only receipt of the peer's
    // heartbeat restarts this timer, independently of our own ACK.
    if (packet[0] == KeepAlive && movieDeadline != Time::max()) movieDeadline = now + 20s;
    // ProcessInGameMessages 0x22c178. Acknowledge retries without
    // carrying a second skip into the next movie.
    if (packet[0] == SkipCinematic && !hosting && state == Phase::Running) {
        skipping = true;
    }
    if (packet[0] == Savepoint && !hosting && state == Phase::Running) {
        saveResult = packet[8] != 0;
    }
    if (packet[0] == Leave || packet[0] == Kick) {
        leftDuringPlay = state == Phase::Running && packet[0] == Leave;
        // the partner's load-barrier refusal (a build before protocol 3 sends 0)
        if (packet[0] == Leave && state == Phase::Loading && refused == Refusal::None) {
            const auto reason = word(packet, 8);
            if (reason >= uint32_t(Refusal::Version) && reason <= uint32_t(Refusal::TickRate))
                refused = Refusal(reason);
        }
        state = Phase::Closed;
        pending.clear();
        deadline = sendLoaded = Time::max();
    } else if (hosting && state == Phase::Loading && packet[0] == Loaded && pending.empty()) {
        agreedRate = SessionTickRate(ownRate, neededRate, int(word(packet, 20)));
        if (!agreedRate) {
            refused = Refusal::TickRate;
            leave(socket, now, uint32_t(refused));
            return true;
        }
        send(socket, Start, now);
        deadline = now + 60s;
    } else if (!hosting && packet[0] == Start) {
        if (state == Phase::Staging) startTransfer(socket, now);
        else if (state == Phase::Loading) {
            state = Phase::Running;
            pending.clear();
            deadline = sendLoaded = Time::max();
        }
    }
    return true;
}
}

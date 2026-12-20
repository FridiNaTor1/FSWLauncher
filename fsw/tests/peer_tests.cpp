#include "managers/random_manager.h"
#include "managers/replay_manager.h"
#include "network/session.h"
#include "network/team_order.h"
#include "network/handshake.h"
#include "network/turns.h"
#include "network/trade.h"
#include "network/voice.h"
#include <cmath>
#include "network/peer.h"
#include "network/warriorspy.h"
#include "network/socket.h"
#include "main/settings.h"
#include <atomic>
#include <future>
#include <optional>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

using namespace fsw::warriorspy;
using namespace std::chrono_literals;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed " #x "\n"; return 1; } } while (0)
template<class F> bool eventually(F condition) {
    for (int i = 0; i < 150; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return false;
}
// Exercise the host recorder with a negotiated guest. The session singleton
// runs Alpha, so Bravo drives its own turn queue on the second socket.
static int recordSession(Peer& first, Peer& second) {
    using namespace fsw::coop;
    auto task = std::async(std::launch::async, [&] { return first.negotiate(); });
    auto client = second.negotiate();
    auto server = task.get();
    Handshake host(true), guest(false);
    auto now = Handshake::Clock::now();
    auto pump = [&](Socket& socket, Handshake& side) {
        return socket.ready(1000) && side.receive(socket, socket.read(), now);
    };
    host.begin(*server, now);
    CHECK(pump(*client, guest) && pump(*server, host));
    host.loaded(now, 123);
    guest.loaded(now, 123);
    now += 4s;
    guest.update(*client, now);
    CHECK(pump(*server, host) && pump(*client, guest) && pump(*client, guest) && pump(*server, host));
    CHECK(host.phase() == Handshake::Phase::Running && guest.phase() == Handshake::Phase::Running);

    CRandomManager random;
    CReplayManager writer, reader;
    constexpr unsigned step = 66, duration = 5 * turnMs;
    const auto alpha = Encode(1, {1,0,0});
    const auto bravo = Encode(2, {0,0,1});
    {
        Start({std::move(server), true, 123, 1}, std::move(host), u"bravo");
        Turns partner({std::move(client), false, 123, 1});
        writer.StartRecording(random, true);
        Queue(alpha);
        partner.enqueue(bravo);
        for (unsigned ms = 0; ms < duration; ms += step) {
            Turns::Orders due;
            CHECK(partner.poll(ms, ms, due) == Turns::Result::Ready);
            if (ms == 3 * turnMs) CHECK(due[0] == alpha && due[1] == bravo);
            else CHECK(due == Turns::Orders{});
            Frame result;
            CHECK(eventually([&] { return (result = Advance(ms, ms, &writer)) != Frame::Wait; }));
            CHECK(result == Frame::Advance);
            CHECK(writer.UpdateRecord(step, ms + step, random));
            CReplayManager::Input input;
            input.axes[1] = ms == turnMs ? 25 : 0;
            CHECK(writer.RecordInput(input, true, true));
        }
        writer.Freeze();
        ContinueSolo();
        Finish();
    }

    CHECK(!Active() && reader.StartPlayback(writer.Save(duration), random));
    CHECK(reader.Multiplayer() && reader.EndTime() == duration);
    BeginReplay();
    Queue(alpha);
    unsigned count = 0;
    for (unsigned ms = 0; ms < duration; ms += step) {
        // Check the payload independently, then rewind for normal dispatch.
        const auto pos = reader.Stream().Position();
        std::vector<CommandSet> sets;
        CHECK(reader.ReadRemote(sets));
        for (const auto& set : sets) {
            CHECK(set.command == 3 && set.orders == bravo);
            ++count;
        }
        CHECK(reader.Stream().SeekBit(pos) && AdvanceReplay(ms, reader));
        CHECK(reader.ReadFrame(ms, random) == CReplayManager::Result::Frame);
        CHECK(reader.PlaybackInput().axes[1] == (ms == turnMs ? 25 : 0));
    }
    CHECK(count == 1 && reader.ReadFrame(duration, random) == CReplayManager::Result::End);
    EndReplay();
    std::cout << "Negotiated host recording replayed offline with one unique guest order\n";
    return 0;
}

// CNetManager::RebootForSaves 0x22d330: the host's save-replays flag reaches the guest with NET_HANDSHAKE_SAVEPOINT;
// with it both machines reboot into the save, without it the mission goes on. Exercise both sides of the session.
static int savepointSession(Peer& first, Peer& second, bool asGuest = false) {
    using namespace fsw::coop;
    auto task = std::async(std::launch::async, [&] { return first.negotiate(); });
    auto client = second.negotiate();
    auto server = task.get();
    Handshake host(true), guest(false);
    auto now = Handshake::Clock::now();
    auto pump = [&](Socket& socket, Handshake& side) {
        return socket.ready(1000) && side.receive(socket, socket.read(), now);
    };
    host.begin(*server, now);
    CHECK(pump(*client, guest) && pump(*server, host));
    host.loaded(now, 123);
    guest.loaded(now, 123);
    now += 4s;
    guest.update(*client, now);
    CHECK(pump(*server, host) && pump(*client, guest) && pump(*client, guest) && pump(*server, host));
    CHECK(host.phase() == Handshake::Phase::Running && guest.phase() == Handshake::Phase::Running);
    if (asGuest) {
        // Let the host receive the ACK and queue the redeploy before
        // the guest has finished displaying the save confirmation.
        host.saved(*server, true, now);
        CHECK(pump(*client, guest) && pump(*server, host));
        host.redeploy(*server, 123, now, "report");
        Start({std::move(client), false, 123, 1}, std::move(guest), u"alpha");
        CHECK(SyncSavepoint(false));
        CHECK(TakeRebootForSaves() && !TakeRebootForSaves());
        ContinueSolo();
        Finish();
        return 0;
    }
    Start({std::move(server), true, 123, 1}, std::move(host), u"bravo");
    for (bool replays : {true, false}) {
        CSettings::Get()->saveReplays = replays;
        std::atomic<bool> done = false;
        std::optional<bool> flag;
        auto partner = std::async(std::launch::async, [&] {
            while (!done) {
                if (client->ready(10)) guest.receive(*client, client->read(), Handshake::Clock::now());
                if (auto taken = guest.takeSavepoint()) flag = taken;
            }
        });
        const bool synced = SyncSavepoint(true);
        done = true;
        partner.get();
        CHECK(synced && flag == replays);
        CHECK(TakeRebootForSaves() == replays && !TakeRebootForSaves());
    }
    CSettings::Get()->saveReplays = 0;
    ContinueSolo();
    Finish();
    std::cout << "Save point: the host's save-replays flag reached the guest and decides the reboot\n";
    return 0;
}

int main(int argc, char** argv) try {
    CHECK(argc == 3);
    CHECK(argv[2] == std::string_view(titleKey));
    Peer first(argv[2], argv[1]), second(argv[2], argv[1]);
    CHECK(available(argv[1], "other") == Availability::Disabled);
    Peer disabled(argv[2], argv[1], "other");
    try { disabled.createAccount("alpha", "alpha-test"); return 1; }
    catch (const std::runtime_error& e) { CHECK(std::string_view(e.what()) == "Online play is disabled."); }
    try { disabled.login("alpha", "alpha-test"); return 1; }
    catch (const std::runtime_error& e) { CHECK(std::string_view(e.what()) == "Online play is disabled."); }
    auto a = first.createAccount("alpha", "alpha-test");
    auto b = second.createAccount("bravo", "bravo-test");
    CHECK(a > 0 && b > 0 && a != b);
    try { first.createAccount("alpha", "duplicate"); return 1; } catch (const std::runtime_error&) {}
    try { second.login("bravo", "wrong"); return 1; } catch (const std::runtime_error&) {}
    first.login("alpha", "alpha-test");
    second.login("bravo", "bravo-test");
    CHECK(first.profile() == a && second.profile() == b);
    std::cout << "Two accounts online\n";
    first.say("before staging");
    CHECK(eventually([&] { auto m = second.poll(); return m.size() == 1 && m[0].text == "before staging"; }));
    CHECK(second.list().empty());
    const std::string map = "-123,0,1,0,example";
    // Hand the same local reporting port to the other player immediately.
    // A delayed PART would make the fresh listing appear full.
    for (int i = 0; i < 4; ++i) {
        second.hostGame(map);
        CHECK(second.players().size() == 1);
        second.leave();
        first.hostGame(map);
        CHECK(first.players().size() == 1);
        first.leave();
    }
    first.hostGame(map);
    std::vector<Game> games;
    CHECK(eventually([&] { first.poll(); games = second.list(); return games.size() == 1; }));
    CHECK(games[0].name == "alpha" && games[0].map == map && games[0].capacity == 2 && games[0].players == 1);
    second.join(games[0]);
    CHECK(eventually([&] { first.poll(); return first.players().size() == 2; }));
    CHECK(second.players() == first.players());
    second.say("hello alpha");
    CHECK(eventually([&] { auto m = first.poll(); return m.size() == 1 && m[0].from == "bravo" && m[0].text == "hello alpha"; }));
    std::cout << "Host, encrypted list, join and staging chat passed\n";
    auto hostTask = std::async(std::launch::async, [&] { return first.negotiate(); });
    auto client = second.negotiate();
    auto server = hostTask.get();
    client->write("client");
    server->write("host");
    CHECK(server->ready(1000) && server->read() == "client");
    CHECK(client->ready(1000) && client->read() == "host");
    std::cout << "NAT negotiation and bidirectional direct UDP passed\n";
    using Hand = fsw::coop::Handshake;
    using Phase = Hand::Phase;
    Hand host(true), guest(false);
    auto time = Hand::Clock::now();
    auto pump = [&](Socket& link, Hand& side) {
        return link.ready(1000) && side.receive(link, link.read(), time);
    };
    host.begin(*server, time);
    CHECK(pump(*client, guest) && guest.phase() == Phase::Loading);
    CHECK(server->ready(1000));
    auto lostAck = server->read();
    CHECK(lostAck.size() == 492 && lostAck[0] == 1 && lostAck[6] == 12);
    time += 120ms;
    host.update(*server, time);
    CHECK(pump(*client, guest) && guest.phase() == Phase::Loading);
    CHECK(pump(*server, host) && host.phase() == Phase::Loading);
    host.loaded(time, 0xfedcba9876543210ULL);
    guest.loaded(time, 0xfedcba9876543210ULL);
    CHECK(!host.canCancelLoad(time + 8s) && host.canCancelLoad(time + 8001ms));
    CHECK(!guest.canCancelLoad(time + 12s) && guest.canCancelLoad(time + 12001ms));
    guest.update(*client, time + 3999ms);
    CHECK(!server->ready(0));
    time += 4s;
    guest.update(*client, time);
    CHECK(pump(*server, host));
    CHECK(pump(*client, guest) && pump(*client, guest));
    CHECK(pump(*server, host));
    CHECK(host.phase() == Phase::Running && guest.phase() == Phase::Running);
    CHECK(!host.canCancelLoad(time + 20s) && !guest.canCancelLoad(time + 20s));
    {
        auto movieHost = host, movieGuest = guest;
        CHECK(movieHost.updateMovie(*server, time, true));
        CHECK(movieGuest.updateMovie(*client, time, true));
        CHECK(movieHost.updateMovie(*server, time + 999ms, true) && !client->ready(0));
        time += 1s;
        CHECK(movieHost.updateMovie(*server, time, true) && client->ready(1000));
        const auto heartbeat = client->read();
        CHECK(heartbeat.size() == 492 && heartbeat[0] == 11);
        time += 1s;
        CHECK(movieHost.updateMovie(*server, time, true) && client->ready(1000));
        CHECK(client->read() == heartbeat);
        CHECK(movieGuest.receive(*client, heartbeat, time) && pump(*server, movieHost));
        // No return heartbeat. An ACK by itself cannot hide the timeout.
        time += 18s;
        CHECK(!movieHost.updateMovie(*server, time, true) && client->ready(1000));
        CHECK(client->read() != heartbeat);
        CHECK(movieGuest.updateMovie(*client, time, true) && server->ready(1000));
        server->read();
        CHECK(movieGuest.updateMovie(*client, time, false));
        CHECK(movieGuest.updateMovie(*client, time + 30s, true));
    }
    guest.skipCinematic(*client, time);
    CHECK(!server->ready(0) && !guest.takeCinematicSkip());
    host.skipCinematic(*server, time);
    CHECK(host.takeCinematicSkip() && !host.takeCinematicSkip());
    CHECK(pump(*client, guest) && guest.takeCinematicSkip() && !guest.takeCinematicSkip());
    CHECK(server->ready(1000));
    lostAck = server->read();
    CHECK(lostAck.size() == 492 && lostAck[6] == 13);
    time += 120ms;
    host.update(*server, time);
    CHECK(pump(*client, guest) && !guest.takeCinematicSkip() && pump(*server, host));
    host.skipCinematic(*server, time);
    CHECK(host.takeCinematicSkip() && pump(*client, guest) && guest.takeCinematicSkip());
    CHECK(pump(*server, host));
    host.saved(*server, true, time);
    CHECK(host.waitingForAck() && pump(*client, guest));
    CHECK(guest.takeSavepoint() == true);
    time += 120ms;
    host.update(*server, time);
    CHECK(pump(*client, guest) && !guest.takeSavepoint().has_value());
    CHECK(pump(*server, host) && pump(*server, host) && !host.waitingForAck());
    host.saved(*server, false, time);
    CHECK(pump(*client, guest) && guest.takeSavepoint() == false && pump(*server, host));
    CHECK(!host.retryAfterLoss() && !guest.retryAfterLoss());
    host.redeploy(*server, 0xfedcba98, time, {}, true);
    CHECK(host.phase() == Phase::Redeploying && !host.takeMission());
    CHECK(pump(*client, guest) && guest.takeMission() == 0xfedcba98);
    CHECK(host.retryAfterLoss() && guest.retryAfterLoss());
    CHECK(server->ready(1000));
    lostAck = server->read();
    CHECK(lostAck.size() == 492 && lostAck[6] == Hand::Redeploy);
    time += 120ms;
    host.update(*server, time);
    CHECK(pump(*client, guest) && !guest.takeMission());
    CHECK(pump(*server, host) && host.takeMission() == 0xfedcba98);
    host.loaded(time, 0xfedcba9876543210ULL);
    guest.loaded(time, 0xfedcba9876543210ULL);
    time += 4s;
    guest.update(*client, time);
    CHECK(pump(*server, host) && pump(*client, guest) && pump(*client, guest) && pump(*server, host));
    CHECK(host.phase() == Phase::Running && guest.phase() == Phase::Running);
    guest.leave(*client, time);
    CHECK(pump(*server, host) && pump(*client, guest));
    CHECK(host.phase() == Phase::Closed && guest.phase() == Phase::Closed);
    CHECK(host.partnerLeft() && !guest.partnerLeft());
    Hand incompatibleHost(true), incompatibleGuest(false);
    incompatibleHost.begin(*server, time);
    CHECK(pump(*client, incompatibleGuest) && pump(*server, incompatibleHost));
    incompatibleHost.loaded(time, 0x8000000000000001ULL);
    incompatibleGuest.loaded(time, 1);
    time += 4s;
    incompatibleGuest.update(*client, time);
    CHECK(pump(*server, incompatibleHost) && incompatibleHost.phase() == Phase::Leaving);
    CHECK(pump(*client, incompatibleGuest) && incompatibleGuest.phase() == Phase::Closed);
    CHECK(pump(*server, incompatibleHost) && incompatibleHost.phase() == Phase::Closed);
    CHECK(!incompatibleHost.partnerLeft() && !incompatibleGuest.partnerLeft());
    // A legacy host may ACK Loaded but omit the fingerprint on Start.
    // Even after losing Leave, its retried Start must never get an ACK.
    Hand legacyHost(true), currentGuest(false);
    legacyHost.begin(*server, time);
    CHECK(pump(*client, currentGuest) && pump(*server, legacyHost));
    legacyHost.loaded(time, 0);
    currentGuest.loaded(time, 0);
    time += 4s;
    currentGuest.update(*client, time);
    CHECK(pump(*server, legacyHost) && pump(*client, currentGuest));
    CHECK(client->ready(1000));
    auto unversioned = client->read();
    CHECK(unversioned.size() == 492 && unversioned[0] == Hand::Start);
    unversioned.replace(8, 12, 12, char(0));
    CHECK(currentGuest.receive(*client, unversioned, time) && currentGuest.phase() == Phase::Leaving);
    CHECK(server->ready(1000) && server->read()[0] == Hand::Leave);
    time += 120ms;
    CHECK(currentGuest.receive(*client, unversioned, time) && !server->ready(0));
    currentGuest.update(*client, time);
    CHECK(pump(*server, legacyHost) && pump(*client, currentGuest));
    CHECK(legacyHost.phase() == Phase::Closed && currentGuest.phase() == Phase::Closed);
    std::cout << "Different and missing campaign fingerprints refused before clock start\n";
    std::cout << "Start, lost ACK, finished loading, start clock and leave passed\n";
    {
        // 0x22e608 at clock 1000 with send times 601, 600, 500.
        using namespace fsw::coop;
        FileWindow window{{65534, "young", time - 399ms}, {65535, "due", time - 400ms}, {0, "late", time - 500ms}};
        CHECK(retryChunk(window, time) == &window[1].packet);
        CHECK(window[2].sent == time - 500ms);
        CHECK(retryChunk(window, time) == &window[2].packet);
        CHECK(!retryChunk(window, time));
        CHECK(acknowledge(window, 65534) && !acknowledge(window, 65534));
        CHECK(!retryChunk(window, time + 399ms));
        CHECK(retryChunk(window, time + 400ms) == &window[0].packet);
    }
    Hand sender(true), receiver(false);
    std::string snapshot(65536, 0);
    for (size_t i = 0; i < snapshot.size(); ++i) snapshot[i] = char(i * 17);
    sender.begin(*server, time, snapshot);
    CHECK(pump(*client, receiver) && pump(*server, sender) && pump(*server, sender));
    CHECK(receiver.phase() == Phase::Transferring && client->ready(1000));
    auto damaged = client->read();
    CHECK(damaged[0] == Hand::Chunk);
    damaged[14] ^= 1;
    receiver.receive(*client, damaged, time);
    for (int i = 0; i < 1000 && receiver.phase() != Phase::Loading; ++i) {
        while (client->ready(0)) CHECK(pump(*client, receiver));
        while (server->ready(0)) CHECK(pump(*server, sender));
        time += 5ms;
        sender.update(*server, time);
        receiver.update(*client, time);
        client->ready(1);  // real time for a relayed round trip
    }
    CHECK(sender.phase() == Phase::Loading && receiver.phase() == Phase::Loading);
    CHECK(receiver.checkpoint() == snapshot && sender.checkpoint() == snapshot);
    std::cout << "Checkpoint transferred with damaged first chunk, retry and whole-file CRC passed\n";
    {
        // CNetTrade: offer, decline, then offer, accept and a full file with one lost chunk.
        using fsw::coop::Trade;
        Trade offerer, taker;
        auto tick = [&](auto& socket, Trade& trade) {
            bool any = false;
            while (socket->ready(0)) any = trade.receive(*socket, socket->read(), time) || any;
            return any;
        };
        std::string file(5000, 0);
        for (size_t i = 0; i < file.size(); ++i) file[i] = char(i * 7 + 3);
        // TradeSessionInit's limit (PS2 and PC): 0x20000 bytes.
        CHECK(Trade::maxSize == 0x20000 && !offerer.initiate(*server, std::string(0x20001, 'x'), "big", time));
        CHECK(!client->ready(50));
        CHECK(offerer.initiate(*server, file, "Replay-Chapter 1", time));
        CHECK(!offerer.initiate(*server, file, "again", time));
        CHECK(client->ready(1000));
        tick(client, taker);
        CHECK(taker.offerPending() && taker.offeredSize() == 5000 && taker.offeredName() == "Replay-Chapter 1");
        CHECK(server->ready(1000));
        tick(server, offerer);
        CHECK(taker.decline(*client, time));
        CHECK(server->ready(1000));
        tick(server, offerer);
        CHECK(!offerer.sending() && offerer.status() == Trade::Status::Idle);
        CHECK(client->ready(1000));
        tick(client, taker);
        CHECK(offerer.initiate(*server, file, "Replay-Chapter 1", time));
        CHECK(client->ready(1000));
        tick(client, taker);
        CHECK(taker.accept(*client, time));
        bool dropped = false;
        for (int i = 0; i < 2000 && taker.status() == Trade::Status::Transferring; ++i) {
            while (client->ready(0)) {
                auto data = client->read();
                if (!dropped && data[0] == 22 && data[8] == 3) {
                    dropped = true;  // chunk 3 lost once
                    continue;
                }
                CHECK(taker.receive(*client, data, time));
            }
            tick(server, offerer);
            time += 5ms;
            offerer.update(*server, time);
            taker.update(*client, time);
            client->ready(1);
        }
        for (int i = 0; i < 50 && offerer.status() == Trade::Status::Transferring; ++i) {
            tick(server, offerer);
            tick(client, taker);
            time += 5ms;
            offerer.update(*server, time);
            client->ready(1);
        }
        CHECK(dropped && taker.status() == Trade::Status::Done && offerer.status() == Trade::Status::Done);
        CHECK(taker.progress() == 1.0f && taker.takeReceived() == file);
        while (client->ready(0)) client->read();
        while (server->ready(0)) server->read();
        std::cout << "Replay trade declined, then transferred with a lost chunk and whole-file CRC\n";
    }
    if (fsw::coop::Voice::available()) {
        // CNetVoiceManager: a 440 Hz tone through Opus, one packet lost, then muted.
        using fsw::coop::Voice;
        Voice talker, listener;
        std::vector<float> heard;
        listener.testOutput = &heard;
        listener.testInput.resize(960);  // silent device
        listener.update(*client, time, Voice::Mode::OpenMic);
        for (int i = 0; i < 48000; ++i) talker.testInput.push_back(.2f * std::sin(6.2831853f * 440.f * float(i) / 48000));
        int packets = 0;
        for (int i = 0; i < 40; ++i) {
            talker.update(*server, time, Voice::Mode::OpenMic);
            time += 40ms;
            while (client->ready(5)) {
                auto data = client->read();
                CHECK(data.size() != 0x1ec && data.size() != 1304);
                if (++packets == 10) continue;  // lost
                CHECK(listener.receive(data, time, false));
            }
        }
        CHECK(talker.talking() && listener.peerTalking(time) && listener.peerHasVoice(time));
        CHECK(listener.framesReceived > 60 && listener.framesConcealed == 2);
        unsigned crossings = 0;
        for (size_t i = 48000; i < heard.size(); ++i) crossings += (heard[i - 1] < 0) != (heard[i] < 0);
        const float hz = float(crossings) / 2 / (float(heard.size() - 48000) / 48000);
        CHECK(hz > 420 && hz < 460);
        const auto before = listener.framesReceived;
        talker.update(*server, time, Voice::Mode::OpenMic);
        CHECK(client->ready(100));
        const auto packet = client->read();
        CHECK(listener.receive(packet, time + 1s, true) && listener.framesReceived == before);
        CHECK(!listener.peerTalking(time + 1s) && listener.peerHasVoice(time + 1s));
        CHECK(!listener.receive(std::string(0x1ec, 0), time, false));
        time += 1s;
        const auto samples = heard.size();
        listener.update(*client, time, Voice::Mode::Off);
        CHECK(listener.receive(packet, time, false) && listener.framesReceived == before);
        CHECK(heard.size() == samples && !listener.peerTalking(time));
        listener.update(*client, time, Voice::Mode::PushToTalk);
        CHECK(listener.receive(packet, time, false) && listener.framesReceived > before);
        CHECK(heard.size() > samples && listener.peerTalking(time));
        listener.update(*client, time, Voice::Mode::Off);
        CHECK(!listener.peerTalking(time));
        talker.update(*server, time, Voice::Mode::Off);
        CHECK(!talker.talking());
        while (client->ready(0)) client->read();
        std::cout << "Voice: Opus tone at " << hz << " Hz, one packet concealed, muted frames dropped\n";
    }
    using namespace fsw::coop;
    using Result = Turns::Result;
    auto now = Turns::Clock::now();
    Turns hostTurns({std::move(server), true, 123, 1}, now);
    Turns::Orders alpha, bravo;
    const std::string orderA("\x12\x01\0\0", 4), orderB("\x12\x02\0\0", 4);
    hostTurns.enqueue(orderA);
    CHECK(hostTurns.poll(turnMs, 1, alpha, now) == Result::Ready);
    CHECK(client->ready(1000));
    auto dropped = Packet::decode(client->read());
    CHECK(dropped && dropped->current.orders == orderA && dropped->current.command == 3);
    CHECK(hostTurns.poll(2*turnMs, 2, alpha, now) == Result::Waiting);
    CHECK(client->ready(1000));
    auto backup = Packet::decode(client->read());
    CHECK(backup && backup->previous == dropped->current);
    CHECK(hostTurns.poll(2*turnMs, 2, alpha, now + 119ms) == Result::Waiting);
    CHECK(!client->ready(0));
    CHECK(hostTurns.poll(2*turnMs, 2, alpha, now + 120ms) == Result::Waiting);
    CHECK(client->ready(1000));
    now += 120ms;
    Turns guestTurns({std::move(client), false, 123, 1});
    guestTurns.enqueue(orderB);
    CHECK(guestTurns.poll(turnMs, 1, bravo, now) == Result::Ready);
    CHECK(guestTurns.poll(2*turnMs, 2, bravo, now) == Result::Ready);
    // A relayed datagram takes a server hop: let it arrive before polling.
    auto settle = [](Turns&) { std::this_thread::sleep_for(30ms); };
    std::vector<CommandSet> received;
    settle(hostTurns);
    CHECK(hostTurns.poll(2*turnMs, 2, alpha, now, nullptr, &received) == Result::Ready);
    CHECK(received.size() == 1 && received.front().orders == orderB && received.front().command == 3);
    CHECK(alpha == Turns::Orders{} && bravo == alpha);
    CHECK(hostTurns.poll(3*turnMs, 3, alpha, now, nullptr, &received) == Result::Ready);
    CHECK(received.size() == 1);  // no duplicate backup or heartbeat in the replay
    settle(guestTurns);
    CHECK(guestTurns.poll(3*turnMs, 3, bravo, now) == Result::Ready);
    CHECK(alpha == bravo && alpha[0] == orderA && alpha[1] == orderB);
    CHECK(hostTurns.poll(3*turnMs, 3, alpha, now) == Result::Ready && alpha == Turns::Orders{});
    settle(hostTurns);
    CHECK(hostTurns.poll(4*turnMs, 4, alpha, now) == Result::Ready);
    // CNetSyncHistory: turns 1..3 agree, the guest's turn 4 hash differs.
    CHECK(hostTurns.synced() && guestTurns.synced());
    settle(guestTurns);
    CHECK(guestTurns.poll(4*turnMs, 5, bravo, now) == Result::Ready);
    CHECK(!guestTurns.synced() && guestTurns.syncHistory().mismatchTime() == 4);
    CHECK(guestTurns.syncHistory().lastAgreed() == 3);
    settle(hostTurns);
    CHECK(hostTurns.poll(4*turnMs, 4, alpha, now) == Result::Ready);
    CHECK(!hostTurns.synced() && !hostTurns.synced() && hostTurns.syncHistory().mismatchTime() == 4);
    std::cout << "Negotiated turns recovered a lost order, dispatched once and detected RNG mismatch\n";
    second.leave();
    CHECK(eventually([&] { first.poll(); return first.players().size() == 1; }));
    first.logout();
    CHECK(eventually([&] { return second.list().empty(); }));
    first.login("alpha", "alpha-test", false);
    CHECK(first.chatChannel().empty());
    try { first.say("hidden"); return 1; } catch (const std::runtime_error&) {}
    first.hostGame(map, "local");
    first.setReady(true);
    CHECK(eventually([&] { first.poll(); games = second.list(); return first.ready("alpha") && !games.empty(); }));
    CHECK(games.front().passwordRequired && !first.allReady());
    try { second.join(games.front(), "wrong"); return 1; } catch (const std::runtime_error&) {}
    try { second.join(games.front()); return 1; } catch (const std::runtime_error&) {}
    second.say("public");
    second.join(games.front(), "local");
    CHECK(second.ready("alpha") && !second.allReady());
    second.say("private");
    bool receivedPublic = false;
    CHECK(eventually([&] {
        bool receivedPrivate = false;
        for (const auto& message : first.poll()) {
            if (message.text == "public") receivedPublic = true;
            if (message.text == "private") receivedPrivate = true;
        }
        return receivedPrivate;
    }));
    CHECK(!receivedPublic);
    second.setReady(true);
    CHECK(eventually([&] { first.poll(); second.poll(); return first.allReady() && second.allReady(); }));
    CHECK(recordSession(first, second) == 0);
    CHECK(savepointSession(first, second) == 0);
    CHECK(savepointSession(first, second, true) == 0);
    auto again = std::async(std::launch::async, [&] { return first.negotiate(); });
    auto silent = second.negotiate();
    Turns waiting({again.get(), true, 123, 1});
    now = Turns::Clock::now();
    CHECK(waiting.poll(turnMs, 1, alpha, now) == Result::Ready);
    CHECK(waiting.poll(2*turnMs, 2, alpha, now) == Result::Waiting);
    CHECK(waiting.poll(2*turnMs, 2, alpha, now + 19999ms) == Result::Waiting);
    CHECK(waiting.poll(2*turnMs, 2, alpha, now + 20s) == Result::Timeout);
    Turns returning({std::move(silent), false, 123, 1});
    CHECK(returning.poll(turnMs, 1, bravo, now + 21s) == Result::Ready);
    CHECK(eventually([&] { return waiting.poll(2*turnMs, 2, alpha, now + 21s) == Result::Ready; }));
    std::cout << "Silent peer recovered during the countdown after 20 seconds of frame lock\n";
    first.setReady(false);
    CHECK(eventually([&] { first.poll(); second.poll(); return !first.allReady() && !second.allReady(); }));
    second.leave();
    CHECK(eventually([&] { first.poll(); return !first.ready("bravo") && first.players().size() == 1; }));
    first.leave();
    CHECK(first.chatChannel().empty());
    first.logout();
    std::cout << "Public chat opt-out and private staging chat passed\n";
    std::cout << "Room password enforcement and ready flags passed\n";
    second.logout();
    second.login("", "");
    CHECK(second.profile() > 0);
    second.logout();
    first.login("alpha", "alpha-test");
    CHECK(first.profile() == a && !first.chatChannel().empty());
    first.logout();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}

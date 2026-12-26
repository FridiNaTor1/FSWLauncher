// Co-op voice after a stall: the packets stay within a relay frame, the partner hears the newest audio without a
// gap, and a packet that cannot be sent never ends the session.
#include "network/link.h"
#include "network/voice.h"
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace fsw::warriorspy;
using namespace std::chrono_literals;
using fsw::coop::Voice;
#define CHECK(x) do { if (!(x)) { std::cerr << "Failed line " << __LINE__ << ": " #x "\n"; return 1; } } while (0)
namespace {
struct Recorder : DatagramPath {
    std::vector<std::string>& sent;
    bool& broken;
    Recorder(std::vector<std::string>& sent, bool& broken) : sent(sent), broken(broken) {}
    bool ready(int) override { return false; }
    std::string read() override { throw std::runtime_error("nothing to read"); }
    void write(std::string_view bytes) override {
        if (broken) throw std::runtime_error("WarriorSpy send failed");
        sent.emplace_back(bytes);
    }
};
// The packet format of release 0.1.3, read strictly. The number of frames, or -1.
int frames013(std::string_view p, uint16_t& sequence) {
    if (p.size() < 8 || p.substr(0, 4) != "FSWV") return -1;
    sequence = uint16_t(uint8_t(p[4]) | uint8_t(p[5]) << 8);
    size_t at = 8;
    for (int i = 0; i < uint8_t(p[7]); ++i) {
        if (at + 2 > p.size()) return -1;
        const size_t n = uint8_t(p[at]) | size_t(uint8_t(p[at + 1])) << 8;
        at += 2 + n;
        if (!n || at > p.size()) return -1;
    }
    return p.size() == at ? uint8_t(p[7]) : -1;
}
}

int main() {
    if (!Voice::available()) {
        std::cout << "Voice is not built in\n";
        return 0;
    }
    Link host, guest;
    host.hosting = true;
    host.game = guest.game = "fswps2pal";
    host.cookie = guest.cookie = "abcd";
    pairForTest(host, guest);
    std::vector<std::string> sent;
    bool broken = false;
    Socket out(std::make_unique<Recorder>(sent, broken));
    const auto start = Voice::Time{} + 1h;
    for (const auto stall : {500ms, 1000ms, 10000ms}) {
        Voice talker, listener;
        std::vector<float> heard;
        listener.testOutput = &heard;
        listener.testInput.resize(960);
        listener.update(out, start, Voice::Mode::OpenMic);
        uint32_t noise = 1;
        for (int i = 0; i < 48000; ++i) {
            noise = noise * 1664525 + 1013904223;
            talker.testInput.push_back(float(int32_t(noise)) / 2147483648.f * .9f);  // the hardest to compress
        }
        auto now = start;
        uint16_t expected = 0;
        size_t largest = 0;
        int burst = 0;
        // Returns the frames of one update, everything checked on the way.
        auto step = [&]() {
            sent.clear();
            talker.update(out, now, Voice::Mode::OpenMic);
            int count = 0;
            for (const auto& packet : sent) {
                uint16_t sequence = 0;
                const int n = frames013(packet, sequence);
                if (n < 0 || sequence != expected || packet.size() > 480) return -1;
                const auto opened = relayOpen(guest, relaySeal(host, packet));  // throws when it is too large
                if (opened != packet || !listener.receive(*opened, now, false)) return -1;
                expected = uint16_t(expected + n);
                largest = std::max(largest, packet.size());
                count += n;
            }
            return count;
        };
        for (int i = 0; i < 50; ++i, now += 33ms) CHECK(step() >= 0);
        const auto before = heard.size();
        now += stall;
        burst = step();
        // The newest 200 ms (and a frame that waited for its pair): not the whole stall.
        CHECK(burst >= 9 && burst <= 11 && sent.size() == 2);
        CHECK(heard.size() - before == size_t(burst) * 960);
        for (int i = 0; i < 50; ++i) {
            now += 33ms;
            CHECK(step() >= 0);
        }
        CHECK(listener.framesConcealed == 0 && listener.framesReceived == talker.framesSent);
        CHECK(listener.peerTalking(now));
        std::cout << "Stall of " << stall.count() << " ms: " << burst << " frames sent in two packets, largest packet " << largest
                  << " bytes\n";
    }
    // The largest datagram, one byte more, and a send that fails.
    sent.clear();
    out.writeOptional(std::string(maxDatagram + 1, 'x'));
    CHECK(sent.empty());
    out.writeOptional(std::string(maxDatagram, 'x'));
    CHECK(sent.size() == 1 && relaySeal(host, sent[0]).size() == relayHeader + maxDatagram + relayTag + relayMac);
    broken = true;
    out.writeOptional("pose");
    Voice talker;
    talker.testInput.assign(48000, .5f);
    talker.update(out, start, Voice::Mode::OpenMic);
    talker.update(out, start + 500ms, Voice::Mode::OpenMic);
    CHECK(talker.talking());
    try {
        out.write("turn");
        return 1;
    } catch (const std::runtime_error&) {
    }
    std::cout << "Voice survives stalls and failed sends\n";
}

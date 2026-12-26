// The way of the packets (network/wire.h) on the side of the host. The others are bare sockets: somebody whose next search happens to
// leave from the port of one before is heard, and nobody gets the place of a guest who is in the game.
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "fswth/network/wire.h"
#include "network/socket.h"

using namespace fswth;
using namespace std::chrono_literals;

static int g_failures;
#define CHECK(x) ((x) ? void(0) : void((g_failures++, std::cerr << "FAILED: " #x " in line " << __LINE__ << "\n")))

static constexpr uint16_t kPort = 11877;

class Station {
public:
    Station() : _socket(::socket(AF_INET, SOCK_DGRAM, 0)) {
        sockaddr_in any{};
        any.sin_family = AF_INET;
        bind(_socket, reinterpret_cast<const sockaddr *>(&any), sizeof any);  // a port that it keeps
    }

    // A search, as wire::Search sends it
    void Ask(uint32_t machine, const std::string &question) {
        std::string frame = "THW2\x40";
        for (const uint32_t word : {machine << 8, wire::kEveryone})
            for (int i = 0; i < 4; i++)
                frame += static_cast<char>(word >> 8 * i);
        frame += question;
        sockaddr_in host{};
        host.sin_family = AF_INET;
        host.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        host.sin_port = htons(kPort);
        sendto(_socket, frame.data(), static_cast<int>(frame.size()), 0, reinterpret_cast<const sockaddr *>(&host), sizeof host);
    }

private:
    decltype(::socket(0, 0, 0)) _socket;
};

// Whether the host hears it, and as whose
static bool Hears(const std::string &question, uint32_t machine, std::chrono::milliseconds patience) {
    const auto end = std::chrono::steady_clock::now() + patience;
    do {
        std::string text;
        wire::Address from;
        if (wire::ReceiveQuestion(text, from)) {
            CHECK(text == question && wire::MachineOf(from) == machine);
            return true;
        }
        std::this_thread::sleep_for(2ms);
    } while (std::chrono::steady_clock::now() < end);
    return false;
}

int main() {
    fsw::warriorspy::startNetwork();
    wire::SetTestPort(kPort);
    wire::Open();
    wire::SetHosting(true);
    wire::Announce(true);
    Station one, two;
    one.Ask(0x111111, "first search");
    CHECK(Hears("first search", 0x111111, 5s));
    one.Ask(0x222222, "the next one, from the same port");
    CHECK(Hears("the next one, from the same port", 0x222222, 5s));
    two.Ask(0x222222, "another port, his number");
    CHECK(!Hears("another port, his number", 0x222222, 300ms));

    wire::Admit(0x222222 << 8);
    one.Ask(0x333333, "in his place");
    CHECK(!Hears("in his place", 0x333333, 300ms));
    one.Ask(0x222222, "he himself");
    CHECK(Hears("he himself", 0x222222, 5s));
    wire::Drop(0x222222 << 8);
    one.Ask(0x333333, "back after he left");
    CHECK(Hears("back after he left", 0x333333, 5s));
    wire::Close();
    std::cout << g_failures << " failures\n";
    return g_failures != 0;
}

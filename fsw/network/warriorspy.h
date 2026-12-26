#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace fsw::warriorspy {
// The project's public server: every player connects to this one. Only the source code changes it (owner,
// 2026-12-15): release builds have no setting for it. Development builds (CMake FSW_WARRIORSPY_DEV_SERVER, on
// with the tests) may point the game at a local server: FSW_WARRIORSPY_HOST / FSW_WARRIORSPY_KEY or fsw.ini
// [warriorspy] host / key (runtime/main.cpp, vita_main.cpp); the tests set `host` directly. LAN and ad hoc play
// need no server.
inline constexpr std::string_view defaultHost = "warriorspy.fridinator.fo";
inline std::string host(defaultHost);
// fsw.ini [warriorspy] upnp=0 turns off the host's router mapping.
inline bool upnpEnabled = true;
// The account channel's server key (X25519, 64 hex digits; server.py --public-key prints it). The default host
// must show defaultKey before the client sends a password. A development server's key comes from serverKey, else
// the client trusts the first key a server shows and remembers it per host in knownServers (a file; empty: for
// this run only).
inline constexpr std::string_view defaultKey = "91637235837841213b65b94e76d411032441761c6834c24c208fd2a3dfba8a0e";
// A second key of the public server, as good as the first: with only one, a key that is lost or stolen would lock every
// released game out. The owner makes it at the release of 0.5.0 and keeps its secret half offline; only the public half
// goes here (WarriorSpy, docs/DEPLOY.md "Security"). Empty: there is none yet.
inline constexpr std::string_view spareKey = "";
static_assert(spareKey.empty() || spareKey.size() == 64);
inline std::string serverKey;  // for a development server; two keys with a comma between them for both places
inline std::filesystem::path knownServers;
inline constexpr std::string_view title = "fswps2pal";
// Public WarriorSpy protocol constant, independent of the installed game.
// Keep in sync with tools/warriorspy/configure.py.
inline constexpr char titleKey[] = "WSFSW1";
// The server's ports (tools/warriorspy/ports.py): the defaults, or the ones the tests' private server picked,
// passed in FSW_WARRIORSPY_PORTS ("master,natneg,account,chat,list"), so a program holding a default port on every
// address (PCSX2, a running server) does not break them. The game itself always runs with the defaults.
enum class Service { Master, NatNeg, Account, Chat, List };
unsigned short port(Service service);
enum class Availability { Waiting, Available, Disabled, Maintenance };

struct AvailabilityCheck {
    explicit AvailabilityCheck(std::string_view game);
    std::string request;
    Availability result = Availability::Waiting;
    bool sendDue(uint32_t now);
    void receive(std::string_view packet);
private:
    uint32_t lastSend = 0;
    unsigned sends = 0;
};

Availability available(std::string_view address = host, std::string_view game = title,
                       unsigned short at = port(Service::Master));
}

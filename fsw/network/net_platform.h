#pragma once
// The platform network under the WarriorSpy sockets (socket.h). Desktop systems need no set-up here (Winsock starts
// in socket.h); the Vita brings up SceNet and SceNetCtl once, on the first socket (network/vita_net.cpp).
#include <stdexcept>

namespace fsw::warriorspy::net {
// The system has no network connection (Vita: Wi-Fi off or not connected to an access point).
struct Unavailable : std::runtime_error {
    using std::runtime_error::runtime_error;
};
#ifdef __vita__
// Idempotent and thread-safe. Throws Unavailable when the module or the stack cannot start.
void start();
// True when the system reports an IP connection (SceNetCtl state Connected). Starts the network first.
bool connected();
// At process exit, after every socket is closed.
void stop();
#else
inline void start() {}
inline bool connected() { return true; }
inline void stop() {}
#endif
// The message the online menus show when connected() is false.
inline constexpr const char16_t* unavailableText =
#ifdef __vita__
    u"Not connected to a network. Turn on Wi-Fi in Settings > Network and try again.";
#else
    u"Not connected to a network.";
#endif
}

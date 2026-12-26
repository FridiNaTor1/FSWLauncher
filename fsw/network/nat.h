#pragma once
#include "network/socket.h"
#include "network/warriorspy.h"
#include <functional>
#include <memory>

namespace fsw::warriorspy {
inline constexpr std::string_view nnMagic = "\xfd\xfc\x1e\x66\x6a\xb2";
std::string peerAddress(const std::string& server, const std::string& reported);
// askAgain: tells the host once more, while nothing is heard of it (the guest).
std::unique_ptr<Socket> negotiateUdp(const std::string& address, const std::string& game,
                                     const std::string& cookie, bool hosting, unsigned short at = port(Service::NatNeg),
                                     const std::function<void()>& askAgain = {});
}

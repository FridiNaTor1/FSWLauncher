#pragma once
#include "network/socket.h"
#include <memory>

namespace fsw::warriorspy {
inline constexpr std::string_view nnMagic = "\xfd\xfc\x1e\x66\x6a\xb2";
std::string peerAddress(const std::string& server, const std::string& reported);
std::unique_ptr<Socket> negotiateUdp(const std::string& address, const std::string& game,
                                     const std::string& cookie, bool hosting);
}

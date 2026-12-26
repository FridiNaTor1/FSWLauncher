#pragma once
#include "network/peer.h"

namespace fsw::warriorspy {
class Socket;
std::vector<Game> browse(Socket& master, const std::string& game, const std::string& key);
std::string qrResponse(std::string challenge, const std::string& key);
std::string nonce(size_t count);
// The list's column ws_ping: ms, 0: not known. Text after a space is for later versions.
int hostPing(std::string_view column);
}

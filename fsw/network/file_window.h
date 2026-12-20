#pragma once

#include "network/socket.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace fsw::coop {
// CNetFileRetransmitSocket::Remember 0x22e960 appends in send order, even
// across a sequence wrap. Each packet has its own system clock timestamp.
inline constexpr auto fileRetry = std::chrono::milliseconds(400);
struct FileChunk {
    uint16_t sequence;
    std::string packet;
    warriorspy::Clock::time_point sent;
};
using FileWindow = std::vector<FileChunk>;

inline bool acknowledge(FileWindow& window, uint16_t sequence) {
    return std::erase_if(window, [=](const FileChunk& chunk) { return chunk.sequence == sequence; }) != 0;
}

// Update 0x22e608 resends only the first expired entry per call.
inline const std::string* retryChunk(FileWindow& window, warriorspy::Clock::time_point now) {
    for (auto& chunk : window) {
        if (now < chunk.sent + fileRetry) continue;
        chunk.sent = now;
        return &chunk.packet;
    }
    return nullptr;
}
}  // namespace fsw::coop

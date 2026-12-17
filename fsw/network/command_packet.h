#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fsw::coop {
// PAL CNetTimeStamp and CNetLag. Times in the packet are turns, not milliseconds.
constexpr uint32_t turnMs = 3 * 66;
constexpr uint32_t leadTurns = 2;
struct CommandSet {
    uint32_t got, command, sent, hash;
    std::string orders;
    bool merged = false;
    std::string encode() const;
    static std::optional<CommandSet> decode(std::string_view bytes);
    bool operator==(const CommandSet&) const = default;
    bool heartbeat() const { return orders == std::string_view("\0", 1); }
};

struct Packet {
    CommandSet current;
    std::optional<CommandSet> previous;
    std::string encode() const;
    static std::optional<Packet> decode(std::string_view bytes);
};
}

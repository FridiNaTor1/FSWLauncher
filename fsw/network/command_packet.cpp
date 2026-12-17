#include "network/command_packet.h"

#include <stdexcept>

namespace fsw::coop {
namespace {
// CNetPacket 0x22d4b0. Only the used prefix travels, never the read cursor.
constexpr size_t capacity = 0x28c, header = 0x14;
void put(std::string& out, uint32_t value) {
    for (unsigned i = 0; i < 32; i += 8)
        out.push_back(static_cast<char>((value >> i) & 255));
}
uint32_t get(std::string_view in, size_t offset) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= uint32_t(static_cast<unsigned char>(in[offset + i])) << (8 * i);
    return value;
}
void append(std::string& out, const CommandSet& set) {
    if (set.orders.empty() || set.orders.size() > capacity - header)
        throw std::invalid_argument("Invalid network command set size");
    put(out, (uint32_t(header + set.orders.size()) << 1) | set.merged);
    put(out, set.got);
    put(out, set.command);
    put(out, set.sent);
    put(out, set.hash);
    out += set.orders;
}
std::optional<CommandSet> take(std::string_view& in) {
    if (in.size() < header) return {};
    const auto flags = get(in, 0);
    const size_t size = flags >> 1;
    if (size <= header || size > capacity || size > in.size()) return {};
    CommandSet set{get(in, 4), get(in, 8), get(in, 12), get(in, 16),
                   std::string(in.substr(header, size - header)), bool(flags & 1)};
    in.remove_prefix(size);
    return set;
}
}

std::string CommandSet::encode() const {
    std::string bytes;
    append(bytes, *this);
    return bytes;
}

std::optional<CommandSet> CommandSet::decode(std::string_view bytes) {
    auto set = take(bytes);
    return bytes.empty() ? set : std::nullopt;
}

std::string Packet::encode() const {
    std::string out;
    out.reserve(2 * capacity);
    append(out, current);
    if (previous) append(out, *previous);
    // SendToPeers 0x22f2b8 always sends the entire zero-filled buffer.
    out.resize(2 * capacity);
    return out;
}

std::optional<Packet> Packet::decode(std::string_view bytes) {
    if (bytes.size() != 2 * capacity) return {};
    auto first = take(bytes);
    if (!first) return {};
    std::optional<CommandSet> second;
    if (get(bytes, 0)) {
        second = take(bytes);
        if (!second) return {};
    }
    if (bytes.find_first_not_of('\0') != bytes.npos) return {};
    return Packet{std::move(*first), std::move(second)};
}
}

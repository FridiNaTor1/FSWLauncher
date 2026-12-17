#include "network/trade.h"
#include "interface/crc.h"

#include <algorithm>
#include <utility>

namespace fsw::coop {
using namespace std::chrono_literals;

namespace {
constexpr size_t packetSize = 0x1ec, chunkSize = 246, nameSize = 0x100;
constexpr uint8_t Ack = 1, Ready = 21, Chunk = 22, Sent = 23, Received = 24;

void put(std::string& packet, size_t offset, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) packet[offset + i] = char(value >> (8 * i));
}
uint32_t word(std::string_view packet, size_t offset) {
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= uint32_t(uint8_t(packet[offset + i])) << (8 * i);
    return value;
}
bool fileType(uint8_t type) { return type == Ready || type == Sent || type == Received; }
}

float Trade::progress() const {
    if (state == Status::Done) return 1.0f;
    if (state != Status::Transferring || !size) return 0.0f;
    // SendDataChunk 0x21e448 advances +0x1c as each chunk is sent.
    // GetProgress 0x21d7b8 includes data still awaiting acknowledgement.
    return float(receiving ? got : offset) / float(size);
}

void Trade::control(warriorspy::Socket& socket, Message type, Time now, uint32_t value, std::string_view text) {
    // CNetRetransmitSocket::SendTo 0x22e170: one outstanding message, resent until acknowledged.
    pending.assign(packetSize, 0);
    if (++sequence < 0x8000) sequence = 0x8000;
    pending[0] = pending[6] = char(type);
    pending[4] = char(sequence & 255);
    pending[5] = char(sequence >> 8);
    put(pending, 8, value);
    if (type == Offer) pending.replace(12, std::min(text.size(), nameSize - 1), text.substr(0, nameSize - 1));
    else if (fileType(type)) put(pending, 264, transfer);
    socket.write(pending);
    retry = now + (fileType(type) ? fileRetry : 120ms);
}

bool Trade::initiate(warriorspy::Socket& socket, std::string file, std::string_view fileName, Time now) {
    if (outgoing || offered || file.empty() || file.size() > maxSize) return false;
    reset();
    data = std::move(file);
    size = uint32_t(data.size());
    name = std::string(fileName.substr(0, nameSize - 1));
    control(socket, Offer, now, size, name);
    transfer = word(pending, 4);
    outgoing = true;
    state = Status::Transferring;
    deadline = now + 60s;
    return true;
}

bool Trade::accept(warriorspy::Socket& socket, Time now) {
    if (!offered || receiving || size == 0 || size > maxSize) return false;
    receiving = true;
    data.assign(size, 0);
    chunks.assign((size + chunkSize - 1) / chunkSize, false);
    got = 0;
    state = Status::Transferring;
    deadline = now + 60s;
    control(socket, Accept, now);
    return true;
}

bool Trade::decline(warriorspy::Socket& socket, Time now) {
    if (!offered) return false;
    const auto id = transfer;
    reset();
    control(socket, Decline, now, id);
    return true;
}

bool Trade::cancel(warriorspy::Socket& socket, Time now) {
    if (!outgoing) return false;
    const auto id = transfer;
    reset();
    control(socket, Cancel, now, id);
    return true;
}

// SendDataChunk 0x21e448 keeps one of eight history entries free.
void Trade::fillWindow(warriorspy::Socket& socket, Time now) {
    while (window.size() < 7 && offset < data.size()) {
        std::string chunk(packetSize, 0);
        const auto n = std::min(chunkSize, data.size() - offset);
        if (++sequence < 0x8000) sequence = 0x8000;
        chunk[0] = char(Chunk);
        put(chunk, 4, sequence | (uint32_t(Chunk) << 16));
        put(chunk, 8, uint32_t(offset / chunkSize));
        chunk[12] = char(n);
        chunk.replace(14, n, data, offset, n);
        put(chunk, 260, CalcCRC(chunk.data() + 8, 252));
        put(chunk, 264, transfer);
        socket.write(chunk);
        window.push_back({sequence, std::move(chunk), now});
        offset += n;
    }
    if (window.empty() && offset == data.size() && !sentSent && pending.empty()) {
        sentSent = true;
        control(socket, Message(Sent), now, CalcCRC(data.data(), data.size()));
    }
}

void Trade::finish(Status result) {
    const bool keep = result == Status::Done && receiving;
    auto file = keep ? std::move(data) : std::string{};
    reset();
    state = result;
    data = std::move(file);
}

bool Trade::receive(warriorspy::Socket& socket, std::string_view packet, Time now) {
    if (packet.size() != packetSize) return false;
    const auto type = uint8_t(packet[0]);
    if (type == Ack) {
        const auto acked = uint8_t(packet[6]);
        if (acked == Chunk) {
            if (!outgoing || !acknowledge(window, uint16_t(word(packet, 4)))) return false;
            deadline = now + 60s;
            fillWindow(socket, now);
            return true;
        }
        if ((acked < Offer || acked > Decline) && !fileType(acked)) return false;
        if (pending.empty() || packet.substr(4, 4) != std::string_view(pending).substr(4, 4)) return acked < Ready;
        pending.clear();
        if (acked == Accept) control(socket, Message(Ready), now, size);
        else if (acked == Received) finish(Status::Done);
        return true;
    }
    if (packet[6] != packet[0] || packet[7]) return false;
    const bool file = fileType(type) || type == Chunk;
    if (!file && (type < Offer || type > Decline)) return false;
    if (file && (word(packet, 264) != transfer || !transfer || state != Status::Transferring)) return false;
    if (type == Chunk) {
        if (!receiving) return true;
        const auto index = word(packet, 8);
        if (index >= chunks.size() || word(packet, 260) != CalcCRC(packet.data() + 8, 252)) return true;
        const size_t pos = size_t(index) * chunkSize;
        const size_t n = std::min(chunkSize, data.size() - pos);
        if (uint8_t(packet[12]) != n || packet[13]) return true;
        if (!chunks[index]) {
            data.replace(pos, n, packet.substr(14, n));
            chunks[index] = true;
            got += n;
            deadline = now + 60s;
        }
    }
    // Ack 0x22e2a8 echoes the sequence word, also for repeats.
    std::string ack(packetSize, 0);
    ack[0] = char(Ack);
    ack.replace(4, 4, packet.substr(4, 4));
    socket.write(ack);
    // Keep control history across trades on this connection. A delayed
    // offer must not replace a newer transfer or reopen a declined one.
    if (!file) {
        const auto id = word(packet, 4);
        if (controls.contains(id)) return true;
        controls.remember(id);
    }
    switch (type) {
    case Offer:
        // Process 0x2303a0: an offer while our own is out drops both.
        if (outgoing) {
            reset();
            break;
        }
        reset();
        offered = true;
        size = word(packet, 8);
        name.assign(packet.substr(12, nameSize));
        name.resize(std::min(name.find('\0'), nameSize - 1));
        transfer = word(packet, 4);
        break;
    case Cancel:
    case Decline:
        // Process 0x2303a0 clears the trade to idle even after data
        // started. TradeUpdate 0x1de798 handles idle on the progress screen.
        if ((offered || outgoing) && word(packet, 8) == transfer) reset();
        break;
    case Accept:
    case Ready:
        if (!outgoing) break;
        // The accept answers the offer even if its acknowledgement was lost.
        if (!pending.empty() && uint8_t(pending[0]) == Offer) pending.clear();
        deadline = now + 60s;
        if (type == Ready && word(packet, 8) == size && !offset) fillWindow(socket, now);
        break;
    case Sent:
        if (!receiving || got != data.size()) break;
        if (word(packet, 8) != CalcCRC(data.data(), data.size())) {
            finish(Status::Failed);
            break;
        }
        if (pending.empty() || uint8_t(pending[0]) != Received)
            control(socket, Message(Received), now, word(packet, 8));
        break;
    case Received:
        if (outgoing && !offset) break;
        if (outgoing) finish(Status::Done);
        break;
    }
    return true;
}

void Trade::update(warriorspy::Socket& socket, Time now) {
    if (state == Status::Transferring && now >= deadline) {
        finish(Status::Failed);
        return;
    }
    if (const auto* chunk = retryChunk(window, now)) socket.write(*chunk);
    if (!pending.empty() && now >= retry) {
        socket.write(pending);
        retry = now + (fileType(uint8_t(pending[0])) ? fileRetry : 120ms);
    }
}

std::string Trade::takeReceived() {
    if (state != Status::Done) return {};
    state = Status::Idle;
    return std::exchange(data, {});
}

void Trade::reset() {
    offered = outgoing = receiving = sentSent = false;
    state = Status::Idle;
    name.clear();
    data.clear();
    pending.clear();
    window.clear();
    chunks.clear();
    size = transfer = 0;
    offset = got = 0;
    deadline = Time::max();
}
}

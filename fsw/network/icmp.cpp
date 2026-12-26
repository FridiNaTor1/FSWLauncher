#include "network/icmp.h"

#include <cstring>
#include <random>
#include <thread>
#ifdef _WIN32
#include <iphlpapi.h>
#include <icmpapi.h>
#include "platform/windows_clean.h"
#endif

namespace fsw::icmp {
using warriorspy::Clock;
using namespace std::chrono_literals;

namespace {
constexpr auto apart = 10ms;

#ifdef _WIN32
// Winsock has no such sockets without an administrator's rights; the system's own function does the same.
class SystemEcho final : public Echo {
public:
    explicit SystemEcho(HANDLE handle) : icmp(handle) {}
    ~SystemEcho() override { IcmpCloseHandle(icmp); }
    std::vector<int> round(const std::vector<sockaddr_in>& addresses, std::chrono::milliseconds limit) override {
        struct Ping {
            HANDLE done = nullptr;
            alignas(8) char reply[sizeof(ICMP_ECHO_REPLY) + 64]{};
        };
        std::vector<Ping> pings(addresses.size());
        char text[8] = {'W', 'S', 'p', 'i', 'n', 'g'};
        for (size_t i = 0; i < pings.size(); ++i) {
            Ping& ping = pings[i];
            ping.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!ping.done) continue;
            const DWORD sent = IcmpSendEcho2(icmp, ping.done, nullptr, nullptr, addresses[i].sin_addr.s_addr, text, sizeof text,
                                             nullptr, ping.reply, sizeof ping.reply, DWORD(limit.count()));
            if (!sent && GetLastError() != ERROR_IO_PENDING) {
                CloseHandle(ping.done);
                ping.done = nullptr;
            }
            std::this_thread::sleep_for(apart);
        }
        std::vector<int> times(pings.size());
        for (size_t i = 0; i < pings.size(); ++i) {
            if (!pings[i].done) continue;
            // Until the system is done with the buffer, at the latest when its own time is up.
            WaitForSingleObject(pings[i].done, INFINITE);
            CloseHandle(pings[i].done);
            const auto* reply = reinterpret_cast<const ICMP_ECHO_REPLY*>(pings[i].reply);
            if (IcmpParseReplies(pings[i].reply, sizeof pings[i].reply) && reply->Status == IP_SUCCESS &&
                reply->Address == addresses[i].sin_addr.s_addr)
                times[i] = std::max(1, int(reply->RoundTripTime));
        }
        return times;
    }

private:
    HANDLE icmp;
};
#else
// Linux, Android and macOS give every program ICMP sockets that can do nothing but this. The Vita knows raw ones.
#ifdef __vita__
constexpr int kind = SOCK_RAW;
#else
constexpr int kind = SOCK_DGRAM;
#endif

class SocketEcho final : public Echo {
public:
    explicit SocketEcho(int descriptor) : fd(descriptor) {}
    ~SocketEcho() override { close(fd); }
    std::vector<int> round(const std::vector<sockaddr_in>& addresses, std::chrono::milliseconds limit) override {
        std::vector<int> times(addresses.size());
        std::vector<Clock::time_point> sent(addresses.size());
        const uint16_t first = next;
        next = uint16_t(next + addresses.size());
        for (size_t i = 0; i < addresses.size(); ++i) {
            // Type, code, checksum, identifier (Linux puts its own there), sequence, then our own text
            unsigned char packet[16] = {8};
            const uint16_t sequence = uint16_t(first + i);
            std::memcpy(packet + 4, &token, 2);
            packet[6] = uint8_t(sequence >> 8);
            packet[7] = uint8_t(sequence);
            std::memcpy(packet + 8, &token, sizeof token);
            uint32_t sum = 0;
            for (size_t k = 0; k < sizeof packet; k += 2) sum += uint32_t(packet[k] << 8 | packet[k + 1]);
            while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
            packet[2] = uint8_t(~sum >> 8);
            packet[3] = uint8_t(~sum);
            sent[i] = Clock::now();
            sendto(fd, packet, sizeof packet, 0, reinterpret_cast<const sockaddr*>(&addresses[i]), sizeof addresses[i]);
            receive(addresses, sent, times, first, sent[i] + apart);
        }
        if (!addresses.empty()) receive(addresses, sent, times, first, sent.back() + limit);
        return times;
    }

private:
    void receive(const std::vector<sockaddr_in>& addresses, const std::vector<Clock::time_point>& sent, std::vector<int>& times,
                 uint16_t first, Clock::time_point until) {
        // Every one has answered or the time is up; before the last is sent, there is always one without an answer.
        while (std::count(times.begin(), times.end(), 0)) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
            pollfd wait{fd, POLLIN, 0};
            if (left <= 0 || ::poll(&wait, 1, int(left)) <= 0) return;
            unsigned char data[256];
            sockaddr_in from{};
            socklen_t size = sizeof from;
            const auto got = recvfrom(fd, data, sizeof data, 0, reinterpret_cast<sockaddr*>(&from), &size);
            const auto now = Clock::now();
            if (got <= 0) continue;
            // Raw sockets and macOS put the IP header before it.
            const size_t start = data[0] >> 4 == 4 ? (data[0] & 15) * 4u : 0u;
            if (size_t(got) < start + 16 || data[start] != 0 || std::memcmp(data + start + 8, &token, sizeof token) != 0) continue;
            const size_t i = uint16_t((data[start + 6] << 8 | data[start + 7]) - first);
            if (i >= addresses.size() || from.sin_addr.s_addr != addresses[i].sin_addr.s_addr || times[i] || sent[i] == Clock::time_point{})
                continue;
            times[i] = std::max(1, int(std::chrono::ceil<std::chrono::milliseconds>(now - sent[i]).count()));
        }
    }

    int fd;
    uint64_t token = uint64_t(std::random_device{}()) << 32 | std::random_device{}();
    uint16_t next = 1;
};
#endif
}

std::unique_ptr<Echo> open() {
    try {
        warriorspy::startNetwork();
    } catch (const std::exception&) {
        return nullptr;
    }
#ifdef _WIN32
    const HANDLE handle = IcmpCreateFile();
    if (handle == INVALID_HANDLE_VALUE) return nullptr;
    return std::make_unique<SystemEcho>(handle);
#else
    const int fd = socket(AF_INET, kind, IPPROTO_ICMP);
    if (fd < 0) return nullptr;
    return std::make_unique<SocketEcho>(fd);
#endif
}
}

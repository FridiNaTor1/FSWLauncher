#include "fswth/network/wire.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "network/adhoc_radio.h"
#include "network/lan.h"
#include "network/socket.h"
#ifndef _WIN32
#include <fcntl.h>
#endif

namespace fswth::wire {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// Beside the first game's 11002 (fsw/network/lan.h); the original's port was 1002, which needs privileges here.
static constexpr uint16_t kSearchPort = 11012;
static constexpr std::string_view kMagic{"THW2", 4};
static constexpr size_t kHeader = 4 + 1 + 4 + 4;
static constexpr size_t kQueueLimit = 1024;

enum Kind : uint8_t { kKindChannel = 0, kKindQuestion = 0x40, kKindAnswer, kKindAlive, kKindLoading, kKindWanted, kKindPiece };

// Pieces of a block: a guest asks for up to so many at once.
static constexpr size_t kPieceSize = 1200, kMostWanted = 32, kMostPieces = 4096;

// Addresses in host order
class Port {
public:
    virtual ~Port() = default;
    virtual void Send(uint32_t ip, uint16_t port, std::string_view bytes) = 0;
    virtual bool Receive(std::string &bytes, uint32_t &ip, uint16_t &port) = 0;
};

// The first game's lobby socket has the same shape, but belongs to its class.
class Udp final : public Port {
public:
    Udp(uint16_t port, bool shared) {
        fsw::warriorspy::startNetwork();
        _fd = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (_fd == kNone)
            throw std::runtime_error("no socket");
        const int on = 1;
        setsockopt(_fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char *>(&on), sizeof on);
        if (shared)  // several copies of the game at one machine all hear the searches
            setsockopt(_fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&on), sizeof on);
#ifdef _WIN32
        u_long nonblocking = 1;
        ioctlsocket(_fd, FIONBIO, &nonblocking);
#else
        fcntl(_fd, F_SETFL, fcntl(_fd, F_GETFL) | O_NONBLOCK);
#endif
        ::sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(port);
        if (bind(_fd, reinterpret_cast<const ::sockaddr *>(&address), sizeof address) != 0) {
            CloseSocket();
            throw std::runtime_error("port in use");
        }
    }
    ~Udp() override { CloseSocket(); }
    Udp(const Udp &) = delete;
    Udp &operator=(const Udp &) = delete;

    void Send(uint32_t ip, uint16_t port, std::string_view bytes) override {
        ::sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(ip);
        address.sin_port = htons(port);
        sendto(_fd, bytes.data(), static_cast<int>(bytes.size()), 0, reinterpret_cast<const ::sockaddr *>(&address),
                sizeof address);
    }

    bool Receive(std::string &bytes, uint32_t &ip, uint16_t &port) override {
        char buffer[2048];
        ::sockaddr_in address{};
#ifdef _WIN32
        int size = sizeof address;
#else
        socklen_t size = sizeof address;
#endif
        const auto n = recvfrom(_fd, buffer, sizeof buffer, 0, reinterpret_cast<::sockaddr *>(&address), &size);
        if (n <= 0 || address.sin_family != AF_INET)
            return false;
        bytes.assign(buffer, static_cast<size_t>(n));
        ip = ntohl(address.sin_addr.s_addr);
        port = ntohs(address.sin_port);
        return true;
    }

#ifdef _WIN32
    using Descriptor = SOCKET;
    static constexpr Descriptor kNone = INVALID_SOCKET;
#else
    using Descriptor = int;
    static constexpr Descriptor kNone = -1;
#endif

private:
    void CloseSocket() {
#ifdef _WIN32
        closesocket(_fd);
#else
        ::close(_fd);
#endif
    }
    Descriptor _fd = kNone;
};

// Every station has the game on the same port.
class RadioPort final : public Port {
public:
    static constexpr uint16_t kPort = 1;
    explicit RadioPort(std::unique_ptr<fsw::adhoc::Port> port) : _port(std::move(port)) {}
    void Send(uint32_t ip, uint16_t, std::string_view bytes) override { _port->send({ip}, bytes); }
    bool Receive(std::string &bytes, uint32_t &ip, uint16_t &port) override {
        fsw::adhoc::Address from;
        if (!_port->receive(bytes, from))
            return false;
        ip = from.ip;
        port = kPort;
        return true;
    }

private:
    std::unique_ptr<fsw::adhoc::Port> _port;
};

// What the hosts say to all stations. They go on saying it, so one that is gone is forgotten soon.
static constexpr std::string_view kHello{"THWA\1", 5};
static constexpr auto kHostForgotten = 3s;
enum class Matching { Silent, Listening, SayingHello };

struct Peer {
    uint32_t machine = 0;  // 0: a link whose end has not said yet who it is
    uint32_t ip = 0;
    uint16_t port = 0;
    std::shared_ptr<Link> link;
    bool admitted = false, lost = false;
    Clock::time_point loadingUntil{};
};

struct Packet {
    std::string payload;
    Address from;
};

struct Delayed {
    Clock::time_point due;
    uint32_t ip;
    uint16_t port;
    std::weak_ptr<Link> link;
    bool isLink;
    std::string bytes;
};

struct Lingering {
    Clock::time_point until;
    Address to;
    std::string frame;
};

struct OfferedBlock {
    uint32_t mission = 0, crc = 0;
    std::string data;
};

struct FetchedBlock {
    uint32_t mission = 0, crc = 0;
    bool wanted = false, done = false;
    std::string own, data;
    std::vector<bool> pieces;  // empty: nothing has come yet, so its size is not known
    Clock::time_point next{};
};

struct State {
    std::mutex mutex;
    std::unique_ptr<Port> socket;
    std::unique_ptr<Udp> search;
    std::shared_ptr<fsw::adhoc::Radio> radio;
    Matching matching = Matching::Silent;
    std::map<uint32_t, Clock::time_point> hosts;  // of the radio's: when each was last heard
    std::string question;                         // for those who are heard only now
    uint32_t machine = 0, host = 0;
    bool hosting = false, loading = false, open = false;
    uint16_t searchPort = kSearchPort;
    bool loopback = false;
    std::vector<Peer> peers;
    std::deque<Packet> channels[kChannels], questions, answers;
    Conditions conditions;
    std::vector<Delayed> delayed;
    std::vector<Lingering> lingering;
    Clock::time_point nextLingering{};
    OfferedBlock offered[kBlocks];
    FetchedBlock fetched[kBlocks];
    std::mt19937 random{std::random_device{}()};
    Statistics statistics;
    Clock::time_point nextAlive{};
    std::jthread thread;
};

static State &Get() {
    static State state;
    return state;
}

static void PutWord(std::string &out, uint32_t value) {
    for (int i = 0; i < 4; i++)
        out += static_cast<char>(value >> (8 * i));
}

static uint32_t Word(std::string_view in, size_t at) {
    uint32_t value = 0;
    for (int i = 0; i < 4; i++)
        value |= static_cast<uint32_t>(static_cast<uint8_t>(in[at + i])) << (8 * i);
    return value;
}

static std::string Frame(uint8_t kind, Address from, Address to, std::string_view payload) {
    std::string out(kMagic);
    out += static_cast<char>(kind);
    PutWord(out, from);
    PutWord(out, to);
    out += payload;
    return out;
}

static Peer *FindPeer(State &s, uint32_t machine) {
    const auto it = std::find_if(s.peers.begin(), s.peers.end(), [&](const Peer &p) { return p.machine == machine; });
    return it == s.peers.end() || !machine ? nullptr : &*it;
}

static void WriteNow(State &s, Peer &peer, std::string_view bytes) {
    if (peer.link) {
        try {
            peer.link->Write(bytes);
        } catch (const std::runtime_error &) {
            peer.lost = true;
        }
    } else if (s.socket && peer.port) {
        s.socket->Send(peer.ip, peer.port, bytes);
    }
}

static void Write(State &s, Peer &peer, std::string bytes) {
    s.statistics.sent++;
    s.statistics.bytesSent += bytes.size();
    const Conditions &c = s.conditions;
    if (c.delay == 0 && c.jitter == 0 && c.loss == 0 && c.reorder == 0) {
        WriteNow(s, peer, bytes);
        return;
    }
    const auto percent = [&] { return std::uniform_real_distribution<float>(0, 100)(s.random); };
    if (percent() < c.loss) {
        s.statistics.dropped++;
        return;
    }
    int ms = c.delay + (c.jitter ? std::uniform_int_distribution<int>(-c.jitter, c.jitter)(s.random) : 0);
    if (percent() < c.reorder)
        ms += 2 * c.jitter + 40;
    s.delayed.push_back({Clock::now() + std::chrono::milliseconds(std::max(ms, 0)), peer.ip, peer.port, peer.link,
            peer.link != nullptr, std::move(bytes)});
}

static bool SendFrame(State &s, Address to, const std::string &frame) {
    if (!s.hosting) {
        for (Peer &peer : s.peers)
            if (s.host ? peer.machine == s.host : peer.link != nullptr) {
                Write(s, peer, frame);
                return !peer.lost;
            }
        return false;
    }
    bool sent = false;
    for (Peer &peer : s.peers) {
        if (to == kEveryone ? !peer.admitted : peer.machine != MachineOf(to))
            continue;
        Write(s, peer, frame);
        sent = !peer.lost;
    }
    return sent || to == kEveryone;
}

static void SendDelayed(State &s) {
    const auto now = Clock::now();
    std::stable_sort(s.delayed.begin(), s.delayed.end(), [](const Delayed &a, const Delayed &b) { return a.due < b.due; });
    size_t n = 0;
    for (; n < s.delayed.size() && s.delayed[n].due <= now; n++) {
        Delayed &d = s.delayed[n];
        if (!d.isLink) {
            if (s.socket)
                s.socket->Send(d.ip, d.port, d.bytes);
        } else if (const auto link = d.link.lock()) {
            try {
                link->Write(d.bytes);
            } catch (const std::runtime_error &) {
                for (Peer &peer : s.peers)
                    if (peer.link == link)
                        peer.lost = true;
            }
        }
    }
    s.delayed.erase(s.delayed.begin(), s.delayed.begin() + static_cast<std::ptrdiff_t>(n));
}

// Nobody takes them while a level loads; then the newest are the ones that count.
static void Queue(std::deque<Packet> &queue, std::string_view payload, Address from) {
    if (queue.size() >= kQueueLimit)
        queue.pop_front();
    queue.push_back({std::string(payload), from});
}

// {block, mission, CRC of the guest's own, first piece, bits of the pieces after it that are missing}
static void AskForPieces(State &s) {
    const auto now = Clock::now();
    for (int i = 0; i < kBlocks; i++) {
        FetchedBlock &f = s.fetched[i];
        if (!f.wanted || f.done || now < f.next)
            continue;
        f.next = now + 100ms;
        const size_t first = static_cast<size_t>(std::find(f.pieces.begin(), f.pieces.end(), false) - f.pieces.begin());
        uint32_t missing = f.pieces.empty() ? 1 : 0;
        for (size_t k = 0; k < kMostWanted && first + k < f.pieces.size(); k++)
            missing |= f.pieces[first + k] ? 0u : 1u << k;
        std::string payload(1, static_cast<char>(i));
        for (const uint32_t word : {f.mission, f.crc, static_cast<uint32_t>(first), missing})
            PutWord(payload, word);
        SendFrame(s, s.host << 8, Frame(kKindWanted, Self(), s.host << 8, payload));
    }
}

// {block, mission, size of all, number, data}; a size of 0 with the number 1: the same as the guest's own
static void SendPieces(State &s, Peer &peer, std::string_view wanted) {
    if (wanted.size() != 17 || static_cast<uint8_t>(wanted[0]) >= kBlocks || !peer.admitted)
        return;
    const OfferedBlock &o = s.offered[static_cast<uint8_t>(wanted[0])];
    if (!o.mission || Word(wanted, 1) != o.mission)
        return;
    const bool same = Word(wanted, 5) == o.crc;
    const uint32_t first = Word(wanted, 9), missing = Word(wanted, 13);
    for (uint32_t k = 0; k < kMostWanted; k++) {
        const size_t piece = size_t(first) + k;
        if (!(missing >> k & 1) || (piece && piece * kPieceSize >= o.data.size()))
            continue;
        std::string payload(wanted.substr(0, 5));
        PutWord(payload, same ? 0 : static_cast<uint32_t>(o.data.size()));
        PutWord(payload, same ? 1 : static_cast<uint32_t>(piece));
        if (!same)
            payload.append(o.data, piece * kPieceSize, kPieceSize);
        Write(s, peer, Frame(kKindPiece, Self(), peer.machine << 8, payload));
        if (same)
            return;
    }
}

static void TakePiece(State &s, std::string_view piece) {
    if (piece.size() < 13 || static_cast<uint8_t>(piece[0]) >= kBlocks)
        return;
    FetchedBlock &f = s.fetched[static_cast<uint8_t>(piece[0])];
    const uint32_t mission = Word(piece, 1), size = Word(piece, 5), number = Word(piece, 9);
    piece.remove_prefix(13);
    if (!f.wanted || f.done || mission != f.mission || size > kMostPieces * kPieceSize)
        return;
    if (size == 0) {
        f.data = number == 1 ? f.own : std::string();
        f.done = true;
        return;
    }
    if (f.pieces.empty()) {
        f.data.assign(size, '\0');
        f.pieces.assign((size + kPieceSize - 1) / kPieceSize, false);
    }
    const size_t at = size_t(number) * kPieceSize;
    if (f.data.size() != size || number >= f.pieces.size() || piece.size() != std::min(kPieceSize, size - at) || f.pieces[number])
        return;
    std::copy(piece.begin(), piece.end(), f.data.begin() + static_cast<std::ptrdiff_t>(at));
    f.pieces[number] = true;
    // The first of all, or the last one that was asked for: on with the next ones.
    const auto first = std::find(f.pieces.begin(), f.pieces.end(), false);
    f.done = first == f.pieces.end();
    if (number == 0 || (number + 1) % kMostWanted == 1)
        f.next = {};
}

// From the machine itself, at the end of its own way
static void Handle(State &s, std::string_view bytes, uint32_t ip, uint16_t port, const std::shared_ptr<Link> &link) {
    if (bytes.size() < kHeader || !bytes.starts_with(kMagic))
        return;
    const uint8_t kind = static_cast<uint8_t>(bytes[4]);
    const Address from = Word(bytes, 5), to = Word(bytes, 9);
    const uint32_t machine = MachineOf(from);
    const std::string_view payload = bytes.substr(kHeader);
    if (!machine || machine == s.machine)
        return;
    s.statistics.received++;

    auto way = std::find_if(s.peers.begin(), s.peers.end(), [&](const Peer &p) {
        return link ? p.link == link : !p.link && p.ip == ip && p.port == port;
    });
    if (s.radio && s.hosting && way != s.peers.end() && way->machine != machine && !FindPeer(s, machine)) {
        // Every session of a machine has a port of its own, but a station of the radio's always the same: a number that
        // nobody had yet is its next session, and the one before is over.
        way->lost = true;
        way->ip = 0;
        way->port = 0;
        way = s.peers.end();
    }
    if (s.hosting) {
        // A number belongs to the way it first came from.
        if (way == s.peers.end()) {
            if (link || FindPeer(s, machine))
                return;
            if (s.peers.size() >= 64) {
                // Somebody who only searched
                const auto old = std::find_if(s.peers.begin(), s.peers.end(), [](const Peer &p) { return !p.admitted && !p.link; });
                if (old == s.peers.end())
                    return;
                s.peers.erase(old);
            }
            Peer peer;
            peer.machine = machine;
            peer.ip = ip;
            peer.port = port;
            s.peers.push_back(peer);
        } else if (way->machine != machine) {
            // A link's first packet says who is at its end. A port comes back too: every search has a new one, and by chance it is
            // one that somebody had before. As long as he isn't in the game that is his next session.
            if (FindPeer(s, machine) || (way->machine && (link || way->admitted)))
                return;
            way->machine = machine;
            way->loadingUntil = {};
        }
    } else if (kind == kKindAnswer) {
        if (!FindPeer(s, machine) && !link) {
            Peer peer;
            peer.machine = machine;
            peer.ip = ip;
            peer.port = port;
            s.peers.push_back(peer);
        }
    } else if (way == s.peers.end()) {
        return;
    } else if (way->machine == 0) {
        way->machine = machine;
        s.host = machine;
    }

    switch (kind) {
    case kKindQuestion:
        if (s.hosting)
            Queue(s.questions, payload, from);
        return;
    case kKindAnswer:
        Queue(s.answers, payload, from);
        return;
    case kKindAlive:
    case kKindLoading:
        if (Peer *peer = FindPeer(s, machine))
            peer->loadingUntil = kind == kKindLoading ? Clock::now() + 5s : Clock::time_point{};
        return;
    case kKindWanted:
        if (Peer *peer = FindPeer(s, machine); peer && s.hosting)
            SendPieces(s, *peer, payload);
        return;
    case kKindPiece:
        if (!s.hosting && machine == s.host)
            TakePiece(s, payload);
        return;
    default:
        break;
    }
    if (kind >= kChannels)
        return;
    const bool everyone = to == kEveryone;
    if (everyone || MachineOf(to) == s.machine)
        Queue(s.channels[kind], payload, from);
    if (!s.hosting || (!everyone && MachineOf(to) == s.machine))
        return;
    const Peer *sender = FindPeer(s, machine);
    if (!sender || !sender->admitted)
        return;
    for (Peer &peer : s.peers) {
        if (peer.machine == machine || !peer.admitted || (!everyone && peer.machine != MachineOf(to)))
            continue;
        Write(s, peer, std::string(bytes));
        s.statistics.forwarded++;
    }
}

static void SetMatching(State &s, Matching matching) {
    if (!s.radio || s.matching == matching)
        return;
    s.matching = Matching::Silent;
    s.hosts.clear();
    s.question.clear();
    s.radio->stop();
    if (matching == Matching::Silent)
        return;
    try {
        s.radio->start(matching == Matching::SayingHello, matching == Matching::SayingHello ? kHello : std::string_view{});
        s.matching = matching;
    } catch (const std::runtime_error &) {
        // The next search or the next game tries it again
    }
}

static void ListenForHosts(State &s) {
    if (s.matching == Matching::Silent)
        return;
    const auto now = Clock::now();
    for (const fsw::adhoc::Notice &notice : s.radio->poll()) {
        if (notice.type != fsw::adhoc::Event::Hello || notice.opt != kHello)
            continue;
        const bool isNew = !s.hosts.contains(notice.from.ip);
        s.hosts[notice.from.ip] = now;
        if (isNew && s.socket && !s.question.empty())
            s.socket->Send(notice.from.ip, RadioPort::kPort, s.question);
    }
    std::erase_if(s.hosts, [&](const auto &host) { return now - host.second > kHostForgotten; });
}

static void Run(std::stop_token stop) {
    State &s = Get();
    while (!stop.stop_requested()) {
        {
            std::lock_guard lock(s.mutex);
            ListenForHosts(s);
            std::string bytes;
            uint32_t ip;
            uint16_t port;
            for (int i = 0; i < 256 && s.socket && s.socket->Receive(bytes, ip, port); i++)
                Handle(s, bytes, ip, port, nullptr);
            for (int i = 0; i < 64 && s.search && s.search->Receive(bytes, ip, port); i++)
                Handle(s, bytes, ip, port, nullptr);
            for (size_t p = 0; p < s.peers.size(); p++) {
                const std::shared_ptr<Link> link = s.peers[p].link;
                if (!link || s.peers[p].lost)
                    continue;
                try {
                    for (int i = 0; i < 256 && link->Read(bytes); i++)
                        Handle(s, bytes, 0, 0, link);
                } catch (const std::runtime_error &) {
                    s.peers[p].lost = true;
                }
            }
            const auto now = Clock::now();
            if (now >= s.nextAlive) {
                s.nextAlive = now + 500ms;
                for (Peer &peer : s.peers)
                    if (s.hosting ? peer.admitted : peer.link || peer.machine == s.host)
                        Write(s, peer, Frame(s.loading ? kKindLoading : kKindAlive, Self(), kEveryone, {}));
            }
            if (now >= s.nextLingering && !s.lingering.empty()) {
                s.nextLingering = now + 120ms;
                std::erase_if(s.lingering, [&](const Lingering &l) { return now >= l.until; });
                for (const Lingering &l : s.lingering)
                    SendFrame(s, l.to, l.frame);
            }
            if (!s.hosting && s.host)
                AskForPieces(s);
            SendDelayed(s);
        }
        // Links have no descriptor of their own to wait for; a turn is 330 ms long.
        std::this_thread::sleep_for(2ms);
    }
}

Address Self(int player) {
    return Get().machine << 8 | static_cast<uint32_t>(player & 0xff);
}

bool Open() {
    State &s = Get();
    if (s.open)
        return true;
    {
        std::lock_guard lock(s.mutex);
        do
            s.machine = s.random() & 0xffffff;
        while (s.machine == 0 || s.machine == 0xffffff);
        try {
            if (s.radio) {
                SetMatching(s, Matching::Listening);  // first: without virtual ports (Vita3K) the game's port moves out of its way
                s.socket = std::make_unique<RadioPort>(s.radio->port());
            } else {
                s.socket = std::make_unique<Udp>(0, false);
            }
        } catch (const std::runtime_error &) {
            // Without a network a session with WarriorSpy's links, or none at all, is still possible.
        }
        s.open = true;
    }
    s.thread = std::jthread(Run);
    return true;
}

void Close() {
    State &s = Get();
    if (!s.open)
        return;
    Announce(false);
    // What was just sent (goodbyes) still leaves; the thread needs no more than its next round for it.
    if (s.thread.joinable()) {
        s.thread.request_stop();
        s.thread.join();
    }
    std::lock_guard lock(s.mutex);
    for (Delayed &d : s.delayed)
        d.due = {};
    SendDelayed(s);
    SetMatching(s, Matching::Silent);
    s.socket.reset();
    s.peers.clear();
    for (auto &channel : s.channels)
        channel.clear();
    s.questions.clear();
    s.answers.clear();
    s.lingering.clear();
    for (OfferedBlock &offered : s.offered)
        offered = {};
    for (FetchedBlock &fetched : s.fetched)
        fetched = {};
    s.host = 0;
    s.hosting = s.loading = s.open = false;
}

bool IsOpen() {
    return Get().open;
}

void SetRadio(std::shared_ptr<fsw::adhoc::Radio> radio) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    SetMatching(s, Matching::Silent);
    s.radio = std::move(radio);
}

bool Search(std::string_view question) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (!s.socket)
        return false;
    const std::string frame = Frame(kKindQuestion, Self(), kEveryone, question);
    if (s.radio) {
        SetMatching(s, Matching::Listening);
        s.question = frame;
        for (const auto &[ip, heard] : s.hosts)
            s.socket->Send(ip, RadioPort::kPort, frame);
        return true;
    }
    if (s.loopback) {
        s.socket->Send(0x7fffffff, s.searchPort, frame);
        return true;
    }
    for (const uint32_t ip : fsw::lan::BroadcastAddresses())
        s.socket->Send(ip, kSearchPort, frame);
    return true;
}

bool ReceiveAnswer(std::string &answer, Address &host) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (s.answers.empty())
        return false;
    answer = std::move(s.answers.front().payload);
    host = s.answers.front().from;
    s.answers.pop_front();
    return true;
}

void Announce(bool on) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (s.radio) {  // the questions come to the game's own port
        if (on || s.matching == Matching::SayingHello)
            SetMatching(s, on ? Matching::SayingHello : Matching::Silent);
        return;
    }
    if (on == (s.search != nullptr))
        return;
    if (on) {
        try {
            s.search = std::make_unique<Udp>(s.searchPort, true);
        } catch (const std::runtime_error &) {
            return;
        }
    } else {
        s.search.reset();
    }
    if (fsw::lan::holdBroadcasts)
        fsw::lan::holdBroadcasts(on);
}

bool ReceiveQuestion(std::string &question, Address &from) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (s.questions.empty())
        return false;
    question = std::move(s.questions.front().payload);
    from = s.questions.front().from;
    s.questions.pop_front();
    return true;
}

void Answer(Address to, std::string_view answer) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (Peer *peer = FindPeer(s, MachineOf(to)))
        Write(s, *peer, Frame(kKindAnswer, Self(), to, answer));
}

void SetHosting(bool on) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    s.hosting = on;
}

void Admit(Address guest) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (Peer *peer = FindPeer(s, MachineOf(guest)))
        peer->admitted = true;
}

void SetHost(Address host) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    s.host = MachineOf(host);
    if (s.host)
        SetMatching(s, Matching::Silent);  // found
}

void AddLink(std::unique_ptr<Link> link, uint32_t machine) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (machine)
        std::erase_if(s.peers, [&](const Peer &p) { return p.machine == machine; });
    if (machine && !s.hosting)
        s.host = machine;
    Peer peer;
    peer.machine = machine;
    peer.link = std::move(link);
    s.peers.push_back(std::move(peer));
}

bool HasLink() {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    return std::any_of(s.peers.begin(), s.peers.end(), [](const Peer &p) { return p.link && !p.lost; });
}

void Drop(Address machine) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    // Its way stays known until the session closes: the goodbye to it may still have to be repeated.
    if (Peer *peer = FindPeer(s, MachineOf(machine)))
        peer->admitted = false;
}

bool Send(Channel channel, Address from, Address to, std::string_view payload) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    return s.open && payload.size() <= kMaxPayload && SendFrame(s, to, Frame(static_cast<uint8_t>(channel), from, to, payload));
}

void Linger(Channel channel, Address from, Address to, std::string_view payload) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (s.open && payload.size() <= kMaxPayload)
        s.lingering.push_back({Clock::now() + 5s, to, Frame(static_cast<uint8_t>(channel), from, to, payload)});
}

void Offer(Block block, uint32_t mission, std::string data) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    const uint32_t crc = CalcCRC(data.data(), static_cast<unsigned int>(data.size()));
    s.offered[static_cast<int>(block)] = {mission, crc, std::move(data)};
}

void Fetch(Block block, uint32_t mission, std::string own) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    FetchedBlock &f = s.fetched[static_cast<int>(block)];
    f = {};
    f.mission = mission;
    f.wanted = true;
    // Without one of its own nothing is the same: another number than the CRC of nothing (0) then.
    f.crc = own.empty() ? 0xffffffff : CalcCRC(own.data(), static_cast<unsigned int>(own.size()));
    f.own = std::move(own);
}

bool Fetched(Block block, uint32_t mission, std::string &data) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    const FetchedBlock &f = s.fetched[static_cast<int>(block)];
    if (!f.done || f.mission != mission)
        return false;
    data = f.data;
    return true;
}

void StopLingering() {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    s.lingering.clear();
}

bool Receive(Channel channel, std::string &payload, Address &from) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    auto &queue = s.channels[static_cast<int>(channel)];
    if (queue.empty())
        return false;
    payload = std::move(queue.front().payload);
    from = queue.front().from;
    queue.pop_front();
    return true;
}

bool IsLost(Address machine) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    const Peer *peer = FindPeer(s, s.hosting ? MachineOf(machine) : s.host);
    return peer && peer->lost;
}

void SetLoading(bool loading) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    s.loading = loading;
    s.nextAlive = {};
}

bool IsLoading(Address machine) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    if (MachineOf(machine) == s.machine)
        return s.loading;
    const Peer *peer = FindPeer(s, MachineOf(machine));
    return peer && Clock::now() < peer->loadingUntil;
}

void SetConditions(const Conditions &conditions) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    s.conditions = conditions;
}

bool ParseConditions(std::string_view text, Conditions &conditions) {
    while (!text.empty()) {
        const std::string_view item = text.substr(0, text.find(','));
        text.remove_prefix(std::min(item.size() + 1, text.size()));
        const size_t equal = item.find('=');
        if (equal == item.npos)
            return false;
        const std::string_view name = item.substr(0, equal), digits = item.substr(equal + 1);
        int value = 0;
        if (std::from_chars(digits.data(), digits.data() + digits.size(), value).ec != std::errc{} || value < 0)
            return false;
        if (name == "delay")
            conditions.delay = value;
        else if (name == "jitter")
            conditions.jitter = value;
        else if (name == "loss")
            conditions.loss = static_cast<float>(value);
        else if (name == "reorder")
            conditions.reorder = static_cast<float>(value);
        else
            return false;
    }
    return true;
}

void SetTestPort(uint16_t searchPort) {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    s.loopback = true;
    s.searchPort = searchPort;
}

Statistics GetStatistics() {
    State &s = Get();
    std::lock_guard lock(s.mutex);
    return s.statistics;
}

}  // namespace fswth::wire

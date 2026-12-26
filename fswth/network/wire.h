#pragma once
// The way of the packets between the machines of a session, below the original's sockets (CNetSocket). On the console
// that was the system link or Xbox Live's secure addresses; here it is UDP on the local network, or a path that
// WarriorSpy negotiated (direct or its relay), or the ad hoc network of the handhelds near by.
// Every guest is connected to the host only, and the host passes on what the guests send each other: players at home
// often cannot reach each other directly, but all of them reached the host to join. A thread of its own does that, so a
// machine that is loading a level still passes packets on and still answers.
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace fsw::adhoc {
class Radio;
}

namespace fswth::wire {

// Stands where the original has an IP address: a player's place at a machine (the machine's number << 8 | the index of
// the player there). Handshakes go to a machine and carry its first player's address.
using Address = uint32_t;
inline constexpr Address kEveryone = 0xffffffff;
constexpr uint32_t MachineOf(Address address) { return address >> 8; }
constexpr Address FirstAt(Address address) { return address & ~0xffu; }

enum class Channel : uint8_t { Commands, Handshake, Voice };
inline constexpr int kChannels = 3;
inline constexpr size_t kMaxPayload = 1360;

// A path to one other machine that somebody else opened (WarriorSpy)
class Link {
public:
    virtual ~Link() = default;
    virtual bool Read(std::string &datagram) = 0;  // false: nothing there. Throws std::runtime_error when it is gone
    virtual void Write(std::string_view datagram) = 0;
};

// This machine's address; a new one for every session
Address Self(int player = 0);
bool Open();
void Close();
bool IsOpen();

// The stations of an ad hoc network stand where the local network does, from the next Open until this is null again.
// The radio is open; hosts say hello there, and a search asks every one of them.
void SetRadio(std::shared_ptr<fsw::adhoc::Radio> radio);

// The local network: a search goes to every machine of it, the hosts among them answer the one who asked.
bool Search(std::string_view question);
bool ReceiveAnswer(std::string &answer, Address &host);
void Announce(bool on);  // the host listens for searches
bool ReceiveQuestion(std::string &question, Address &from);
void Answer(Address to, std::string_view answer);

// As host: a guest whose packets are passed on from now on. As guest: the way to the host.
void SetHosting(bool on);
void Admit(Address guest);
void SetHost(Address host);
// The machine at its end, if it is known: otherwise its first packet says it. For a guest it is the host.
void AddLink(std::unique_ptr<Link> link, uint32_t machine = 0);
bool HasLink();
void Drop(Address machine);

bool Send(Channel channel, Address from, Address to, std::string_view payload);
bool Receive(Channel channel, std::string &payload, Address &from);

// Data of the host's that every guest needs before a mission begins: guests ask for the pieces they miss until they have
// all, and the threads do that among themselves, whatever the two games are busy with.
enum class Block : uint8_t { Save, Speech };
inline constexpr int kBlocks = 2;
// The host: for the mission with this number (CNetManager::_epoch); it replaces the one before.
void Offer(Block block, uint32_t mission, std::string data);
// A guest. `own`: what this machine has itself; the host sends nothing if his is the same.
void Fetch(Block block, uint32_t mission, std::string own = {});
bool Fetched(Block block, uint32_t mission, std::string &data);  // false: not all there yet

// Repeats a packet for some seconds from now on, whatever the game does: the last words before a level is loaded, when
// nobody else could answer that one of them was lost.
void Linger(Channel channel, Address from, Address to, std::string_view payload);
void StopLingering();

// The way to a machine is gone for good (not: it has been quiet for a while)
bool IsLost(Address machine);
// A machine that loads a level says so itself; it cannot answer anything else in that time.
void SetLoading(bool loading);
bool IsLoading(Address machine);

// Tests: what the network does to every packet that leaves this machine
struct Conditions {
    int delay = 0, jitter = 0;       // ms, one way
    float loss = 0, reorder = 0;     // percent
};
void SetConditions(const Conditions &conditions);
bool ParseConditions(std::string_view text, Conditions &conditions);  // "delay=50,jitter=10,loss=2,reorder=5"
// Tests: searches stay on this machine and use another port, so that two tests at a time don't find each other's games
void SetTestPort(uint16_t searchPort);

struct Statistics {
    uint64_t sent = 0, received = 0, forwarded = 0, bytesSent = 0, dropped = 0;
};
Statistics GetStatistics();

}  // namespace fswth::wire

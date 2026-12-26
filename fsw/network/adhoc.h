#pragma once
// Ad hoc co-op: two nearby handhelds without a server or an internet
// connection. Matching finds and joins a host, a datagram port between the
// two carries the same co-op session as WarriorSpy (handshake, turns, sync
// hash, save-point transfer, trade, voice).
#include "network/adhoc_radio.h"
#include "network/lobby.h"

#include <map>

namespace fsw::adhoc {
// The hello a host advertises and a client's join request.
struct Hello {
    std::string nick, map;
    int players = 1;
    std::string encode() const;
    static std::optional<Hello> decode(std::string_view data);
};

// The co-op menus' service over a Radio: hosts by nickname, join requests,
// ready flags and chat in the room, then the datagram link.
class Lobby final : public coop::Lobby {
public:
    explicit Lobby(std::unique_ptr<Radio> radio);
    ~Lobby() override;
    void login(const std::string& nick, const std::string& password, bool appearOnline = true) override;
    void logout() override;
    std::vector<coop::Game> list() override;
    void hostGame(const std::string& map, const std::string& password = {}) override;
    void join(const coop::Game& game, const std::string& password = {}) override;
    void kick(const std::string& player) override;
    bool inRoom() const override { return room; }
    void setReady(bool value) override;
    bool ready(const std::string& nick) const override;
    bool allReady() const override;
    std::unique_ptr<warriorspy::Socket> negotiate() override;
    void leave() override;
    std::string chatChannel() const override { return room ? "#adhoc" : std::string(); }
    void say(const std::string& message) override;
    std::vector<coop::Message> poll() override;
    const std::vector<std::string>& players() const override { return roster; }
    const std::string& nickname() const override { return nick; }
    bool hosting() const { return mode == Mode::Host; }

    // Timings (tests shorten them).
    std::chrono::milliseconds listenFor{1500}, refreshFor{1100}, hostsExpire{2500}, joinTimeout{8000},
                              linkTimeout{10000};
private:
    enum class Mode { Idle, Browse, Host, Guest };
    struct Seen {
        Hello hello;
        Clock::time_point last;
    };
    void handle(const Notice& notice, std::vector<coop::Message>& messages);
    void browse();
    void dropPartner();
    void reset();
    std::unique_ptr<Radio> radio;
    Address self;
    std::string nick;
    bool connected = false, room = false, kicked = false;
    Mode mode = Mode::Idle;
    Clock::time_point browsing;
    std::map<Address, Seen> hosts;
    std::optional<Address> partner, pending;
    std::string partnerNick, pendingNick, map;
    bool localReady = false, partnerReady = false;
    std::vector<std::string> roster;
};
}

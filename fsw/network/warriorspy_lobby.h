#pragma once
#include "network/lobby.h"
#include "network/peer.h"

namespace fsw::warriorspy {
// The co-op menus' service over a WarriorSpy account (network/peer.h).
class PeerLobby : public coop::Lobby {
public:
    PeerLobby(std::string key, std::string address, std::string game = std::string(title))
        : peer(std::move(key), std::move(address), std::move(game)) {}
    int createAccount(const std::string& nick, const std::string& password) override {
        return peer.createAccount(nick, password);
    }
    void login(const std::string& nick, const std::string& password, bool appearOnline) override {
        peer.login(nick, password, appearOnline);
    }
    void loginWithKey(const std::string& key, bool appearOnline) override { peer.loginWithKey(key, appearOnline); }
    void setPublicChat(bool on) override { peer.setPublicChat(on); }
    int accountId() const override { return peer.hasFriends() ? peer.profile() : 0; }
    bool keepsSignedIn() const override { return peer.keepsSignedIn(); }
    void logout() override { peer.logout(); }
    std::vector<Game> list() override { return peer.list(); }
    void hostGame(const std::string& map, const std::string& password) override { peer.hostGame(map, password); }
    void join(const Game& game, const std::string& password) override { peer.join(game, password); }
    void kick(const std::string& player) override { peer.kick(player); }
    bool inRoom() const override { return peer.inRoom(); }
    void setReady(bool value) override { peer.setReady(value); }
    bool inVR(const std::string& nick) const override { return peer.inVR(nick); }
    bool ready(const std::string& nick) const override { return peer.ready(nick); }
    bool allReady() const override { return peer.allReady(); }
    std::unique_ptr<Socket> negotiate() override { return peer.negotiate(); }
    void leave() override { peer.leave(); }
    std::string chatChannel() const override { return peer.chatChannel(); }
    void say(const std::string& message) override { peer.say(message); }
    std::vector<Message> poll() override { return peer.poll(); }
    void wait(std::chrono::milliseconds limit) override { peer.wait(limit); }
    const std::string& nickname() const override { return peer.nickname(); }
    const std::vector<std::string>& players() const override { return peer.players(); }
    bool hasFriends() const override { return peer.hasFriends(); }
    void friendCommand(const std::string& line) override { peer.friendCommand(line); }
    const std::vector<friends::Entry>* friendsList() const override { return peer.friendsList(); }
    unsigned friendsLists() const override { return peer.friendsLists(); }
    std::vector<friends::Reply> takeFriendReplies() override { return peer.takeFriendReplies(); }
    std::vector<friends::Ticket> takeFriendTickets() override { return peer.takeFriendTickets(); }
    std::string newerVersion() const override { return peer.newerVersion(); }
protected:
    Peer peer;
};
}

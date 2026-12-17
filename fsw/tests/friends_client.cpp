// One WarriorSpy player for the two-client friends test (tools/warriorspy/friendsclients.py runs two of these, each
// with its own HOME, against a local server):
//   friends_client <server> <title key> --known FILE [--create] <nick> <pass>
// Signs in (registers first with --create), then takes commands on stdin, one per line:
//   send <friends command line>    e.g. "FRIEND ADD BOB", "INVITE 2", "ANSWER 1 1"
//   presence <mission> <crc>       PRESENCE (voice off, visible)
//   host <map> <password>          hosts a room
//   join <host> <token>            finds <host>'s game in the list and joins it with the token as the password
//   quit
// and prints what arrives: "list <id>:<name>:<flags hex>:<activity>:<crc> ..." when the friends list changes,
// "reply <op> <status> <id>", "ticket <id> <host> <token>", "hosting", "joined <players...>", "players <...>",
// "error <what>".
#include "network/friends.h"
#include "network/peer.h"
#include "network/warriorspy.h"

#include <chrono>
#include <deque>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace fsw::warriorspy;
using namespace std::chrono_literals;

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.size() < 4) return 1;
    const std::string server = args[0], key = args[1];
    args.erase(args.begin(), args.begin() + 2);
    bool create = false;
    while (!args.empty() && args[0].starts_with("--")) {
        if (args[0] == "--known" && args.size() >= 2) {
            knownServers = args[1];
            args.erase(args.begin(), args.begin() + 2);
        } else if (args[0] == "--create") {
            create = true;
            args.erase(args.begin());
        } else {
            return 1;
        }
    }
    if (args.size() != 2) return 1;
    std::mutex mutex;
    std::deque<std::string> lines;
    bool closed = false;
    std::thread input([&] {
        std::string line;
        while (std::getline(std::cin, line)) {
            std::lock_guard lock(mutex);
            lines.push_back(line);
        }
        std::lock_guard lock(mutex);
        closed = true;
    });
    input.detach();
    try {
        Peer peer(key, server);
        if (create) peer.createAccount(args[0], args[1]);
        peer.login(args[0], args[1]);
        std::cout << "signed-in " << peer.profile() << ' ' << peer.nickname() << std::endl;
        std::vector<fsw::friends::Entry> shown;
        bool shownAny = false;
        size_t players = 0;
        for (;;) {
            std::deque<std::string> todo;
            {
                std::lock_guard lock(mutex);
                todo.swap(lines);
                if (closed && todo.empty()) break;
            }
            bool quit = false;
            for (const auto& line : todo) {
                std::istringstream in(line);
                std::string command;
                in >> command;
                try {
                    if (command == "quit") {
                        quit = true;
                    } else if (command == "send") {
                        std::string rest;
                        std::getline(in >> std::ws, rest);
                        peer.friendCommand(rest);
                    } else if (command == "presence") {
                        int mission = 0;
                        int32_t crc = 0;
                        in >> mission >> crc;
                        peer.friendCommand(fsw::friends::PresenceCommand(mission != 0, crc, false, true));
                    } else if (command == "host") {
                        std::string map, password;
                        in >> map >> password;
                        peer.hostGame(map, password);
                        std::cout << "hosting" << std::endl;
                    } else if (command == "join") {
                        std::string host, token;
                        in >> host >> token;
                        bool found = false;
                        for (const auto& game : peer.list())
                            if (game.name == host) {
                                found = true;
                                peer.join(game, token);
                                std::cout << "joined";
                                for (const auto& name : peer.players()) std::cout << ' ' << name;
                                std::cout << std::endl;
                                break;
                            }
                        if (!found) std::cout << "error not-listed" << std::endl;
                    }
                } catch (const std::exception& error) {
                    std::cout << "error " << error.what() << std::endl;
                }
            }
            if (quit) break;
            peer.poll();
            if (const auto* list = peer.friendsList(); list && (!shownAny || *list != shown)) {
                shown = *list;
                shownAny = true;
                std::cout << "list";
                for (const auto& e : shown)
                    std::cout << ' ' << e.id << ':' << e.name << ':' << std::hex << e.flags << std::dec << ':'
                              << int(e.activity) << ':' << e.mission;
                std::cout << std::endl;
            }
            for (const auto& r : peer.takeFriendReplies())
                std::cout << "reply " << r.op << ' ' << int(r.status) << ' ' << r.id << std::endl;
            for (const auto& t : peer.takeFriendTickets())
                std::cout << "ticket " << t.id << ' ' << t.host << ' ' << t.token << std::endl;
            if (peer.players().size() != players) {
                players = peer.players().size();
                std::cout << "players";
                for (const auto& name : peer.players()) std::cout << ' ' << name;
                std::cout << std::endl;
            }
            std::this_thread::sleep_for(20ms);
        }
        peer.logout();
        return 0;
    } catch (const std::exception& error) {
        std::cout << "error " << error.what() << std::endl;
        return 2;
    }
}

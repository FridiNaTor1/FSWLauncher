// The game client's side of the WarriorSpy account checks (driven by
// tools/warriorspy/accounttest.py, which also runs the website flows):
//   account_tests <server> <title key> [--key HEX] [--known FILE] [--version V] <command> ...
//   (--version: the game version the client sends, instead of this build's; "login" then also prints
//   "newer V" when the server names a newer release; an update-required refusal prints its port text key)
//   create NICK PASS             register through the encrypted channel
//   login NICK PASS              sign in (account channel ticket + Peer)
//   host NICK PASS               sign in, host a game, wait for a guest
//   join NICK PASS HOSTNAME      sign in, find HOSTNAME's game in the list, join
//   news                         the news ticker's text, once ("news <text>")
//   watch SECONDS TEXT           a news feed refreshing every 500 ms while shown, until it reads TEXT
//   restart SECONDS              a news feed until it shows an announced restart ("restart N", N seconds left)
//   release SECONDS              a news feed until it names a newer release with the time until this version is refused
//                                ("newest V update N", N seconds left)
//   late NICK PASS HOSTNAME SECONDS   sign in and stay; after SECONDS host, and join HOSTNAME's game: what becomes of it
#include "network/account.h"
#include "network/news.h"
#include "network/peer.h"
#include "network/socket.h"
#include "network/warriorspy.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace fsw::warriorspy;
using namespace std::chrono_literals;

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.size() < 3) return 1;
    const std::string server = args[0], key = args[1];
    args.erase(args.begin(), args.begin() + 2);
    while (args.size() >= 2 && args[0].starts_with("--")) {
        if (args[0] == "--key") serverKey = args[1];
        else if (args[0] == "--known") knownServers = args[1];
        else if (args[0] == "--version") clientVersionOverride = args[1];
        else return 1;
        args.erase(args.begin(), args.begin() + 2);
    }
    if (args.empty()) return 1;
    const auto& command = args[0];
    try {
        Peer peer(key, server);
        if (command == "create" && args.size() == 3) {
            const int id = peer.createAccount(args[1], args[2]);
            std::cout << "id " << id << std::endl;
        } else if (command == "login" && args.size() == 3) {
            peer.login(args[1], args[2]);
            std::cout << "id " << peer.profile() << " nick " << peer.nickname()
                      << (peer.newerVersion().empty() ? "" : " newer " + peer.newerVersion()) << std::endl;
        } else if (command == "host" && args.size() == 3) {
            peer.login(args[1], args[2]);
            peer.hostGame("-123,0,1,0,example");
            std::cout << "hosting as " << peer.nickname() << std::endl;
            const auto deadline = std::chrono::steady_clock::now() + 20s;
            while (peer.players().size() < 2) {
                if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("no guest joined");
                peer.poll();
                std::this_thread::sleep_for(20ms);
            }
            std::cout << "players";
            for (const auto& name : peer.players()) std::cout << ' ' << name;
            std::cout << std::endl;
        } else if (command == "join" && args.size() == 4) {
            peer.login(args[1], args[2]);
            const auto deadline = std::chrono::steady_clock::now() + 15s;
            for (;;) {
                Game found;
                bool seen = false;
                for (const auto& game : peer.list())
                    if (game.name == args[3]) found = game, seen = true;
                if (seen) {
                    std::cout << "listed " << found.name << std::endl;
                    peer.join(found);
                    break;
                }
                if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("game not listed");
                std::this_thread::sleep_for(200ms);
            }
            std::cout << "players";
            for (const auto& name : peer.players()) std::cout << ' ' << name;
            std::cout << std::endl;
            std::this_thread::sleep_for(1500ms);  // stay until the host has seen the guest
        } else if (command == "news" && args.size() == 1) {
            const auto news = newsRequest(addressText(resolveAddress(server, 0)), server, title);
            std::cout << (news ? "news " + news->text : std::string("no news")) << std::endl;
            if (news && news->restartSeconds >= 0) std::cout << "restart " << news->restartSeconds << std::endl;
            if (news && !news->newest.empty()) std::cout << "newest " << news->newest << " update " << news->updateSeconds << std::endl;
            return 0;
        } else if (command == "watch" && args.size() == 3) {
            NewsFeed feed(server, 500ms);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(std::stoi(args[1]));
            while (feed.text() != args[2]) {
                if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("still " + feed.text());
                feed.shown();
                std::this_thread::sleep_for(50ms);
            }
            std::cout << "news " << feed.text() << " after " << feed.answers() << " answers" << std::endl;
            return 0;
        } else if (command == "restart" && args.size() == 2) {
            NewsFeed feed(server, 500ms);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(std::stoi(args[1]));
            while (!feed.restartSeconds()) {
                if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("no restart announced");
                feed.shown();
                std::this_thread::sleep_for(50ms);
            }
            std::cout << "restart " << *feed.restartSeconds() << std::endl;
            return 0;
        } else if (command == "release" && args.size() == 2) {
            NewsFeed feed(server, 500ms);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(std::stoi(args[1]));
            for (;;) {
                const auto release = AnnouncedRelease();
                if (release && release->seconds) {
                    std::cout << "newest " << release->version << " update " << *release->seconds << std::endl;
                    return 0;
                }
                if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("no release announced");
                feed.shown();
                std::this_thread::sleep_for(50ms);
            }
        } else if (command == "late" && args.size() == 5) {
            peer.login(args[1], args[2]);
            const auto games = peer.list();
            const auto found = std::find_if(games.begin(), games.end(), [&](const Game& game) { return game.name == args[3]; });
            if (found == games.end()) throw std::runtime_error("game not listed");
            const Game game = *found;
            std::this_thread::sleep_for(std::chrono::seconds(std::stoi(args[4])));
            const auto refused = [&](const char* what, auto&& ask) {
                try {
                    ask();
                    std::cout << what << " accepted" << std::endl;
                } catch (const fsw::coop::SignInRefused& why) {
                    std::cout << what << ' ' << why.what() << std::endl;
                }
            };
            refused("host", [&] { peer.hostGame("-123,0,1,0,example"); });
            refused("join", [&] { peer.join(game); });
            const auto release = AnnouncedRelease();
            std::cout << "newest " << (release ? release->version : "") << " refusals " << Refusals() << " still " << peer.nickname()
                      << std::endl;
        } else {
            return 1;
        }
        peer.logout();
        return 0;
    } catch (const std::exception& error) {
        std::cout << "error: " << error.what() << std::endl;
        return 2;
    }
}

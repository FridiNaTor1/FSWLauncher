// The accounts a device remembers and the sign-in that goes by itself (network/account_store.h, network/sign_in.h).
//   sign_in_tests WORKDIR                          the store's file and the sign-in's steps on a made-up service
//   sign_in_tests client SERVER ACCOUNTS VERSION   one device for tools/warriorspy/devicetest.py: commands on the
//     standard input (signin NICK PASS, create NICK PASS, choose NAME, signout, remove NAME, automatic 0|1, list,
//     hurry, quit), one line for each new state on the standard output
#include "network/account.h"
#include "network/account_store.h"
#include "network/sign_in.h"
#include "network/socket.h"
#include "network/warriorspy.h"
#include "platform/whole_file.h"

#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

using namespace fsw;
using namespace fsw::warriorspy;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {
int failures = 0;
#define TCHECK(x) \
    do { \
        if (!(x)) std::cout << "FAIL " << __FILE__ << ':' << __LINE__ << ": " #x "\n", ++failures; \
    } while (0)

std::string key(char c) { return std::string(32, c); }
std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void storeTests(const fs::path& work) {
    const auto file = work / "store" / accountsFile;
    AccountStore store;
    // Nothing is remembered before the file is known.
    store.signedIn("a.example", 1, "Alpha", key('a'));
    TCHECK(!store.active() && store.list("a.example").empty() && !store.automaticAccount("a.example"));
    store.open(file);
    TCHECK(store.active() && store.automatic() && store.list("a.example").empty() && !fs::exists(file));

    store.signedIn("A.example", 1, "Alpha", key('a'));
    store.signedIn("a.example", 2, "Bravo", key('b'));
    store.signedIn("b.example", 1, "Other", key('c'));
#ifndef _WIN32
    struct stat info{};
    TCHECK(::stat(file.c_str(), &info) == 0 && (info.st_mode & 0777) == 0600);
#endif
    TCHECK(!fs::exists(file.string() + ".tmp"));
    {
        AccountStore again;
        again.open(file);
        const auto list = again.list("a.example");
        TCHECK(list.size() == 2 && list[0].nick == "Bravo" && list[1].nick == "Alpha" && list[1].key == key('a'));
        TCHECK(again.automaticAccount("a.example")->id == 2 && again.automaticAccount("b.example")->nick == "Other");
        TCHECK(!again.automaticAccount("c.example"));
    }
    // Another sign-in: on top, under its present name, with the key it has.
    store.signedIn("a.example", 1, "ALPHA");
    TCHECK(store.list("a.example")[0].nick == "ALPHA" && store.list("a.example")[0].key == key('a'));
    TCHECK(store.takeReturns("a.example").empty());
    // A new key replaces the old one, which goes back to its own server.
    store.signedIn("a.example", 1, "Alpha", key('d'));
    TCHECK(store.takeReturns("b.example").empty());
    TCHECK(store.takeReturns("a.example") == std::vector<std::string>{key('a')} && store.takeReturns("a.example").empty());

    store.signedOut("a.example", 1);
    TCHECK(!store.automaticAccount("a.example") && store.find("a.example", 1)->key == key('d'));
    store.signedIn("a.example", 1, "Alpha");
    TCHECK(store.automaticAccount("a.example")->id == 1);
    store.setAutomatic(false);
    TCHECK(!store.automaticAccount("a.example"));
    {
        AccountStore again;
        again.open(file);
        TCHECK(!again.automatic());
    }
    store.setAutomatic(true);
    store.keyEnded("a.example", key('d'));
    TCHECK(!store.automaticAccount("a.example") && store.find("a.example", 1)->key.empty());
    TCHECK(store.automaticAccount("b.example"));
    store.keyEnded("a.example", "");
    TCHECK(store.find("a.example", 2)->key == key('b'));
    store.remove("a.example", 2);
    TCHECK(!store.find("a.example", 2) && store.takeReturns("a.example") == std::vector<std::string>{key('b')});

    // One more than fits: the one unused for the longest time goes, and its key goes back.
    for (int i = 10; i < 10 + int(AccountStore::most); ++i)
        store.signedIn("c.example", i, "N" + std::to_string(i), key(char('a' + i)));
    store.signedIn("c.example", 99, "Last", key('z'));
    TCHECK(store.list("c.example").size() == AccountStore::most && !store.find("c.example", 10));
    TCHECK(store.takeReturns("c.example") == std::vector<std::string>{key(char('a' + 10))});
    TCHECK(store.list("b.example").size() == 1);

    // Damaged lines and unknown files.
    const auto damaged = work / "store" / "damaged.txt";
    std::ofstream(damaged) << "warriorspy-accounts 1\nautomatic 1\naccount a.example 5 in Good " << std::string(64, '4')
                           << "\naccount a.example x in Bad -\naccount a.example 6 in Short 1234\n"
                              "account a.example 7 maybe Bad -\naccount a.example 8 in\nrubbish\n"
                              "account a.example 9 out NoKey -\n";
    AccountStore mended;
    mended.open(damaged);
    TCHECK(mended.list("a.example").size() == 2 && mended.automaticAccount("a.example")->id == 5);
    std::ofstream(damaged, std::ios::trunc) << "something else\naccount a.example 5 in Good " << std::string(64, '4') << "\n";
    mended.open(damaged);
    TCHECK(mended.list("a.example").empty());
    // A folder that cannot be written: the game goes on without remembering.
    std::ofstream(work / "plain") << "x";
    AccountStore nowhere;
    nowhere.open(work / "plain" / accountsFile);
    nowhere.signedIn("a.example", 1, "Alpha", key('a'));
    TCHECK(nowhere.list("a.example").size() == 1);
}

// A file that is there, but can't be read for a while: without the permission, or (for root and Windows too) with a
// folder in its place. Nothing is lost and nothing is written; what changed in the meantime follows.
void unreadableTests(const fs::path& work, bool folder) {
    const auto file = work / "store" / (folder ? "away.txt" : "locked.txt"), aside = work / "store" / "aside";
    const auto take = [&] {
        if (folder) fs::rename(file, aside), fs::create_directory(file);
        else fs::permissions(file, fs::perms::owner_write);
    };
    const auto giveBack = [&] {
        if (folder) fs::remove(file), fs::rename(aside, file);
        else fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
    };
    const auto names = [](const AccountStore& store) {
        std::string out;
        for (const auto& a : store.list("a.example")) out += a.nick + ' ';
        return out;
    };
    std::string text = "before";
    TCHECK(readWholeFile(file, text) == FileRead::Missing && text.empty());
    AccountStore store;
    store.open(file);
    store.signedIn("a.example", 1, "Alpha", key('a'));
    store.signedIn("a.example", 2, "Bravo", key('b'));
    TCHECK(store.reachable());
    const auto before = readFile(file);
    TCHECK(readWholeFile(file, text) == FileRead::Whole && text == before && !before.empty());

    take();
    TCHECK(readWholeFile(file, text) == FileRead::Failed && text.empty());
    store.signedIn("a.example", 3, "Charlie", key('c'));
    TCHECK(!store.reachable() && names(store) == "Charlie Bravo Alpha ");
    store.signedIn("a.example", 2, "Bravo", key('n'));
    store.remove("a.example", 1);
    TCHECK(names(store) == "Bravo Charlie " && store.find("a.example", 2)->key == key('n'));
    TCHECK(store.takeReturns("a.example").empty());  // the file still signs in with them
    // A game that starts in the meantime.
    AccountStore later;
    later.open(file);
    TCHECK(later.active() && !later.reachable() && names(later).empty() && !later.automaticAccount("a.example"));
    later.signedIn("a.example", 4, "Delta", key('d'));
    later.again();
    TCHECK(!later.reachable() && names(later) == "Delta ");
    giveBack();
    TCHECK(readFile(file) == before);

    later.again();
    TCHECK(later.reachable() && names(later) == "Delta Bravo Alpha ");
    store.setAutomatic(false);
    TCHECK(store.reachable() && names(store) == "Bravo Charlie Delta " && store.find("a.example", 2)->key == key('n'));
    TCHECK(store.takeReturns("a.example") == (std::vector<std::string>{key('b'), key('a')}));
    AccountStore again;
    again.open(file);
    TCHECK(names(again) == "Bravo Charlie Delta " && !again.automatic() && again.list("a.example")[1].key == key('c'));

    // Readable, but not writable: the same.
    if (folder) return;
    const auto place = file.parent_path();
    fs::permissions(place, fs::perms::owner_read | fs::perms::owner_exec);
    again.remove("a.example", 2);
    TCHECK(!again.reachable() && names(again) == "Charlie Delta " && again.takeReturns("a.example").empty());
    fs::permissions(place, fs::perms::owner_all);
    again.again();
    TCHECK(again.reachable() && again.takeReturns("a.example") == std::vector<std::string>{key('n')});
    store.open(file);
    TCHECK(names(store) == "Charlie Delta ");
}

// A service that answers as the test says.
struct Script {
    enum class Answer { Ok, Away, Denied, Update, InUse, Lose, LoseElsewhere };
    std::mutex mutex;
    Answer answer = Answer::Ok;
    std::atomic<int> tries{0}, logins{0}, logouts{0};
    std::atomic<bool> lose{false}, elsewhere{false}, chat{false};
    std::string nick = "Alpha";
};

struct FakeLobby final : coop::Lobby {
    std::shared_ptr<Script> script;
    bool in = false, keyed = false;
    std::string nick;
    std::vector<std::string> none;
    explicit FakeLobby(std::shared_ptr<Script> s) : script(std::move(s)) {}
    void enter(const std::string& secret, const std::string& name) {
        using Why = coop::SignInRefused::Why;
        logout();
        ++script->tries;
        std::lock_guard lock(script->mutex);
        switch (script->answer) {
        case Script::Answer::Away: throw std::runtime_error("no server");
        case Script::Answer::Denied:
            accountStore().keyEnded(host, secret);
            throw coop::SignInRefused(Why::Denied, "Wrong username or password.");
        case Script::Answer::Update: throw coop::SignInRefused(Why::UpdateRequired, coop::updateRequiredKey);
        case Script::Answer::InUse: throw coop::SignInRefused(Why::InUse, "In use.");
        default: break;
        }
        in = true;
        nick = name.empty() ? script->nick : name;
        ++script->logins;
    }
    int accountId() const override { return in ? nick == "Bravo" ? 2 : 1 : 0; }
    bool keepsSignedIn() const override { return in; }
    void login(const std::string& name, const std::string&, bool) override {
        enter({}, name);
        accountStore().signedIn(host, accountId(), nick, key(char(nick[0])));
    }
    void loginWithKey(const std::string& k, bool) override {
        enter(k, k == key('B') ? "Bravo" : "");
        accountStore().signedIn(host, accountId(), nick);
    }
    void setPublicChat(bool on) override { script->chat = on; }
    void logout() override {
        if (in) ++script->logouts;
        in = false;
    }
    std::vector<coop::Message> poll() override {
        if (script->elsewhere.exchange(false)) throw coop::SignedInElsewhere("Signed in again on this device");
        if (script->lose.exchange(false)) throw std::runtime_error("Connection lost");
        return {};
    }
    bool hasFriends() const override { return in; }
    void friendCommand(const std::string&) override {}
    std::vector<coop::Game> list() override { return {}; }
    void hostGame(const std::string&, const std::string&) override {}
    void join(const coop::Game&, const std::string&) override {}
    void kick(const std::string&) override {}
    bool inRoom() const override { return false; }
    void setReady(bool) override {}
    bool ready(const std::string&) const override { return false; }
    bool allReady() const override { return false; }
    std::unique_ptr<Socket> negotiate() override { return {}; }
    void leave() override {}
    std::string chatChannel() const override { return {}; }
    void say(const std::string&) override {}
    const std::string& nickname() const override { return nick; }
    const std::vector<std::string>& players() const override { return none; }
    void wait(std::chrono::milliseconds) override { std::this_thread::sleep_for(1ms); }
};

using Phase = SignIn::Phase;
const char* name(Phase p) {
    switch (p) {
    case Phase::SignedOut: return "out";
    case Phase::SigningIn: return "signing in";
    case Phase::Online: return "online";
    case Phase::Waiting: return "waiting";
    case Phase::NeedsPassword: return "password";
    case Phase::InUse: return "in use";
    case Phase::Elsewhere: return "elsewhere";
    case Phase::UpdateRequired: return "update";
    }
    return "?";
}

// The game's clock is the test's: only the worker's own thread takes real time.
struct Device {
    std::shared_ptr<Script> script = std::make_shared<Script>();
    SignIn service;
    SignIn::Clock::time_point now{std::chrono::hours(1)};
    void begin(const fs::path& file) {
        service.begin(file, [s = script] { return std::make_unique<FakeLobby>(s); });
    }
    bool reaches(Phase wanted) {
        for (int i = 0; i < 4000; ++i) {
            service.tick(now);
            const auto session = service.current();
            if (service.view().phase == wanted && !(session && session->signInView().busy)) return true;
            std::this_thread::sleep_for(1ms);
        }
        std::cout << "still: " << name(service.view().phase) << "\n";
        return false;
    }
    // No try before `least`, one at `most` at the latest.
    bool triesBetween(std::chrono::seconds least, std::chrono::seconds most, Phase after) {
        const int before = script->tries;
        now += least - 1s;
        for (int i = 0; i < 30; ++i) service.tick(now), std::this_thread::sleep_for(1ms);
        if (script->tries != before) return false;
        now += most - least + 2s;
        service.tick(now);
        for (int i = 0; i < 4000 && script->tries == before; ++i) std::this_thread::sleep_for(1ms);
        return script->tries == before + 1 && reaches(after);
    }
};

void answer(Device& d, Script::Answer a) {
    std::lock_guard lock(d.script->mutex);
    d.script->answer = a;
}

void stepTests(const fs::path& work) {
    host = "test.example";
    TCHECK(SignIn::pause(0) == 10s && SignIn::pause(1) == 20s && SignIn::pause(5) == 320s && SignIn::pause(6) == 600s &&
           SignIn::pause(1000) == 600s);
    const auto file = work / "steps" / accountsFile;
    {   // Nobody ever signed in here: nothing happens at all.
        Device d;
        d.begin(file);
        for (int i = 0; i < 100; ++i) d.service.tick(d.now += 10s);
        TCHECK(!d.service.current() && d.service.view().phase == Phase::SignedOut && !fs::exists(file));
        // The first sign-in with the password.
        d.service.signIn("Alpha", "secret-word");
        TCHECK(d.service.view().phase == Phase::SigningIn && d.reaches(Phase::Online));
        TCHECK(d.service.view().nick == "Alpha" && d.service.view().account == 1);
        TCHECK(readFile(file).find("secret-word") == std::string::npos && readFile(file).find("Alpha") != std::string::npos);
        // The public chat follows the menus.
        d.service.setLobby(true, true);
        for (int i = 0; i < 2000 && !d.script->chat; ++i) std::this_thread::sleep_for(1ms);
        TCHECK(d.script->chat);
        d.service.setLobby(false, false);
        for (int i = 0; i < 2000 && d.script->chat; ++i) std::this_thread::sleep_for(1ms);
        TCHECK(!d.script->chat);
        d.service.end();
        TCHECK(d.script->logouts == 1);
    }
    {   // The next start: by itself, after the first wait, through an absence of the server with longer pauses.
        Device d;
        answer(d, Script::Answer::Away);
        d.begin(file);
        d.service.tick(d.now);
        TCHECK(d.script->tries == 0 && d.service.view().phase == Phase::Waiting && d.service.view().nick == "Alpha");
        TCHECK(d.triesBetween(3s, 3s, Phase::Waiting));
        TCHECK(d.triesBetween(10s, 13s, Phase::Waiting));
        TCHECK(d.triesBetween(20s, 23s, Phase::Waiting));
        TCHECK(d.triesBetween(40s, 43s, Phase::Waiting));
        TCHECK(d.service.current()->read().status.empty());  // no message of its own
        // The player opens the online menus: at once.
        const int before = d.script->tries;
        answer(d, Script::Answer::Ok);
        d.service.hurry();
        TCHECK(d.reaches(Phase::Online) && d.script->tries == before + 1);
        TCHECK(!d.service.view().chosen);
        // The connection breaks: back within seconds, quietly.
        d.script->lose = true;
        TCHECK(d.reaches(Phase::Waiting) && d.service.current()->read().status.empty());
        TCHECK(d.triesBetween(1s, 5s, Phase::Online));
        // The radio serves ad hoc play.
        d.script->lose = true;
        TCHECK(d.reaches(Phase::Waiting));
        d.service.hold(true);
        const int held = d.script->tries;
        for (int i = 0; i < 50; ++i) d.service.tick(d.now += 60s), std::this_thread::sleep_for(1ms);
        TCHECK(d.script->tries == held);
        d.service.hold(false);
        TCHECK(d.reaches(Phase::Online));
        // Another copy of the game took over: this one stays away.
        d.script->elsewhere = true;
        TCHECK(d.reaches(Phase::Elsewhere));
        const int left = d.script->tries;
        for (int i = 0; i < 50; ++i) d.service.tick(d.now += 60s), std::this_thread::sleep_for(1ms);
        TCHECK(d.script->tries == left);
        d.service.end();
    }
    {   // On another device: tries again later.
        Device d;
        answer(d, Script::Answer::InUse);
        d.begin(file);
        d.service.tick(d.now);
        TCHECK(d.triesBetween(3s, 3s, Phase::InUse));
        answer(d, Script::Answer::Ok);
        TCHECK(d.triesBetween(10s, 13s, Phase::Online));
        d.service.end();
    }
    {   // Too old for the server: no more tries, and the key stays for the updated game.
        Device d;
        answer(d, Script::Answer::Update);
        d.begin(file);
        d.service.tick(d.now);
        TCHECK(d.triesBetween(3s, 3s, Phase::UpdateRequired));
        for (int i = 0; i < 50; ++i) d.service.tick(d.now += 60s), std::this_thread::sleep_for(1ms);
        TCHECK(d.script->tries == 1 && accountStore().automaticAccount(host));
        // The online pages are opened again, and the server takes this version after all.
        answer(d, Script::Answer::Ok);
        d.service.hurry();
        TCHECK(d.reaches(Phase::Online) && d.script->tries == 2);
        d.service.end();
    }
    {   // Two accounts; the player's own choices.
        Device d;
        d.begin(file);
        d.service.signIn("Bravo", "secret-word");
        TCHECK(d.reaches(Phase::Online) && d.service.view().account == 2);
        TCHECK(d.service.choose(1) && d.reaches(Phase::Online) && d.service.view().account == 1);
        TCHECK(d.service.view().nick == "Alpha" && d.service.view().chosen);
        TCHECK(accountStore().list(host)[0].id == 1);
        TCHECK(!d.service.choose(77));
        // Signed out: stays in the list, does not come back by itself.
        d.service.signOut();
        TCHECK(d.reaches(Phase::SignedOut) && !rememberedAccount());
        const int out = d.script->tries;
        for (int i = 0; i < 50; ++i) d.service.tick(d.now += 60s), std::this_thread::sleep_for(1ms);
        TCHECK(d.script->tries == out && !accountStore().automaticAccount(host) && accountStore().list(host).size() == 2);
        // Signing out in the middle of a sign-in.
        TCHECK(d.service.choose(1));
        d.service.signOut();
        for (int i = 0; i < 300; ++i) d.service.tick(d.now), std::this_thread::sleep_for(1ms);
        TCHECK(d.service.view().phase == Phase::SignedOut && !d.service.current()->read().connected);
        TCHECK(!accountStore().automaticAccount(host) && !rememberedAccount());
        // The key of the chosen account has ended.
        answer(d, Script::Answer::Denied);
        TCHECK(d.service.choose(1) && d.reaches(Phase::NeedsPassword) && d.service.view().chosen);
        TCHECK(accountStore().find(host, 1)->key.empty() && !d.service.choose(1));
        // A wrong password is the player's own message.
        d.service.signIn("Alpha", "wrong");
        TCHECK(d.reaches(Phase::SignedOut) && d.service.current()->read().status == "Wrong username or password.");
        d.service.end();
    }
    {   // A key that ended while the game was off.
        accountStore().signedIn(host, 1, "Alpha", key('A'));
        Device d;
        answer(d, Script::Answer::Denied);
        d.begin(file);
        d.service.tick(d.now);
        TCHECK(d.triesBetween(3s, 3s, Phase::NeedsPassword) && !d.service.view().chosen);
        TCHECK(d.service.current()->read().status.empty());
        d.service.end();
    }
    {   // Automatic sign-in switched off.
        accountStore().signedIn(host, 1, "Alpha", key('A'));
        accountStore().setAutomatic(false);
        Device d;
        d.begin(file);
        for (int i = 0; i < 50; ++i) d.service.tick(d.now += 60s);
        TCHECK(!d.service.current() && d.service.view().phase == Phase::SignedOut);
        d.service.end();
    }
    {   // The accounts can't be read when the game starts: no tries. The online menus look again.
        accountStore().setAutomatic(true);
        const auto aside = work / "aside";
        fs::rename(file, aside), fs::create_directory(file);
        Device d;
        d.begin(file);
        for (int i = 0; i < 50; ++i) d.service.tick(d.now += 60s);
        d.service.hurry();
        TCHECK(!d.service.current() && !accountStore().reachable() && accountStore().list(host).empty());
        fs::remove(file), fs::rename(aside, file);
        d.service.hurry();
        TCHECK(accountStore().reachable() && accountStore().list(host).size() == 2 && d.service.choose(1));
        TCHECK(d.reaches(Phase::Online));
        d.service.end();
    }
    accountStore().close();
    forgetAccount();
}

int client(const std::string& server, const fs::path& file, const std::string& version) {
    host = server;
    clientVersionOverride = version;
    auto& service = SignIn::get();
    service.begin(file, {}, 0s);
    std::mutex mutex;
    std::deque<std::string> lines;
    std::atomic<bool> closed{false};
    std::thread([&] {
        for (std::string line; std::getline(std::cin, line);) {
            std::lock_guard lock(mutex);
            lines.push_back(line);
        }
        closed = true;
    }).detach();
    auto idOf = [](const std::string& nick) {
        for (const auto& a : accountStore().list(host))
            if (a.nick == nick) return a.id;
        return 0;
    };
    std::string shown;
    for (;;) {
        std::string line;
        const auto session = service.current();
        if (!session || !session->signInView().busy) {
            std::lock_guard lock(mutex);
            if (!lines.empty()) line = std::move(lines.front()), lines.pop_front();
            else if (closed) line = "quit";
        }
        std::istringstream in(line);
        std::string command, a, b;
        in >> command >> a >> b;
        if (command == "quit") break;
        if (command == "signin") service.signIn(a, b);
        else if (command == "create") service.signIn(a, b, true);
        else if (command == "choose") { if (!service.choose(idOf(a))) std::cout << "needs password" << std::endl; }
        else if (command == "signout") service.signOut();
        else if (command == "remove") service.remove(idOf(a));
        else if (command == "automatic") accountStore().setAutomatic(a == "1");
        else if (command == "hurry") service.hurry();
        else if (command == "list") {
            std::cout << "list";
            for (const auto& x : accountStore().list(host))
                std::cout << ' ' << x.nick << (x.key.empty() ? ":password" : ":key") << (x.signedOut ? ":out" : "");
            std::cout << std::endl;
        }
        service.tick();
        const auto view = service.view();
        std::string now = std::string("state ") + name(view.phase) + (view.nick.empty() ? "" : " " + view.nick);
        if (const auto s = service.current(); s && view.phase != Phase::SigningIn)
            if (const auto status = s->read().status; !status.empty()) now += " | " + status;
        if (!command.empty() || now != shown) std::cout << now << std::endl;
        shown = now;
        std::this_thread::sleep_for(5ms);
    }
    service.end();
    std::cout << "bye" << std::endl;
    std::cout.flush();
    std::_Exit(0);  // the reader still waits for the standard input
}
}

int main(int argc, char** argv) {
    if (argc == 5 && std::string(argv[1]) == "client") return client(argv[2], argv[3], argv[4]);
    if (argc != 2) return 2;
    const fs::path work = argv[1];
    fs::remove_all(work);
    fs::create_directories(work);
    storeTests(work);
    unreadableTests(work, true);
#ifndef _WIN32
    if (::geteuid() != 0) unreadableTests(work, false);
#endif
    stepTests(work);
    fs::remove_all(work);
    if (failures) return 1;
    std::cout << "sign-in tests passed\n";
    return 0;
}

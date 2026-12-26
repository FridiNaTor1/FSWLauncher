#pragma once
// Signed in to WarriorSpy for the whole run of the game: one connection that starts by itself with the account used
// last (network/account_store.h), goes on through the menus and the solo missions, and comes back by itself after the
// server, the network or the device was away. Nothing waits for it: the work is the session's own thread's
// (network/online_session.h), tick() only looks.
//
// Every game on the engine can use it: begin() with its accounts file and service, tick() once a frame, view() for a
// line in its menus, session() for its lobby.
#include "network/account_store.h"
#include "network/online_session.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace fsw::warriorspy {
class SignIn {
public:
    using Session = coop::OnlineSession;
    using Clock = std::chrono::steady_clock;
    enum class Phase {
        SignedOut,
        SigningIn,
        Online,
        Waiting,         // no server: the next try follows
        NeedsPassword,   // the device key ended
        InUse,           // the account plays on another device; the next try follows
        Elsewhere,       // another copy of the game on this device took over
        UpdateRequired,  // this build is too old for the server
    };
    struct View {
        Phase phase = Phase::SignedOut;
        int account = 0;
        std::string nick;
        bool chosen = false;  // the player chose the account (not an automatic sign-in)
    };

    static SignIn& get();

    // The accounts file; from here on the account used last signs in by itself. `service`: the game's own title
    // (default: this game on WarriorSpy). `first`: the wait before the first try, so the start of the game has the
    // machine to itself.
    void begin(const std::filesystem::path& accounts, Session::Factory service = {},
               Clock::duration first = std::chrono::seconds(3));
    // Once a frame on the menu thread.
    void tick(Clock::time_point now = Clock::now());
    // The game quits: signs off when that takes no time, and never waits for a server that does not answer.
    void end();

    // The connection, made at the first use.
    std::shared_ptr<Session> session();
    // The connection when there is one.
    std::shared_ptr<Session> current() const { return connection; }
    View view() const;

    // The player's wishes. A sign-in with the password also makes the account new when `create` is set.
    void signIn(std::string nick, std::string password, bool create = false);
    // An account of the store: false when it needs its password.
    bool choose(int account);
    // The account stays in the store, but does not sign in by itself until it is chosen again.
    void signOut();
    // Takes an account off this device and gives its key back.
    void remove(int account);
    // Appear offline (the profile's setting) for the menus' public chat.
    void setLobby(bool open, bool chat);
    // No tries while the device's radio serves something else (the Vita's ad hoc mode).
    void hold(bool on);
    // Tries again at once instead of after the pause (the player opened the online menus).
    void hurry();

    // The pause before try number `attempt` (0: after the first failure): 10 s, twice as long each time, 10 min at
    // most.
    static std::chrono::seconds pause(unsigned attempt);

private:
    void start(bool quiet);
    void finished(const Session::SignInView& now, Clock::time_point when);
    void leave();
    void returnKeys();

    Session::Factory service;
    std::shared_ptr<Session> connection;
    // The account to be signed in to. Without a key it cannot come back by itself.
    std::optional<StoredAccount> target;
    Phase phase = Phase::SignedOut;
    bool chosen = false, held = false, leaving = false;
    std::string nick;
    int account = 0;
    unsigned signIns = 0, losses = 0, attempt = 0;
    Clock::time_point next{};
    Clock::duration firstWait{};
    bool waitFirst = false;
};
}

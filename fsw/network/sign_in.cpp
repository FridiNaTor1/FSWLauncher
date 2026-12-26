#include "network/sign_in.h"

#include "network/account.h"
#include "network/warriorspy.h"
#include "network/warriorspy_lobby.h"

#include <algorithm>
#include <cstdio>
#include <random>
#include <thread>
#include <utility>

namespace fsw::warriorspy {
namespace {
using State = coop::OnlineSession::State;

// Signs in on the session's thread and publishes how it ended. An account's own message only answers the player: a
// sign-in with a key says what to do in the menus' language instead (SignIn::View).
void signInWith(coop::Lobby& peer, State& s, const std::string& nick, const std::string& password,
                const std::string& key, bool create, bool chat) {
    const unsigned count = s.signIns + 1, losses = s.losses;
    s = {};
    s.signIns = count;
    s.losses = losses;
    s.signIn = State::SignIn::Failed;
    try {
        if (!net::connected()) throw std::runtime_error("Not connected to a network.");
        if (create) {
            peer.logout();
            peer.createAccount(nick, password);
        }
        // A new account's first sign-in doesn't fail for a connection that breaks: the player would have to find out that
        // the account is there already and "create" is wrong now.
        for (int left = create ? 2 : 0; ; left--) {
            try {
                if (key.empty()) peer.login(nick, password, chat);
                else peer.loginWithKey(key, chat);
                break;
            } catch (const coop::SignInRefused&) {
                throw;
            } catch (const std::exception&) {
                if (left <= 0) throw;
            }
            std::this_thread::sleep_for(std::chrono::seconds(2));
        }
    } catch (const coop::SignInRefused& refused) {
        using Why = coop::SignInRefused::Why;
        s.signIn = refused.why == Why::Denied ? State::SignIn::Denied
                 : refused.why == Why::UpdateRequired ? State::SignIn::UpdateRequired
                 : refused.why == Why::InUse ? State::SignIn::InUse : State::SignIn::Failed;
        if (key.empty()) s.status = refused.what();
        return;
    } catch (const std::exception& error) {
        if (key.empty()) s.status = error.what();
        return;
    }
    s.signIn = State::SignIn::Done;
    s.nick = peer.nickname();
    s.newer = peer.newerVersion();
    s.publicChat = !peer.chatChannel().empty();
    s.account = peer.accountId();
    s.keyed = peer.keepsSignedIn();
    s.connected = true;
}

// Up to a few seconds more or less, so that not everybody comes back in the same second after a restart.
std::chrono::milliseconds spread(int most) {
    static std::minstd_rand random{std::random_device{}()};
    return std::chrono::milliseconds(random() % unsigned(most));
}
}

SignIn& SignIn::get() {
    static SignIn one;
    return one;
}

std::chrono::seconds SignIn::pause(unsigned attempt) {
    return std::chrono::seconds(std::min(600u, 10u << std::min(attempt, 6u)));
}

void SignIn::begin(const std::filesystem::path& accounts, Session::Factory of, Clock::duration first) {
    accountStore().open(accounts);
    service = std::move(of);
    target = accountStore().automaticAccount(host);
    firstWait = first;
    waitFirst = target.has_value();
    if (target) {
        nick = target->nick;
        account = target->id;
        phase = Phase::Waiting;
    }
}

std::shared_ptr<SignIn::Session> SignIn::session() {
    if (!connection || connection->broken()) {
        auto make = service ? service : Session::Factory([address = host] {
            return std::unique_ptr<coop::Lobby>(std::make_unique<PeerLobby>(titleKey, address));
        });
        connection = std::make_shared<Session>(std::move(make), false);
        signIns = losses = 0;
    }
    return connection;
}

void SignIn::start(bool quiet) {
    if (!target || target->key.empty()) return;
    const bool taken = session()->request([key = target->key](coop::Lobby& peer, State& s) {
        signInWith(peer, s, {}, {}, key, false, false);  // (the worker joins the public chat when a menu wants it)
    }, quiet);
    if (taken) phase = Phase::SigningIn;
}

void SignIn::finished(const Session::SignInView& now, Clock::time_point when) {
    switch (now.signIn) {
    case State::SignIn::Done:
        attempt = 0;
        phase = Phase::Online;
        nick = now.nick;
        account = now.account;
        target = now.keyed ? accountStore().find(host, account) : std::nullopt;
        return;
    case State::SignIn::Denied:
        phase = target ? Phase::NeedsPassword : Phase::SignedOut;
        target.reset();
        return;
    case State::SignIn::UpdateRequired:
        phase = target ? Phase::UpdateRequired : Phase::SignedOut;
        target.reset();
        return;
    case State::SignIn::None:
        return;
    case State::SignIn::InUse:
    case State::SignIn::Failed:
        break;
    }
    if (!target) {
        phase = Phase::SignedOut;
        return;
    }
    phase = now.signIn == State::SignIn::InUse ? Phase::InUse : Phase::Waiting;
    next = when + pause(attempt++) + spread(3000);
}

void SignIn::tick(Clock::time_point now) {
    if (waitFirst) {
        waitFirst = false;
        next = now + firstWait;
    }
    if (connection && connection->broken()) {
        // The session's thread ended on an error it could not handle: another one takes over.
        connection.reset();
        leaving = false;
        phase = target ? Phase::Waiting : Phase::SignedOut;
        next = now + pause(attempt++);
    }
    if (!connection && !target) return;
    if (connection) {
        const auto seen = connection->signInView();
        if (leaving) {
            signIns = seen.signIns;
            losses = seen.losses;
            if (!seen.busy) {
                // The sign-in that was under way may have made it the account of this device again.
                if (seen.connected) accountStore().signedOut(host, seen.account);
                forgetAccount();
                leave();
            }
            return;
        }
        if (seen.signIns != signIns) {
            signIns = seen.signIns;
            finished(seen, now);
        }
        if (seen.losses != losses) {
            losses = seen.losses;
            if (seen.loss == State::Loss::Elsewhere) {
                phase = Phase::Elsewhere;
                target.reset();
            } else if (target) {
                phase = Phase::Waiting;
                attempt = 0;
                next = now + std::chrono::seconds(1) + spread(4000);
            } else {
                phase = Phase::SignedOut;
            }
        }
        if (seen.connected || seen.busy) return;
    }
    if (!target || held || now < next) return;
    start(true);
}

SignIn::View SignIn::view() const { return {phase, account, nick, chosen}; }

void SignIn::signIn(std::string name, std::string password, bool create) {
    const auto open = session();
    const bool taken = open->request([name, password = std::move(password), create](coop::Lobby& peer, State& s) {
        signInWith(peer, s, name, password, {}, create, false);
    });
    if (!taken) return;
    target.reset();
    chosen = true;
    attempt = 0;
    phase = Phase::SigningIn;
    nick = std::move(name);
    account = 0;
}

bool SignIn::choose(int id) {
    const auto stored = accountStore().find(host, id);
    if (!stored || stored->key.empty()) return false;
    target = stored;
    chosen = true;
    attempt = 0;
    nick = stored->nick;
    account = id;
    phase = Phase::Waiting;
    next = {};
    // Another account may still be signed in; the sign-in ends that connection.
    start(false);
    return true;
}

void SignIn::signOut() {
    accountStore().signedOut(host, account);
    forgetAccount();
    target.reset();
    phase = Phase::SignedOut;
    chosen = false;
    leaving = connection != nullptr;
    leave();
}

// In the middle of a sign-in it takes effect right after (tick).
void SignIn::leave() {
    if (!leaving || !connection->request([](coop::Lobby& peer, State& s) {
            const unsigned count = s.signIns, losses = s.losses;
            peer.logout();
            s = {};
            s.signIns = count;
            s.losses = losses;
        })) return;
    leaving = false;
}

void SignIn::remove(int id) {
    const bool own = id == account;
    accountStore().remove(host, id);
    if (own && (target || phase == Phase::Online)) signOut();
    if (own) phase = Phase::SignedOut;
    returnKeys();
}

// On a thread of its own: the answer matters to nobody here.
void SignIn::returnKeys() {
    auto keys = accountStore().takeReturns(host);
    if (keys.empty()) return;
    std::thread([keys = std::move(keys), address = host] {
        for (const auto& key : keys) try {
            endKey(addressText(resolveAddress(address, 0)), address, title, key);
        } catch (const std::exception&) {
            // The key is gone here; the website's list of devices still has it.
        }
    }).detach();
}

void SignIn::setLobby(bool open, bool chat) {
    if (connection) connection->setLobby(open, chat);
}

void SignIn::hold(bool on) { held = on; }

void SignIn::hurry() {
    accountStore().again();
    attempt = 0;
    // An administrator or a release that was taken back may let this build in again.
    if (phase == Phase::UpdateRequired)
        if (auto stored = accountStore().find(host, account); stored && !stored->key.empty()) target = std::move(stored);
    if (target) next = {};
}

void SignIn::end() {
    if (!connection) return;
    target.reset();
    // A server that answers takes no longer than this.
    for (int i = 0; i < 50 && connection->signInView().busy; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    // In the middle of a request that may take a minute to fail: the process ends without it.
    if (connection->signInView().busy) new std::shared_ptr<Session>(connection);
    connection.reset();
}
}

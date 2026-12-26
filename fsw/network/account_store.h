#pragma once
// The WarriorSpy accounts this device knows: what the Accounts page lists and what signs in by itself
// (network/sign_in.h). For each account its number, its name and a device key: 32 random bytes from the server
// (account.h AccountOp::Key) that stand for the password on this device only. The password itself is never stored.
//
// One small text file of its own beside the settings, readable for the player only (0600; Android: the app's private
// storage), so it is never part of a profile, a cross-save, a log or a bug report. Accounts belong to a server
// (the host the game connects to): a development server sees neither the names nor the keys of the public one.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsw::warriorspy {
// The file's name, beside fsw.ini.
inline constexpr char accountsFile[] = "warriorspy-accounts.txt";

struct StoredAccount {
    std::string host;
    int id = 0;
    std::string nick;
    std::string key;        // 32 bytes; empty: the password is needed
    bool signedOut = false; // the player signed out: no automatic sign-in until the account is chosen again
};

class AccountStore {
public:
    // The most accounts per server; the one unused for the longest time makes room.
    static constexpr size_t most = 6;

    // Reads `file` and keeps it up to date from now on. Before that nothing is remembered (tests, tools).
    void open(std::filesystem::path file);
    void close();
    bool active() const;
    // False: the file is there, but it could not be read or written the last time. Nothing takes its place then. The
    // accounts known before stay, changes hold for this run of the game, and they get into the file with the next
    // change or again().
    bool reachable() const;
    void again();

    // The accounts of a server, the one used last first.
    std::vector<StoredAccount> list(std::string_view host) const;
    std::optional<StoredAccount> find(std::string_view host, int id) const;
    // The account that signs in by itself: the one used last, unless it needs its password, the player signed out,
    // or automatic sign-in is off.
    std::optional<StoredAccount> automaticAccount(std::string_view host) const;

    // The account signed in: it moves to the top under its present name. `key`: a new key (empty: the one it has
    // stays). A key this replaces, and those of accounts that had to make room, are waiting in takeReturns().
    void signedIn(std::string_view host, int id, const std::string& nick, const std::string& key = {});
    void signedOut(std::string_view host, int id);
    // The server refused the key.
    void keyEnded(std::string_view host, const std::string& key);
    void remove(std::string_view host, int id);
    // Keys that are not needed any more, to be given back to the server: none while the file still holds them.
    std::vector<std::string> takeReturns(std::string_view host);

    bool automatic() const;
    void setAutomatic(bool on);

private:
    bool load();
    bool save() const;
    bool settle();
    void change(std::function<void()> step);
    void giveBack(const StoredAccount& account);

    mutable std::mutex mutex;
    std::filesystem::path file;
    std::vector<StoredAccount> accounts;  // of every server, the one used last first
    std::vector<StoredAccount> returns;
    std::vector<std::function<void()>> waiting;  // changes that are not in the file yet
    bool autoSignIn = true, good = true;
};

// The store of this process.
AccountStore& accountStore();
}

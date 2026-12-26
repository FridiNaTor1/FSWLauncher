#include "network/account_store.h"

#include "platform/settings_ini.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <sstream>
#include <system_error>
#include <utility>
#if !defined(_WIN32) && !defined(__vita__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace fsw::warriorspy {
namespace {
constexpr std::string_view header = "warriorspy-accounts 1";
constexpr size_t keySize = 32;

std::string hex(std::string_view data) {
    std::string out;
    for (unsigned char c : data) {
        out += "0123456789abcdef"[c >> 4];
        out += "0123456789abcdef"[c & 15];
    }
    return out;
}

std::optional<std::string> unhex(std::string_view text) {
    if (text == "-") return std::string();
    if (text.size() != keySize * 2) return std::nullopt;
    std::string out;
    for (size_t i = 0; i < text.size(); i += 2) {
        unsigned value = 0;
        const auto [end, error] = std::from_chars(text.data() + i, text.data() + i + 2, value, 16);
        if (error != std::errc{} || end != text.data() + i + 2) return std::nullopt;
        out += char(value);
    }
    return out;
}

// account HOST NUMBER in|out NAME KEY
std::optional<StoredAccount> parse(const std::string& line) {
    std::istringstream in(line);
    std::string word, state, key, more;
    StoredAccount out;
    if (!(in >> word >> out.host >> out.id >> state >> out.nick >> key) || in >> more) return std::nullopt;
    const auto bytes = unhex(key);
    if (word != "account" || out.id <= 0 || out.nick.size() > 30 || (state != "in" && state != "out") || !bytes)
        return std::nullopt;
    out.signedOut = state == "out";
    out.key = *bytes;
    return out;
}

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

// Only the player may read the file, from its first byte on.
bool writePrivate(const std::filesystem::path& file, const std::string& text) {
#if defined(_WIN32) || defined(__vita__)
    // Windows: the user's own AppData. The Vita has no users.
    return fsw::ini::writeFileAtomic(file, text);
#else
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    auto temporary = file;
    temporary += ".tmp";
    ::unlink(temporary.c_str());
    const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    size_t done = 0;
    while (done < text.size()) {
        const auto n = ::write(fd, text.data() + done, text.size() - done);
        if (n <= 0) break;
        done += size_t(n);
    }
    const bool written = done == text.size() && ::fsync(fd) == 0;
    if (::close(fd) != 0 || !written || ::rename(temporary.c_str(), file.c_str()) != 0) {
        ::unlink(temporary.c_str());
        return false;
    }
    return true;
#endif
}
}

void AccountStore::open(std::filesystem::path path) {
    std::lock_guard lock(mutex);
    file = std::move(path);
    accounts.clear();
    waiting.clear();
    autoSignIn = true;
    settle();
}

void AccountStore::close() {
    std::lock_guard lock(mutex);
    file.clear();
    accounts.clear();
    returns.clear();
    waiting.clear();
    autoSignIn = good = true;
}

bool AccountStore::active() const {
    std::lock_guard lock(mutex);
    return !file.empty();
}

bool AccountStore::reachable() const {
    std::lock_guard lock(mutex);
    return good;
}

void AccountStore::again() {
    std::lock_guard lock(mutex);
    if (!good) settle();
}

// False: there is a file, but it can't be read. What is known stays.
bool AccountStore::load() {
    std::string text;
    if (readWholeFile(file, text) == FileRead::Failed) return false;
    accounts.clear();
    autoSignIn = true;
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != header) return true;
    while (std::getline(in, line)) {
        if (line == "automatic 0") autoSignIn = false;
        else if (auto account = parse(line)) accounts.push_back(std::move(*account));
    }
    return true;
}

bool AccountStore::save() const {
    std::string out(header);
    out += autoSignIn ? "\nautomatic 1\n" : "\nautomatic 0\n";
    for (const auto& a : accounts)
        out += "account " + a.host + ' ' + std::to_string(a.id) + (a.signedOut ? " out " : " in ") + a.nick + ' ' +
               (a.key.empty() ? "-" : hex(a.key)) + '\n';
    return writePrivate(file, out);
}

// What the file holds now (another game on this device may have changed it), then the changes that are not in it yet.
// False: it could not be read.
bool AccountStore::settle() {
    const bool read = load();
    if (read)
        for (const auto& step : waiting) step();
    good = read && (waiting.empty() || save());
    if (good) waiting.clear();
    else std::fprintf(stderr, "WarriorSpy: the accounts' file could not be %s; it stays as it is\n", read ? "written" : "read");
    return read;
}

void AccountStore::change(std::function<void()> step) {
    std::lock_guard lock(mutex);
    if (file.empty()) return;
    constexpr size_t enough = 64;
    if (waiting.size() == enough) waiting.erase(waiting.begin());
    waiting.push_back(std::move(step));
    if (!settle()) waiting.back()();
}

void AccountStore::giveBack(const StoredAccount& account) {
    const auto same = [&](const StoredAccount& a) { return a.host == account.host && a.key == account.key; };
    if (!account.key.empty() && std::ranges::none_of(returns, same)) returns.push_back(account);
}

std::vector<StoredAccount> AccountStore::list(std::string_view host) const {
    std::lock_guard lock(mutex);
    std::vector<StoredAccount> out;
    for (const auto& a : accounts)
        if (a.host == lower(host)) out.push_back(a);
    return out;
}

std::optional<StoredAccount> AccountStore::find(std::string_view host, int id) const {
    for (auto& a : list(host))
        if (a.id == id) return a;
    return std::nullopt;
}

std::optional<StoredAccount> AccountStore::automaticAccount(std::string_view host) const {
    const auto known = list(host);
    if (!automatic() || known.empty() || known.front().signedOut || known.front().key.empty()) return std::nullopt;
    return known.front();
}

void AccountStore::signedIn(std::string_view host, int id, const std::string& nick, const std::string& key) {
    change([this, account = StoredAccount{lower(host), id, nick, key, false}] {
        StoredAccount now = account;
        const auto same = [&](const StoredAccount& a) { return a.host == now.host && a.id == now.id; };
        if (const auto old = std::find_if(accounts.begin(), accounts.end(), same); old != accounts.end()) {
            if (now.key.empty()) now.key = old->key;
            else if (old->key != now.key) giveBack(*old);
            accounts.erase(old);
        }
        accounts.insert(accounts.begin(), now);
        size_t count = 0;
        std::erase_if(accounts, [&](const StoredAccount& a) {
            if (a.host != now.host || ++count <= most) return false;
            giveBack(a);
            return true;
        });
    });
}

void AccountStore::signedOut(std::string_view host, int id) {
    change([this, host = lower(host), id] {
        for (auto& a : accounts)
            if (a.host == host && a.id == id) a.signedOut = true;
    });
}

void AccountStore::keyEnded(std::string_view host, const std::string& key) {
    if (key.empty()) return;
    change([this, host = lower(host), key] {
        for (auto& a : accounts)
            if (a.host == host && a.key == key) a.key.clear();
    });
}

void AccountStore::remove(std::string_view host, int id) {
    change([this, host = lower(host), id] {
        std::erase_if(accounts, [&](const StoredAccount& a) {
            if (a.host != host || a.id != id) return false;
            giveBack(a);
            return true;
        });
    });
}

std::vector<std::string> AccountStore::takeReturns(std::string_view host) {
    std::lock_guard lock(mutex);
    std::vector<std::string> out;
    if (!waiting.empty()) return out;
    std::erase_if(returns, [&](const StoredAccount& a) {
        if (a.host != lower(host)) return false;
        out.push_back(a.key);
        return true;
    });
    return out;
}

bool AccountStore::automatic() const {
    std::lock_guard lock(mutex);
    return autoSignIn;
}

void AccountStore::setAutomatic(bool on) {
    change([this, on] { autoSignIn = on; });
}

AccountStore& accountStore() {
    // Never destroyed: a sign-in that hangs at the end of the game may still look (SignIn::end).
    static auto& store = *new AccountStore;
    return store;
}
}

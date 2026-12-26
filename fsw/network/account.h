#pragma once
// The encrypted account channel (TCP 29901, tools/warriorspy/server.py):
// registration and sign-in send the password only inside an X25519 +
// ChaCha20-Poly1305 channel to a server key the client pins, and sign-in
// returns a one-time ticket that Peer's LOGIN carries instead of the
// original password digest. The original protocol sent the password in
// clear text at registration; the server refuses that on the internet.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsw::warriorspy {
// News (7): the online menus' ticker text (tools/warriorspy/server.py OP_NEWS); 3..6 are CloudOp.
// Key (8): Login that also returns a device key; EndKey (9) gives one back. A server from before the keys (the
// Python one) answers BadRequest. Wherever a request has a name and a password, no name and a device key's 32 bytes
// sign in as well.
// Where (10): where the services are (network/where.h). 11 and 12 are the leaderboards' (boardResult, boardRead).
enum class AccountOp : uint8_t { Create = 1, Login = 2, News = 7, Key = 8, EndKey = 9, Where = 10 };
// Full also: the account's cross-save slot or the server's storage is full; TooLarge: over the server's cap;
// Empty: no cross-save stored for the account; Suspended: an administrator disabled the account; UpdateRequired:
// this build is older than the oldest version the server lets play (tools/warriorspy/versions.py). Implausible: a
// leaderboard result that cannot be one; the server never takes it. NotCounted: a leaderboard result of a map or version
// that the server does not know, or not yet. A later server may have others: a refusal like the rest. Fields after the
// known ones of a reply are ignored.
enum class AccountStatus : uint8_t {
    Ok, BadRequest, Denied, Taken, Limited, Full, Disabled, TooLarge, Empty, Suspended, UpdateRequired, Implausible,
    NotCounted
};

// The version check at sign-in: Create, Login and News send this build's version (FSW_VERSION_STRING; the tests
// may set clientVersion) and platform after their fields. A server from before the check refuses the longer
// request as BadRequest; the client then asks again without them.
const std::string& clientVersion();
inline std::string clientVersionOverride;  // tests only: the version sent instead of FSW_VERSION_STRING
// The version for the server's log, with the build's commit when it is known ("0.5.0+1a2b3c4d"). Servers compare only
// the number.
std::string clientBuild();
const char* clientPlatform();              // "Linux", "Windows", "Android", "PS Vita", "macOS"
// What the player's list of devices on the website calls this one: the kind of machine ("Steam Deck", "Windows PC",
// a phone's model), never a name someone gave it.
const std::string& clientDevice();

struct AccountReply {
    AccountStatus status = AccountStatus::BadRequest;
    int id = 0;
    std::string nick;    // Login: the account's current name (the website can change it)
    std::string ticket;  // Login: 32 bytes for Peer's LOGIN, single use, 60 s
    std::string key;     // Key: 32 bytes, as good as the password on this device (network/account_store.h)
    // Ok: the newest release when it is newer than this build (still allowed to play), else empty.
    // UpdateRequired: the newest release (may be empty) and the oldest the server accepts.
    std::string newerVersion, minimumVersion;
};

// One request on a fresh connection to `server` (a resolved address).
// `host` names the server for key pinning (the configured name). Throws
// std::runtime_error on connection, key or protocol failures.
AccountReply accountRequest(const std::string& server, std::string_view host, AccountOp op,
                            std::string_view game, std::string_view nick, std::string_view password);

// The online menus' news ticker text (UTF-8; empty: no ticker) on a fresh channel, checked against the pinned key
// like a sign-in, and a restart the server announced (restartSeconds: seconds left, 0 when due; -1: none or a
// server from before the announcement); nullopt when the server does not offer news. newest: a release newer than this
// build, and the seconds until the server refuses this one (0: it does; -1: it does not). A server that does not know
// these fields puts the news about a release into the text. Throws std::runtime_error on connection, key or protocol
// failures.
struct News {
    std::string text;
    int restartSeconds = -1;
    std::string newest;
    int updateSeconds = -1;
};
std::optional<News> newsRequest(const std::string& server, std::string_view host, std::string_view game);

// The fields of the answer to Where, none when the server doesn't know the operation or refuses. Throws
// std::runtime_error on connection, key or protocol failures.
std::vector<std::string> placesRequest(const std::string& server, std::string_view host, std::string_view game);

// Whether a new account may have the name: 3 to 16 letters and digits, a letter first. The server and the website have
// the same rule; sign-in takes older names of any form.
bool validNewName(std::string_view name);

// Cross-save: one profile bundle per account (fsw/ui/cross_save.h).
enum class CloudOp : uint8_t { Info = 3, Upload = 4, Download = 5, Delete = 6 };
inline constexpr size_t cloudChunk = 60000;          // plaintext bytes per record
inline constexpr size_t cloudMaxBytes = 64u << 20;   // no server cap may exceed this
struct CloudInfo {
    uint64_t size = 0;      // uncompressed bundle bytes
    std::string sha256;     // 32 bytes
    int64_t uploaded = 0;   // server time of the upload (Unix seconds)
    int64_t saved = 0;      // the profile's newest file when uploaded (Unix seconds)
    std::string platform, version, profile;
};
struct CloudReply {
    AccountStatus status = AccountStatus::BadRequest;
    bool present = false;
    CloudInfo info;
    std::string data;  // Download: the bundle (SHA-256 checked)
};
// One cross-save request on a fresh account-channel connection (credentials as for Login). Throws
// std::runtime_error on connection, key, protocol or checksum failures.
CloudReply cloudRequest(const std::string& server, std::string_view host, CloudOp op, std::string_view game,
                        std::string_view nick, std::string_view password, const CloudInfo& upload = {},
                        const std::string& data = {}, const std::function<void(size_t, size_t)>& progress = {});
// The same without the whole bundle in memory. Upload: `upload` has its size and SHA-256, `read` gives up to `size` bytes
// from `at`. Download: `write` gets the pieces in their order; they only count once the call has returned Ok. What a
// function throws ends the request.
struct CloudStream {
    std::function<std::string(uint64_t at, size_t size)> read;
    std::function<void(std::string_view piece)> write;
    std::function<void(size_t done, size_t of)> progress;
};
CloudReply cloudRequest(const std::string& server, std::string_view host, CloudOp op, std::string_view game,
                        std::string_view nick, std::string_view password, const CloudInfo& upload, const CloudStream& stream);

// Whether `server` has the title and keeps a slot for each one. The scripts (tools/warriorspy) have a single slot for an
// account, the first game's, and take every title's upload for it; so another title asks this first, each time. They
// don't know the operation Where, and every server that does keeps the titles apart. Carries no account. Throws like
// cloudRequest.
bool cloudPerTitle(const std::string& server, std::string_view host, std::string_view game);

// Leaderboards (the server's docs/PROTOCOL.md), for any title the server keeps some for. What the columns and counters
// are is between the title's games and its section of the server's configuration.
struct BoardResult {
    std::array<uint8_t, 16> id{};  // made once: however often the result is handed in, it counts once
    uint32_t board = 0;
    std::vector<int64_t> columns, counters;
    int64_t seconds = 0;
    std::string content;  // which maps or data were played, as the title names them
    std::string session;  // 16 bytes, the same on every machine that played this game; or empty
    std::string witness;  // boardWitness of each other player; or empty
};
// What this machine saw of another player of the session: his account and the digest of his result.
std::string boardWitness(int account, const BoardResult& his);
struct BoardLine {
    int64_t rank = 0;
    int account = 0;
    std::string name;
    int64_t games = 0, rating = 0;
    std::vector<int64_t> columns, counters;
};
struct BoardReply {
    AccountStatus status = AccountStatus::BadRequest;  // BadRequest: also a server without leaderboards
    bool counted = false;                              // boardResult: false when the server had it already
    int64_t rank = 0, players = 0;
    std::vector<BoardLine> lines;                      // boardRead, best first
};
// Keep a result until the status is Ok or Implausible; after NotCounted offer it again only now and then. Both throw std::runtime_error like accountRequest.
BoardReply boardResult(const std::string& server, std::string_view host, std::string_view title, std::string_view nick,
                       std::string_view password, const BoardResult& result);
// view: "rank" (at: the first rank), "bottom", "around" (at: an account, 0 the own), "friends" (at: the first line),
// "player" (at: an account, 0 the own); 1 to 100 lines.
BoardReply boardRead(const std::string& server, std::string_view host, std::string_view title, std::string_view nick,
                     std::string_view password, uint32_t board, std::string_view view, int64_t at, int count);

// Gives a device key back: the server ends it. Throws std::runtime_error when the server cannot be asked.
void endKey(const std::string& server, std::string_view host, std::string_view game, std::string_view key);

// The WarriorSpy account signed in during this run, in process memory only (never written to disk): the online
// menus' sign-in sets it, an explicit sign-out or a refused password clears it, and cross-save (ui/shell.cpp) uses
// it instead of asking for the name and password again. With a device key (network/account_store.h) the password is
// not kept at all: the request then carries no name and the key.
struct RunAccount {
    std::string nick, password, key;
    // What a request carries as its name and password.
    std::string requestName() const { return key.empty() ? nick : std::string(); }
    const std::string& requestSecret() const { return key.empty() ? password : key; }
};
void rememberAccount(std::string nick, std::string password, std::string key = {});
std::optional<RunAccount> rememberedAccount();
void forgetAccount();

// The keys this client expects from `host` (64 hex digits each), any of them; none when it trusts the server on first
// use (see warriorspy.h serverKey / knownServers).
std::vector<std::string> pinnedKeys(std::string_view host);
// Check a server key against the pin; a first-use key is remembered.
// Returns false when it differs from the pinned or remembered key.
bool acceptServerKey(std::string_view host, const std::array<uint8_t, 32>& key);
// The user-facing text for a refused request.
const char* accountMessage(AccountStatus status);
}

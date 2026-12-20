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

namespace fsw::warriorspy {
// News (7): the online menus' ticker text (tools/warriorspy/server.py OP_NEWS); 3..6 are CloudOp.
enum class AccountOp : uint8_t { Create = 1, Login = 2, News = 7 };
// Full also: the account's cross-save slot or the server's storage is full; TooLarge: over the server's cap;
// Empty: no cross-save stored for the account; Suspended: an administrator disabled the account; UpdateRequired:
// this build is older than the oldest version the server lets play (tools/warriorspy/versions.py).
enum class AccountStatus : uint8_t {
    Ok, BadRequest, Denied, Taken, Limited, Full, Disabled, TooLarge, Empty, Suspended, UpdateRequired
};

// The version check at sign-in: Create, Login and News send this build's version (FSW_VERSION_STRING; the tests
// may set clientVersion) and platform after their fields. A server from before the check refuses the longer
// request as BadRequest; the client then asks again without them.
const std::string& clientVersion();
inline std::string clientVersionOverride;  // tests only: the version sent instead of FSW_VERSION_STRING
const char* clientPlatform();              // "Linux", "Windows", "Android", "PS Vita", "macOS"

struct AccountReply {
    AccountStatus status = AccountStatus::BadRequest;
    int id = 0;
    std::string nick;    // Login: the account's current name (the website can change it)
    std::string ticket;  // Login: 32 bytes for Peer's LOGIN, single use, 60 s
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
// server from before the announcement); nullopt when the server does not offer news. Throws std::runtime_error on
// connection, key or protocol failures.
struct News {
    std::string text;
    int restartSeconds = -1;
};
std::optional<News> newsRequest(const std::string& server, std::string_view host, std::string_view game);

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

// The WarriorSpy account signed in during this run, in process memory only (never written to disk): the online
// menus' sign-in sets it, an explicit sign-out or a refused password clears it, and cross-save (ui/shell.cpp) uses
// it instead of asking for the name and password again.
struct RunAccount {
    std::string nick, password;
};
void rememberAccount(std::string nick, std::string password);
std::optional<RunAccount> rememberedAccount();
void forgetAccount();

// The key this client expects from `host` (64 hex digits), or empty when it
// trusts the server on first use (see warriorspy.h serverKey / knownServers).
std::string pinnedKey(std::string_view host);
// Check a server key against the pin; a first-use key is remembered.
// Returns false when it differs from the pinned or remembered key.
bool acceptServerKey(std::string_view host, const std::array<uint8_t, 32>& key);
// The user-facing text for a refused request.
const char* accountMessage(AccountStatus status);
}

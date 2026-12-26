#pragma once
// HTTP(S) GET for the launcher: the update check and download (update.h) and the Vita VPK download (vpk.cpp).
// Adapted from SafeHouse's launcher/update.h (MIT, same author).
//   Linux / BSD: libcurl, loaded at run time from the system (every distribution has it), so the AppImage carries no
//     TLS library and certificate store of its own; without it the curl program.
//   Windows: WinHTTP (the system's proxy settings and certificate store).
//   Android: HttpURLConnection, through `connect` (android/launcher_platform.cpp).
// Nothing but the URL and a generic User-Agent ("FSWLauncher/<version>") is sent.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace fsw::net {
namespace fs = std::filesystem;

using Progress = std::function<void(uint64_t done, uint64_t total)>;

struct Request {
    std::string url{};             // http:// or https:// (https only with httpsOnly)
    std::string* body = nullptr;   // the answer in memory (at most maxBody bytes) ...
    fs::path file{};               // ... or written to this file
    size_t maxBody = 4u << 20;
    bool api = false;              // GitHub API: its JSON Accept header and a 30 s total limit
    bool httpsOnly = false;        // refuse plain http and redirects to it
    Progress progress{};
    const std::atomic<bool>* cancel = nullptr;
};

// The download. Throws std::runtime_error with a short English reason for the player, one of the sentences below
// (launcher/ui/l10n.cpp translates them), followed by " [<detail>]" where a number or name helps:
//   "Cannot reach the update server", "The connection timed out", "The download was interrupted",
//   "The update server refused the request", "The update server's answer is too large", "Cannot write the download",
//   "Cancelled", "Cannot download: neither libcurl nor the curl program was found", "Unsupported address".
void get(const Request& request);

std::string userAgent();

#ifdef __ANDROID__
// One GET with the system's client. `status`: HTTP's, or one of the negative reasons; read(): bytes, 0 at the end, or
// a negative reason. `length`: bytes in all, -1 unknown.
struct Connection {
    static constexpr int kInterrupted = -2, kTimedOut = -3, kNoConnection = -4;
    virtual ~Connection() = default;
    virtual int read(char* data, int size) = 0;
    int status = kNoConnection;
    int64_t length = -1;
};
extern std::unique_ptr<Connection> (*connect)(const Request& request);
#endif
}  // namespace fsw::net

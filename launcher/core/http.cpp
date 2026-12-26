// See http.h.
#include "http.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include "platform/fs_util.h"
#include "version.h"

#ifdef _WIN32
#include <winhttp.h>
#elif !defined(__ANDROID__)
#include <csignal>
#include <dlfcn.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fsw::net {
namespace {
[[noreturn]] void fail(const char* reason, const std::string& detail = {}) {
    throw std::runtime_error(detail.empty() ? std::string(reason) : std::string(reason) + " [" + detail + "]");
}
bool cancelled(const Request& r) { return r.cancel && r.cancel->load(); }
bool schemeOk(const Request& r) {
    if (r.url.rfind("https://", 0) == 0) return true;
    return !r.httpsOnly && r.url.rfind("http://", 0) == 0;
}

#ifdef _WIN32
struct Handle {
    HINTERNET h = nullptr;
    explicit Handle(HINTERNET handle) : h(handle) {}
    Handle(const Handle&) = delete;
    ~Handle() {
        if (h) WinHttpCloseHandle(h);
    }
};
[[noreturn]] void winHttpFail(const char* fallback) {
    const DWORD code = GetLastError();
    if (code == 12002) fail("The connection timed out");
    if (code == 12007) fail("Cannot reach the update server", "the server name was not found");
    if (code == 12029 || code == 12030) fail("Cannot reach the update server", "no connection");
    if (code == 12175 || code == 12045 || code == 12038 || code == 12037) fail("Cannot reach the update server", "the secure connection failed");
    fail(fallback, "network error " + std::to_string(code));
}

void winGet(const Request& r) {
    const std::wstring url = pathFromUtf8(r.url).wstring();
    URL_COMPONENTS c{};
    c.dwStructSize = sizeof c;
    c.dwSchemeLength = c.dwHostNameLength = c.dwUrlPathLength = c.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &c) || (c.nScheme != INTERNET_SCHEME_HTTPS && (r.httpsOnly || c.nScheme != INTERNET_SCHEME_HTTP)))
        fail("Unsupported address", r.url);
    const std::wstring host(c.lpszHostName, c.dwHostNameLength);
    std::wstring object(c.lpszUrlPath, c.dwUrlPathLength + c.dwExtraInfoLength);
    if (object.empty()) object = L"/";
    const std::wstring agent = pathFromUtf8(userAgent()).wstring();
#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
    Handle session(WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) session.h = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session.h) winHttpFail("Cannot reach the update server");
    WinHttpSetTimeouts(session.h, 10000, 10000, 15000, r.api ? 15000 : 30000);
    if (r.httpsOnly) {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
        WinHttpSetOption(session.h, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
    }
    Handle connection(WinHttpConnect(session.h, host.c_str(), c.nPort, 0));
    if (!connection.h) winHttpFail("Cannot reach the update server");
    Handle request(WinHttpOpenRequest(connection.h, L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      c.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request.h) winHttpFail("Cannot reach the update server");
    const wchar_t* headers = r.api ? L"Accept: application/vnd.github+json\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS;
    if (!WinHttpSendRequest(request.h, headers, r.api ? static_cast<DWORD>(-1L) : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr))
        winHttpFail("Cannot reach the update server");
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (status != 200) fail("The update server refused the request", "HTTP " + std::to_string(status));
    uint64_t total = 0;
    wchar_t lengthText[32] = {};
    size = sizeof lengthText;
    if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, lengthText, &size, WINHTTP_NO_HEADER_INDEX))
        total = std::wcstoull(lengthText, nullptr, 10);
    FILE* out = nullptr;
    if (!r.file.empty() && !(out = _wfopen(r.file.c_str(), L"wb"))) fail("Cannot write the download", pathToUtf8(r.file));
    std::unique_ptr<FILE, int (*)(FILE*)> closer(out, [](FILE* f) { return f ? std::fclose(f) : 0; });
    std::vector<char> buffer(1 << 16);
    uint64_t done = 0;
    for (;;) {
        if (cancelled(r)) fail("Cancelled");
        DWORD got = 0;
        if (!WinHttpReadData(request.h, buffer.data(), static_cast<DWORD>(buffer.size()), &got)) winHttpFail("The download was interrupted");
        if (got == 0) break;
        done += got;
        if (out) {
            if (std::fwrite(buffer.data(), 1, got, out) != got) fail("Cannot write the download", "is the disk full?");
        } else if (r.body) {
            if (r.body->size() + got > r.maxBody) fail("The update server's answer is too large");
            r.body->append(buffer.data(), got);
        }
        if (r.progress) r.progress(done, total);
    }
    if (total && done != total) fail("The download was interrupted");
    if (out && std::fflush(out) != 0) fail("Cannot write the download", pathToUtf8(r.file));
}
#elif defined(__ANDROID__)
[[noreturn]] void connectionFail(int reason) {
    if (reason == Connection::kTimedOut) fail("The connection timed out");
    if (reason == Connection::kInterrupted) fail("The download was interrupted");
    if (reason < 0) fail("Cannot reach the update server");
    fail("The update server refused the request", "HTTP " + std::to_string(reason));
}

void systemGet(const Request& r) {
    const auto connection = connect ? connect(r) : nullptr;
    if (!connection || connection->status != 200) connectionFail(connection ? connection->status : Connection::kNoConnection);
    std::unique_ptr<FILE, int (*)(FILE*)> out(r.file.empty() ? nullptr : std::fopen(r.file.c_str(), "wb"),
                                              [](FILE* f) { return f ? std::fclose(f) : 0; });
    if (!r.file.empty() && !out) fail("Cannot write the download", pathToUtf8(r.file));
    const uint64_t total = uint64_t(std::max<int64_t>(connection->length, 0));
    uint64_t done = 0;
    std::vector<char> buffer(64 << 10);
    while (const int n = connection->read(buffer.data(), int(buffer.size()))) {
        if (cancelled(r)) fail("Cancelled");
        if (n < 0) connectionFail(n);
        done += uint64_t(n);
        if (out) {
            if (std::fwrite(buffer.data(), 1, size_t(n), out.get()) != size_t(n)) fail("Cannot write the download", pathToUtf8(r.file));
        } else if (r.body) {
            if (r.body->size() + size_t(n) > r.maxBody) fail("The update server's answer is too large");
            r.body->append(buffer.data(), size_t(n));
        }
        if (r.progress) r.progress(done, total);
    }
    if (total && done != total) fail("The download was interrupted");
    if (out && std::fflush(out.get()) != 0) fail("Cannot write the download", pathToUtf8(r.file));
}
#else
// libcurl through dlopen: only its stable C ABI (option numbers from curl.h, unchanged since 7.x).
struct Curl {
    void* (*easyInit)() = nullptr;
    int (*easySetopt)(void*, int, ...) = nullptr;
    int (*easyPerform)(void*) = nullptr;
    void (*easyCleanup)(void*) = nullptr;
    int (*easyGetinfo)(void*, int, ...) = nullptr;
    const char* (*easyStrerror)(int) = nullptr;
    void* (*slistAppend)(void*, const char*) = nullptr;
    void (*slistFreeAll)(void*) = nullptr;
    bool ok = false;
    static Curl& get() {
        static Curl curl = load();
        return curl;
    }
    static Curl load() {
        Curl c;
        if (const char* v = std::getenv("FSW_HTTP_NO_LIBCURL"); v && *v) return c;  // tests: the curl program path
        void* lib = nullptr;
#ifdef __APPLE__
        lib = dlopen("/usr/lib/libcurl.4.dylib", RTLD_NOW | RTLD_LOCAL);
#else
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"})
            if ((lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
#endif
        if (!lib) return c;
        auto sym = [&](auto& target, const char* name) { target = reinterpret_cast<std::remove_reference_t<decltype(target)>>(dlsym(lib, name)); };
        sym(c.easyInit, "curl_easy_init");
        sym(c.easySetopt, "curl_easy_setopt");
        sym(c.easyPerform, "curl_easy_perform");
        sym(c.easyCleanup, "curl_easy_cleanup");
        sym(c.easyGetinfo, "curl_easy_getinfo");
        sym(c.easyStrerror, "curl_easy_strerror");
        sym(c.slistAppend, "curl_slist_append");
        sym(c.slistFreeAll, "curl_slist_free_all");
        int (*globalInit)(long) = nullptr;
        sym(globalInit, "curl_global_init");
        c.ok = c.easyInit && c.easySetopt && c.easyPerform && c.easyCleanup && c.easyGetinfo && c.easyStrerror && c.slistAppend &&
               c.slistFreeAll && globalInit && globalInit(3) == 0;
        return c;
    }
};
struct Transfer {
    const Request* request;
    FILE* out = nullptr;
    std::string error{};
    static size_t write(char* data, size_t size, size_t count, void* user) {
        auto* t = static_cast<Transfer*>(user);
        const size_t n = size * count;
        if (cancelled(*t->request)) return 0;
        if (t->out) {
            if (std::fwrite(data, 1, n, t->out) != n) {
                t->error = "Cannot write the download [is the disk full?]";
                return 0;
            }
        } else if (t->request->body) {
            if (t->request->body->size() + n > t->request->maxBody) {
                t->error = "The update server's answer is too large";
                return 0;
            }
            t->request->body->append(data, n);
        }
        return n;
    }
    static int progress(void* user, int64_t total, int64_t now, int64_t, int64_t) {
        auto* t = static_cast<Transfer*>(user);
        if (t->request->progress && now > 0) t->request->progress(uint64_t(now), uint64_t(std::max<int64_t>(total, 0)));
        return cancelled(*t->request) ? 1 : 0;
    }
};

[[noreturn]] void curlCodeFail(int code, long status, const std::string& text) {
    switch (code) {
    case 5:
    case 6: fail("Cannot reach the update server", "the server name was not found");
    case 7: fail("Cannot reach the update server", "no connection");
    case 22: fail("The update server refused the request", status ? "HTTP " + std::to_string(status) : std::string());
    case 28: fail("The connection timed out");
    case 18:
    case 56: fail("The download was interrupted");
    case 35:
    case 60: fail("Cannot reach the update server", "the secure connection failed");
    default: fail("Cannot reach the update server", text);
    }
}

void libcurlGet(const Request& r, Curl& c) {
    Transfer t{&r};
    if (!r.file.empty() && !(t.out = std::fopen(r.file.c_str(), "wb"))) fail("Cannot write the download", pathToUtf8(r.file));
    std::unique_ptr<FILE, int (*)(FILE*)> closer(t.out, [](FILE* f) { return f ? std::fclose(f) : 0; });
    std::unique_ptr<void, void (*)(void*)> handle(c.easyInit(), c.easyCleanup);
    if (!handle) fail("Cannot reach the update server", "libcurl");
    void* h = handle.get();
    void* headers = r.api ? c.slistAppend(nullptr, "Accept: application/vnd.github+json") : nullptr;
    std::unique_ptr<void, void (*)(void*)> headerList(headers, c.slistFreeAll);
    const std::string agent = userAgent();
    const long protocols = r.httpsOnly ? 2L : (1L | 2L);  // CURLPROTO_HTTP 1, CURLPROTO_HTTPS 2
    c.easySetopt(h, 10002 /*URL*/, r.url.c_str());
    c.easySetopt(h, 10018 /*USERAGENT*/, agent.c_str());
    c.easySetopt(h, 181 /*PROTOCOLS*/, protocols);
    c.easySetopt(h, 182 /*REDIR_PROTOCOLS*/, protocols);
    c.easySetopt(h, 52 /*FOLLOWLOCATION*/, 1L);
    c.easySetopt(h, 68 /*MAXREDIRS*/, 10L);
    c.easySetopt(h, 78 /*CONNECTTIMEOUT*/, 10L);
    c.easySetopt(h, 19 /*LOW_SPEED_LIMIT*/, 1L);
    c.easySetopt(h, 20 /*LOW_SPEED_TIME*/, 30L);
    if (r.api) c.easySetopt(h, 13 /*TIMEOUT*/, 30L);
    c.easySetopt(h, 99 /*NOSIGNAL*/, 1L);
    c.easySetopt(h, 45 /*FAILONERROR*/, 1L);
    if (headers) c.easySetopt(h, 10023 /*HTTPHEADER*/, headers);
    c.easySetopt(h, 20011 /*WRITEFUNCTION*/, &Transfer::write);
    c.easySetopt(h, 10001 /*WRITEDATA*/, &t);
    c.easySetopt(h, 43 /*NOPROGRESS*/, 0L);
    c.easySetopt(h, 20219 /*XFERINFOFUNCTION*/, &Transfer::progress);
    c.easySetopt(h, 10057 /*XFERINFODATA*/, &t);
    const int code = c.easyPerform(h);
    if (cancelled(r)) fail("Cancelled");
    if (!t.error.empty()) throw std::runtime_error(t.error);
    if (code != 0) {
        long status = 0;
        c.easyGetinfo(h, 0x200002 /*RESPONSE_CODE*/, &status);
        curlCodeFail(code, status, c.easyStrerror(code));
    }
    if (t.out && std::fflush(t.out) != 0) fail("Cannot write the download", pathToUtf8(r.file));
}

// The curl program (no libcurl): its exit code says what went wrong.
void programGet(const Request& r) {
    static std::atomic<unsigned> counter{0};
    fs::path target = r.file;
    if (target.empty())
        target = fs::temp_directory_path() / ("fsw-launcher-http-" + std::to_string(getpid()) + "-" + std::to_string(counter++) + ".tmp");
    const std::string protocols = r.httpsOnly ? "=https" : "=https,http";
    std::vector<std::string> args{"curl", "-fsSL", "--proto", protocols, "--proto-redir", protocols, "--connect-timeout", "10",
                                  "--speed-limit", "1", "--speed-time", "30", "-A", userAgent(), "-o", target.string()};
    if (r.api) args.insert(args.end(), {"--max-time", "30", "-H", "Accept: application/vnd.github+json"});
    args.push_back(r.url);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = -1;
    const int spawned = posix_spawnp(&pid, "curl", &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (spawned != 0) fail("Cannot download: neither libcurl nor the curl program was found");
    int status = 0;
    bool killed = false;
    for (;;) {
        const pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (w < 0) break;
        if (cancelled(r) && !killed) kill(pid, SIGTERM), killed = true;
        if (r.progress && !r.file.empty()) {
            std::error_code ec;
            const auto size = fs::file_size(target, ec);
            if (!ec) r.progress(size, 0);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::error_code ec;
    if (cancelled(r)) {
        if (r.file.empty()) fs::remove(target, ec);
        fail("Cancelled");
    }
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    if (code == 127) fail("Cannot download: neither libcurl nor the curl program was found");
    if (code != 0) {
        if (r.file.empty()) fs::remove(target, ec);
        curlCodeFail(code, 0, "curl " + std::to_string(code));
    }
    if (r.body) {
        std::ifstream in(target, std::ios::binary);
        r.body->assign(std::istreambuf_iterator<char>(in), {});
        fs::remove(target, ec);
        if (r.body->size() > r.maxBody) fail("The update server's answer is too large");
    }
    if (r.progress) {
        const auto size = fs::file_size(target, ec);
        if (!ec) r.progress(size, size);
    }
}
#endif
}  // namespace

#ifdef __ANDROID__
std::unique_ptr<Connection> (*connect)(const Request&) = nullptr;
#endif

std::string userAgent() { return std::string("FSWLauncher/") + VersionString(); }

void get(const Request& r) {
    if (!schemeOk(r)) fail("Unsupported address", r.url);
    if (cancelled(r)) fail("Cancelled");
#ifdef _WIN32
    winGet(r);
#elif defined(__ANDROID__)
    systemGet(r);
#else
    Curl& c = Curl::get();
    if (c.ok) libcurlGet(r, c);
    else programGet(r);
#endif
}
}  // namespace fsw::net

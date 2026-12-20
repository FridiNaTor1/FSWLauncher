// Cross-save requests (see cross_save.h).
#include "ui/cross_save.h"

#include "network/socket.h"
#include "network/warriorspy.h"

#include <ctime>
#include <exception>

namespace fsw::crosssave {
namespace ws = fsw::warriorspy;

const char* Platform() {
#if defined(__vita__)
    return "PS Vita";
#elif defined(__ANDROID__)
    return "Android";
#elif defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#else
    return "Linux";
#endif
}

namespace {
Result Run(ws::CloudOp op, const std::string& nick, const std::string& password, const ws::CloudInfo& info = {},
           const std::vector<uint8_t>& bundle = {}) {
    Result r;
    try {
        const auto server = ws::addressText(ws::resolveAddress(ws::host, 0));
        const std::string data(bundle.begin(), bundle.end());
        auto reply = ws::cloudRequest(server, ws::host, op, ws::title, nick, password, info, data);
        r.status = reply.status;
        r.present = reply.present;
        r.cloud = std::move(reply.info);
        r.bundle.assign(reply.data.begin(), reply.data.end());
    } catch (const std::exception& e) {
        r.error = e.what();
        if (r.error.empty()) r.error = "WarriorSpy request failed";
    }
    return r;
}
}  // namespace

Result Info(const std::string& nick, const std::string& password) { return Run(ws::CloudOp::Info, nick, password); }

Result Upload(const std::string& nick, const std::string& password, const std::vector<uint8_t>& bundle,
              const std::string& profile, int64_t saved) {
    ws::CloudInfo info;
    info.size = bundle.size();
    info.platform = Platform();
    info.version = FSW_VERSION_STRING;
    info.profile = profile;
    info.saved = saved;
    return Run(ws::CloudOp::Upload, nick, password, info, bundle);
}

Result Download(const std::string& nick, const std::string& password) {
    return Run(ws::CloudOp::Download, nick, password);
}

std::string FormatTime(int64_t unixSeconds) {
    if (unixSeconds <= 0) return "-";
    const std::time_t t = std::time_t(unixSeconds);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char out[32];
    std::strftime(out, sizeof out, "%Y-%m-%d %H:%M", &tm);
    return out;
}
}

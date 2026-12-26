#pragma once
// Times of files as Unix seconds, and Unix seconds as text for the player.
#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>

namespace fsw {

inline int64_t unixTime(std::filesystem::file_time_type t) {
    using namespace std::chrono;
    const auto sys = system_clock::now() + duration_cast<system_clock::duration>(t - std::filesystem::file_time_type::clock::now());
    return duration_cast<seconds>(sys.time_since_epoch()).count();
}

// "2026-12-15 21:04" in local time ("-" for 0)
inline std::string formatTime(int64_t unixSeconds) {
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

}  // namespace fsw

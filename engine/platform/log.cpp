#include "platform/log.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace fsw::log {
namespace {
std::mutex sMutex;
std::FILE* sFile = nullptr;
bool sQuiet = false;
const auto sStart = std::chrono::steady_clock::now();
}  // namespace

bool open(const std::filesystem::path& file) {
    std::lock_guard<std::mutex> lock(sMutex);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (sFile) std::fclose(sFile);
#ifdef _WIN32
    sFile = _wfopen(file.c_str(), L"w");
#else
    sFile = std::fopen(file.c_str(), "w");
#endif
    return sFile != nullptr;
}

void close() {
    std::lock_guard<std::mutex> lock(sMutex);
    if (sFile) std::fclose(sFile);
    sFile = nullptr;
}

void setQuiet(bool quiet) { sQuiet = quiet; }

void line(const char* text) {
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - sStart).count();
    std::lock_guard<std::mutex> lock(sMutex);
    if (!sQuiet) std::fprintf(stderr, "[%8.3f] %s\n", t, text);
    if (sFile) {
        std::fprintf(sFile, "[%8.3f] %s\n", t, text);
        std::fflush(sFile);
    }
}

void print(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    line(text);
}
}  // namespace fsw::log

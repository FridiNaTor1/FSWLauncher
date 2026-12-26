#include "platform/log.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

#include "platform/log_writer.h"

namespace fsw::log {
namespace {
std::mutex sMutex;
std::FILE* sFile = nullptr;
bool sQuiet = false;
LogWriter* sWriter = nullptr;  // (stays until the program ends: any thread may still log)
const auto sStart = std::chrono::steady_clock::now();

void write(const char* text, size_t length) {
    if (!sQuiet) std::fwrite(text, 1, length, stderr);
    if (sFile) {
        std::fwrite(text, 1, length, sFile);
        std::fflush(sFile);
    }
}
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
    if (sWriter) sWriter->Finish();
    if (sFile) std::fclose(sFile);
    sFile = nullptr;
}

void inBackground() {
    std::lock_guard<std::mutex> lock(sMutex);
    if (!sWriter) sWriter = new LogWriter(write);
}

void setQuiet(bool quiet) { sQuiet = quiet; }

void line(const char* text) {
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - sStart).count();
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "[%8.3f] ", t);
    const std::string whole = std::string(stamp) + text + '\n';
    std::lock_guard<std::mutex> lock(sMutex);
    if (sWriter) sWriter->Add(whole.data(), whole.size());
    else write(whole.data(), whole.size());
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

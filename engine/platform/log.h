#pragma once
// The runtime's log: each line to stderr and to a file (the private data folder's logs/fsw.log for the game), with
// the time since start. Thread-safe; flushed per line so a crash keeps everything up to it.
#include <filesystem>

namespace fsw::log {
bool open(const std::filesystem::path& file);  // creates the folder; false (stderr only) when it cannot
void close();
// From here on a thread of its own writes: a line can wait tens of milliseconds for the disk, which nothing that is being
// measured should. (A crash loses what it had not written yet.)
void inBackground();
void line(const char* text);
void print(const char* format, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
void setQuiet(bool quiet);  // no stderr copy
}  // namespace fsw::log

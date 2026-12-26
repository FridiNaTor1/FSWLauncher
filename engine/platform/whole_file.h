#pragma once
// Reads and writes small files whole.
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <io.h>
#elif !defined(__vita__)
#include <unistd.h>
#endif

#include "fs_util.h"
#include "vita_storage.h"

namespace fsw {

enum class FileRead {
    Whole,
    Missing,  // there is no such file
    Failed,   // there is one, but what it holds can't be told now: no permission, in use elsewhere, a card that does not answer
};

inline FileRead readWholeFileAt(const std::filesystem::path& file, std::string& out) {
    out.clear();
    errno = 0;
#ifdef _WIN32
    std::FILE* in = _wfopen(file.c_str(), L"rb");
#else
    std::FILE* in = std::fopen(file.c_str(), "rb");
#endif
    if (!in) return errno == ENOENT || errno == ENOTDIR ? FileRead::Missing : FileRead::Failed;
    const long whole = std::fseek(in, 0, SEEK_END) == 0 ? std::ftell(in) : -1;  // -1: not that kind of file
    std::rewind(in);
    char part[4096];
    for (size_t size; (size = std::fread(part, 1, sizeof(part), in)) != 0;) out.append(part, size);
    const bool good = !std::ferror(in) && (whole < 0 || out.size() >= static_cast<size_t>(whole));  // else it broke off
    std::fclose(in);
    if (good) return FileRead::Whole;
    out.clear();
    return FileRead::Failed;
}
// Whoever keeps something in the file and writes it anew must not take Failed for an empty one.
inline FileRead readWholeFile(const std::filesystem::path& file, std::string& out) {
    FileRead read = readWholeFileAt(file, out);
#ifdef __vita__
    // While it is being replaced (vita::replace), and after a replacing that broke off, the old one lies beside its place
    if (read == FileRead::Missing) read = readWholeFileAt(vita::previous(file), out);
    if (read == FileRead::Missing) read = readWholeFileAt(file, out);
#endif
    return read;
}

inline bool writeWholeFileOnce(const std::filesystem::path& file, const void* data, size_t size, [[maybe_unused]] bool durable) {
    std::filesystem::path temporary = file;
    temporary += ".tmp";
#ifdef _WIN32
    std::FILE* out = _wfopen(temporary.c_str(), L"wb");
#else
    std::FILE* out = std::fopen(temporary.c_str(), "wb");
#endif
    if (!out) return false;
    bool good = std::fwrite(data, 1, size, out) == size && std::fflush(out) == 0;
#ifdef _WIN32
    good = good && (!durable || _commit(_fileno(out)) == 0);
#elif !defined(__vita__)  // vita::replace does it for the whole card
    good = good && (!durable || ::fsync(fileno(out)) == 0);
#endif
    good = std::fclose(out) == 0 && good;
#ifdef __vita__
    std::error_code sizeError;
    good = good && std::filesystem::file_size(temporary, sizeError) == size && vita::replace(temporary, file);
#else
    good = good && atomicReplace(temporary, file);
#endif
    if (!good) {
        std::error_code ec;
        std::filesystem::remove(temporary, ec);
    }
    return good;
}

// Writes the file whole or not at all: into a new one next to it, down to the disk, then renamed over the old one.
// A crash, a full disk or an empty battery at any moment leaves the old file or the new one.
// `durable`: false for a file that nobody needs after the program's end
inline bool writeWholeFile(const std::filesystem::path& file, const void* data, size_t size, bool durable = true) {
#ifdef __vita__
    // The program was in the background in the middle of it, and the new file is lost (vita_open_files.h): again from the beginning
    for (int i = 0; i < 3; ++i) {
        const unsigned lost = vita::filesLost;
        if (writeWholeFileOnce(file, data, size, durable)) return true;
        if (vita::filesLost == lost) return false;
    }
#endif
    return writeWholeFileOnce(file, data, size, durable);
}

}  // namespace fsw

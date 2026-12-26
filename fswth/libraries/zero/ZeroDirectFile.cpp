#include "fswth/libraries/zero/ZeroDirectFile.h"

#include <cstdarg>
#include <cstdio>
#include <system_error>

#include "fswth/runtime/files.h"

namespace fswth {

static std::FILE *Handle(void *hFile) {
    return static_cast<std::FILE *>(hFile);
}

ZeroDirectFile::ZeroDirectFile(const char *pszFilename, bool bReadOnly, bool bTrunc) {
    if (bReadOnly) {
        _hFile = files::Open(pszFilename);
        return;
    }
    const std::filesystem::path path = files::Resolve(pszFilename);
    std::error_code error;
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path(), error);
    const bool create = bTrunc || !std::filesystem::exists(path, error);
#ifdef _WIN32
    _hFile = _wfopen(path.c_str(), create ? L"w+b" : L"r+b");
#else
    _hFile = std::fopen(path.c_str(), create ? "w+b" : "r+b");
#endif
}

ZeroDirectFile::~ZeroDirectFile() {
    Close();
}

void ZeroDirectFile::Close() {
    if (_hFile)
        std::fclose(Handle(_hFile));
    _hFile = nullptr;
}

uint32_t ZeroDirectFile::GetSize() {
    if (!_hFile)
        return 0;
    const long at = std::ftell(Handle(_hFile));
    std::fseek(Handle(_hFile), 0, SEEK_END);
    const long size = std::ftell(Handle(_hFile));
    std::fseek(Handle(_hFile), at, SEEK_SET);
    return static_cast<uint32_t>(size);
}

// Only ever asked for more room, to have it before the parts are written
bool ZeroDirectFile::SetSize(uint32_t lSize) {
    if (!_hFile || lSize < GetSize())
        return false;
    if (lSize == GetSize())
        return true;
    const uint32_t at = Tell();
    const bool done = !std::fseek(Handle(_hFile), static_cast<long>(lSize - 1), SEEK_SET) &&
            std::fputc(0, Handle(_hFile)) != EOF;
    return Seek(at) == at && done;
}

uint32_t ZeroDirectFile::Seek(uint32_t lOffset) {
    if (!_hFile || std::fseek(Handle(_hFile), static_cast<long>(lOffset), SEEK_SET))
        return 0;
    return lOffset;
}

uint32_t ZeroDirectFile::Tell() {
    return _hFile ? static_cast<uint32_t>(std::ftell(Handle(_hFile))) : 0;
}

uint32_t ZeroDirectFile::Read(void *pBuffer, uint32_t lSize) {
    return _hFile ? static_cast<uint32_t>(std::fread(pBuffer, 1, lSize, Handle(_hFile))) : 0;
}

uint32_t ZeroDirectFile::Write(const void *pBuffer, uint32_t lSize) {
    return _hFile ? static_cast<uint32_t>(std::fwrite(pBuffer, 1, lSize, Handle(_hFile))) : 0;
}

bool ZeroDirectFile::Printf(const char *pszString, ...) {
    if (!_hFile)
        return false;
    va_list args;
    va_start(args, pszString);
    const bool done = std::vfprintf(Handle(_hFile), pszString, args) >= 0;
    va_end(args);
    return done;
}

bool ZeroDirectFile::IsValid() const {
    return _hFile != nullptr;
}

}  // namespace fswth

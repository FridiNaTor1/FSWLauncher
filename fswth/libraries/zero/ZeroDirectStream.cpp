#include "fswth/libraries/zero/ZeroDirectStream.h"

#include <chrono>
#include <cstring>
#include <mutex>

#include "fswth/runtime/files.h"

namespace fswth {

void (*ZeroDirectStream::_pfErrorCallback)();

struct ZeroDirectStream::File {
    explicit File(std::FILE *pOpen) : pFile(pOpen) {}
    File(const File &) = delete;
    ~File() { std::fclose(pFile); }

    std::FILE *const pFile;
    std::mutex kReading;
};

ZeroDirectStream::ZeroDirectStream(const char *pszFilename) : _lRefCount(1), _szFilename(pszFilename), _lSize(0) {
    if (std::FILE *const pFile = files::Open(pszFilename))
        _pFile = std::make_shared<File>(pFile);
    if (_pFile && !std::fseek(_pFile->pFile, 0, SEEK_END))
        _lSize = static_cast<unsigned int>(std::ftell(_pFile->pFile));
}

ZeroDirectStream::ZeroDirectStream(const ZeroDirectStream &kStream)
    : _lRefCount(1), _szFilename(kStream._szFilename), _lSize(kStream._lSize), _pFile(kStream._pFile) {}

ZeroDirectStream::~ZeroDirectStream() {
    Close();
}

int ZeroDirectStream::Release() {
    if (--_lRefCount)
        return _lRefCount;
    delete this;
    return 0;
}

bool ZeroDirectStream::Read(File *pFile, void *pBuffer, unsigned int lOffset, unsigned int lBytesToRead) {
    size_t have = 0;
    if (pFile) {
        const std::lock_guard lock(pFile->kReading);
        if (!std::fseek(pFile->pFile, static_cast<long>(lOffset), SEEK_SET))
            have = std::fread(pBuffer, 1, lBytesToRead, pFile->pFile);
    }
    std::memset(static_cast<char *>(pBuffer) + have, 0, lBytesToRead - have);
    return have == lBytesToRead;
}

bool ZeroDirectStream::Read(void *pBuffer, unsigned int lOffset, unsigned int lBytesToRead) {
    return Read(_pFile.get(), pBuffer, lOffset, lBytesToRead);
}

void ZeroDirectStream::ReadBehind(void *pBuffer, unsigned int lOffset, unsigned int lBytesToRead) {
    Finalize();
    // Without a thread to be had it is read in Finalize
    _Behind = std::async(std::launch::async | std::launch::deferred,
            [pFile = _pFile, pBuffer, lOffset, lBytesToRead] { return Read(pFile.get(), pBuffer, lOffset, lBytesToRead); });
}

bool ZeroDirectStream::IsBusy() const {
    return _Behind.valid() && _Behind.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

bool ZeroDirectStream::Finalize() {
    return !_Behind.valid() || _Behind.get();
}

void ZeroDirectStream::Close() {
    Finalize();
    _pFile.reset();
}

}  // namespace fswth

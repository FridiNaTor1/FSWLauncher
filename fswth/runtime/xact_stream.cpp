#include "fswth/runtime/xact_stream.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace fswth {

static int64_t Now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static std::atomic<int64_t> s_lReadingSince = 0;  // the reader's: when its present read began, 0: none
static constexpr double LATE = 1.0;               // seconds: no read takes that long
static constexpr double SILENT = 5.0;             // the disc doesn't answer any more

XactSource::XactSource(std::FILE *pFile) : _pFile(pFile) {
    std::setvbuf(pFile, nullptr, _IONBF, 0);  // whole pieces: straight to where they go
}

// The disc closes a file, too: whoever leaves a mission would wait for one that doesn't answer. Then it stays open
XactSource::~XactSource() {
    if (XactReader::Reading() < LATE)
        std::fclose(_pFile);
}

void XactSource::Read(int64_t lAt, uint8_t *pTo, size_t nBytes) {
    const std::lock_guard kLock(_kMutex);
    size_t nRead = 0;
    if (!std::fseek(_pFile, long(lAt), SEEK_SET))
        nRead = std::fread(pTo, 1, nBytes, _pFile);
    if (nRead < nBytes)
        std::memset(pTo + nRead, 0, nBytes - nRead);
}

XactStream::XactStream(std::shared_ptr<XactSource> pSource, XactReader *pReader, int64_t lOffset, uint32_t dwBytes,
                       uint32_t dwUnit, uint32_t dwSecond)
    : _pSource(std::move(pSource)), _pReader(pReader), _lOffset(lOffset), _dwBytes(dwBytes) {
    const uint32_t dwLeast = std::max(dwSecond / 5 * 3, 8192u);
    _dwPiece = (dwLeast + dwUnit - 1) / dwUnit * dwUnit;
}

const uint8_t *XactStream::Get(uint32_t dwAt) const {
    for (const Piece &kPiece : _akPieces)
        if (const uint32_t dw = dwAt - kPiece.dwNumber * _dwPiece; dw < _dwPiece && kPiece.bState.load(std::memory_order_acquire) == READY)
            return kPiece.kData.data() + dw;
    return nullptr;
}

void XactStream::Fill(Piece &kPiece) {
    const uint32_t dwAt = kPiece.dwNumber * _dwPiece;
    const uint32_t dwThere = dwAt < _dwBytes ? std::min(_dwPiece, _dwBytes - dwAt) : 0;
    kPiece.kData.resize(_dwPiece);
    _pSource->Read(_lOffset + dwAt, kPiece.kData.data(), dwThere);
    std::fill(kPiece.kData.begin() + dwThere, kPiece.kData.end(), uint8_t(0));
    kPiece.bState.store(READY, std::memory_order_release);
}

void XactStream::Want(const uint32_t *pdwPieces, int nCount) {
    const uint32_t *pEnd = pdwPieces + std::min(nCount, PIECES);
    for (const uint32_t *p = pdwPieces; p != pEnd; p++) {
        // The place of one that is no longer wanted. While all others are still being read there is none: the next
        // call finds one
        Piece *pPlace = nullptr;
        bool bThere = false;
        for (Piece &kPiece : _akPieces) {
            const uint8_t bState = kPiece.bState.load(std::memory_order_acquire);
            if (bState != EMPTY && kPiece.dwNumber == *p)
                bThere = true;
            else if (!pPlace && (bState == EMPTY || (bState == READY && std::find(pdwPieces, pEnd, kPiece.dwNumber) == pEnd)))
                pPlace = &kPiece;
        }
        if (bThere)
            continue;
        if (!pPlace)
            return;
        pPlace->dwNumber = *p;
        pPlace->bState.store(READING, std::memory_order_relaxed);
        if (_pReader)
            _pReader->Add(weak_from_this(), int(pPlace - _akPieces.data()), p == pdwPieces);
        else
            Fill(*pPlace);
    }
}

XactReader::XactReader() : _pShared(std::make_shared<Shared>()), _kThread([p = _pShared] { Run(p); }) {}

XactReader::~XactReader() {
    std::unique_lock kLock(_pShared->kMutex);
    _pShared->bStop = true;
    _pShared->kWake.notify_one();
    const bool bOver = _pShared->kOver.wait_for(kLock, std::chrono::seconds(2), [this] { return _pShared->bOver; });
    kLock.unlock();
    if (bOver)
        _kThread.join();
    else
        _kThread.detach();
}

double XactReader::Reading() {
    const int64_t lSince = s_lReadingSince;
    return lSince ? double(Now() - lSince) * 1e-3 : 0.0;
}

bool XactReader::IsIdle() const {
    const std::lock_guard kLock(_pShared->kMutex);
    return _pShared->kJobs.empty() && !_pShared->bBusy;
}

void XactReader::Report() {
    if (_bSilent == (Reading() >= SILENT))
        return;
    _bSilent = !_bSilent;
    if (_bSilent)
        std::fprintf(stderr, "sound: the disc has not answered for %.0f seconds; the game goes on without what it should play from there\n", SILENT);
    else
        std::fprintf(stderr, "sound: the disc answers again\n");
}

void XactReader::Add(std::weak_ptr<XactStream> pStream, int iPiece, bool bUrgent) {
    {
        const std::lock_guard kLock(_pShared->kMutex);
        std::deque<Job> &kJobs = _pShared->kJobs;
        if (kJobs.size() >= 64)
            std::erase_if(kJobs, [](const Job &k) { return k.pStream.expired(); });
        const auto it = bUrgent ? std::find_if(kJobs.begin(), kJobs.end(), [](const Job &k) { return !k.bUrgent; }) : kJobs.end();
        kJobs.insert(it, {std::move(pStream), iPiece, bUrgent});
    }
    _pShared->kWake.notify_one();
}

void XactReader::Run(const std::shared_ptr<Shared> &pShared) {
    Shared &k = *pShared;
    std::unique_lock kLock(k.kMutex);
    for (;;) {
        k.kWake.wait(kLock, [&k] { return k.bStop || !k.kJobs.empty(); });
        if (k.bStop)
            break;
        const Job kJob = std::move(k.kJobs.front());
        k.kJobs.pop_front();
        k.bBusy = true;
        kLock.unlock();
        if (std::shared_ptr<XactStream> pStream = kJob.pStream.lock()) {
            s_lReadingSince = Now();
            pStream->Fill(pStream->_akPieces[size_t(kJob.iPiece)]);
            s_lReadingSince = 0;
        }
        kLock.lock();
        k.bBusy = false;
    }
    k.bOver = true;
    kLock.unlock();
    k.kOver.notify_one();
}

}  // namespace fswth

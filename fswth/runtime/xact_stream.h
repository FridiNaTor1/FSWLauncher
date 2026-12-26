#pragma once
// The data of a wave that is read from the disc while it plays: a few pieces of it, around the place where its voice is.
// With a sound device a thread of its own reads them ahead, so that neither the game nor the mixer waits for the disc:
// what isn't read yet isn't there, and the voice waits for it (XactMixer::RenderFrame).
// Without one (tests, films of the sound) each piece is there as soon as it is asked for, as time does not go on by
// itself.
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace fswth {

// The open file of a wave bank. The waves that still play keep it open.
class XactSource {
public:
    explicit XactSource(std::FILE *pFile);
    ~XactSource();
    XactSource(const XactSource &) = delete;
    XactSource &operator=(const XactSource &) = delete;
    void Read(int64_t lAt, uint8_t *pTo, size_t nBytes);  // a bad disc: the rest is silence

private:
    std::mutex _kMutex;
    std::FILE *_pFile;
};

class XactReader;

class XactStream : public std::enable_shared_from_this<XactStream> {
public:
    static constexpr int PIECES = 4;  // of at least 0.6 seconds each

    // dwUnit: what belongs together; dwSecond: so many bytes play in a second
    XactStream(std::shared_ptr<XactSource> pSource, XactReader *pReader, int64_t lOffset, uint32_t dwBytes, uint32_t dwUnit,
               uint32_t dwSecond);

    bool IsOf(const std::shared_ptr<XactSource> &pSource, int64_t lOffset, uint32_t dwBytes) const {
        return _pSource == pSource && _lOffset == lOffset && _dwBytes == dwBytes;
    }
    uint32_t PieceOf(uint32_t dwAt) const { return dwAt / _dwPiece; }
    // What is at dwAt, up to the end of its unit; null as long as it isn't read
    const uint8_t *Get(uint32_t dwAt) const;
    uint32_t Together(uint32_t dwAt) const { return _dwPiece - dwAt % _dwPiece; }  // so many bytes in one piece
    // These pieces, the most urgent first, and no others: now, or when the reader has come to them
    void Want(const uint32_t *pdwPieces, int nCount);
    bool IsReadAhead() const { return _pReader != nullptr; }

private:
    friend class XactReader;
    enum State : uint8_t { EMPTY, READING, READY };
    struct Piece {
        uint32_t dwNumber = 0;
        std::atomic<uint8_t> bState{EMPTY};  // READING: the reader's until it says READY
        std::vector<uint8_t> kData;
    };
    void Fill(Piece &kPiece);

    std::shared_ptr<XactSource> _pSource;
    XactReader *_pReader;
    int64_t _lOffset;
    uint32_t _dwBytes, _dwPiece;
    std::array<Piece, PIECES> _akPieces;
};

// The thread that reads. A disc can stop answering, for a while or for good: whoever wants something from it goes on
// without it, and a thread whose read never ends is left behind.
class XactReader {
public:
    XactReader();
    ~XactReader();
    void Add(std::weak_ptr<XactStream> pStream, int iPiece, bool bUrgent);  // before those that are not
    void Report();  // to be called now and then: says in the log when the disc has stopped answering
    bool IsIdle() const;  // nothing is left to read
    // For so many seconds the read that is going on has been, whoever's it is; 0: there is none
    static double Reading();

private:
    struct Job {
        std::weak_ptr<XactStream> pStream;  // gone with its sound
        int iPiece = 0;
        bool bUrgent = false;
    };
    struct Shared {
        std::mutex kMutex;
        std::condition_variable kWake, kOver;
        std::deque<Job> kJobs;
        bool bBusy = false, bStop = false, bOver = false;
    };
    static void Run(const std::shared_ptr<Shared> &pShared);
    std::shared_ptr<Shared> _pShared;  // the thread has it as well
    bool _bSilent = false;             // Report() has said that the disc doesn't answer
    std::thread _kThread;
};

}  // namespace fswth

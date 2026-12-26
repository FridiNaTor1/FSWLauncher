#pragma once
#include <cstdio>
#include <future>
#include <memory>
#include <string>

#include "fswth/fwd.h"

namespace fswth {

// One file read a part at a time. The original read past the system's cache in chunks, always in the background, and could
// copy the disc's file to the hard disk on the way. Here a read is done when Read returns; one that was started with
// ReadBehind keeps the stream busy. Copies of a stream share the open file.
class ZeroDirectStream {
public:
    explicit ZeroDirectStream(const char *pszFilename);
    ZeroDirectStream(const ZeroDirectStream &kStream);
    ZeroDirectStream &operator=(const ZeroDirectStream &) = delete;
    ~ZeroDirectStream();
    int AddRef() { return ++_lRefCount; }
    int Release();
    bool IsBusy() const;
    bool IsValid() const { return _pFile != nullptr; }
    const char *GetFilename() const { return _szFilename.c_str(); }
    unsigned int GetSize() const { return _lSize; }
    // What the file does not have is zero, and the result is false
    bool Read(void *pBuffer, unsigned int lOffset, unsigned int lBytesToRead);
    // The same by another thread; the buffer has to stay until Finalize. One at a time for each stream.
    void ReadBehind(void *pBuffer, unsigned int lOffset, unsigned int lBytesToRead);
    bool Abort() { return Finalize(); }
    // Waits for ReadBehind and gives its result
    bool Finalize();
    void Close();
    static void SetFatalErrorCallback(void (*pfErrorCallback)()) { _pfErrorCallback = pfErrorCallback; }

    int _lRefCount;
    std::string _szFilename;
    unsigned int _lSize;
    struct File;
    static bool Read(File *pFile, void *pBuffer, unsigned int lOffset, unsigned int lBytesToRead);
    std::shared_ptr<File> _pFile;
    std::future<bool> _Behind;
    static void (*_pfErrorCallback)();  // the disc is dirty: nobody calls it here
};

}  // namespace fswth

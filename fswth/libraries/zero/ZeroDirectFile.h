#pragma once
#include "fswth/fwd.h"

namespace fswth {

class ZeroDirectFile {
public:
    ZeroDirectFile(const char *pszFilename, bool bReadOnly, bool bTrunc);
    ~ZeroDirectFile();
    bool IsValid() const;
    void Close();
    uint32_t GetSize();
    bool SetSize(uint32_t lSize);
    uint32_t Seek(uint32_t lOffset);
    uint32_t Tell();
    uint32_t Read(void *pBuffer, uint32_t lSize);
    uint32_t Write(const void *pBuffer, uint32_t lSize);
    bool Printf(const char *pszString, ...);

    void *_hFile;
};

}  // namespace fswth

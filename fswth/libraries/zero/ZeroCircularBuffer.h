#pragma once
#include "fswth/fwd.h"

namespace fswth {

struct CItemHeader {
    unsigned int _ItemSize;
    unsigned char *_pNextItem;
};

// A queue of blocks of any size in one piece of memory. A block stays where it is until Pop.
class ZeroCircularBuffer {
public:
    enum : int {
        MIN_BUFF_SIZE = 32,
    };

    ZeroCircularBuffer(const ZeroCircularBuffer &) = delete;
    ZeroCircularBuffer &operator=(const ZeroCircularBuffer &) = delete;
    ZeroCircularBuffer(unsigned int SizeBytes) : ZeroCircularBuffer() { Init(SizeBytes); }
    ZeroCircularBuffer()
        : _BufferSize(0), _pBuffer(nullptr), _pEndBuff(nullptr), _pNextAvail(nullptr), _pNextGet(nullptr),
          _pPrevHeader(nullptr) {}
    ~ZeroCircularBuffer() { delete[] _pBuffer; }
    bool Init(unsigned int SizeBytes);
    void Flush();
    // false: no room
    bool Push(const void *pData, unsigned int DataSizeBytes);
    void *GetHeadItem(unsigned int &SizeBytesDest);
    // false: that was the last one
    bool Pop();
    unsigned int GetRemainingSize();

    unsigned int _BufferSize;
    unsigned char *_pBuffer;
    unsigned char *_pEndBuff;
    unsigned char *_pNextAvail;
    unsigned char *_pNextGet;
    CItemHeader *_pPrevHeader;
};

}  // namespace fswth

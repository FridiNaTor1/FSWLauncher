#include "fswth/libraries/zero/ZeroCircularBuffer.h"

namespace fswth {

constexpr unsigned int kHeader = (sizeof(CItemHeader) + 7u) & ~7u;

unsigned int ZeroCircularBuffer::GetRemainingSize() {
    if (!_BufferSize)
        return 0;
    if (_pNextAvail < _pNextGet)
        return static_cast<unsigned int>(_pNextGet - _pNextAvail) - 1;
    const unsigned int behind = static_cast<unsigned int>(_pEndBuff - _pNextAvail) - 1;
    const unsigned int before = _pNextGet == _pBuffer ? 0 : static_cast<unsigned int>(_pNextGet - _pBuffer) - 1;
    return behind > before ? behind : before;
}

bool ZeroCircularBuffer::Pop() {
    if (!_BufferSize || _pNextAvail == _pNextGet)
        return false;
    if (unsigned char *next = reinterpret_cast<CItemHeader *>(_pNextGet)->_pNextItem) {
        _pNextGet = next;
        return true;
    }
    Flush();
    return false;
}

void *ZeroCircularBuffer::GetHeadItem(unsigned int &SizeBytesDest) {
    if (!_BufferSize || _pNextAvail == _pNextGet)
        return nullptr;
    SizeBytesDest = reinterpret_cast<CItemHeader *>(_pNextGet)->_ItemSize;
    return _pNextGet + kHeader;
}

bool ZeroCircularBuffer::Push(const void *pData, unsigned int DataSizeBytes) {
    const auto need = static_cast<ptrdiff_t>(kHeader + ((DataSizeBytes + 7u) & ~7u));
    if (!_BufferSize)
        return false;
    if (_pNextAvail == _pNextGet)
        Flush();
    if (_pNextAvail < _pNextGet) {
        if (_pNextGet - _pNextAvail - 1 < need)
            return false;
    } else if (_pEndBuff - _pNextAvail - 1 < need) {
        if (_pNextGet - _pBuffer - 1 < need)
            return false;
        _pNextAvail = _pBuffer;
    }
    if (_pPrevHeader)
        _pPrevHeader->_pNextItem = _pNextAvail;
    _pPrevHeader = new (_pNextAvail) CItemHeader{DataSizeBytes, nullptr};
    std::memcpy(_pNextAvail + kHeader, pData, DataSizeBytes);
    _pNextAvail += need;
    return true;
}

void ZeroCircularBuffer::Flush() {
    _pNextGet = _pNextAvail = _pBuffer;
    _pPrevHeader = nullptr;
}

bool ZeroCircularBuffer::Init(unsigned int SizeBytes) {
    if (SizeBytes < MIN_BUFF_SIZE)
        SizeBytes = MIN_BUFF_SIZE;
    if (SizeBytes != _BufferSize) {
        delete[] _pBuffer;
        _pBuffer = new unsigned char[SizeBytes];
        _BufferSize = SizeBytes;
        _pEndBuff = _pBuffer + SizeBytes;
    }
    Flush();
    return true;
}

}  // namespace fswth

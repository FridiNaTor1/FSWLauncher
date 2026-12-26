#pragma once
#include <atomic>
#include <memory>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroUnknown.h"

namespace fswth {

// All vertices or all indices of a level's meshes: one buffer on the GPU, never written to again.
class XBGpuBlock {
public:
    XBGpuBlock(std::vector<unsigned char> Data, bool bIndices);
    ~XBGpuBlock();
    XBGpuBlock(const XBGpuBlock &) = delete;
    XBGpuBlock &operator=(const XBGpuBlock &) = delete;

    std::vector<unsigned char> _Data;  // breaking windows, fur and the meshes turned on the CPU read it
    bool _bIndices;
    std::atomic<uint32_t> _nBuffer;
    KnownMark _Known;
};

// Vertices or indices of a descriptor. The original hands out pieces of two memory pools; here a level's meshes have
// pieces of its blocks, and every other descriptor has its own data. Static data is uploaded once, before its first
// draw; dynamic data goes into the stream of each frame that draws it, until a later frame finds it unchanged: from then
// on it has a buffer of its own as well. While two threads draw (XBTwoLists) both may ask for static data.
class XBGpuBuffer {
public:
    enum { DYNAMIC = 1 };

    XBGpuBuffer(uint32_t nBytes, unsigned char Flags, bool bIndices);
    XBGpuBuffer(std::shared_ptr<XBGpuBlock> pBlock, uint32_t nStart, uint32_t nBytes);
    ~XBGpuBuffer();
    XBGpuBuffer(const XBGpuBuffer &) = delete;
    XBGpuBuffer &operator=(const XBGpuBuffer &) = delete;
    // To write: what is there now is uploaded again. A piece of a block is only read.
    void *Lock();
    // Dynamic: the data is somewhere else and stays there until it has been drawn, once
    void Lend(const void *pData, uint32_t nBytes) { _pLent = pData, _nBytes = nBytes, _bChanged = true; }
    const void *GetData() const { return _pBlock ? _pBlock->_Data.data() + _nOffset : _pLent ? _pLent : _Data.data(); }
    uint32_t GetSize() const { return _pBlock || _pLent ? _nBytes : static_cast<uint32_t>(_Data.size()); }
    bool IsDynamic() const { return (_Flags & DYNAMIC) != 0; }
    bool IsPiece() const { return _pBlock != nullptr; }
    // A piece of a block is the same in every picture. Its block then has the mark
    bool MarkKnown() const {
        if (_pBlock)
            _pBlock->_Known.Set();
        return _pBlock != nullptr;
    }
    // For a draw: the buffer on the GPU and where in it the data starts. Of dynamic data only what is used goes there.
    uint32_t Bind(uint32_t nStride, uint32_t &nOffset, uint32_t nUsed);
    static uint32_t GetMemoryUsed(bool bIndices) { return s_nMemoryUsed[bIndices]; }

private:
    uint32_t BindDynamic(uint32_t nStride, uint32_t &nOffset, uint32_t nUsed);
    void Upload();

    std::vector<unsigned char> _Data;
    std::shared_ptr<XBGpuBlock> _pBlock;
    const void *_pLent = nullptr;
    uint32_t _nBytes;  // of the block, from _nOffset on, or of what is lent
    unsigned char _Flags;
    bool _bIndices;
    std::atomic<bool> _bChanged;
    std::atomic<uint32_t> _nBuffer;
    uint32_t _nOffset;
    uint64_t _nFrame;
    uint32_t _nStreamed, _nKept;  // dynamic: how much of it this frame's stream has, and the buffer
    static uint32_t s_nMemoryUsed[2];
    friend class XBGpuBlock;
};

class XBVertexBuffer : public ZeroUnknown, public XBGpuBuffer {
public:
    XBVertexBuffer(uint32_t nBytes, unsigned char Flags) : XBGpuBuffer(nBytes, Flags, false) {}
    XBVertexBuffer(std::shared_ptr<XBGpuBlock> pBlock, uint32_t nStart, uint32_t nBytes)
        : XBGpuBuffer(std::move(pBlock), nStart, nBytes) {}
};

}  // namespace fswth

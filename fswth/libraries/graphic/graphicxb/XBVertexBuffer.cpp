#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <utility>

#include "render/gpu.h"

namespace fswth {

uint32_t XBGpuBuffer::s_nMemoryUsed[2];

XBGpuBlock::XBGpuBlock(std::vector<unsigned char> Data, bool bIndices)
    : _Data(std::move(Data)), _bIndices(bIndices), _nBuffer(0) {
    XBGpuBuffer::s_nMemoryUsed[_bIndices] += static_cast<uint32_t>(_Data.size());
}

XBGpuBlock::~XBGpuBlock() {
    XBGpuBuffer::s_nMemoryUsed[_bIndices] -= static_cast<uint32_t>(_Data.size());
    if (_nBuffer)
        fsw::gpu::Get().DestroyBuffer(_nBuffer);
}

XBGpuBuffer::XBGpuBuffer(std::shared_ptr<XBGpuBlock> pBlock, uint32_t nStart, uint32_t nBytes)
    : _pBlock(std::move(pBlock)), _nBytes(nBytes), _Flags(0), _bIndices(_pBlock->_bIndices), _bChanged(false),
      _nBuffer(0), _nOffset(nStart), _nFrame(~uint64_t(0)), _nStreamed(0), _nKept(0) {}

XBGpuBuffer::XBGpuBuffer(uint32_t nBytes, unsigned char Flags, bool bIndices)
    : _Data(nBytes), _nBytes(nBytes), _Flags(Flags), _bIndices(bIndices), _bChanged(true), _nBuffer(0), _nOffset(0),
      _nFrame(~uint64_t(0)), _nStreamed(0), _nKept(0) {
    s_nMemoryUsed[_bIndices] += nBytes;
}

XBGpuBuffer::~XBGpuBuffer() {
    if (_pBlock)
        return;
    s_nMemoryUsed[_bIndices] -= static_cast<uint32_t>(_Data.size());
    if (_nBuffer && IsDynamic())
        fsw::gpu::Get().DestroyBufferLater(_nBuffer);
    else if (_nBuffer)
        fsw::gpu::Get().DestroyBuffer(_nBuffer);
}

void *XBGpuBuffer::Lock() {
    if (_pBlock)
        return _pBlock->_Data.data() + _nOffset;
    _bChanged = true;
    return _Data.data();
}

uint32_t XBGpuBuffer::BindDynamic(uint32_t nStride, uint32_t &nOffset, uint32_t nUsed) {
    auto &gpu = fsw::gpu::Get();
    // The pictures between two steps (render/gpu_blend.h) are made of all that both steps have in their streams
    const bool following = gpu.Following();
    const uint32_t size = GetSize(), bytes = following ? size : std::min(nUsed, size);
    const bool changed = _bChanged.load(std::memory_order_relaxed), first = _nFrame != gpu.FrameNumber();
    _bChanged.store(false, std::memory_order_relaxed);
    _nFrame = gpu.FrameNumber();
    if (first)
        _nStreamed = 0;
    if (changed)
        _nKept = 0;
    if (_nKept >= bytes && !following) {
        nOffset = 0;
        return _nBuffer;
    }
    if (_nBuffer && first) {
        gpu.DestroyBuffer(_nBuffer);
        _nBuffer = _nKept = 0;
    }
    constexpr uint32_t WORTH_IT = 1024;
    if (!changed && first && !following && bytes >= WORTH_IT) {
        _nBuffer = gpu.CreateBuffer(GetData(), bytes, _bIndices);
        _nKept = bytes;
        nOffset = 0;
        return _nBuffer;
    }
    if (changed || bytes > _nStreamed) {
        std::memcpy(gpu.Vertices(bytes, nStride, _nOffset), GetData(), bytes);
        _nStreamed = bytes;
    }
    nOffset = _nOffset;
    return fsw::gpu::kStream;
}

// Whoever comes first does it
void XBGpuBuffer::Upload() {
    static std::mutex s_Mutex;
    const std::lock_guard lock(s_Mutex);
    auto &gpu = fsw::gpu::Get();
    if (_pBlock) {
        if (!_pBlock->_nBuffer)
            _pBlock->_nBuffer = gpu.CreateBuffer(_pBlock->_Data.data(), _pBlock->_Data.size(), _bIndices);
        return;
    }
    if (!_nBuffer)
        _nBuffer = gpu.CreateBuffer(_Data.data(), _Data.size(), _bIndices);
    else if (_bChanged)
        gpu.UpdateBuffer(_nBuffer, _Data.data(), _Data.size());
    _bChanged = false;
}

uint32_t XBGpuBuffer::Bind(uint32_t nStride, uint32_t &nOffset, uint32_t nUsed) {
    if (!_pBlock && IsDynamic())
        return BindDynamic(nStride, nOffset, nUsed);
    // (only the number counts here, so any order will do)
    const std::atomic<uint32_t> &buffer = _pBlock ? _pBlock->_nBuffer : _nBuffer;
    if (!buffer.load(std::memory_order_relaxed) || _bChanged.load(std::memory_order_relaxed))
        Upload();
    nOffset = _pBlock ? _nOffset : 0;
    return buffer.load(std::memory_order_relaxed);
}

}  // namespace fswth

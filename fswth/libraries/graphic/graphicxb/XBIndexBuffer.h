#pragma once
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"

namespace fswth {

class XBIndexBuffer : public XBGpuBuffer {
public:
    XBIndexBuffer(uint32_t nCount, unsigned char Flags) : XBGpuBuffer(nCount * 2, Flags, true) {}
    XBIndexBuffer(std::shared_ptr<XBGpuBlock> pBlock, uint32_t nFirst, uint32_t nCount)
        : XBGpuBuffer(std::move(pBlock), nFirst * 2, nCount * 2) {}
    uint32_t GetCount() const { return GetSize() / 2; }
    unsigned short *GetIndices() { return static_cast<unsigned short *>(Lock()); }
};

}  // namespace fswth

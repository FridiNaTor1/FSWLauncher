#include "fswth/libraries/graphic/graphicxb/XBPakGeometry.h"

#include "fswth/libraries/graphic/graphicxb/XBIndexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"

namespace fswth {

XBPakGeometry::XBPakGeometry(import::GpuMeshes Meshes)
    : _Draws(std::move(Meshes.draws)), _Streams(std::move(Meshes.streams)),
      _pVertices(std::make_shared<XBGpuBlock>(std::move(Meshes.vertices), false)),
      _pPlaces(std::make_shared<std::vector<import::GpuPlace>>(std::move(Meshes.places))) {
    const auto *indices = reinterpret_cast<const unsigned char *>(Meshes.indices.data());
    _pIndices = std::make_shared<XBGpuBlock>(std::vector(indices, indices + Meshes.indices.size() * 2), true);
    for (const import::GpuStream &stream : _Streams)
        _Buffers.push_back(new XBVertexBuffer(_pVertices, stream.at, stream.stride * stream.count));
}

XBPakGeometry::~XBPakGeometry() {
    for (XBVertexBuffer *buffer : _Buffers)
        buffer->Release();
}

void XBPakGeometry::Create(uint32_t nDescriptor, ZeroRenderDescriptor &Owner) {
    static constexpr uint32_t PACKED = ZERO_FORMAT_PACKED_POSITION | ZERO_FORMAT_PACKED_NORMAL | ZERO_FORMAT_PACKED_UV;
    const import::GpuDraw &draw = _Draws[nDescriptor];
    auto *cookie = new XBRenderCookie;
    uint32_t packed = 0;
    for (const int32_t n : draw.stream) {
        if (n < 0)
            continue;
        const auto i = static_cast<size_t>(n);
        const uint32_t slot = cookie->_nStreams++;
        cookie->_ZeroFmt[slot] = _Streams[i].format;
        cookie->_UVMap[slot] = _Streams[i].uvMap;
        cookie->_Stride[slot] = _Streams[i].stride;
        cookie->_pVB[slot] = _Buffers[i];
        _Buffers[i]->AddRef();
        packed |= _Streams[i].format & PACKED;
    }
    Owner.format = (Owner.format & ~PACKED) | packed;  // the PC's records say what the Xbox's meshes are
    Owner._Codec = draw.codec;
    Owner.primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    if (draw.indices)
        cookie->_pIB = new XBIndexBuffer(_pIndices, draw.first, draw.indices);
    cookie->Resize(Owner, static_cast<int>(draw.vertices), static_cast<int>(draw.indices));
    cookie->MakeLayout();
    if (draw.place >= 0) {
        cookie->_pPlace = {_pPlaces, &(*_pPlaces)[static_cast<size_t>(draw.place)]};
        Owner._Order = draw.first + 1;
    }
    Owner.cookie = cookie;
}

}  // namespace fswth

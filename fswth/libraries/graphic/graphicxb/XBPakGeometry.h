#pragma once
#include <memory>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/import/gpu_mesh.h"

namespace fswth {

class XBGpuBlock;

// Makes the cookies of a pak's descriptors: pieces of one block of vertices and one of indices.
class XBPakGeometry {
public:
    explicit XBPakGeometry(import::GpuMeshes Meshes);
    ~XBPakGeometry();
    XBPakGeometry(const XBPakGeometry &) = delete;
    XBPakGeometry &operator=(const XBPakGeometry &) = delete;
    // Fills in Owner's counts and gives it its cookie
    void Create(uint32_t nDescriptor, ZeroRenderDescriptor &Owner);

private:
    std::vector<import::GpuDraw> _Draws;
    std::vector<import::GpuStream> _Streams;
    std::shared_ptr<XBGpuBlock> _pVertices, _pIndices;
    std::shared_ptr<const std::vector<import::GpuPlace>> _pPlaces;
    std::vector<XBVertexBuffer *> _Buffers;  // one for each stream
};

}  // namespace fswth

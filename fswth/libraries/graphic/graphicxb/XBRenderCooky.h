#pragma once
#include <atomic>
#include <memory>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/import/gpu_mesh.h"
#include "fswth/libraries/zero/ZeroKnown.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "render/gpu.h"

namespace fswth {

// The bits of ZeroRenderDescriptor::format
enum ZeroFormat : uint32_t {
    ZERO_FORMAT_POSITION4 = 1,       // four floats: a place on the screen
    ZERO_FORMAT_SKIN = 2,            // position, two weights, three bones
    ZERO_FORMAT_NORMAL = 4,
    ZERO_FORMAT_DIFFUSE = 0x10,
    ZERO_FORMAT_LIGHT = 0x20,
    ZERO_FORMAT_VECTORS = 0xc0,      // the number of tangent space vectors
    ZERO_FORMAT_UVS = 0xf00,         // the number of UV sets
    ZERO_FORMAT_UV_3D = 0xf000,      // a bit for each set
    ZERO_FORMAT_NO_POSITION = 0x10000,
    ZERO_FORMAT_SHADOW = 0x20000,    // the corners of the skinned shadow volume
    ZERO_FORMAT_PACKED_POSITION = 0x40000,
    ZERO_FORMAT_PACKED_NORMAL = 0x80000,
    ZERO_FORMAT_PACKED_DIFFUSE = 0x100000,
    ZERO_FORMAT_PACKED_LIGHT = 0x200000,
    ZERO_FORMAT_PACKED_UV = 0x1000000,
};

// The vertices of a descriptor on the GPU. A vertex has the original's attributes in the original's order, but each
// begins at a multiple of four bytes.
class XBRenderCookie : public ZeroRenderCookie {
public:
    static constexpr uint32_t UV_MAP_ALL = 0x76543210;

    XBRenderCookie();
    XBRenderCookie(const XBRenderCookie &) = delete;
    virtual ~XBRenderCookie();
    virtual void Release(ZeroRenderDescriptor &Owner) override;
    virtual bool Lock(ZeroRenderDescriptor &Owner, unsigned char Flags, ZeroVertexRecord &Rec) override;
    virtual void Unlock(ZeroRenderDescriptor &Owner) override;
    // Instead of Lock and Unlock: the vertices are made already, as MakeLayout has them for Owner's format, and stay where they
    // are until they have been drawn, once
    void Lend(ZeroRenderDescriptor &Owner, const void *pVertices, int nVertexCount);
    virtual void RefData(ZeroRenderDescriptor &Owner, const ZeroRenderDescriptor &Ref) override;
    virtual void Resize(ZeroRenderDescriptor &Owner, int nVertexCount, int nIndexCount) override;
    virtual void RefIndices(ZeroRenderDescriptor &Owner, const ZeroRenderDescriptor &Ref) override;
    virtual unsigned short *CreateIndices(ZeroRenderDescriptor &Owner, int nIndexCount) override;
    // The size of a vertex, and with Layout the attributes of one stream, after those of the stream before it
    // UVMap has four bits for each texture stage: the UV set it reads. Only the sets that are read are there.
    static uint32_t CalcLayout(uint32_t ZeroFmt, uint32_t StreamNr, int &nTextures, int &nVectors,
            fsw::gpu::VertexLayout *pLayout, uint32_t UVMap = UV_MAP_ALL);
    static uint32_t CalcSize(uint32_t ZeroFmt, uint32_t UVMap = UV_MAP_ALL);
    // For the pictures between two steps, after Lock: the vertices belong to things that come and go, nVertices each. The
    // caller adds one element for each, in their order; its number is the same in the next step.
    static XBRenderCookie &BeginElements(ZeroRenderDescriptor &Desc, int nVertices, bool bScreenUV = false);
    void AddElement(const void *pOwner, uint32_t nIndex);
    static void SetupRecord(ZeroVertexRecord &Rec, unsigned char *Ptr, uint32_t ZeroFmt, int Stride, int Codec,
            int &nTextures, int &nVectors, uint32_t UVMap = UV_MAP_ALL);
    XBRenderCookie &operator=(const XBRenderCookie &) = delete;
    void MakeLayout();
    // Made with the level and the same in every picture: draws of it can be kept (XBKnownDraws). It then has the mark
    bool MarkKnown();
    // A shadow volume without a hole, wherever the light is (XBShadowVolume.cpp). Looked at once
    bool IsClosed(const ZeroRenderDescriptor &Owner);
    // Whether every corner has the full alpha, or the full green, which is that of some decals. Looked at once
    bool HasSolidCorners(const ZeroRenderDescriptor &Owner, bool bGreen);
    // Whether the three normals of each of its triangles are the same but for ten degrees: what light falls on it can be worked out at
    // the corners then, and in between it is right but for less than one level of 255. Looked at once
    bool IsEven(const ZeroRenderDescriptor &Owner) const;
    // For the corners of a skin (XBBoneBalls.cpp), once, when the level is made: any thread reads what it found
    void MeasureBones(const ZeroRenderDescriptor &Owner);

    uint32_t _PrimCount;
    uint32_t _nStreams;
    XBIndexBuffer *_pIB;
    uint32_t _Stride[2];
    uint32_t _ZeroFmt[2];
    XBVertexBuffer *_pVB[2];
    uint32_t _UVMap[2];
    uint16_t _Layout;
    bool _bWholeScreen;  // a picture that covers the screen from side to side (all of it in a window narrower than 4:3)
    // Where the object stood when its vertices were put into the world; none: they are around its origin
    std::shared_ptr<const import::GpuPlace> _pPlace;
    std::vector<uint64_t> _Elements;  // until the next Lock
    uint8_t _nElement;
    bool _bStill;                     // what is there stays where it is; another one may take its place
    bool _bScreenUV;                  // the texture coordinates are a place on the screen and move with it
    bool _bGrows;                     // the elements are a line that gets longer all the time, the newest one first
    signed char _nClosed;             // -1: not looked at yet
    signed char _nSolid;              // the same; 1: the alpha is full, 2: the green
    mutable std::atomic<signed char> _nEven;  // the same, by either of two threads that draw
    std::vector<ZeroVector4> _BoneBalls;  // around the corners on each bone, in the mesh's space. w < 0: none; empty: not measured
    KnownMark _Known;
};

uint32_t MergeFormat(uint32_t ZeroFmt1, uint32_t ZeroFmt2);

}  // namespace fswth

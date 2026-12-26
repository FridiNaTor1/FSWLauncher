#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

#include "engine/once.h"
#include "fswth/libraries/graphic/graphicxb/XBIndexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"

namespace fswth {

// The format of a descriptor with the streams of both
uint32_t MergeFormat(uint32_t ZeroFmt1, uint32_t ZeroFmt2) {
    const uint32_t nUVs = ZeroFmt2 >> 8 & 0xf;
    return ((nUVs * 0x100 + (ZeroFmt1 & 0xffffff00)) & ZERO_FORMAT_UVS) |
           (((ZeroFmt1 & ZERO_FORMAT_NO_POSITION) | 0x73ef03f) & ZeroFmt2) |
           (((ZeroFmt1 & 0xffffffc0) + ZeroFmt2) & ZERO_FORMAT_VECTORS) | (ZeroFmt1 & ZERO_FORMAT_UV_3D) << nUVs |
           (ZeroFmt1 & 0x73e003f);
}

XBRenderCookie::XBRenderCookie()
    : _PrimCount(0), _nStreams(0), _pIB(nullptr), _Stride(), _ZeroFmt(), _pVB(), _UVMap{UV_MAP_ALL, UV_MAP_ALL},
      _Layout(0), _bWholeScreen(false), _nElement(1), _bStill(false), _bScreenUV(false), _bGrows(false), _nClosed(-1), _nSolid(-1), _nEven(-1) {}

XBRenderCookie::~XBRenderCookie() {
    delete _pIB;
    for (XBVertexBuffer *buffer : _pVB)
        if (buffer)
            buffer->Release();
}

bool XBRenderCookie::MarkKnown() {
    if (!_nStreams || (_ZeroFmt[0] & ZERO_FORMAT_POSITION4) || _Known.ChangesOften() || (_pIB && !_pIB->MarkKnown()))
        return false;
    for (uint32_t i = 0; i < _nStreams; i++)
        if (!_pVB[i]->MarkKnown())
            return false;
    _Known.Set();
    return true;
}

bool XBRenderCookie::HasSolidCorners(const ZeroRenderDescriptor &Owner, bool bGreen) {
    if (_nSolid < 0) {
        uint8_t alpha = 0, green = 0;  // both are the lowest there are, once a stream has them
        for (uint32_t i = 0; i < _nStreams; i++) {
            size_t end = 0, at = 0;
            bool coloured = false;
            import::ForEachAttribute(_ZeroFmt[i], _UVMap[i], [&](int input, fsw::gpu::Attribute, int size) {
                if (input == 2)
                    at = end, coloured = true;
                end += static_cast<size_t>(size);
            });
            const size_t count = Owner.vertexCount, stride = _Stride[i];
            if (!coloured || !count || _pVB[i]->GetSize() < stride * count)
                continue;
            const auto *colour = static_cast<const unsigned char *>(_pVB[i]->GetData()) + at;  // blue, green, red, alpha
            alpha = green = 255;
            for (size_t n = 0; n < count; n++, colour += stride)
                alpha = std::min(alpha, colour[3]), green = std::min(green, colour[1]);
        }
        _nSolid = static_cast<signed char>((alpha == 255 ? 1 : 0) | (green == 255 ? 2 : 0));
    }
    return (_nSolid & (bGreen ? 2 : 1)) != 0;
}

static bool FindEven(const XBRenderCookie &Cookie, const ZeroRenderDescriptor &Owner) {
    static constexpr float LEAST = 0.9848f;  // the cosine of ten degrees
    const uint32_t count = static_cast<uint32_t>(Owner.vertexCount);
    if (Owner.primitive != ZERO_PRIMITIVE_TRIANGLELIST)
        return false;
    const unsigned char *normals = nullptr;
    size_t stride = 0;
    bool packed = false;
    for (uint32_t i = 0; i < Cookie._nStreams; i++) {
        size_t end = 0;
        import::ForEachAttribute(Cookie._ZeroFmt[i], Cookie._UVMap[i], [&](int input, fsw::gpu::Attribute, int size) {
            if (input == 1 && !Cookie._pVB[i]->IsDynamic() && Cookie._pVB[i]->GetSize() >= Cookie._Stride[i] * count) {
                normals = static_cast<const unsigned char *>(Cookie._pVB[i]->GetData()) + end;
                stride = Cookie._Stride[i];
                packed = size == 4;
            }
            end += static_cast<size_t>(size);
        });
    }
    if (!normals)
        return false;
    const auto *index = Cookie._pIB ? static_cast<const uint16_t *>(Cookie._pIB->GetData()) : nullptr;
    const uint32_t corners = index ? static_cast<uint32_t>(Cookie._pIB->GetCount()) : count;
    for (uint32_t i = 0; i + 3 <= corners; i += 3) {
        const unsigned char *at[3];
        for (uint32_t k = 0; k < 3; k++) {
            const uint32_t corner = index ? index[i + k] : i + k;
            if (corner >= count)
                return false;
            at[k] = normals + corner * stride;
        }
        const size_t bytes = packed ? 3 : 12;
        if (!std::memcmp(at[0], at[1], bytes) && !std::memcmp(at[0], at[2], bytes))
            continue;
        ZeroVector3 n[3];
        for (uint32_t k = 0; k < 3; k++) {
            float v[3];
            if (packed)
                for (int e = 0; e < 3; e++)
                    v[e] = static_cast<float>(at[k][e]) * (2.0f / 255.0f) - 1.0f;
            else
                std::memcpy(v, at[k], sizeof v);
            const float size = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (!(size > 0.5f))
                return false;
            n[k].Set(v[0] / size, v[1] / size, v[2] / size);
        }
        for (int k = 0; k < 3; k++) {
            const ZeroVector3 &a = n[k], &b = n[(k + 1) % 3];
            if (a.x * b.x + a.y * b.y + a.z * b.z < LEAST)
                return false;
        }
    }
    return true;
}

bool XBRenderCookie::IsEven(const ZeroRenderDescriptor &Owner) const {
    signed char even = _nEven.load(std::memory_order_relaxed);
    if (even < 0) {
        even = FindEven(*this, Owner);
        _nEven.store(even, std::memory_order_relaxed);
    }
    return even != 0;
}

void XBRenderCookie::Release(ZeroRenderDescriptor &) {
    delete this;
}

void XBRenderCookie::RefData(ZeroRenderDescriptor &Owner, const ZeroRenderDescriptor &Ref) {
    _Known.Change();
    _nSolid = _nEven = -1;
    Owner.format = MergeFormat(Owner.format, Ref.format);
    if (Owner.vertexCount < Ref.vertexCount)
        Owner.vertexCount = Ref.vertexCount;
    const auto &other = static_cast<const XBRenderCookie &>(*Ref.cookie);
    for (uint32_t i = 0; i < other._nStreams && _nStreams < 2; i++, _nStreams++) {
        _Stride[_nStreams] = other._Stride[i];
        _ZeroFmt[_nStreams] = other._ZeroFmt[i];
        _UVMap[_nStreams] = other._UVMap[i];
        other._pVB[i]->AddRef();
        _pVB[_nStreams] = other._pVB[i];
    }
    if (!_pPlace)
        _pPlace = other._pPlace;
    _Layout = 0;
}

void XBRenderCookie::RefIndices(ZeroRenderDescriptor &, const ZeroRenderDescriptor &) {}

void XBRenderCookie::Resize(ZeroRenderDescriptor &Owner, int nVertexCount, int nIndexCount) {
    _Known.Change();
    Owner.vertexCount = static_cast<unsigned int>(nVertexCount) & 0x1ffff;
    Owner.indexCount = nIndexCount;
    const uint32_t n = static_cast<uint32_t>(nIndexCount ? nIndexCount : nVertexCount);
    switch (Owner.primitive) {
    case ZERO_PRIMITIVE_POINTLIST: _PrimCount = n; break;
    case ZERO_PRIMITIVE_LINELIST: _PrimCount = n / 2; break;
    case ZERO_PRIMITIVE_LINESTRIP: _PrimCount = n - 1; break;
    case ZERO_PRIMITIVE_TRIANGLELIST: _PrimCount = n / 3; break;
    case ZERO_PRIMITIVE_TRIANGLESTRIP:
    case ZERO_PRIMITIVE_TRIANGLEFAN: _PrimCount = n - 2; break;
    case ZERO_PRIMITIVE_QUADLIST: _PrimCount = n / 4; break;
    default: _PrimCount = 0; break;
    }
}

bool XBRenderCookie::Lock(ZeroRenderDescriptor &Owner, unsigned char Flags, ZeroVertexRecord &Rec) {
    const bool dynamic = (Flags & XBGpuBuffer::DYNAMIC) != 0;
    // Pieces of a level's blocks are only read: a pane that breaks looks for its corners
    const bool changes = dynamic || !_nStreams || !std::all_of(_pVB, _pVB + _nStreams, [](const auto *buffer) { return buffer->IsPiece(); }) ||
                         (_pIB ? !Owner.indexCount || !_pIB->IsPiece() : Owner.indexCount != 0);
    Rec = ZeroVertexRecord();
    _Elements.clear();
    if (changes)
        _nSolid = _nEven = -1;
    if (!Owner.vertexCount || Owner.format == ZERO_FORMAT_NO_POSITION) {
        _nStreams = 0;
    } else {
        if (!_nStreams || dynamic) {
            const uint32_t stride = CalcSize(Owner.format), size = stride * Owner.vertexCount;
            if (!_pVB[0] || !_pVB[0]->IsDynamic() || _pVB[0]->GetRefCount() > 1 || _pVB[0]->GetSize() != size) {
                if (_pVB[0])
                    _pVB[0]->Release();
                _pVB[0] = new XBVertexBuffer(size, Flags);
            }
            if (!_nStreams || _ZeroFmt[0] != Owner.format)
                _Layout = 0;
            _nStreams = 1;
            _ZeroFmt[0] = Owner.format;
            _UVMap[0] = UV_MAP_ALL;
            _Stride[0] = stride;
        }
        int nTextures = 0, nVectors = 0;
        for (uint32_t i = _nStreams; i-- > 0;)
            SetupRecord(Rec, static_cast<unsigned char *>(_pVB[i]->Lock()), _ZeroFmt[i], static_cast<int>(_Stride[i]),
                    static_cast<int>(Owner._Codec), nTextures, nVectors, _UVMap[i]);
    }
    if (!Owner.indexCount) {
        delete _pIB;
        _pIB = nullptr;
    } else {
        if (!_pIB || dynamic) {
            if (!_pIB || !_pIB->IsDynamic() || _pIB->GetCount() != static_cast<uint32_t>(Owner.indexCount)) {
                delete _pIB;
                _pIB = new XBIndexBuffer(static_cast<uint32_t>(Owner.indexCount), Flags);
            }
        }
        Rec.indexArray = _pIB->GetIndices();
    }
    if (changes)
        Resize(Owner, static_cast<int>(Owner.vertexCount), Owner.indexCount);
    return true;
}

void XBRenderCookie::Unlock(ZeroRenderDescriptor &Owner) {
    if (_nStreams && _ZeroFmt[0] & ZERO_FORMAT_POSITION4) {
        float left = 1.0f, right = 0.0f, top = 1.0f, bottom = 0.0f;
        const auto *vertex = static_cast<const unsigned char *>(_pVB[0]->GetData());
        for (uint32_t i = 0; i < Owner.vertexCount; i++, vertex += _Stride[0]) {
            float p[2];
            std::memcpy(p, vertex, sizeof p);
            left = std::min(left, p[0]);
            right = std::max(right, p[0]);
            top = std::min(top, p[1]);
            bottom = std::max(bottom, p[1]);
        }
        // A camera's pane ends at the last pixel, not behind it: the cinematics' borders are 639 wide
        const XBVideo *video = static_cast<XBVideo *>(ZeroVideo::GetVideo());
        _bWholeScreen = left <= 0.0f && right >= static_cast<float>(video->GetWidth()) - 1.0f &&
                (video->GetTall() == 1.0f || (top <= 0.0f && bottom >= static_cast<float>(video->GetHeight()) - 1.0f));
    }
    if (!_Layout && _nStreams)
        MakeLayout();
}

void XBRenderCookie::Lend(ZeroRenderDescriptor &Owner, const void *pVertices, int nVertexCount) {
    if (!_nStreams) {
        _nStreams = 1;
        _ZeroFmt[0] = Owner.format;
        _UVMap[0] = UV_MAP_ALL;
        _Stride[0] = CalcSize(Owner.format);
        _pVB[0] = new XBVertexBuffer(0, XBGpuBuffer::DYNAMIC);
        MakeLayout();
    }
    _Elements.clear();
    _pVB[0]->Lend(pVertices, static_cast<uint32_t>(nVertexCount) * _Stride[0]);
    Resize(Owner, nVertexCount, 0);
}

void XBRenderCookie::MakeLayout() {
    auto &layouts = fsw::Once([]() -> auto & {
        static std::map<std::array<uint32_t, 4>, uint16_t> s_Layouts;
        return s_Layouts;
    });
    const bool two = _nStreams > 1;
    uint16_t &layout = layouts[{_ZeroFmt[0], _UVMap[0], two ? _ZeroFmt[1] : 0, two ? _UVMap[1] : 0}];
    if (!layout) {
        fsw::gpu::VertexLayout l;
        int nTextures = 0, nVectors = 0;
        for (uint32_t i = _nStreams; i-- > 0;)
            CalcLayout(_ZeroFmt[i], i, nTextures, nVectors, &l, _UVMap[i]);
        layout = fsw::gpu::Get().Layout(l);
    }
    _Layout = layout;
}

unsigned short *XBRenderCookie::CreateIndices(ZeroRenderDescriptor &Owner, int nIndexCount) {
    delete _pIB;
    _pIB = new XBIndexBuffer(static_cast<uint32_t>(nIndexCount), 0);
    Resize(Owner, static_cast<int>(Owner.vertexCount), nIndexCount);
    return _pIB->GetIndices();
}

uint32_t XBRenderCookie::CalcLayout(uint32_t ZeroFmt, uint32_t StreamNr, int &nTextures, int &nVectors,
        fsw::gpu::VertexLayout *pLayout, uint32_t UVMap) {
    int offset = 0;
    import::ForEachAttribute(ZeroFmt, UVMap, [&](int input, fsw::gpu::Attribute format, int size) {
        const auto add = [&](int location, int last) {
            if (pLayout && location <= last)
                pLayout->Add(location, static_cast<int>(StreamNr), format, offset);
        };
        if (input >= 32) {
            add(4 + nVectors + input - 32, 5);
        } else if (input >= 16) {
            for (int stage = 0; stage < static_cast<int>(ZeroFmt >> 8 & 0xf); stage++)
                if (static_cast<int>(UVMap >> 4 * stage & 0xf) == input - 16)
                    add(6 + nTextures + stage, 11);
        } else {
            add(input, input);
        }
        offset += size;
    });
    nTextures += static_cast<int>(ZeroFmt >> 8 & 0xf);
    nVectors += static_cast<int>(ZeroFmt >> 6 & 3);
    if (pLayout)
        pLayout->stride[StreamNr] = static_cast<uint8_t>(offset);
    return static_cast<uint32_t>(offset);
}

uint32_t XBRenderCookie::CalcSize(uint32_t ZeroFmt, uint32_t UVMap) {
    int nTextures = 0, nVectors = 0;
    return CalcLayout(ZeroFmt, 0, nTextures, nVectors, nullptr, UVMap);
}

XBRenderCookie &XBRenderCookie::BeginElements(ZeroRenderDescriptor &Desc, int nVertices, bool bScreenUV) {
    XBRenderCookie &cookie = *static_cast<XBRenderCookie *>(Desc.cookie);
    cookie._Elements.clear();
    cookie._nElement = static_cast<uint8_t>(nVertices);
    cookie._bScreenUV = bScreenUV;
    cookie._bGrows = false;
    return cookie;
}

void XBRenderCookie::AddElement(const void *pOwner, uint32_t nIndex) {
    if (fsw::gpu::Get().Following())
        _Elements.push_back((reinterpret_cast<uintptr_t>(pOwner) ^ static_cast<uint64_t>(nIndex) << 40) * 0x9e3779b97f4a7c15 ^
                nIndex);
}

void XBRenderCookie::SetupRecord(ZeroVertexRecord &Rec, unsigned char *Ptr, uint32_t ZeroFmt, int Stride, int Codec,
        int &nTextures, int &nVectors, uint32_t UVMap) {
    Rec.data = Ptr;
    if (!(ZeroFmt & (ZERO_FORMAT_POSITION4 | ZERO_FORMAT_NO_POSITION)))
        Rec.posScale = ZeroFmt & ZERO_FORMAT_PACKED_POSITION ? g_PosCodecLookup[Codec >> 16 & 0xf] * 3.051851e-05f
                : -1.0f;
    import::ForEachAttribute(ZeroFmt, UVMap, [&](int input, fsw::gpu::Attribute, int size) {
        const auto set = [&](ZeroStridedArray &array) {
            array.pBytes = Ptr;
            array.Stride = static_cast<uint32_t>(Stride);
            array.Size = static_cast<uint32_t>(size);
        };
        if (input >= 32) {
            set(Rec.vec[std::min(nVectors + input - 32, 2)]);
        } else if (input >= 16) {
            for (int stage = 0; stage < static_cast<int>(ZeroFmt >> 8 & 0xf); stage++)
                if (static_cast<int>(UVMap >> 4 * stage & 0xf) == input - 16)
                    set(Rec.uv[std::min(nTextures + stage, 7)]);
        } else {
            ZeroStridedArray *const arrays[16] = {&Rec.position, &Rec.normal, &Rec.diffuse, &Rec.specular, &Rec.vec[0],
                    &Rec.vec[1], nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &Rec.weights, &Rec.triWeights};
            if (arrays[input] && !(ZeroFmt & ZERO_FORMAT_SHADOW && input == 1))
                set(*arrays[input]);
        }
        Ptr += size;
    });
    nTextures += static_cast<int>(ZeroFmt >> 8 & 0xf);
    nVectors += static_cast<int>(ZeroFmt >> 6 & 3);
}

}  // namespace fswth
